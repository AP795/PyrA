// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// Pvue's page side, a classic script defining globalThis.Pvue:
// - the frame rules every viewer uses: a view plus its halo band (haloRequest),
//   and when a prepared frame still serves a view (servesView, needsRender);
// - PvueClient, which drives the browser client (pvue_worker.js) for one slide;
// - SlideReport, the report a viewer shows when a slide closes (../slide_report.h).
// Views are requests {epoch, generation, plane, display, x, y, width, height,
// mpp} in microns; `display` asks for the display view around `plane` (a
// channel composite where the slide has one).

(function (global) {
'use strict';

// The frame rules, twins of ../view_frame.h; ../tests/vectors/view_frame.txt
// holds the cases both test suites check. Rectangles are {x, y, width, height,
// mpp} in microns.
//
// The view plus its halo band of `halo` percent of the view's raster width on
// every side, capped per axis at `maxEdge` pixels (halo_view).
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
function coversRect(frame, view) {
	return frame.mpp === view.mpp && frame.x <= view.x && frame.y <= view.y &&
		frame.x + frame.width >= view.x + view.width && frame.y + frame.height >= view.y + view.height;
}

// A frame still serves the view until the view has used up half of its actual
// halo on any side; without a halo, until the view leaves it (view_served).
function servesRect(frame, view) {
	const marginX = Math.max(0, (frame.width - view.width) / 4);
	const marginY = Math.max(0, (frame.height - view.height) / 4);
	return coversRect(frame, {x: view.x - marginX, y: view.y - marginY, width: view.width + 2 * marginX,
		height: view.height + 2 * marginY, mpp: view.mpp});
}

// The overview of a plane's bounds, its longest edge `overviewEdge` pixels (overview_view).
function overviewRect(bounds, overviewEdge) {
	return {x: bounds.x, y: bounds.y, width: bounds.width, height: bounds.height,
		mpp: Math.max(bounds.width, bounds.height) / overviewEdge};
}

// The two requests name the same frame: slide, plane and kind of view.
function sameView(a, b) {
	return a.epoch === b.epoch && a.generation === b.generation && a.plane === b.plane &&
		Boolean(a.display) === Boolean(b.display);
}

// The shown frame is complete and covers the view.
function coversView(frame, view) {
	const shown = frame?.complete && frame.request;
	return Boolean(shown) && sameView(shown, view) && coversRect(shown, view);
}

// A prepared request of the current halo serves the view.
function servesView(prepared, view, halo) {
	return Boolean(prepared) && sameView(prepared, view) && prepared.halo === halo && servesRect(prepared, view);
}

// The shown complete frame or the request in flight already serves the view.
function needsRender(frame, inflight, view, halo) {
	return !(frame?.complete && servesView(frame.request, view, halo)) && !servesView(inflight, view, halo);
}

// Navigation, the JS twin of ../view_nav.h; ../tests/vectors/view_nav.txt holds
// the cases both test suites check. `limits` are view_nav.h's constants as the
// server sends them (/api/state "nav": zoom_step, zoom_step_min, zoom_step_max,
// zoom_in_limit, zoom_out_limit, wheel_max_notches, key_pan). Sizes and offsets
// are device pixels; a plane is {x, y, width, height, mpp}, a view {x, y, mpp}
// with (x, y) its centre.
function nav(limits) {
	const clampTo = (value, low, high) => Math.min(Math.max(value, low), high);
	const zoomStep = step => Number.isFinite(step) ? clampTo(step, limits.zoom_step_min, limits.zoom_step_max)
		: limits.zoom_step;
	const fitMpp = (plane, width, height) => Math.max(plane.width / Math.max(1, width), plane.height / Math.max(1, height));
	const clamp = (view, plane) => ({x: clampTo(view.x, plane.x, plane.x + plane.width),
		y: clampTo(view.y, plane.y, plane.y + plane.height), mpp: view.mpp});
	return {
		limits, zoomStep, fitMpp, clamp,
		wheelFactor: (step, notches) => Math.pow(zoomStep(step), clampTo(notches, -limits.wheel_max_notches,
			limits.wheel_max_notches)),
		fit: (plane, width, height) => ({x: plane.x + plane.width / 2, y: plane.y + plane.height / 2,
			mpp: fitMpp(plane, width, height)}),
		native: (view, plane) => clamp({x: view.x, y: view.y, mpp: plane.mpp}, plane),
		zoom(view, plane, width, height, factor, dx, dy) {
			const coarsest = Math.max(fitMpp(plane, width, height), plane.mpp) * limits.zoom_out_limit;
			const mpp = clampTo(view.mpp * factor, plane.mpp / limits.zoom_in_limit, coarsest);
			return clamp({x: view.x + dx * (view.mpp - mpp), y: view.y + dy * (view.mpp - mpp), mpp}, plane);
		},
		pan: (view, plane, dx, dy) => clamp({x: view.x - dx * view.mpp, y: view.y - dy * view.mpp, mpp: view.mpp}, plane),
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
function fixedText(value, decimals) {
	const scale = 10 ** decimals;
	const units = Math.floor(value * scale + 0.5);
	const magnitude = Math.abs(units);
	const sign = units < 0 ? '-' : '';
	if (!decimals) return `${sign}${magnitude}`;
	return `${sign}${Math.floor(magnitude / scale)}.${String(magnitude % scale).padStart(decimals, '0')}`;
}
const zoomText = (nativeMpp, mpp) => `${fixedText(100 * nativeMpp / mpp, 1)}%`;
function resolutionText(mpp) {
	const magnitude = mpp > 0 ? Math.floor(Math.log10(mpp)) : 0;
	return `${fixedText(mpp, Math.min(Math.max(kResolutionDigits - 1 - magnitude, 0), kResolutionMaxDecimals))} µm/px`;
}
const positionText = (x, y) => `${fixedText(x, 1)}, ${fixedText(y, 1)} µm`;

// A URL template's {name} placeholders replaced by `values`, URL-encoded.
function fillTemplate(template, values) {
	return template.replace(/\{(\w+)\}/g, (match, key) => key in values ? encodeURIComponent(values[key]) : match);
}

// What a failure is remembered by: a plane, or the composite around it.
function viewKey(request) {
	return `${request.display ? 'display' : 'plane'}:${request.plane}`;
}

// Drives pvue_worker.js for the open slide. `options`: workerUrl, clientUrl,
// urls {geometry, tile, render} (templates; render without query), headers,
// tbfMiB and pbfMiB (cache budgets; pbfMiB 0: none), topology (0 arena, 1 per
// level), threads, and callbacks onOpened(composites), onFrame(message),
// onError(message), onCache(usage), onStarted(), onStartFailed(reason). Frames of each lane arrive in request order; an older one
// than the newest shown is dropped.
class PvueClient {
	constructor(options) {
		this.options = options;
		this.worker = null;
		this.generation = 0;
		this.ready = false;
		this.started = false;
		this.icc = false;
		this.startFailed = null;
		this.failed = new Set();
		this.composites = [];
		this.next = 0;
		this.shown = {view: 0, overview: 0};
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

	open(generation) {
		this.ready = false;
		this.failed.clear();
		this.composites = [];
		this.generation = generation;
		if (!this.start()) return false;
		const {urls, headers, tbfMiB, pbfMiB, topology = 0, threads} = this.options;
		this.worker.postMessage({type: 'open', generation, urls, headers, tbfMiB, pbfMiB, topology, threads});
		return true;
	}

	// The browser renders this request itself.
	usable(request) {
		return this.ready && this.generation === request.generation && (!request.icc || this.icc) &&
			!this.failed.has(viewKey(request));
	}

	// The browser can decode the server's frame for this view.
	decodes(request) {
		return this.ready && this.generation === request.generation;
	}

	// Empties the open slide's caches, `caches` = 1 compressed | 2 decoded
	// (PYRA_CACHE_*); onCache answers with the usage after, onClearFailed(reason)
	// if the module refused.
	clear(caches) {
		if (this.worker && this.ready) this.worker.postMessage({type: 'clear', caches});
	}

	// Asks for the client's cache usage; onCache({compressed, decoded}) answers,
	// each {bytes, cap} (absent before the client has a slide).
	cacheUsage() {
		if (this.worker) this.worker.postMessage({type: 'cache'});
	}

	// `type` 'render' renders in the browser; 'server' decodes the server's frame.
	send(request, type = 'render', lane = 'view') {
		request.id = ++this.next;
		request.lane = lane;
		request.started = performance.now();
		this.worker.postMessage({type, request});
	}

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
		if (message.generation !== this.generation) return;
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
		} else if (message.type === 'clear-failed') {
			this.options.onClearFailed?.(message.message);
		} else if (message.type === 'frame') {
			const lane = message.request.lane || 'view';
			if (message.request.id < this.shown[lane]) return;
			this.shown[lane] = message.request.id;
			this.options.onFrame?.(message);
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

function duration(ms) {
	const seconds = Math.floor(Math.max(ms, 0) / 1000);
	if (seconds < 60) return `${seconds} s`;
	if (seconds < 3600) return `${Math.floor(seconds / 60)} min ${seconds % 60} s`;
	return `${Math.floor(seconds / 3600)} h ${Math.floor(seconds % 3600 / 60)} min`;
}

function hitsCell(last, hits, misses) {
	if (!last) return '-';
	if (!last.capBytes) return 'off';
	if (last.hitsKnown === false) return 'n/a';
	const lookups = hits + misses;
	if (!lookups) return 'no lookups';
	return `${tenths(Math.floor(1000 * hits / lookups))}% (${grouped(hits)} / ${grouped(misses)})`;
}

function peakCell(last, peak) {
	if (!last) return '-';
	if (!last.capBytes) return 'off';
	const cap = last.capBytes;
	const mib = bytes => tenths(Math.floor((bytes * 10 + kBytesPerMiB / 2) / kBytesPerMiB));
	return `${mib(peak)} / ${mib(cap)} MiB (${tenths(Math.floor((peak * 1000 + Math.floor(cap / 2)) / cap))}%)`;
}

// A cache panel's row, the JS twin of ../cache_text.h (cache_text, cache_title,
// level_text); ../tests/vectors/cache_text.txt holds the cases both test suites
// check. `row` is {bytes, cap, held, hits, misses, bypassed} as /api/cache and
// PvueClient.cacheUsage give it; an absent figure is unknown.
const kDecimalMiBBelow = 10 * kBytesPerMiB;
const kSeparator = ' · ';
const knownStat = value => value !== null && value !== undefined;
const cacheMiB = bytes => bytes < kDecimalMiBBelow ? tenths(Math.floor((bytes * 10 + kBytesPerMiB / 2) / kBytesPerMiB))
	: String(Math.floor((bytes + kBytesPerMiB / 2) / kBytesPerMiB));
const percentOf = (part, whole) => Math.floor((200 * part + whole) / (2 * whole));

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
function levelText(use) {
	if (use.level < 0) return 'Level: awaiting first render';
	if (use.synthetic) return `Level ${use.level}: synthetic, no tile cache`;
	let text = `Level ${use.level}: TBF ${grouped(use.compressedTiles)} tiles${kSeparator}PBF ` +
		`${grouped(use.decodedTiles)} / ${grouped(use.decodedSlots)} slots`;
	if (use.decodedSlots > 0) text += ` (${percentOf(use.decodedTiles, use.decodedSlots)}%)`;
	return text;
}

class SlideReport {
	constructor() { this.open = false; this.caches = []; }

	opened(path, t, names = []) {
		Object.assign(this, {path, openedAt: t, open: true, caches: [], waits: [], firstDisplay: null,
			waitStart: 0, actions: 0, served: 0, waiting: false});
		for (const name of names) this.addCache(name);
	}

	isOpen() { return this.open; }
	close() { this.open = false; }

	// A cache that appears after the open; its index follows the declared ones.
	addCache(name) {
		this.caches.push({name, last: null, peakBytes: 0, carriedHits: 0, carriedMisses: 0});
		return this.caches.length - 1;
	}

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

	shown(coversCurrent, t) {
		if (!this.open || !coversCurrent) return;
		if (this.firstDisplay === null) { this.firstDisplay = t - this.openedAt; return; }
		if (this.waiting) { this.waits.push(t - this.waitStart); this.waiting = false; }
	}

	// sample: {usedBytes, capBytes, hits, misses, hitsKnown}.
	cache(index, sample) {
		const cache = this.open && this.caches[index];
		if (!cache) return;
		cache.last = {...sample};
		cache.peakBytes = Math.max(cache.peakBytes, sample.usedBytes);
	}

	// The cache's counts restart: those so far are carried into the report.
	cacheReset(index) {
		const cache = this.open && this.caches[index];
		if (!cache?.last) return;
		cache.carriedHits += cache.last.hits;
		cache.carriedMisses += cache.last.misses;
		cache.last.hits = cache.last.misses = 0;
	}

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

global.Pvue = {haloRequest, coversRect, servesRect, overviewRect, coversView, servesView, needsRender,
	nav, zoomText, resolutionText, positionText, cacheText, cacheTitle, levelText, fillTemplate, viewKey, PvueClient, SlideReport};
})(globalThis);
