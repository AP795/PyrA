// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT
// @ts-check

// Pvue's page side, a classic script defining globalThis.Pvue:
// - the frame rules every viewer uses: a view plus its halo band (haloRequest),
//   and when a prepared frame still serves a view (servesView, needsRender);
// - PvueClient, which drives the browser client (pvue_worker.js) for one slide;
// - SlideReport, the report a viewer shows when a slide closes (pvue/slide_report.h).
// Views are requests {epoch, generation, plane, display, x, y, width, height,
// mpp} in microns; `display` asks for the display view around `plane` (a
// channel composite where the slide has one).

(function (/** @type {{Pvue: PvueViewApi}} */ global) {
'use strict';

// The frame rules, twins of pvue/view_frame.h; ../tests/vectors/view_frame.txt
// holds the cases both test suites check. Rectangles are {x, y, width, height,
// mpp} in microns.
const clampTo = (value, low, high) => Math.min(Math.max(value, low), high);

function rasterScale(width, height, maxEdge) {
	return Math.max(1, width / maxEdge, height / maxEdge);
}

// Keep the part of the frame inside bounds at half-open, outward-rounded raster edges.
function rasterClip(frame, width, height, bounds) {
	if (!(frame.mpp > 0) || !Number.isFinite(frame.mpp) || width <= 0 || height <= 0 ||
		!(bounds.width > 0 && bounds.height > 0)) return null;
	const x0 = clampTo(Math.floor((bounds.x - frame.x) / frame.mpp), 0, width);
	const y0 = clampTo(Math.floor((bounds.y - frame.y) / frame.mpp), 0, height);
	const x1 = clampTo(Math.ceil((bounds.x + bounds.width - frame.x) / frame.mpp), 0, width);
	const y1 = clampTo(Math.ceil((bounds.y + bounds.height - frame.y) / frame.mpp), 0, height);
	return x1 > x0 && y1 > y0 ? {x0, y0, x1, y1} : null;
}

// The view plus its halo band of `halo` percent of the view's raster width on
// every side, capped per axis at `maxEdge` pixels (halo_view).
/**
 * @template {PvueRect} V
 * @param {V} view @param {number} halo @param {number} maxEdge @returns {V & {halo: number}}
 */
function haloRequest(view, halo, maxEdge) {
	const width = Math.ceil(view.width / view.mpp);
	const height = Math.ceil(view.height / view.mpp);
	const band = Math.ceil(width * halo / 100);
	const bandX = Math.max(0, Math.min(band, Math.floor((maxEdge - width) / 2))) * view.mpp;
	const bandY = Math.max(0, Math.min(band, Math.floor((maxEdge - height) / 2))) * view.mpp;
	return {...view, x: view.x - bandX, y: view.y - bandY, width: view.width + 2 * bandX,
		height: view.height + 2 * bandY, halo};
}

// `frame` holds all of `view`, at the same mpp (view_covered).
/** @param {PvueRect} frame @param {PvueRect} view */
function coversRect(frame, view) {
	return frame.mpp === view.mpp && frame.x <= view.x && frame.y <= view.y &&
		frame.x + frame.width >= view.x + view.width && frame.y + frame.height >= view.y + view.height;
}

// A frame still serves the view until the view has used up half of its actual
// halo on any side; without a halo, until the view leaves it (view_served).
/** @param {PvueRect} frame @param {PvueRect} view */
function servesRect(frame, view) {
	const marginX = Math.max(0, (frame.width - view.width) / 4);
	const marginY = Math.max(0, (frame.height - view.height) / 4);
	return coversRect(frame, {x: view.x - marginX, y: view.y - marginY, width: view.width + 2 * marginX,
		height: view.height + 2 * marginY, mpp: view.mpp});
}

// An incomplete frame is retried as the bare view: same mpp, and the frame was
// larger than the view on some axis - it carried a halo band (halo_retry).
/** @param {PvueRect} frame @param {PvueRect} view */
function haloRetry(frame, view) {
	return frame.mpp === view.mpp && (frame.width > view.width || frame.height > view.height);
}

// The request to render for `view`: the view alone where `failure` {mpp, halo}
// (or null) names its mpp and `halo`, else haloRequest (view_request). The bare
// request keeps the `halo` tag, so servesView still matches it.
/**
 * @template {PvueRect} V
 * @param {V} view @param {number} halo @param {number} maxEdge @param {PvueHaloFailure | null} failure
 * @returns {V & {halo: number}}
 */
function viewRequest(view, halo, maxEdge, failure) {
	if (failure && failure.mpp === view.mpp && failure.halo === halo) return {...view, halo};
	return haloRequest(view, halo, maxEdge);
}

// The overview of a plane's bounds, its longest edge `overviewEdge` pixels (overview_view).
/** @param {Omit<PvueRect, 'mpp'>} bounds @param {number} overviewEdge @returns {PvueRect} */
function overviewRect(bounds, overviewEdge) {
	return {x: bounds.x, y: bounds.y, width: bounds.width, height: bounds.height,
		mpp: Math.max(bounds.width, bounds.height) / overviewEdge};
}

// The backdrop under a view's frame (backdrop_rects): the part of `view` inside
// `bounds`, the world rectangle an overview image of imageWidth x imageHeight
// shows, as {source} image pixels and {target} view-raster pixels; null when
// they do not meet.
/** @param {Omit<PvueRect, 'mpp'>} bounds @param {number} imageWidth @param {number} imageHeight @param {PvueRect} view */
function backdropRects(bounds, imageWidth, imageHeight, view) {
	const x0 = Math.max(view.x, bounds.x), y0 = Math.max(view.y, bounds.y);
	const x1 = Math.min(view.x + view.width, bounds.x + bounds.width);
	const y1 = Math.min(view.y + view.height, bounds.y + bounds.height);
	if (x1 <= x0 || y1 <= y0 || bounds.width <= 0 || bounds.height <= 0 || view.mpp <= 0) return null;
	const sx = imageWidth / bounds.width, sy = imageHeight / bounds.height;
	return {
		source: {x: (x0 - bounds.x) * sx, y: (y0 - bounds.y) * sy, width: (x1 - x0) * sx, height: (y1 - y0) * sy},
		target: {x: (x0 - view.x) / view.mpp, y: (y0 - view.y) / view.mpp, width: (x1 - x0) / view.mpp,
			height: (y1 - y0) / view.mpp}
	};
}

// The settings rules (settings.h) with the bounds a server sends in
// settings_json(): {halo_default, halo_max, tbf_min, pbf_min, ...}.
// - viewHalo: a halo percent as a setting, rounded into 0..halo_max; not a number
//   is the default (view_halo_setting);
// - cacheSizeValid('tbf'|'pbf', mib, maxMiB) (cache_size_valid);
// - apply(before, after, resetCompressed, resetDecoded, slideOpen), each choice
//   {tbf, pbf, type}: a new size or type reopens the open slide, otherwise the
//   caches asked for are reset in place; without a slide nothing now
//   (settings_apply).
/** @param {PvueSettingsLimits} limits @returns {PvueSettingsRules} */
function settingsRules(limits) {
	return {
		limits,
		viewHalo(percent) {
			const value = typeof percent === 'number' ? percent : Number(percent ?? NaN);
			if (!Number.isFinite(value)) return limits.halo_default;
			return Math.min(limits.halo_max, Math.max(0, Math.round(value)));
		},
		cacheSizeValid(field, mib, maxMiB) {
			const minimum = field === 'tbf' ? limits.tbf_min : limits.pbf_min;
			return Number.isFinite(mib) && mib >= minimum && mib <= maxMiB;
		},
		apply(before, after, resetCompressed, resetDecoded, slideOpen) {
			if (!slideOpen) return {reopen: false, resetCompressed: false, resetDecoded: false};
			const changed = ['tbf', 'pbf', 'type'].some(key => Number(before[key]) !== Number(after[key]));
			if (changed) return {reopen: true, resetCompressed: false, resetDecoded: false};
			return {reopen: false, resetCompressed: Boolean(resetCompressed), resetDecoded: Boolean(resetDecoded)};
		}
	};
}

// The contrast controls' rules (pvue/contrast.h) with the bounds a server sends
// in contrast_json(): {gamma_steps, gamma_scale, gamma_stops, gamma_stick_steps,
// overview_delay_ms, texts}. A contrast is {low, high, gamma}, low and high
// fractions of the full range; a control stands at a whole step of its scale {steps, percent}. Auto and the
// pixel under the pointer have no twin: Pvue's C++ answers them wherever the
// frame was rendered.
/** @param {PvueContrastLimits} limits @returns {PvueContrastRules} */
function contrastRules(limits) {
	/** @param {number} value */
	const rounded = value => Math.sign(value) * Math.floor(Math.abs(value) + 0.5) + 0;
	/** @param {number} fraction @param {number} steps */
	const step = (fraction, steps) => rounded(clampTo(fraction, 0, 1) * steps);
	/** @param {number} gamma */
	const gammaStep = gamma => gamma > 0 && Number.isFinite(gamma)
		? clampTo(rounded(Math.log10(gamma) * limits.gamma_scale), -limits.gamma_steps, limits.gamma_steps) : 0;
	return {
		limits,
		neutral: () => ({low: 0, high: 1, gamma: 1}),
		step,
		withLow: (contrast, to, steps) => ({...contrast,
			low: clampTo(to, 0, Math.max(0, step(contrast.high, steps) - 1)) / steps}),
		withHigh: (contrast, to, steps) => ({...contrast,
			high: clampTo(to, Math.min(steps, step(contrast.low, steps) + 1), steps) / steps}),
		withGamma: (contrast, to, dragged) => {
			const at = clampTo(to, -limits.gamma_steps, limits.gamma_steps);
			const reach = dragged ? limits.gamma_stick_steps : 0;
			const stop = limits.gamma_stops.find(gamma => Math.abs(at - gammaStep(gamma)) <= reach);
			return {...contrast, gamma: stop ?? 10 ** (at / limits.gamma_scale)};
		},
		gammaStep,
		text: (at, scale) => scale.percent ? `${(100 * at / scale.steps).toFixed(1)} %` : String(at),
		gammaText: gamma => gamma.toFixed(2)
	};
}

// Two contrasts give the same picture; a missing one is the default.
/** @param {PvueContrast | undefined} a @param {PvueContrast | undefined} b */
function sameContrast(a, b) {
	return (a?.low ?? 0) === (b?.low ?? 0) && (a?.high ?? 1) === (b?.high ?? 1) && (a?.gamma ?? 1) === (b?.gamma ?? 1);
}

// Where a frame rendered for `frame` lands in the raster of `view` (placed_rect).
/** @param {PvueRect} frame @param {PvueRect} view */
function placedRect(frame, view) {
	return {x: (frame.x - view.x) / view.mpp, y: (frame.y - view.y) / view.mpp, width: frame.width / view.mpp,
		height: frame.height / view.mpp};
}

// The two requests name the same frame: slide, plane, kind of view and contrast.
/** @param {PvueView} a @param {PvueView} b */
function sameView(a, b) {
	return a.epoch === b.epoch && a.generation === b.generation && a.plane === b.plane &&
		Boolean(a.display) === Boolean(b.display) && sameContrast(a.contrast, b.contrast);
}

// The shown frame is complete and covers the view.
/** @param {{complete?: boolean, request?: PvueView} | null | undefined} frame @param {PvueView} view */
function coversView(frame, view) {
	const shown = frame?.complete && frame.request;
	return Boolean(shown) && sameView(shown, view) && coversRect(shown, view);
}

// A prepared request of the current halo serves the view.
/** @param {PvueView | null | undefined} prepared @param {PvueView} view @param {number} halo */
function servesView(prepared, view, halo) {
	return Boolean(prepared) && sameView(prepared, view) && prepared.halo === halo && servesRect(prepared, view);
}

// The shown complete frame or the request in flight already serves the view.
/**
 * @param {{complete?: boolean, request?: PvueView} | null | undefined} frame
 * @param {PvueView | null | undefined} inflight @param {PvueView} view @param {number} halo
 */
function needsRender(frame, inflight, view, halo) {
	return !(frame?.complete && servesView(frame.request, view, halo)) && !servesView(inflight, view, halo);
}

// The request that gives the shown frame `view`'s contrast, when only that sets
// them apart: the same picture, coloured again. Null when it takes a render.
/** @param {{complete?: boolean, request?: PvueView} | null | undefined} frame @param {PvueView} view @param {number} halo */
function recolourRequest(frame, view, halo) {
	const shown = frame?.complete ? frame.request : null;
	if (!shown || Boolean(shown.icc) !== Boolean(view.icc) || sameContrast(shown.contrast, view.contrast)) return null;
	const {epoch, generation, plane, display, icc, x, y, width, height, mpp} = shown;
	const request = {epoch, generation, plane, display, icc, x, y, width, height, mpp, halo: shown.halo,
		contrast: view.contrast, recolour: true};
	return servesView(request, view, halo) ? request : null;
}

// Navigation, the JS twin of pvue/view_nav.h; ../tests/vectors/view_nav.txt holds
// the cases both test suites check. `limits` are view_nav.h's constants as the
// server sends them (nav_limits_json: zoom_step, zoom_step_min, zoom_step_max,
// zoom_in_limit, wheel_max_notches, key_pan). Sizes and offsets are device
// pixels; a plane is {x, y, width, height, mpp}, a view {x, y, mpp} with (x, y)
// its centre. A zoom keeps the micron under its anchor; the coarsest view is the
// fit, or 1:1 for a plane smaller than the viewport; the viewport's edges stay on
// the plane, and an axis showing the whole plane is centred.
/** @param {PvueNavLimits} limits @returns {PvueNav} */
function nav(limits) {
	/** @type {(value: number, low: number, high: number) => number} */
	/** @type {PvueNav['zoomStep']} */
	const zoomStep = step => Number.isFinite(step) ? clampTo(step, limits.zoom_step_min, limits.zoom_step_max)
		: limits.zoom_step;
	/** @type {PvueNav['fitMpp']} */
	const fitMpp = (plane, width, height) => Math.max(plane.width / Math.max(1, width), plane.height / Math.max(1, height));
	/** @type {PvueNav['finestMpp']} */
	const finestMpp = plane => plane.mpp / limits.zoom_in_limit;
	/** @type {PvueNav['coarsestMpp']} */
	const coarsestMpp = (plane, width, height) => Math.max(fitMpp(plane, width, height), plane.mpp);
	/** @type {(centre: number, start: number, length: number, span: number) => number} */
	const clampAxis = (centre, start, length, span) => span >= length ? start + length / 2
		: clampTo(centre, start + span / 2, start + length - span / 2);
	/** @type {PvueNav['clamp']} */
	const clamp = (view, plane, width, height) => ({x: clampAxis(view.x, plane.x, plane.width, width * view.mpp),
		y: clampAxis(view.y, plane.y, plane.height, height * view.mpp), mpp: view.mpp});
	/** @type {PvueNav['constrain']} */
	const constrain = (view, plane, width, height) => clamp({x: view.x, y: view.y,
		mpp: clampTo(view.mpp, finestMpp(plane), coarsestMpp(plane, width, height))}, plane, width, height);
	return {
		limits, zoomStep, fitMpp, finestMpp, coarsestMpp, clamp, constrain,
		wheelFactor: (step, notches) => Math.pow(zoomStep(step), clampTo(notches, -limits.wheel_max_notches,
			limits.wheel_max_notches)),
		fit: (plane, width, height) => ({x: plane.x + plane.width / 2, y: plane.y + plane.height / 2,
			mpp: fitMpp(plane, width, height)}),
		native: (view, plane, width, height) => clamp({x: view.x, y: view.y, mpp: plane.mpp}, plane, width, height),
		zoom(view, plane, width, height, factor, dx, dy) {
			const mpp = clampTo(view.mpp * factor, finestMpp(plane), coarsestMpp(plane, width, height));
			return clamp({x: view.x + dx * (view.mpp - mpp), y: view.y + dy * (view.mpp - mpp), mpp}, plane, width,
				height);
		},
		pan: (view, plane, width, height, dx, dy) => clamp({x: view.x - dx * view.mpp, y: view.y - dy * view.mpp,
			mpp: view.mpp}, plane, width, height),
		keyPan: limits.key_pan,
		// The plane scaled to fit `width` x `height` and centred there (minimap_box).
		minimapBox(planeWidth, planeHeight, width, height) {
			if (!(planeWidth > 0 && planeHeight > 0 && width > 0 && height > 0)) return null;
			const scale = Math.min(width / planeWidth, height / planeHeight);
			const w = planeWidth * scale;
			const h = planeHeight * scale;
			return {x: (width - w) / 2, y: (height - h) / 2, width: w, height: h, scale};
		},
		// The plane position under a minimap point, kept on the plane (minimap_metric).
		minimapMetric: (box, plane, px, py) => ({x: plane.x + clampTo(px - box.x, 0, box.width) / box.scale,
			y: plane.y + clampTo(py - box.y, 0, box.height) / box.scale})
	};
}

// The readouts, twins of view_nav.h's zoom_text, resolution_text and
// position_text: rounded half up in integers.
const kResolutionDigits = 4;
const kResolutionMaxDecimals = 6;
/** @param {number} value @param {number} decimals */
function fixedText(value, decimals) {
	const scale = 10 ** decimals;
	const units = Math.floor(value * scale + 0.5);
	const magnitude = Math.abs(units);
	const sign = units < 0 ? '-' : '';
	if (!decimals) return `${sign}${magnitude}`;
	return `${sign}${Math.floor(magnitude / scale)}.${String(magnitude % scale).padStart(decimals, '0')}`;
}
/** @type {PvueApi['zoomText']} */
const zoomText = (nativeMpp, mpp) => `${fixedText(100 * nativeMpp / mpp, 1)}%`;
/** @param {number} mpp */
function resolutionText(mpp) {
	const magnitude = mpp > 0 ? Math.floor(Math.log10(mpp)) : 0;
	return `${fixedText(mpp, Math.min(Math.max(kResolutionDigits - 1 - magnitude, 0), kResolutionMaxDecimals))} µm/px`;
}
/** @type {PvueApi['positionText']} */
const positionText = (x, y) => `${fixedText(x, 1)}, ${fixedText(y, 1)} µm`;

// A browser wheel event in notches, positive zooming out (Pvue.nav's
// wheelFactor takes notches). Browsers report pixels, about this many to a notch
// (Chrome, Edge, Firefox in pixel mode), or lines, a third of a notch each; a
// page is a notch.
const kWheelPixelsPerNotch = 100;
const kWheelLinesPerNotch = 3;
/** @param {{deltaMode: number, deltaY: number}} event */
function wheelNotches(event) {
	return event.deltaMode === 1 ? event.deltaY / kWheelLinesPerNotch
		: event.deltaMode === 2 ? event.deltaY : event.deltaY / kWheelPixelsPerNotch;
}

// A URL template's {name} placeholders replaced by `values`, URL-encoded.
/** @param {string} template @param {Record<string, string | number>} values */
function fillTemplate(template, values) {
	return template.replace(/\{(\w+)\}/g, (match, key) => key in values ? encodeURIComponent(values[key]) : match);
}

// What a failure is remembered by: a plane, or the composite around it.
/** @param {{display?: boolean, plane: number}} request */
function viewKey(request) {
	return `${request.display ? 'display' : 'plane'}:${request.plane}`;
}

// Drives pvue_worker.js for the open slide. `options`: workerUrl, clientUrl,
// urls {geometry, tile, render} (templates; render without query), headers,
// tbfMiB and pbfMiB (cache budgets; pbfMiB 0: none), topology (0 arena, 1 per
// level), threads, frameBitmaps (default true: onFrame receives an ImageBitmap;
// false: onFrame receives RGBA8 pixels), and callbacks onOpened(composites),
// onFrame(message), onError(message), onCache(usage), onStarted(), onStartFailed(reason).
// acceptsFrame(request) can reject a frame the page has superseded. The check
// also runs after asynchronous conversion, before ownership passes to onFrame.
/** @implements {PvueClientInstance} */
class PvueClient {
	/** @param {PvueClientOptions} options */
	constructor(options) {
		this.options = options;
		/** @type {Worker | null} */
		this.worker = null;
		this.generation = 0;
		this.ready = false;
		this.started = false;
		this.icc = false;
		/** @type {string | null} */
		this.startFailed = null;
		/** @type {Set<string>} */
		this.failed = new Set();
		/** @type {PvueComposite[]} */
		this.composites = [];
		this.next = 0;
		this.firstRequest = 1;
		/** @type {Record<PvueLane, number>} */
		this.shown = {view: 0, overview: 0};
		/** @type {Map<number, (answer: any) => void>} */
		this.asked = new Map();
	}

	static available() { return typeof Worker !== 'undefined'; }

	// Starts the worker and its WebAssembly module, before any slide: `started`
	// becomes true (onStarted) once the module and its decode threads run, or
	// `startFailed` holds the reason (onStartFailed). Only a started client renders.
	start() {
		if (!PvueClient.available()) return false;
		if (!this.worker) {
			this.worker = new Worker(`${this.options.workerUrl}?client=${encodeURIComponent(this.options.clientUrl)}`);
			this.worker.onmessage = event => this.message(event.data);
		}
		return true;
	}

	/** @param {number} generation */
	open(generation) {
		this.ready = false;
		this.firstRequest = this.next + 1;
		this.failed.clear();
		for (const answer of this.asked.values()) answer(undefined);
		this.asked.clear();
		this.composites = [];
		this.generation = generation;
		if (!this.start()) return false;
		const {urls, headers, tbfMiB, pbfMiB, topology = 0, threads, frameBitmaps = true} = this.options;
		this.worker.postMessage(/** @satisfies {PvueWorkerTask} */ ({type: 'open', generation, urls, headers, tbfMiB, pbfMiB,
			topology, threads, bitmaps: frameBitmaps}));
		return true;
	}

	// The browser renders this request itself.
	/** @param {PvueView} request */
	usable(request) {
		return this.ready && this.generation === request.generation && (!request.icc || this.icc) &&
			!this.failed.has(viewKey(request));
	}

	// The browser can decode the server's frame for this view.
	/** @param {PvueView} request */
	decodes(request) {
		return this.ready && this.generation === request.generation;
	}

	// Empties the open slide's caches, `caches` = 1 compressed | 2 decoded
	// (PYRA_CACHE_*); onCache answers with the usage after, onClearFailed(reason)
	// if the module refused.
	/** @param {number} caches */
	clear(caches) {
		if (this.worker && this.ready) this.worker.postMessage(/** @satisfies {PvueWorkerTask} */ ({type: 'clear', caches}));
	}

	// Low and High fitted to the samples of the view the browser rendered last,
	// inside `view`; null when it holds none of that plane.
	/** @param {PvueView} view @returns {Promise<PvueContrast | null>} */
	async autoContrast(view) { return (await this.ask('auto', {request: view})) ?? null; }

	// The sample of the view the browser rendered last at (x, y) microns, as
	// frame_pixel_text writes it; empty when there is none to show.
	/** @param {PvueView} view @param {number} x @param {number} y @returns {Promise<string>} */
	async pixelText(view, x, y) { return (await this.ask('pixel', {request: view, x, y})) ?? ''; }

	// An open answers what was asked about the slide before with undefined.
	/** @param {'auto' | 'pixel'} type @param {any} fields @returns {Promise<any>} */
	ask(type, fields) {
		if (!this.worker || !this.ready) return Promise.resolve(undefined);
		return new Promise(resolve => {
			const id = ++this.next;
			this.asked.set(id, resolve);
			this.worker.postMessage(/** @satisfies {PvueWorkerTask} */ ({type, id, ...fields}));
		});
	}

	// Asks for the client's cache usage; onCache({compressed, decoded}) answers,
	// each {bytes, cap} (absent before the client has a slide).
	cacheUsage() {
		if (this.worker) this.worker.postMessage(/** @satisfies {PvueWorkerTask} */ ({type: 'cache'}));
	}

	// `type` 'render' renders in the browser; 'server' decodes the server's frame.
	/** @param {PvueView} request @param {'render' | 'server'} type @param {PvueLane} lane */
	send(request, type = 'render', lane = 'view') {
		request.id = ++this.next;
		request.lane = lane;
		request.started = performance.now();
		this.worker.postMessage(/** @satisfies {PvueWorkerTask} */ ({type, request}));
	}

	/** @param {PvueFrameMessage} message */
	async deliverFrame(message) {
		const {request} = message;
		const lane = request.lane || 'view';
		const current = () => message.generation === this.generation && request.id >= this.firstRequest &&
			request.id >= this.shown[lane] && (this.options.acceptsFrame?.(request) ?? true);
		if (!this.options.onFrame || !current()) { message.bitmap?.close(); return; }
		this.shown[lane] = request.id;
		if (!message.bitmap && this.options.frameBitmaps !== false) {
			try {
				const bitmap = await createImageBitmap(new ImageData(new Uint8ClampedArray(message.pixels),
					message.width, message.height), {colorSpaceConversion: 'none'});
				if (!current()) { bitmap.close(); return; }
				const {pixels, ...frame} = message;
				message = {...frame, bitmap};
			} catch (error) {
				if (current()) this.options.onError?.({type: 'error', generation: message.generation,
					plane: request.plane, display: request.display, lane, request, server: message.server,
					message: error?.message ?? String(error), conversion: true});
				return;
			}
		}
		this.options.onFrame(message);
	}

	/** @param {PvueWorkerReply} message */
	message(message) {
		if (message.type === 'started') {
			this.started = true;
			this.icc = Boolean(message.icc);
			this.options.onStarted?.();
			return;
		}
		if (message.type === 'start-failed') {
			this.startFailed = message.message;
			this.options.onStartFailed?.(message.message);
			return;
		}
		if (message.generation !== this.generation) { message.bitmap?.close(); return; }
		if (message.type === 'opened') {
			this.ready = true;
			this.composites = message.composites || [];
			this.options.onOpened?.(this.composites);
		} else if (message.type === 'error') {
			if (message.plane < 0) this.ready = false;
			else if (!message.server) this.failed.add(viewKey(message));
			this.options.onError?.(message);
		} else if (message.type === 'cache') {
			this.options.onCache?.(message);
		} else if (message.type === 'auto' || message.type === 'pixel') {
			this.asked.get(message.id)?.(message.type === 'auto' ? message.contrast : message.text);
			this.asked.delete(message.id);
		} else if (message.type === 'clear-failed') {
			this.options.onClearFailed?.(message.message);
		} else if (message.type === 'frame') {
			void this.deliverFrame(message);
		}
	}
}

// What a viewer reports when a slide closes: the JS twin of Pvue's C++
// SlideReport (slide_report.h), which defines it; both write the same text from
// the same events. Times are milliseconds (performance.now()); the caches are
// the caller's, named at open. Figures use integer arithmetic so that the
// digits match the C++ ones.
const kBytesPerMiB = 1024 * 1024;
const kWaitPercentile = 95;
const kColumnGap = '   ';

const roundMs = ms => Math.floor(ms + 0.5);
const grouped = value => String(value).replace(/\B(?=(\d{3})+(?!\d))/g, ',');
const tenths = value => `${Math.floor(value / 10)}.${value % 10}`;

/** @param {number} ms */
function duration(ms) {
	const seconds = Math.floor(Math.max(ms, 0) / 1000);
	if (seconds < 60) return `${seconds} s`;
	if (seconds < 3600) return `${Math.floor(seconds / 60)} min ${seconds % 60} s`;
	return `${Math.floor(seconds / 3600)} h ${Math.floor(seconds % 3600 / 60)} min`;
}

/** @param {PvueCacheSample | null} last @param {number} hits @param {number} misses */
function hitsCell(last, hits, misses) {
	if (!last) return '-';
	if (!last.capBytes) return 'off';
	if (last.hitsKnown === false) return 'n/a';
	const lookups = hits + misses;
	if (!lookups) return 'no lookups';
	return `${tenths(Math.floor(1000 * hits / lookups))}% (${grouped(hits)} / ${grouped(misses)})`;
}

/** @param {PvueCacheSample | null} last @param {number} peak */
function peakCell(last, peak) {
	if (!last) return '-';
	if (!last.capBytes) return 'off';
	const cap = last.capBytes;
	const mib = bytes => tenths(Math.floor((bytes * 10 + kBytesPerMiB / 2) / kBytesPerMiB));
	return `${mib(peak)} / ${mib(cap)} MiB (${tenths(Math.floor((peak * 1000 + Math.floor(cap / 2)) / cap))}%)`;
}

// A cache panel's row, the JS twin of pvue/cache_text.h (cache_text, cache_title,
// level_text); ../tests/vectors/cache_text.txt holds the cases both test suites
// check. `row` is {bytes, cap, held, hits, misses, bypassed} as /api/cache and
// PvueClient.cacheUsage give it; an absent figure is unknown.
const kDecimalMiBBelow = 10 * kBytesPerMiB;
const kSeparator = ' · ';
const knownStat = value => value !== null && value !== undefined;
const cacheMiB = bytes => bytes < kDecimalMiBBelow ? tenths(Math.floor((bytes * 10 + kBytesPerMiB / 2) / kBytesPerMiB))
	: String(Math.floor((bytes + kBytesPerMiB / 2) / kBytesPerMiB));
const percentOf = (part, whole) => Math.floor((200 * part + whole) / (2 * whole));

/** @param {PvueCacheRow | null | undefined} row */
function cacheText(row) {
	if (!row || !knownStat(row.bytes)) return '—';
	if (!row.cap) return 'off';
	let text = `${cacheMiB(row.bytes)} / ${cacheMiB(row.cap)} MiB`;
	if (knownStat(row.held)) text += `${kSeparator}${grouped(row.held)} tiles`;
	text += `${kSeparator}${percentOf(row.bytes, row.cap)}% full`;
	if (knownStat(row.hits) && knownStat(row.misses) && row.hits + row.misses > 0)
		text += `${kSeparator}${tenths(Math.floor(1000 * row.hits / (row.hits + row.misses)))}% hits`;
	if (row.bypassed > 0) text += `${kSeparator}${grouped(row.bypassed)} bypassed`;
	return text;
}

/** @param {PvueCacheRow | null | undefined} row @param {boolean} compressed */
function cacheTitle(row, compressed) {
	if (!row || !knownStat(row.bytes) || !row.cap) return '';
	const parts = [];
	if (row.held > 0) {
		const kib = tenths(Math.floor((Math.floor(row.bytes * 10 / row.held) + 512) / 1024));
		parts.push(compressed ? `${grouped(row.held)} tiles of ${kib} KiB on average, each stored at its own size.`
			: `${grouped(row.held)} tiles in slots of ${kib} KiB on average, a slot per decoded tile.`);
	}
	if (knownStat(row.hits) && knownStat(row.misses))
		parts.push(`${grouped(row.hits)} hits, ${grouped(row.misses)} misses since the image was opened.`);
	if (row.bypassed > 0)
		parts.push(`${grouped(row.bypassed)} tiles were sent past this cache: no slot was free to hold them. ` +
			'Open the slide with a larger TBF.');
	return parts.join(' ');
}

// `use` is {level, synthetic, compressedTiles, decodedTiles, decodedSlots}.
/** @param {PvueLevelUse} use */
function levelText(use) {
	if (use.level < 0) return 'Level: awaiting first render';
	if (use.synthetic) return `Level ${use.level}: synthetic, no tile cache`;
	let text = `Level ${use.level}: TBF ${grouped(use.compressedTiles)} tiles${kSeparator}PBF ` +
		`${grouped(use.decodedTiles)} / ${grouped(use.decodedSlots)} slots`;
	if (use.decodedSlots > 0) text += ` (${percentOf(use.decodedTiles, use.decodedSlots)}%)`;
	return text;
}

/**
 * @typedef {{name: string, last: PvueCacheSample | null, peakBytes: number, carriedHits: number,
 *   carriedMisses: number}} PvueReportCache
 */
/** @implements {PvueSlideReport} */
class SlideReport {
	constructor() {
		this.open = false;
		/** @type {PvueReportCache[]} */
		this.caches = [];
// Set by opened().
		/** @type {string} */ this.path;
		/** @type {number} */ this.openedAt;
		/** @type {number[]} */ this.waits;
		/** @type {number | null} */ this.firstDisplay;
		/** @type {number} */ this.waitStart;
		/** @type {number} */ this.actions;
		/** @type {number} */ this.served;
		/** @type {boolean} */ this.waiting;
	}

	/** @param {string} path @param {number} t @param {string[]} names */
	opened(path, t, names = []) {
		Object.assign(this, {path, openedAt: t, open: true, caches: [], waits: [], firstDisplay: null,
			waitStart: 0, actions: 0, served: 0, waiting: false});
		for (const name of names) this.addCache(name);
	}

	isOpen() { return this.open; }
	close() { this.open = false; }

	// A cache that appears after the open; its index follows the declared ones.
	/** @param {string} name */
	addCache(name) {
		this.caches.push({name, last: null, peakBytes: 0, carriedHits: 0, carriedMisses: 0});
		return this.caches.length - 1;
	}

	/** @param {boolean} covered @param {number} t */
	action(covered, t) {
		if (!this.open || this.firstDisplay === null) return;
		++this.actions;
		if (covered) {
			++this.served;
			if (this.waiting) { this.waits.push(t - this.waitStart); this.waiting = false; }
		} else if (!this.waiting) {
			this.waiting = true;
			this.waitStart = t;
		}
	}

	/** @param {boolean} coversCurrent @param {number} t */
	shown(coversCurrent, t) {
		if (!this.open || !coversCurrent) return;
		if (this.firstDisplay === null) { this.firstDisplay = t - this.openedAt; return; }
		if (this.waiting) { this.waits.push(t - this.waitStart); this.waiting = false; }
	}

	// sample: {usedBytes, capBytes, hits, misses, hitsKnown}.
	/** @param {number} index @param {PvueCacheSample} sample */
	cache(index, sample) {
		const cache = this.open && this.caches[index];
		if (!cache) return;
		cache.last = {...sample};
		cache.peakBytes = Math.max(cache.peakBytes, sample.usedBytes);
	}

	// The cache's counts restart: those so far are carried into the report.
	/** @param {number} index */
	cacheReset(index) {
		const cache = this.open && this.caches[index];
		if (!cache?.last) return;
		cache.carriedHits += cache.last.hits;
		cache.carriedMisses += cache.last.misses;
		cache.last.hits = cache.last.misses = 0;
	}

	/** @param {number} t */
	text(t) {
		const lines = [`Slide report: ${this.path} (open ${duration(t - this.openedAt)})`,
			this.firstDisplay === null ? 'Open → first display: none' : `Open → first display: ${roundMs(this.firstDisplay)} ms`,
			`Display after a user action: ${grouped(this.actions)} actions, ${grouped(this.served)} served from the shown image`];
		const unfinished = this.waiting ? ', 1 unfinished' : '';
		if (!this.waits.length) lines.push(`  no waits${unfinished}`);
		else {
			const sorted = [...this.waits].sort((a, b) => a - b);
			const n = sorted.length;
			const mean = this.waits.reduce((sum, wait) => sum + wait, 0) / n;
			const median = n % 2 ? sorted[(n - 1) / 2] : (sorted[n / 2 - 1] + sorted[n / 2]) / 2;
			const rank = Math.floor((kWaitPercentile * n + 99) / 100);
			lines.push(`  ${grouped(n)} waits: mean ${roundMs(mean)} ms, median ${roundMs(median)} ms, ` +
				`p${kWaitPercentile} ${roundMs(sorted[rank - 1])} ms, max ${roundMs(sorted[n - 1])} ms${unfinished}`);
		}
		if (this.caches.length) {
			const rows = [['Cache', 'Hits', 'Peak'], ...this.caches.map(cache => [cache.name,
				hitsCell(cache.last, cache.carriedHits + (cache.last?.hits ?? 0), cache.carriedMisses + (cache.last?.misses ?? 0)),
				peakCell(cache.last, cache.peakBytes)])];
			const widths = [0, 1].map(column => Math.max(...rows.map(row => row[column].length)));
			for (const row of rows)
				lines.push(`  ${row[0].padEnd(widths[0])}${kColumnGap}${row[1].padEnd(widths[1])}${kColumnGap}${row[2]}`);
		}
		return lines.join('\n');
	}
}

// pvue_settings.js adds the rest.
global.Pvue = {rasterScale, rasterClip, haloRequest, coversRect, servesRect, haloRetry, viewRequest, overviewRect, backdropRects, placedRect, settingsRules, contrastRules, sameContrast, coversView, servesView, needsRender,
	recolourRequest,
	nav, wheelNotches, zoomText, resolutionText, positionText, cacheText, cacheTitle, levelText, fillTemplate, viewKey, PvueClient, SlideReport};
})(globalThis);
