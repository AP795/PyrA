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

// The view plus its halo band of `halo` percent of the view's raster width on
// every side, capped per axis at `maxEdge` pixels.
function haloRequest(view, halo, maxEdge) {
	const width = Math.ceil(view.width / view.mpp);
	const height = Math.ceil(view.height / view.mpp);
	const band = Math.ceil(width * halo / 100);
	const bandX = Math.max(0, Math.min(band, Math.floor((maxEdge - width) / 2))) * view.mpp;
	const bandY = Math.max(0, Math.min(band, Math.floor((maxEdge - height) / 2))) * view.mpp;
	return {...view, x: view.x - bandX, y: view.y - bandY, width: view.width + 2 * bandX,
		height: view.height + 2 * bandY, halo};
}

// A prepared rectangle of the current halo serves the view until the view has
// used up half of its actual halo on any side; without a halo, until the view
// leaves it.
function servesView(prepared, view, halo) {
	if (!prepared || prepared.epoch !== view.epoch || prepared.generation !== view.generation ||
		prepared.plane !== view.plane || Boolean(prepared.display) !== Boolean(view.display) ||
		prepared.mpp !== view.mpp || prepared.halo !== halo) return false;
	const marginX = Math.max(0, (prepared.width - view.width) / 4);
	const marginY = Math.max(0, (prepared.height - view.height) / 4);
	return prepared.x <= view.x - marginX && prepared.y <= view.y - marginY &&
		prepared.x + prepared.width >= view.x + view.width + marginX &&
		prepared.y + prepared.height >= view.y + view.height + marginY;
}

// The shown complete frame or the request in flight already serves the view.
function needsRender(frame, inflight, view, halo) {
	return !(frame?.complete && servesView(frame.request, view, halo)) && !servesView(inflight, view, halo);
}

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
		return this.ready && this.generation === request.generation && !this.failed.has(viewKey(request));
	}

	// The browser can at least decode the server's frame of this request's plane.
	decodes(request) {
		return this.ready && this.generation === request.generation && !request.display;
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
			if (message.plane >= 0) this.failed.add(viewKey(message));
			else this.ready = false;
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

global.Pvue = {haloRequest, servesView, needsRender, fillTemplate, viewKey, PvueClient, SlideReport};
})(globalThis);
