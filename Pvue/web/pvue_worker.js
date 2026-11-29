// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// Pvue's browser-client worker. PyrA's reader and Pvue's display rule, compiled
// to WebAssembly (pvue_client.js, built from Pvue/wasm), hold a sister copy of
// the open slide, built from the server's geometry. Each view is rendered here
// from the stored tiles the server sends unchanged - a channel composite from
// its monochrome channel tiles; tiles a render lacks are fetched, put, and the
// view rendered again until it is complete. A pass posts its frame only when it
// is complete, or when it is the last pass a render allows: a first pass after a
// jump holds none of the view's tiles and would show black where the page keeps
// the previous frame over the overview until the tiles arrive.
//
// Views travel in lanes ('view', 'overview'): a newer request supersedes an
// older one of its own lane between passes. Passes of different lanes never
// overlap, so the tiles one render asked for are the tiles it takes.
//
// The page addresses the server through URL templates with {generation},
// {level} and {tile} placeholders and sends its own headers (Pvue.PvueClient).

'use strict';

const kMissingBatch = 64;
// A browser's connections per host: more fetches in flight only queue.
const kConcurrentFetches = 6;
// Each pass can reveal tiles of at most one more level; more means no progress.
const kMaxPasses = 12;
const kStatusOk = 0;
const kStatusIncomplete = 6;

// The client script comes from the worker's own URL (?client=, set by
// Pvue.PvueClient) and is loaded at once, as the worker starts.
const kClientUrl = new URL(self.location.href).searchParams.get('client') || 'pvue_client.js';

let module = null;
let session = null;
let exclusive = Promise.resolve();

function fill(template, values) {
	return template.replace(/\{(\w+)\}/g, (match, key) => key in values ? encodeURIComponent(values[key]) : match);
}

async function api(slide, path) {
	const response = await fetch(path, {headers: slide.headers, signal: slide.abort.signal});
	if (!response.ok) throw new Error(`${path.split('?')[0]}: server returned ${response.status}`);
	return response;
}

function clientError() { return module.UTF8ToString(module._pvue_client_error()); }

function withBytes(bytes, action) {
	const pointer = module._malloc(Math.max(1, bytes.length));
	module.HEAPU8.set(bytes, pointer);
	try { return action(pointer); } finally { module._free(pointer); }
}

// Runs `task` alone: a render pass with the fetches it starts.
function alone(task) {
	const run = exclusive.then(task);
	exclusive = run.catch(() => {});
	return run;
}

// Decoding runs on threads sharing WebAssembly memory, which a browser allows
// only on a cross-origin isolated page (the server sends COOP/COEP). Its thread
// workers must load the client script, not this one. The module resolves only
// once every thread has loaded; a browser that never starts them (the Claude
// app's browser pane starts none) would leave it pending, so the start is
// bounded and its outcome posted: 'started', or 'start-failed' with the reason.
const kStartTimeoutMs = 20000;
let ready;
if (self.crossOriginIsolated !== false) {
	importScripts(kClientUrl);
	ready = Promise.race([createPvueClient({mainScriptUrlOrBlob: kClientUrl}),
		new Promise((_, reject) => setTimeout(() => reject(new Error(
			`its decode threads did not start within ${kStartTimeoutMs / 1000} s`)), kStartTimeoutMs))]);
} else
	ready = Promise.reject(new Error('the page is not cross-origin isolated'));
ready.then(client => postMessage({type: 'started', icc: Boolean(client._pvue_client_icc_supported?.())}),
	error => postMessage({type: 'start-failed', message: error.message}));

// The slide's distinct channel composites (pyra::pvue::display_composites):
// [{reference, planes: [r, g, b]}].
function composites() {
	const base = module._pvue_client_composite_planes() >> 2;
	return Array.from({length: module._pvue_client_composite_count()}, (_, i) => {
		const planes = Array.from(module.HEAPU32.subarray(base + 3 * i, base + 3 * i + 3));
		return {reference: planes[0], planes};
	});
}

async function open(slide) {
	module = await ready;
	if (session !== slide) return;
	const geometry = new Uint8Array(await (await api(slide, fill(slide.urls.geometry,
		{generation: slide.generation}))).arrayBuffer());
	if (session !== slide) return;
	const status = withBytes(geometry, pointer =>
		module._pvue_client_open(pointer, geometry.length, slide.tbfMiB, slide.pbfMiB, slide.topology || 0, slide.threads));
	if (status !== kStatusOk) throw new Error(clientError());
	return composites();
}

function current(slide, request) {
	return slide === session && request.id === slide.latest[request.lane || 'view'];
}

// Fetch a view the server renders as lossless HTJ2K or raw RGBA.
async function serverRender(slide, request) {
	await slide.opening;
	if (!current(slide, request)) return;
	const params = new URLSearchParams({generation: slide.generation, plane: request.plane,
		display: Boolean(request.display), icc: request.icc ? '1' : '0', x: request.x,
		y: request.y, width: request.width, height: request.height, mpp: request.mpp, encoding: 'htj2k'});
	const response = await api(slide, `${fill(slide.urls.render, {generation: slide.generation})}?${params}`);
	const body = new Uint8Array(await response.arrayBuffer());
	if (!current(slide, request)) return;
	let width = Number(response.headers.get('X-Pyra-Width'));
	let height = Number(response.headers.get('X-Pyra-Height'));
	let pixels = body;
	const started = performance.now();
	if (response.headers.get('X-Pyra-Encoding') === 'htj2k') {
		if (withBytes(body, pointer => module._pvue_client_decode(pointer, body.length)) !== kStatusOk)
			throw new Error(clientError());
		width = module._pvue_client_width();
		height = module._pvue_client_height();
		pixels = module.HEAPU8.slice(module._pvue_client_pixels(), module._pvue_client_pixels() + width * height * 4);
	}
	postMessage({type: 'frame', generation: slide.generation, request, width, height, pixels: pixels.buffer,
		complete: response.headers.get('X-Pyra-Incomplete') !== '1', server: true,
		ms: Number(response.headers.get('X-Pyra-Render-Ms')),
		decodeMs: performance.now() - started, tiles: 0, bytes: body.length}, [pixels.buffer]);
}

async function fetchTiles(slide, request, ids, stats) {
	const bodies = new Array(ids.length);
	let next = 0;
	const fetchNext = async () => {
		while (next < ids.length && current(slide, request)) {
			const index = next++;
			const [level, tile] = ids[index];
			bodies[index] = new Uint8Array(await (await api(slide, fill(slide.urls.tile,
				{generation: slide.generation, level, tile}))).arrayBuffer());
		}
	};
	await Promise.all(Array.from({length: Math.min(kConcurrentFetches, ids.length)}, fetchNext));
	if (!current(slide, request)) return;
	ids.forEach(([level, tile], index) => {
		const body = bodies[index];
		if (withBytes(body, pointer => module._pvue_client_put(level, tile, pointer, body.length)) !== kStatusOk)
			throw new Error(clientError());
		stats.bytes += body.length;
	});
	stats.tiles += ids.length;
}

function missingTiles() {
	const count = module._pvue_client_take_missing(kMissingBatch);
	if (count < 0) throw new Error(clientError());
	const base = module._pvue_client_missing() >> 2;
	return Array.from({length: count}, (_, i) => [module.HEAPU32[base + 2 * i], module.HEAPU32[base + 2 * i + 1]]);
}

// One pass: post the terminal frame, or fetch the tiles needed for another pass.
async function pass(slide, request, stats, last) {
	const started = performance.now();
	const status = request.display
		? module._pvue_client_render_display(request.plane, request.x, request.y, request.width, request.height, request.mpp,
			Number(Boolean(request.icc)))
		: module._pvue_client_render(request.plane, request.x, request.y, request.width, request.height, request.mpp,
			Number(Boolean(request.icc)));
	stats.ms += performance.now() - started;
	if (status !== kStatusOk && status !== kStatusIncomplete) throw new Error(clientError());
	let missing = status === kStatusIncomplete ? missingTiles() : [];
	const complete = status === kStatusOk;
	if (complete || last || !missing.length) {
		const width = module._pvue_client_width();
		const height = module._pvue_client_height();
		const pixels = module.HEAPU8.slice(module._pvue_client_pixels(), module._pvue_client_pixels() + width * height * 4);
		postMessage({type: 'frame', generation: slide.generation, request, width, height, pixels: pixels.buffer,
			complete, ms: stats.ms, tiles: stats.tiles, bytes: stats.bytes}, [pixels.buffer]);
		return true;
	}
	while (missing.length && current(slide, request)) {
		await fetchTiles(slide, request, missing, stats);
		if (!current(slide, request)) return true;
		missing = missingTiles();
	}
	return false;
}

async function render(slide, request) {
	await slide.opening;
	const stats = {tiles: 0, bytes: 0, ms: 0};
	for (let count = 0; count < kMaxPasses && current(slide, request); ++count) {
		const last = count === kMaxPasses - 1;
		if (await alone(() => !current(slide, request) || pass(slide, request, stats, last))) return;
	}
}

// The client's caches, {compressed: {bytes, cap, held, hits, misses}, decoded: {...}};
// empty before the module is ready or a slide is open.
function cacheUsage() {
	const pointer = module?._pvue_client_cache?.();
	if (!pointer) return {};
	const [bytes, cap, hits, misses, decodedBytes, decodedCap, decodedHits, decodedMisses, held, decodedHeld,
		level, synthetic, compressedTiles, decodedTiles, decodedSlots] = module.HEAPF64.slice(pointer >> 3, (pointer >> 3) + 15);
// A per-level cache's share at the last render's level; none in Arena topology.
	const levelUse = level === undefined || level < -1 ? null
		: {level, synthetic: synthetic !== 0, compressedTiles, decodedTiles, decodedSlots};
	return {compressed: {bytes, cap, held, hits, misses},
		decoded: {bytes: decodedBytes, cap: decodedCap, held: decodedHeld, hits: decodedHits, misses: decodedMisses},
		level: levelUse};
}

// A failure while rendering a plane - a tile whose codec this build lacks, even
// one only reached while storing it - is the plane's (or the composite's): the
// page shows it another way.
onmessage = event => {
	const task = event.data;
	if (task.type === 'open') {
		session?.abort.abort();
		const slide = {...task, headers: task.headers || {}, latest: {}, abort: new AbortController()};
		session = slide;
		slide.opening = alone(() => open(slide));
		slide.opening.then(found => {
			if (slide === session) postMessage({type: 'opened', generation: slide.generation, composites: found});
		}, error => {
			if (slide === session) postMessage({type: 'error', generation: slide.generation, plane: -1, message: error.message});
		});
		return;
	}
	const slide = session;
	if (!slide) return;
	if (task.type === 'render' || task.type === 'server') {
		const {request} = task;
		if (request.generation !== slide.generation) return;
		const lane = request.lane || 'view';
		slide.latest[lane] = request.id;
		const server = task.type === 'server';
		(server ? serverRender(slide, request) : render(slide, request)).catch(error => {
			if (current(slide, request)) postMessage({type: 'error', generation: slide.generation,
				plane: request.plane, display: Boolean(request.display), lane, request, server, message: error.message});
		});
	} else if (task.type === 'cache') {
		slide.opening.then(() => {
			if (slide === session) postMessage({type: 'cache', generation: slide.generation, ...cacheUsage()});
		}).catch(() => {});
	} else if (task.type === 'clear') {
		slide.opening.then(() => alone(() => {
			if (slide !== session) return;
			if (module?._pvue_client_clear?.(task.caches) !== kStatusOk) throw new Error(clientError());
			postMessage({type: 'cache', generation: slide.generation, ...cacheUsage()});
		})).catch(error => {
			if (slide === session) postMessage({type: 'clear-failed', generation: slide.generation, message: error.message});
		});
	}
};
