// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT
// @ts-check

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
// The module keeps the samples of each lane's last render: a request with
// `recolour` for the very view its lane holds gets it in the new contrast without
// a tile, and 'auto' and 'pixel' tasks read the view's samples.
//
// The page addresses the server through URL templates with {generation},
// {level} and {tile} placeholders and sends its own headers (Pvue.PvueClient).
//
// A frame reaches the page as an ImageBitmap it draws at once: the frame is
// uploaded to a WebGL2 texture straight from the WebAssembly memory (no copy,
// shared memory included), drawn texel for texel and transferred. Without
// WebGL2 in workers, with the slide's `bitmaps` false, above the texture limit
// or after a lost context, the frame goes as RGBA8 pixels instead.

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

/**
 * The open slide: its open task and what the worker keeps for it.
 * @typedef {Extract<PvueWorkerTask, {type: 'open'}> & {headers: Record<string, string>,
 *   latest: Partial<Record<PvueLane, number>>, held: Partial<Record<PvueLane, PvueView | null>>, abort: AbortController,
 *   opening?: Promise<PvueComposite[] | undefined>}} WorkerSlide
 */

/** @type {PvueClientModule | null} */
let module = null;
/** @type {WorkerSlide | null} */
let session = null;
/** @type {Promise<unknown>} */
let exclusive = Promise.resolve();

/** @param {string} template @param {Record<string, string | number>} values */
function fill(template, values) {
	return template.replace(/\{(\w+)\}/g, (match, key) => key in values ? encodeURIComponent(values[key]) : match);
}

/** @param {WorkerSlide} slide @param {string} path */
async function api(slide, path) {
	const response = await fetch(path, {headers: slide.headers, signal: slide.abort.signal});
	if (!response.ok) throw new Error(`${path.split('?')[0]}: server returned ${response.status}`);
	return response;
}

function clientError() { return module.UTF8ToString(module._pvue_client_error()); }

/** @template T @param {Uint8Array} bytes @param {(pointer: number) => T} action @returns {T} */
function withBytes(bytes, action) {
	const pointer = module._malloc(Math.max(1, bytes.length));
	module.HEAPU8.set(bytes, pointer);
	try { return action(pointer); } finally { module._free(pointer); }
}

// Runs `task` alone: a render pass with the fetches it starts.
/** @template T @param {() => T | Promise<T>} task @returns {Promise<T>} */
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
/** @type {Promise<PvueClientModule>} */
let ready;
if (self.crossOriginIsolated !== false) {
	importScripts(kClientUrl);
	ready = Promise.race([createPvueClient({mainScriptUrlOrBlob: kClientUrl}),
		/** @type {Promise<never>} */ (new Promise((_, reject) => setTimeout(() => reject(new Error(
			`its decode threads did not start within ${kStartTimeoutMs / 1000} s`)), kStartTimeoutMs)))]);
} else
	ready = Promise.reject(new Error('the page is not cross-origin isolated'));
ready.then(client => postMessage(/** @satisfies {PvueWorkerReply} */ ({type: 'started',
	icc: Boolean(client._pvue_client_icc_supported?.())})),
	error => postMessage(/** @satisfies {PvueWorkerReply} */ ({type: 'start-failed', message: error.message})));

// The slide's distinct channel composites (pyra::pvue::display_composites):
// [{reference, planes: [r, g, b]}].
/** @returns {PvueComposite[]} */
function composites() {
	const base = module._pvue_client_composite_planes() >> 2;
	return Array.from({length: module._pvue_client_composite_count()}, (_, i) => {
		const planes = Array.from(module.HEAPU32.subarray(base + 3 * i, base + 3 * i + 3));
		return {reference: planes[0], planes};
	});
}

/** @param {WorkerSlide} slide */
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

/** @param {WorkerSlide} slide @param {PvueView} request */
function current(slide, request) {
	return slide === session && request.id === slide.latest[request.lane || 'view'];
}

// The frame uploader: a WebGL2 OffscreenCanvas drawing its texture's texels
// unchanged (texelFetch, rows flipped to the bitmap's top-down order), alpha
// premultiplied as an ImageBitmap of the pixels would be. Made on the first
// frame; `null` once made impossible (no OffscreenCanvas or WebGL2).
const kFrameVertexShader = `#version 300 es
void main() { gl_Position = vec4(vec2(gl_VertexID & 1, gl_VertexID >> 1) * 4.0 - 1.0, 0.0, 1.0); }`;
const kFrameFragmentShader = `#version 300 es
precision highp float;
uniform highp sampler2D frame;
out vec4 color;
void main() {
	ivec2 size = textureSize(frame, 0);
	vec4 texel = texelFetch(frame, ivec2(int(gl_FragCoord.x), size.y - 1 - int(gl_FragCoord.y)), 0);
	color = vec4(texel.rgb * texel.a, texel.a);
}`;
/**
 * @typedef {{canvas: OffscreenCanvas, gl: WebGL2RenderingContext, width: number, height: number,
 *   maxSize: number, shared: boolean}} FrameUploader
 */
/** @type {FrameUploader | null | undefined} */
let uploader;

/** @returns {FrameUploader | null} */
function makeUploader() {
	if (typeof OffscreenCanvas !== 'function') return null;
	const canvas = new OffscreenCanvas(1, 1);
	const gl = canvas.getContext('webgl2', {alpha: true, premultipliedAlpha: true, antialias: false, depth: false,
		stencil: false, preserveDrawingBuffer: false});
	if (!gl) return null;
	const program = gl.createProgram();
	for (const [type, source] of /** @type {[number, string][]} */ ([[gl.VERTEX_SHADER, kFrameVertexShader],
		[gl.FRAGMENT_SHADER, kFrameFragmentShader]])) {
		const shader = gl.createShader(type);
		gl.shaderSource(shader, source);
		gl.compileShader(shader);
		gl.attachShader(program, shader);
	}
	gl.linkProgram(program);
	if (!gl.getProgramParameter(program, gl.LINK_STATUS)) return null;
	gl.useProgram(program);
	gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
	gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
	gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
	return {canvas, gl, width: 0, height: 0, maxSize: gl.getParameter(gl.MAX_TEXTURE_SIZE), shared: true};
}

// The frame `bytes` (RGBA8, width x height) as an ImageBitmap, or null when the
// pixels must go instead. A lost context is dropped; the next frame makes another.
/** @param {Uint8Array} bytes @param {number} width @param {number} height @returns {ImageBitmap | null} */
function uploadFrame(bytes, width, height) {
	if (bytes.length !== width * height * 4) return null;
	if (uploader?.gl.isContextLost()) { uploader = undefined; return null; }
	if (uploader === undefined) uploader = makeUploader();
	if (!uploader || width > uploader.maxSize || height > uploader.maxSize) return null;
	const {canvas, gl} = uploader;
	if (uploader.width !== width || uploader.height !== height) {
		canvas.width = width;
		canvas.height = height;
		gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, width, height, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
		gl.viewport(0, 0, width, height);
		Object.assign(uploader, {width, height});
	}
	/** @param {Uint8Array} source */
	const upload = source => gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, width, height, gl.RGBA, gl.UNSIGNED_BYTE, source);
// A browser refusing a view of shared memory gets a copy, from then on.
	if (uploader.shared) {
		try { upload(bytes); } catch (error) {
			if (error?.name !== 'TypeError') throw error;
			uploader.shared = false;
		}
	}
	if (!uploader.shared) upload(bytes.slice());
	gl.drawArrays(gl.TRIANGLES, 0, 3);
	return canvas.transferToImageBitmap();
}

// A frame message's image, {bitmap} or {pixels}, and its transfer list. `bytes`
// is a view of the frame; `owned` when its buffer is the worker's own to give.
/**
 * @param {WorkerSlide} slide @param {Uint8Array} bytes @param {number} width @param {number} height
 * @param {boolean} owned @returns {{image: {bitmap?: ImageBitmap, pixels?: ArrayBuffer}, transfer: Transferable[]}}
 */
function frameImage(slide, bytes, width, height, owned) {
	const bitmap = slide.bitmaps === false ? null : uploadFrame(bytes, width, height);
	if (bitmap) return {image: {bitmap}, transfer: [bitmap]};
// Owned bytes are a fetched body and a slice is a copy: neither is shared memory.
	const pixels = /** @type {ArrayBuffer} */ ((owned ? bytes : bytes.slice()).buffer);
	return {image: {pixels}, transfer: [pixels]};
}

/** @param {number} width @param {number} height */
function clientFrameBytes(width, height) {
	const pointer = module._pvue_client_pixels();
	return module.HEAPU8.subarray(pointer, pointer + width * height * 4);
}

/** @param {PvueView} request */
function setTarget(request) {
	const {low, high, gamma} = request.contrast ?? {low: 0, high: 1, gamma: 1};
	module._pvue_client_target?.(Number(request.lane === 'overview'), low, high, gamma);
}

// `held` is the very picture `request` asks for, whatever their contrasts.
/** @param {PvueView | null | undefined} held @param {PvueView} request */
function holds(held, request) {
	return Boolean(held) && held.plane === request.plane && Boolean(held.display) === Boolean(request.display) &&
		Boolean(held.icc) === Boolean(request.icc) && held.x === request.x && held.y === request.y &&
		held.width === request.width && held.height === request.height && held.mpp === request.mpp;
}

// Fetch a view the server renders as lossless HTJ2K or raw RGBA.
/** @param {WorkerSlide} slide @param {PvueView} request */
async function serverRender(slide, request) {
	await slide.opening;
	if (!current(slide, request)) return;
	const params = new URLSearchParams(/** @type {Record<string, any>} */ ({generation: slide.generation, plane: request.plane,
		display: Boolean(request.display), icc: request.icc ? '1' : '0', x: request.x,
		y: request.y, width: request.width, height: request.height, mpp: request.mpp, encoding: 'htj2k',
		...request.contrast, ...(request.recolour ? {recolour: '1'} : {})}));
	const response = await api(slide, `${fill(slide.urls.render, {generation: slide.generation})}?${params}`);
	const body = new Uint8Array(await response.arrayBuffer());
	if (!current(slide, request)) return;
	let width = Number(response.headers.get('X-Pyra-Width'));
	let height = Number(response.headers.get('X-Pyra-Height'));
	/** @type {Uint8Array} */
	let frame = body;
	const started = performance.now();
	const decoded = response.headers.get('X-Pyra-Encoding') === 'htj2k';
	if (decoded) {
		if (withBytes(body, pointer => module._pvue_client_decode(pointer, body.length)) !== kStatusOk)
			throw new Error(clientError());
		width = module._pvue_client_width();
		height = module._pvue_client_height();
		frame = clientFrameBytes(width, height);
	}
	const {image, transfer} = frameImage(slide, frame, width, height, !decoded);
	postMessage(/** @satisfies {PvueWorkerReply} */ ({type: 'frame', generation: slide.generation, request, width, height,
		...image, complete: response.headers.get('X-Pyra-Incomplete') !== '1', server: true,
		ms: Number(response.headers.get('X-Pyra-Render-Ms')),
		decodeMs: performance.now() - started, tiles: 0, bytes: body.length}), transfer);
}

/**
 * @typedef {{tiles: number, bytes: number, ms: number}} RenderStats
 */
/** @param {WorkerSlide} slide @param {PvueView} request @param {[number, number][]} ids @param {RenderStats} stats */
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

/** @returns {[number, number][]} */
function missingTiles() {
	const count = module._pvue_client_take_missing(kMissingBatch);
	if (count < 0) throw new Error(clientError());
	const base = module._pvue_client_missing() >> 2;
	return Array.from({length: count}, (_, i) => [module.HEAPU32[base + 2 * i], module.HEAPU32[base + 2 * i + 1]]);
}

/** @param {WorkerSlide} slide @param {PvueView} request @param {boolean} complete @param {RenderStats} stats */
function postFrame(slide, request, complete, stats) {
	const width = module._pvue_client_width();
	const height = module._pvue_client_height();
	const {image, transfer} = frameImage(slide, clientFrameBytes(width, height), width, height, false);
	postMessage(/** @satisfies {PvueWorkerReply} */ ({type: 'frame', generation: slide.generation, request, width, height,
		...image, complete, ms: stats.ms, tiles: stats.tiles, bytes: stats.bytes}), transfer);
}

// Low and High that fit the part of the held view inside `view`, or null.
/** @param {PvueView} view @returns {PvueContrast | null} */
function autoContrast(view) {
	const pointer = module?._pvue_client_auto?.(view.x, view.y, view.width, view.height, view.mpp);
	if (!pointer) return null;
	const [low, high] = module.HEAPF64.slice(pointer >> 3, (pointer >> 3) + 2);
	return {low, high, gamma: view.contrast?.gamma ?? 1};
}

// The held view is of the plane `request` names.
/** @param {WorkerSlide} slide @param {{plane: number, display?: boolean}} request */
function showsPlane(slide, request) {
	const held = slide.held.view;
	return Boolean(held) && held.plane === request.plane && Boolean(held.display) === Boolean(request.display);
}

// One pass: post the terminal frame, or fetch the tiles needed for another pass.
/** @param {WorkerSlide} slide @param {PvueView} request @param {RenderStats} stats @param {boolean} last */
async function pass(slide, request, stats, last) {
	const started = performance.now();
	const lane = request.lane || 'view';
	setTarget(request);
	if (request.recolour && holds(slide.held[lane], request) && module._pvue_client_recolour?.()) {
		stats.ms += performance.now() - started;
		postFrame(slide, request, true, stats);
		return true;
	}
// Complete views only: a pass that lacks tiles leaves the lane without samples to read.
	slide.held[lane] = null;
	const status = request.display
		? module._pvue_client_render_display(request.plane, request.x, request.y, request.width, request.height, request.mpp,
			Number(Boolean(request.icc)))
		: module._pvue_client_render(request.plane, request.x, request.y, request.width, request.height, request.mpp,
			Number(Boolean(request.icc)));
	stats.ms += performance.now() - started;
	if (status !== kStatusOk && status !== kStatusIncomplete) throw new Error(clientError());
	let missing = status === kStatusIncomplete ? missingTiles() : [];
	const complete = status === kStatusOk;
	if (complete) slide.held[lane] = request;
	if (complete || last || !missing.length) {
		postFrame(slide, request, complete, stats);
		return true;
	}
	while (missing.length && current(slide, request)) {
		await fetchTiles(slide, request, missing, stats);
		if (!current(slide, request)) return true;
		missing = missingTiles();
	}
	return false;
}

/** @param {WorkerSlide} slide @param {PvueView} request */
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
/** @returns {PvueCacheUsage} */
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
onmessage = (/** @type {MessageEvent<PvueWorkerTask>} */ event) => {
	const task = event.data;
	if (task.type === 'open') {
		session?.abort.abort();
		/** @type {WorkerSlide} */
		const slide = {...task, headers: task.headers || {}, latest: {}, held: {}, abort: new AbortController()};
		session = slide;
		slide.opening = alone(() => open(slide));
		slide.opening.then(found => {
			if (slide === session) postMessage(/** @satisfies {PvueWorkerReply} */ ({type: 'opened', generation: slide.generation,
				composites: found}));
		}, error => {
			if (slide === session) postMessage(/** @satisfies {PvueWorkerReply} */ ({type: 'error', generation: slide.generation,
				plane: -1, message: error.message}));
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
			if (current(slide, request)) postMessage(/** @satisfies {PvueWorkerReply} */ ({type: 'error',
				generation: slide.generation, plane: request.plane, display: Boolean(request.display), lane, request, server,
				message: error.message}));
		});
	} else if (task.type === 'auto') {
// Between passes of a render nothing is held; the answer is then "nothing".
		postMessage(/** @satisfies {PvueWorkerReply} */ ({type: 'auto', generation: slide.generation, id: task.id,
			contrast: showsPlane(slide, task.request) ? autoContrast(task.request) : null}));
	} else if (task.type === 'pixel') {
		postMessage(/** @satisfies {PvueWorkerReply} */ ({type: 'pixel', generation: slide.generation, id: task.id,
			text: showsPlane(slide, task.request) && module._pvue_client_pixel_text
				? module.UTF8ToString(module._pvue_client_pixel_text(task.x, task.y)) : ''}));
	} else if (task.type === 'cache') {
		slide.opening.then(() => {
			if (slide === session) postMessage(/** @satisfies {PvueWorkerReply} */ ({type: 'cache', generation: slide.generation,
				...cacheUsage()}));
		}).catch(() => {});
	} else if (task.type === 'clear') {
		slide.opening.then(() => alone(() => {
			if (slide !== session) return;
			if (module?._pvue_client_clear?.(task.caches) !== kStatusOk) throw new Error(clientError());
			postMessage(/** @satisfies {PvueWorkerReply} */ ({type: 'cache', generation: slide.generation, ...cacheUsage()}));
		})).catch(error => {
			if (slide === session) postMessage(/** @satisfies {PvueWorkerReply} */ ({type: 'clear-failed',
				generation: slide.generation, message: error.message}));
		});
	}
};
