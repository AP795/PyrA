// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const test = require('node:test');
const vm = require('node:vm');

// Loads pvue_view.js as a page would, with a fake Worker recording its messages.
function pvue(globals = {}) {
	const workers = [];
	class FakeWorker {
		constructor(url) { this.url = url; this.posted = []; workers.push(this); }
		postMessage(message) { this.posted.push(message); }
	}
	const context = vm.createContext({Worker: FakeWorker, performance: {now: () => 0}, ...globals});
	vm.runInContext(fs.readFileSync(path.join(__dirname, 'pvue_view.js'), 'utf8'), context);
	return {Pvue: vm.runInContext('Pvue', context), workers};
}

const view = {epoch: 1, generation: 4, plane: 2, display: false, x: 100, y: 50, width: 640, height: 480, mpp: 1};

// Loads pvue_worker.js with a fake client module; `globals` adds to its realm
// (a fake OffscreenCanvas, say). Posted messages and their transfer lists are kept.
function worker(fetch, overrides = {}, globals = {}) {
	const messages = [];
	const transfers = [];
	const module = {
		HEAPU8: new Uint8Array(32), HEAPU32: new Uint32Array(4),
		_malloc: () => 0, _free() {}, _pvue_client_open: () => 0,
		_pvue_client_composite_planes: () => 0, _pvue_client_composite_count: () => 0, ...overrides
	};
	const context = vm.createContext({URL, URLSearchParams, AbortController, fetch, onmessage: null,
		self: {location: {href: 'http://localhost/pvue_worker.js'}},
		importScripts() {}, createPvueClient: async () => module, setTimeout() {}, performance: {now: () => 0},
		postMessage: (message, transfer) => { messages.push(message); transfers.push(transfer); }, ...globals});
	vm.runInContext(fs.readFileSync(path.join(__dirname, 'pvue_worker.js'), 'utf8'), context);
	const send = data => context.onmessage({data});
	const open = (generation, extra = {}) => send({type: 'open', generation, urls: {geometry: '/geometry/{generation}',
		tile: '/tile/{generation}/{level}/{tile}', render: '/render'}, ...extra});
	return {messages, transfers, open, send, module};
}

// A worker realm's WebGL2: an OffscreenCanvas whose context records the frame
// uploads; `lost()` answers isContextLost, `refuse(source)` makes an upload throw
// a TypeError, `context` false makes getContext answer null.
function fakeWebgl({lost = () => false, refuse = () => false, maxSize = 16384, context = true} = {}) {
	const uploads = [];
	const bitmaps = [];
	let canvases = 0;
	const gl = {
		VERTEX_SHADER: 1, FRAGMENT_SHADER: 2, TEXTURE_2D: 3, TEXTURE_MIN_FILTER: 4, TEXTURE_MAG_FILTER: 5, NEAREST: 6,
		RGBA8: 7, RGBA: 8, UNSIGNED_BYTE: 9, TRIANGLES: 10, LINK_STATUS: 11, MAX_TEXTURE_SIZE: 12,
		createProgram: () => ({}), createShader: () => ({}), shaderSource() {}, compileShader() {}, attachShader() {},
		linkProgram() {}, getProgramParameter: () => true, useProgram() {}, bindTexture() {}, createTexture: () => ({}),
		texParameteri() {}, getParameter: () => maxSize, viewport() {}, texImage2D() {}, drawArrays() {},
		isContextLost: () => lost(),
		texSubImage2D(...args) {
			const source = args[8];
			if (refuse(source)) throw new TypeError('shared memory refused');
			uploads.push(source);
		}
	};
	class OffscreenCanvas {
		constructor(width, height) { Object.assign(this, {width, height}); ++canvases; }
		getContext(kind) { return kind === 'webgl2' && context ? gl : null; }
		transferToImageBitmap() {
			const bitmap = {width: this.width, height: this.height, closed: false, close() { this.closed = true; }};
			bitmaps.push(bitmap);
			return bitmap;
		}
	}
	return {globals: {OffscreenCanvas}, uploads, bitmaps, canvases: () => canvases};
}

// A client rendering a 2 x 2 frame at heap offset 8 of a shared memory, as the
// threaded client's; `server` decodes a server frame to the same place.
const kFrameAt = 8;
const kFrameBytes = 2 * 2 * 4;
function frameModule() {
	const HEAPU8 = new Uint8Array(new SharedArrayBuffer(32));
	for (let i = 0; i < kFrameBytes; ++i) HEAPU8[kFrameAt + i] = 100 + i;
	return {HEAPU8, _pvue_client_render: () => 0, _pvue_client_decode: () => 0, _pvue_client_width: () => 2,
		_pvue_client_height: () => 2, _pvue_client_pixels: () => kFrameAt};
}
const settle = async () => { for (let i = 0; i < 4; ++i) await new Promise(setImmediate); };
const frames = messages => messages.filter(message => message.type === 'frame');

// Renders requests 1..count one after the other; returns the frame messages.
async function renderFrames(webgl, count = 1, openExtra = {}, between = () => {}) {
	const {messages, transfers, send, open, module} = worker(async () => byteResponse(1), frameModule(), webgl.globals);
	open(view.generation, openExtra);
	await settle();
	for (let id = 1; id <= count; ++id) {
		between(id);
		send({type: 'render', request: {...view, id}});
		await settle();
	}
	return {posted: frames(messages), transfers: transfers.filter((_, i) => messages[i].type === 'frame'), module};
}

test('test_pvue_worker_frame_bitmap_from_shared_heap', async () => {
	const webgl = fakeWebgl();
	const {posted, transfers, module} = await renderFrames(webgl);
	assert.equal(posted.length, 1);
	assert.equal(posted[0].pixels, undefined);
	assert.equal(posted[0].bitmap, webgl.bitmaps[0]);
	assert.deepEqual([posted[0].bitmap.width, posted[0].bitmap.height], [2, 2]);
	assert.equal(transfers[0].length, 1);
	assert.equal(transfers[0][0], posted[0].bitmap);
	assert.equal(webgl.uploads.length, 1);
	assert.equal(webgl.uploads[0].buffer, module.HEAPU8.buffer);
	assert.deepEqual([webgl.uploads[0].byteOffset, webgl.uploads[0].length], [kFrameAt, kFrameBytes]);
});

test('test_pvue_worker_frame_pixels_without_webgl2', async () => {
	const webgl = fakeWebgl({context: false});
	const {posted, transfers} = await renderFrames(webgl, 2);
	assert.equal(posted.length, 2);
	for (const [i, frame] of posted.entries()) {
		assert.equal(frame.bitmap, undefined);
		assert.deepEqual(Array.from(new Uint8Array(frame.pixels)), Array.from({length: kFrameBytes}, (_, j) => 100 + j));
		assert.equal(transfers[i][0], frame.pixels);
	}
	assert.equal(webgl.canvases(), 1);
});

test('test_pvue_worker_frame_copy_when_shared_upload_refused', async () => {
	let refusals = 0;
	const webgl = fakeWebgl({refuse: source => source.buffer instanceof SharedArrayBuffer && ++refusals > 0});
	const {posted} = await renderFrames(webgl, 2);
	assert.equal(refusals, 1);
	assert.equal(webgl.uploads.length, 2);
	for (const source of webgl.uploads) {
		assert.equal(source.buffer instanceof SharedArrayBuffer, false);
		assert.deepEqual(Array.from(source), Array.from({length: kFrameBytes}, (_, j) => 100 + j));
	}
	assert.ok(posted.every(frame => frame.bitmap && frame.pixels === undefined));
});

test('test_pvue_worker_frame_pixels_after_context_loss', async () => {
	let lost = false;
	const webgl = fakeWebgl({lost: () => lost});
	const {posted} = await renderFrames(webgl, 3, {}, id => { lost = id === 2; });
	assert.deepEqual(posted.map(frame => Boolean(frame.bitmap)), [true, false, true]);
	assert.equal(posted[1].pixels.byteLength, kFrameBytes);
	assert.equal(webgl.canvases(), 2);
});

test('test_pvue_worker_frame_pixels_above_texture_limit', async () => {
	const {posted} = await renderFrames(fakeWebgl({maxSize: 1}));
	assert.equal(posted[0].bitmap, undefined);
	assert.equal(posted[0].pixels.byteLength, kFrameBytes);
});

test('test_pvue_worker_frame_pixels_when_bitmaps_off', async () => {
	const webgl = fakeWebgl();
	const {posted} = await renderFrames(webgl, 1, {bitmaps: false});
	assert.equal(posted[0].bitmap, undefined);
	assert.equal(posted[0].pixels.byteLength, kFrameBytes);
	assert.equal(webgl.canvases(), 0);
});

test('test_pvue_worker_server_frame_bitmap', async () => {
	const webgl = fakeWebgl();
	const {messages, send, open, module} = worker(async url => url.startsWith('/geometry/') ? byteResponse(1)
		: byteResponse(1, {'X-Pyra-Encoding': 'htj2k', 'X-Pyra-Width': '2', 'X-Pyra-Height': '2'}),
	frameModule(), webgl.globals);
	open(view.generation);
	send({type: 'server', request: {...view, id: 1}});
	await settle();
	const [frame] = frames(messages);
	assert.equal(frame.server, true);
	assert.equal(frame.bitmap, webgl.bitmaps[0]);
	assert.equal(webgl.uploads[0].buffer, module.HEAPU8.buffer);
});

// A client module that records its calls and holds samples once it has rendered.
function toolsModule() {
	const calls = [];
	const HEAPF64 = new Float64Array(8);
	HEAPF64.set([0.25, 0.5], 2);
	return {calls, module: {...frameModule(), HEAPF64, UTF8ToString: at => at === 5 ? 'x 1, y 2 · 7' : '',
		_pvue_client_target: (...args) => { calls.push(['target', ...args]); },
		_pvue_client_render: () => { calls.push(['render']); return 0; },
		_pvue_client_recolour: () => { calls.push(['recolour']); return 1; },
		_pvue_client_auto: () => 16, _pvue_client_pixel_text: () => 5}};
}

test('test_pvue_worker_recolours_only_the_held_view', async () => {
	const {calls, module} = toolsModule();
	const {messages, send, open} = worker(async () => byteResponse(1), module);
	open(view.generation);
	const contrast = {low: 0.1, high: 0.9, gamma: 2};
	const ask = async request => { calls.length = 0; send({type: 'render', request}); await settle(); return calls.map(call => call[0]); };
	assert.deepEqual(await ask({...view, id: 1, contrast, recolour: true}), ['target', 'render']);
	assert.deepEqual(calls[0], ['target', 0, 0.1, 0.9, 2]);
	assert.deepEqual(await ask({...view, id: 2, recolour: true}), ['target', 'recolour']);
	assert.deepEqual(calls[0], ['target', 0, 0, 1, 1]);
// The same view without the flag is a render (a replay times it), another view too.
	assert.deepEqual(await ask({...view, id: 3, contrast}), ['target', 'render']);
	assert.deepEqual(await ask({...view, id: 4, x: view.x + 1, contrast, recolour: true}), ['target', 'render']);
	assert.deepEqual(await ask({...view, id: 5, lane: 'overview', contrast, recolour: true}), ['target', 'render']);
	assert.deepEqual(calls[0], ['target', 1, 0.1, 0.9, 2]);
	assert.deepEqual(frames(messages).map(frame => frame.complete), [true, true, true, true, true]);
});

test('test_pvue_worker_answers_auto_and_pixel_from_held_view', async () => {
	const {messages, send, open} = worker(async () => byteResponse(1), toolsModule().module);
	open(view.generation);
	const answer = task => { send({request: view, id: 9, x: 1, y: 2, ...task}); return messages.at(-1); };
	await settle();
	assert.equal(answer({type: 'pixel'}).text, '');
	assert.equal(answer({type: 'auto'}).contrast, null);
	send({type: 'render', request: {...view, id: 1}});
	await settle();
	assert.equal(answer({type: 'pixel'}).text, 'x 1, y 2 · 7');
	assert.equal(answer({type: 'pixel', request: {...view, plane: 3}}).text, '');
	const found = answer({type: 'auto', request: {...view, contrast: {low: 0, high: 1, gamma: 2}}});
	assert.deepEqual({...found.contrast}, {low: 0.25, high: 0.5, gamma: 2});
	assert.equal(found.id, 9);
});

test('test_pvue_worker_server_frame_carries_contrast', async () => {
	const asked = [];
	const {send, open} = worker(async url => {
		if (url.startsWith('/render')) asked.push(new URLSearchParams(url.split('?')[1]));
		return byteResponse(1, {'X-Pyra-Encoding': 'htj2k', 'X-Pyra-Width': '2', 'X-Pyra-Height': '2'});
	}, frameModule());
	open(view.generation);
	send({type: 'server', request: {...view, id: 1}});
	await settle();
	send({type: 'server', request: {...view, id: 2, contrast: {low: 0.1, high: 0.9, gamma: 2}, recolour: true}});
	await settle();
	assert.deepEqual(asked.map(params => ['low', 'high', 'gamma', 'recolour'].map(name => params.get(name))),
		[[null, null, null, null], ['0.1', '0.9', '2', '1']]);
});

function byteResponse(byte, headers = {}) {
	return {ok: true, headers: {get: name => headers[name] ?? null},
		arrayBuffer: async () => Uint8Array.of(byte).buffer};
}

test('test_pvue_worker_discards_tiles_after_a_slide_switch', async () => {
	const tick = () => new Promise(setImmediate);
	let release;
	const tile = new Promise(resolve => { release = resolve; });
	let fetching;
	let geometry;
	const inserted = [];
	const {messages, send, open} = worker(async (url, {signal}) => {
		if (url.startsWith('/geometry/')) return byteResponse(Number(url.at(-1)));
		assert.equal(url, '/tile/1/0/0');
		fetching = signal;
		return tile;
	}, {
		_pvue_client_open() { geometry = this.HEAPU8[0]; return 0; },
		_pvue_client_render: () => 6, _pvue_client_take_missing: () => 1,
		_pvue_client_missing: () => 0,
		_pvue_client_put() { inserted.push([this.HEAPU8[0], geometry]); return 0; }
	});
	open(1);
	await tick();
	send({type: 'render', request: {...view, generation: 1, id: 1}});
	await tick();
	assert.ok(fetching);
	open(2);
	assert.equal(fetching.aborted, true);
	release(byteResponse(1));
	await tick();
	assert.deepEqual(inserted, []);
	assert.equal(geometry, 2);
	assert.deepEqual(messages.filter(message => message.type === 'opened').map(message => message.generation), [1, 2]);
	assert.equal(messages.some(message => ['frame', 'error'].includes(message.type)), false);
});

test('test_pvue_worker_propagates_composite_and_incomplete_server_frame', async () => {
	let renderUrl;
	const {messages, send, open} = worker(async url => {
		if (url.startsWith('/geometry/')) return byteResponse(1);
		renderUrl = new URL(url, 'http://localhost');
		return byteResponse(1, {'X-Pyra-Width': '1', 'X-Pyra-Height': '1', 'X-Pyra-Incomplete': '1'});
	});
	open(view.generation);
	send({type: 'server', request: {...view, display: true, id: 1}});
	await new Promise(setImmediate);
	assert.equal(renderUrl.searchParams.get('display'), 'true');
	assert.equal(renderUrl.searchParams.get('generation'), String(view.generation));
	const frame = messages.find(message => message.type === 'frame');
	assert.equal(frame.server, true);
	assert.equal(frame.complete, false);
});

test('test_pvue_halo_request_extends_view_by_fraction', () => {
	const {Pvue} = pvue();
	const halo = Pvue.haloRequest(view, 20, 4096);
	assert.deepEqual([halo.x, halo.y, halo.width, halo.height, halo.halo], [-28, -78, 896, 736, 20]);
});

test('test_pvue_halo_request_capped_at_edge', () => {
	const {Pvue} = pvue();
	const halo = Pvue.haloRequest({...view, width: 4000, height: 1000}, 20, 4096);
	assert.equal(halo.width, 4096);
	assert.equal(halo.height, 1000 + 2 * 800);
});

test('test_pvue_serves_view_until_half_halo_used', () => {
	const {Pvue} = pvue();
	const prepared = Pvue.haloRequest(view, 20, 4096);
	assert.equal(Pvue.servesView(prepared, {...view, x: view.x + 60}, 20), true);
	assert.equal(Pvue.servesView(prepared, {...view, x: view.x + 70}, 20), false);
	assert.equal(Pvue.servesView(prepared, view, 10), false);
});

test('test_pvue_display_view_is_not_served_by_plane_frame', () => {
	const {Pvue} = pvue();
	const prepared = Pvue.haloRequest(view, 20, 4096);
	assert.equal(Pvue.servesView(prepared, {...view, display: true}, 20), false);
	assert.equal(Pvue.needsRender({complete: true, request: prepared}, null, {...view, display: true}, 20), true);
	assert.equal(Pvue.needsRender({complete: true, request: prepared}, null, view, 20), false);
});

// The cases of ../tests/vectors/ that the C++ tests check on the C++ rules
// (tests/vectors.h): "kind word... -> result"; "-" is an unknown figure.
function vectors(name, kind) {
	const lines = fs.readFileSync(path.join(__dirname, '..', 'tests', 'vectors', name), 'utf8').split(/\r?\n/);
	const found = lines.filter(line => line && !line.startsWith('#')).map(line => {
		const arrow = line.indexOf('->');
		const words = line.slice(0, arrow).trim().split(/\s+/);
		const result = line.slice(arrow + 2).trim();
		return {line, kind: words[0], words: words.slice(1), result, input: words.slice(1).map(Number),
			output: result.split(/\s+/).map(Number)};
	}).filter(vector => vector.kind === kind);
	assert.ok(found.length > 0, `no ${kind} vectors`);
	return found;
}
const rectAt = (values, at) => ({x: values[at], y: values[at + 1], width: values[at + 2], height: values[at + 3], mpp: values[at + 4]});
const near = (a, b) => Math.abs(a - b) <= 1e-9 * Math.max(1, Math.abs(b));

test('test_pvue_frame_scale_vectors', () => {
	const {Pvue} = pvue();
	for (const {line, input, output} of vectors('view_frame.txt', 'scale'))
		assert.ok(near(Pvue.rasterScale(...input), output[0]), line);
});

test('test_pvue_frame_clip_vectors', () => {
	const {Pvue} = pvue();
	for (const {line, input, output, result} of vectors('view_frame.txt', 'clip')) {
		const [x, y, mpp, columns, rows, bx, by, width, height] = input;
		const clip = Pvue.rasterClip({x, y, mpp}, columns, rows, {x: bx, y: by, width, height});
		if (result === 'none') assert.equal(clip, null, line);
		else assert.deepEqual([clip?.x0, clip?.y0, clip?.x1, clip?.y1], output, line);
	}
});

test('test_pvue_frame_halo_vectors', () => {
	const {Pvue} = pvue();
	for (const {line, input, output} of vectors('view_frame.txt', 'halo')) {
		const halo = Pvue.haloRequest(rectAt(input, 0), input[5], input[6]);
		assert.ok([halo.x, halo.y, halo.width, halo.height].every((value, i) => near(value, output[i])) &&
			halo.mpp === input[4], line);
	}
});

test('test_pvue_frame_covered_vectors', () => {
	const {Pvue} = pvue();
	for (const {line, input, output} of vectors('view_frame.txt', 'covered'))
		assert.equal(Pvue.coversRect(rectAt(input, 0), rectAt(input, 5)), output[0] !== 0, line);
});

test('test_pvue_frame_served_vectors', () => {
	const {Pvue} = pvue();
	for (const {line, input, output} of vectors('view_frame.txt', 'served'))
		assert.equal(Pvue.servesRect(rectAt(input, 0), rectAt(input, 5)), output[0] !== 0, line);
});

test('test_pvue_frame_retry_vectors', () => {
	const {Pvue} = pvue();
	for (const {line, input, output} of vectors('view_frame.txt', 'retry'))
		assert.equal(Pvue.haloRetry(rectAt(input, 0), rectAt(input, 5)), output[0] !== 0, line);
});

test('test_pvue_frame_request_vectors', () => {
	const {Pvue} = pvue();
	for (const {line, words, input, output} of vectors('view_frame.txt', 'request')) {
		const failure = words[7] === '-' ? null : {mpp: input[7], halo: input[8]};
		const request = Pvue.viewRequest(rectAt(input, 0), input[5], input[6], failure);
		assert.ok([request.x, request.y, request.width, request.height].every((value, i) => near(value, output[i])) &&
			request.mpp === input[4] && request.halo === input[5], line);
	}
});

test('test_pvue_frame_overview_vectors', () => {
	const {Pvue} = pvue();
	for (const {line, input, output} of vectors('view_frame.txt', 'overview')) {
		const overview = Pvue.overviewRect(rectAt(input, 0), input[4]);
		assert.ok(near(overview.mpp, output[0]) && overview.x === input[0] && overview.width === input[2], line);
	}
});

const nearRect = (rect, values, at) => [rect.x, rect.y, rect.width, rect.height].every((v, i) => near(v, values[at + i]));

test('test_pvue_frame_backdrop_vectors', () => {
	const {Pvue} = pvue();
	for (const {line, input, output, result} of vectors('view_frame.txt', 'backdrop')) {
		const bounds = {x: input[0], y: input[1], width: input[2], height: input[3]};
		const backdrop = Pvue.backdropRects(bounds, input[4], input[5], rectAt(input, 6));
		if (result === 'none') { assert.equal(backdrop, null, line); continue; }
		assert.ok(backdrop && nearRect(backdrop.source, output, 0) && nearRect(backdrop.target, output, 4), line);
	}
});

test('test_pvue_frame_placed_vectors', () => {
	const {Pvue} = pvue();
	for (const {line, input, output} of vectors('view_frame.txt', 'placed')) {
		const placed = Pvue.placedRect({x: input[0], y: input[1], width: input[2], height: input[3]},
			{x: input[4], y: input[5], mpp: input[6]});
		assert.ok(nearRect(placed, output, 0), line);
	}
});

// settings_json()'s bounds, as a server sends them.
const kSettingsLimits = {halo_default: 20, halo_max: 50, tbf_min: 1, pbf_min: 0};

test('test_pvue_settings_vectors', () => {
	const {Pvue} = pvue();
	const rules = Pvue.settingsRules(kSettingsLimits);
	for (const {line, words, output} of vectors('settings.txt', 'halo'))
		assert.equal(rules.viewHalo(Number(words[0])), output[0], line);
	for (const {line, words, result} of vectors('settings.txt', 'cache'))
		assert.equal(rules.cacheSizeValid(words[0], Number(words[1]), Number(words[2])), result === '1', line);
	for (const {line, input, output} of vectors('settings.txt', 'apply')) {
		const choice = at => ({tbf: input[at], pbf: input[at + 1], type: input[at + 2]});
		const apply = rules.apply(choice(0), choice(3), input[6] !== 0, input[7] !== 0, input[8] !== 0);
		assert.deepEqual([apply.reopen, apply.resetCompressed, apply.resetDecoded], output.map(v => v !== 0), line);
	}
});

// contrast_json()'s bounds, as a server sends them.
const kContrastLimits = {gamma_steps: 70, gamma_scale: 100, gamma_stops: [0.45, 1, 1 / 0.45], gamma_stick_steps: 4,
	overview_delay_ms: 250};

test('test_pvue_contrast_vectors', () => {
	const {Pvue} = pvue();
	const rules = Pvue.contrastRules(kContrastLimits);
	for (const {line, input, output} of vectors('contrast.txt', 'step'))
		assert.equal(rules.step(input[0], input[1]), output[0], line);
	for (const [kind, move] of [['low', rules.withLow], ['high', rules.withHigh]])
		for (const {line, input: [low, high, steps, to], output} of vectors('contrast.txt', kind)) {
			const moved = move({low: low / steps, high: high / steps, gamma: 1}, to, steps);
			assert.deepEqual([rules.step(moved.low, steps), rules.step(moved.high, steps)], output, line);
		}
	for (const kind of ['gamma', 'gamma_drag'])
		for (const {line, input, output} of vectors('contrast.txt', kind))
			assert.ok(near(rules.withGamma(rules.neutral(), input[0], kind === 'gamma_drag').gamma, output[0]), line);
	for (const {line, input, output} of vectors('contrast.txt', 'gamma_step'))
		assert.equal(rules.gammaStep(input[0]), output[0], line);
	for (const {line, input, result} of vectors('contrast.txt', 'value_text'))
		assert.equal(rules.text(input[0], {steps: input[1], percent: input[2] !== 0}), result, line);
	for (const {line, input, result} of vectors('contrast.txt', 'gamma_text'))
		assert.equal(rules.gammaText(input[0]), result, line);
});

// A frame of one contrast does not serve a view of another; no contrast is the
// default one.
test('test_pvue_contrast_makes_another_frame', () => {
	const {Pvue} = pvue();
	const frame = {complete: true, request: {...view, halo: 0}};
	assert.equal(Pvue.needsRender(frame, null, {...view, contrast: {low: 0, high: 1, gamma: 1}}, 0), false);
	assert.equal(Pvue.needsRender(frame, null, {...view, contrast: {low: 0.1, high: 1, gamma: 1}}, 0), true);
	assert.equal(Pvue.needsRender({complete: true, request: {...view, halo: 0, contrast: {low: 0.1, high: 1, gamma: 1}}}, null,
		view, 0),
		true);
});

const stat = word => word === '-' ? null : Number(word);
const cacheRow = (words, at) => ({bytes: stat(words[at]), cap: stat(words[at + 1]), held: stat(words[at + 2]),
	hits: stat(words[at + 3]), misses: stat(words[at + 4]), bypassed: stat(words[at + 5])});

test('test_pvue_cache_text_vectors', () => {
	const {Pvue} = pvue();
	for (const {line, words, result} of vectors('cache_text.txt', 'cache'))
		assert.equal(Pvue.cacheText(cacheRow(words, 0)), result, line);
});

test('test_pvue_cache_title_vectors', () => {
	const {Pvue} = pvue();
	for (const {line, words, result} of vectors('cache_text.txt', 'title'))
		assert.equal(Pvue.cacheTitle(cacheRow(words, 1), words[0] === 'c'), result, line);
});

test('test_pvue_cache_level_text_vectors', () => {
	const {Pvue} = pvue();
	for (const {line, input, result} of vectors('cache_text.txt', 'level'))
		assert.equal(Pvue.levelText({level: input[0], synthetic: input[1] !== 0, compressedTiles: input[2],
			decodedTiles: input[3], decodedSlots: input[4]}), result, line);
});

// view_nav.h's limits, as the server's /api/state sends them.
const kNavLimits = {zoom_step: 1.25, zoom_step_min: 1.05, zoom_step_max: 3, zoom_in_limit: 64,
	wheel_max_notches: 10, key_pan: 0.25};
const navPlane = (values, at) => ({x: values[at], y: values[at + 1], width: values[at + 2], height: values[at + 3],
	mpp: values[at + 4]});
const navView = (values, at) => ({x: values[at], y: values[at + 1], mpp: values[at + 2]});
function expectView(got, output, line) {
	assert.ok(near(got.x, output[0]) && near(got.y, output[1]) && near(got.mpp, output[2]),
		`${line}\n  gave ${got.x} ${got.y} ${got.mpp}`);
}

test('test_pvue_nav_fit_zoom_pan_native_vectors', () => {
	const {Pvue} = pvue();
	const nav = Pvue.nav(kNavLimits);
	for (const {line, input, output} of vectors('view_nav.txt', 'fit'))
		expectView(nav.fit(navPlane(input, 0), input[5], input[6]), output, line);
	for (const {line, input, output} of vectors('view_nav.txt', 'zoom'))
		expectView(nav.zoom(navView(input, 5), navPlane(input, 0), input[8], input[9], input[10], input[11], input[12]),
			output, line);
	for (const {line, input, output} of vectors('view_nav.txt', 'pan'))
		expectView(nav.pan(navView(input, 5), navPlane(input, 0), input[8], input[9], input[10], input[11]), output, line);
	for (const {line, input, output} of vectors('view_nav.txt', 'native'))
		expectView(nav.native(navView(input, 5), navPlane(input, 0), input[8], input[9]), output, line);
	for (const {line, input, output} of vectors('view_nav.txt', 'clamp'))
		expectView(nav.clamp(navView(input, 5), navPlane(input, 0), input[8], input[9]), output, line);
	for (const {line, input, output} of vectors('view_nav.txt', 'constrain'))
		expectView(nav.constrain(navView(input, 5), navPlane(input, 0), input[8], input[9]), output, line);
});

test('test_pvue_wheel_notches_by_delta_mode', () => {
	const {Pvue} = pvue();
	assert.equal(Pvue.wheelNotches({deltaMode: 0, deltaY: 100}), 1);
	assert.equal(Pvue.wheelNotches({deltaMode: 0, deltaY: -4}), -0.04);
	assert.equal(Pvue.wheelNotches({deltaMode: 1, deltaY: 3}), 1);
	assert.equal(Pvue.wheelNotches({deltaMode: 2, deltaY: -1}), -1);
});

test('test_pvue_nav_wheel_and_step_vectors', () => {
	const {Pvue} = pvue();
	const nav = Pvue.nav(kNavLimits);
	for (const {line, input, output} of vectors('view_nav.txt', 'wheel'))
		assert.ok(near(nav.wheelFactor(input[0], input[1]), output[0]), line);
	for (const {line, input, output} of vectors('view_nav.txt', 'step'))
		assert.equal(nav.zoomStep(input[0]), output[0], line);
});

test('test_pvue_nav_minimap_vectors', () => {
	const {Pvue} = pvue();
	const nav = Pvue.nav(kNavLimits);
	for (const {line, input, output} of vectors('view_nav.txt', 'minimap')) {
		const box = nav.minimapBox(input[0], input[1], input[2], input[3]);
		assert.ok([box.x, box.y, box.width, box.height, box.scale].every((value, i) => near(value, output[i])), line);
	}
	for (const {line, input, output} of vectors('view_nav.txt', 'minimetric')) {
		const box = {x: input[0], y: input[1], width: input[2], height: input[3], scale: input[4]};
		const point = nav.minimapMetric(box, navPlane(input, 5), input[10], input[11]);
		assert.ok(near(point.x, output[0]) && near(point.y, output[1]), `${line}\n  gave ${point.x} ${point.y}`);
	}
});

test('test_pvue_nav_readout_vectors', () => {
	const {Pvue} = pvue();
	for (const {line, input, result} of vectors('view_nav.txt', 'zoomtext'))
		assert.equal(Pvue.zoomText(input[0], input[1]), result, line);
	for (const {line, input, result} of vectors('view_nav.txt', 'resolution'))
		assert.equal(Pvue.resolutionText(input[0]), result, line);
	for (const {line, input, result} of vectors('view_nav.txt', 'position'))
		assert.equal(Pvue.positionText(input[0], input[1]), result, line);
});

test('test_pvue_fill_template_encodes_values', () => {
	const {Pvue} = pvue();
	assert.equal(Pvue.fillTemplate('/wsi/7/tile?v={generation}&level={level}&tile={tile}&x={unknown}',
		{generation: 'a b', level: 2, tile: 15}), '/wsi/7/tile?v=a%20b&level=2&tile=15&x={unknown}');
});

test('test_pvue_client_opens_worker_with_templates', () => {
	const {Pvue, workers} = pvue();
	const urls = {geometry: '/g?{generation}', tile: '/t?{level}&{tile}', render: '/r'};
	const client = new Pvue.PvueClient({workerUrl: 'w.js', clientUrl: 'c.js', urls, headers: {A: '1'}, tbfMiB: 8,
		pbfMiB: 0, topology: 1, threads: 2});
	assert.equal(client.open(4), true);
	assert.equal(workers[0].url, 'w.js?client=c.js');
	assert.deepEqual(JSON.parse(JSON.stringify(workers[0].posted[0])), {type: 'open', generation: 4,
		urls, headers: {A: '1'}, tbfMiB: 8, pbfMiB: 0, topology: 1, threads: 2, bitmaps: true});
	const off = new Pvue.PvueClient({workerUrl: 'w.js', frameBitmaps: false});
	off.open(5);
	assert.equal(workers[1].posted[0].bitmaps, false);
});

test('test_pvue_client_clear_sent_once_open', () => {
	const {Pvue, workers} = pvue();
	const failures = [];
	const client = new Pvue.PvueClient({workerUrl: 'w.js', onClearFailed: reason => failures.push(reason)});
	client.open(4);
	client.clear(1);
	assert.equal(workers[0].posted.some(message => message.type === 'clear'), false);
	client.message({type: 'opened', generation: 4, composites: []});
	client.clear(3);
	assert.deepEqual(JSON.parse(JSON.stringify(workers[0].posted.at(-1))), {type: 'clear', caches: 3});
	client.message({type: 'clear-failed', generation: 4, message: 'busy'});
	assert.deepEqual(failures, ['busy']);
	assert.equal(client.ready, true);
});

test('test_pvue_client_failure_is_per_view_kind', () => {
	const {Pvue} = pvue();
	const errors = [];
	const client = new Pvue.PvueClient({workerUrl: 'w.js', onError: message => errors.push(message)});
	client.open(4);
	client.message({type: 'opened', generation: 4, composites: [{reference: 2, planes: [2, 1, 0]}]});
	assert.equal(client.usable({...view, display: true}), true);
	client.message({type: 'error', generation: 4, plane: 2, display: true, message: 'no'});
	assert.equal(client.usable({...view, display: true}), false);
	assert.equal(client.usable(view), true);
	assert.equal(client.decodes({...view, display: true}), true);
	assert.equal(errors.length, 1);
});

test('test_pvue_client_drops_older_frames_per_lane', () => {
	const {Pvue} = pvue();
	const frames = [];
	const client = new Pvue.PvueClient({workerUrl: 'w.js', onFrame: message => frames.push(message.request.id)});
	client.open(4);
	const frame = (id, lane) => ({type: 'frame', generation: 4, request: {id, lane}, bitmap: {close() {}}});
	client.message(frame(3, 'view'));
	client.message(frame(2, 'view'));
	client.message(frame(1, 'overview'));
	client.message({...frame(9, 'view'), generation: 3});
	assert.deepEqual(frames, [3, 1]);
});

test('test_pvue_client_closes_dropped_frame_bitmap', () => {
	const {Pvue} = pvue();
	const client = new Pvue.PvueClient({workerUrl: 'w.js', onFrame() {}});
	client.open(4);
	const bitmap = () => ({closed: false, close() { this.closed = true; }});
	const frame = (id, generation = 4) => ({type: 'frame', generation, request: {id, lane: 'view'}, bitmap: bitmap()});
	const shown = frame(3);
	const older = frame(2);
	const stale = frame(9, 3);
	for (const message of [shown, older, stale]) client.message(message);
	assert.deepEqual([shown, older, stale].map(message => message.bitmap.closed), [false, true, true]);
});

test('test_pvue_client_closes_bitmap_when_request_is_superseded_during_conversion', async () => {
	let completeConversion;
	const {Pvue} = pvue({ImageData: class {}, createImageBitmap: () =>
		new Promise(resolve => { completeConversion = resolve; })});
	const delivered = [];
	let wanted = 1;
	const client = new Pvue.PvueClient({workerUrl: 'w.js', acceptsFrame: request => request.id === wanted,
		onFrame: message => delivered.push(message)});
	client.open(4);
	const older = {...view};
	client.send(older);
	client.message({type: 'frame', generation: 4, request: older, width: 1, height: 1, pixels: new ArrayBuffer(4)});
	const newer = {...view};
	client.send(newer);
	wanted = newer.id;
	let closed = false;
	completeConversion({close() { closed = true; }});
	await new Promise(setImmediate);
	assert.equal(closed, true);
	assert.deepEqual(delivered, []);
});

test('test_pvue_client_start_reported_whatever_the_generation', () => {
	const {Pvue, workers} = pvue();
	const events = [];
	const client = new Pvue.PvueClient({workerUrl: 'w.js', onStarted: () => events.push('started'),
		onStartFailed: reason => events.push(reason)});
	assert.equal(client.start(), true);
	assert.equal(client.start(), true);
	assert.equal(workers.length, 1);
	client.message({type: 'started'});
	assert.equal(client.started, true);
	client.open(4);
	assert.equal(workers.length, 1);
	client.message({type: 'start-failed', message: 'no threads'});
	assert.equal(client.startFailed, 'no threads');
	assert.deepEqual(events, ['started', 'no threads']);
});

test('test_pvue_client_cache_usage_round_trip', () => {
	const {Pvue, workers} = pvue();
	const usages = [];
	const client = new Pvue.PvueClient({workerUrl: 'w.js', onCache: usage => usages.push(usage)});
	client.open(4);
	client.cacheUsage();
	assert.equal(workers[0].posted[1].type, 'cache');
	client.message({type: 'cache', generation: 4, compressed: {bytes: 1, cap: 2}, decoded: {bytes: 0, cap: 2}});
	client.message({type: 'cache', generation: 3, compressed: {bytes: 9, cap: 9}});
	assert.equal(usages.length, 1);
	assert.equal(usages[0].compressed.cap, 2);
});

test('test_pvue_client_tools_answer_by_id_and_end_with_the_slide', async () => {
	const {Pvue, workers} = pvue();
	const client = new Pvue.PvueClient({workerUrl: 'w.js'});
	assert.equal(await client.pixelText(view, 1, 2), '');
	client.open(4);
	client.message({type: 'opened', generation: 4, composites: []});
	const first = client.pixelText(view, 1, 2);
	const second = client.autoContrast(view);
	const [pixel, auto] = workers[0].posted.slice(-2);
	client.message({type: 'auto', generation: 4, id: auto.id, contrast: {low: 0, high: 0.5, gamma: 1}});
	client.message({type: 'pixel', generation: 4, id: pixel.id, text: 'x 1'});
	assert.equal(await first, 'x 1');
	assert.equal((await second).high, 0.5);
	const abandoned = [client.pixelText(view, 1, 2), client.autoContrast(view)];
	client.open(5);
	assert.deepEqual(await Promise.all(abandoned), ['', null]);
});

test('test_pvue_recolour_request_needs_only_another_contrast', () => {
	const {Pvue} = pvue();
	const contrast = {low: 0.1, high: 0.9, gamma: 1};
	const frame = {complete: true, request: {...view, halo: 0, viewId: 3, id: 8}};
	const request = Pvue.recolourRequest(frame, {...view, contrast}, 0);
	assert.equal(request.recolour, true);
	assert.deepEqual(request.contrast, contrast);
	assert.equal(request.id, undefined);
	assert.equal(Pvue.recolourRequest(frame, view, 0), null);
	assert.equal(Pvue.recolourRequest(frame, {...view, contrast, plane: 5}, 0), null);
	assert.equal(Pvue.recolourRequest(frame, {...view, contrast, icc: true}, 0), null);
	assert.equal(Pvue.recolourRequest(frame, {...view, contrast, x: view.x + 1e6}, 0), null);
	assert.equal(Pvue.recolourRequest({...frame, complete: false}, {...view, contrast}, 0), null);
	assert.equal(Pvue.recolourRequest(null, {...view, contrast}, 0), null);
});

// SlideReport: the same cases as tests/slide_report_test.cpp; the reference
// sequence's text is the C++ one, so the twins cannot drift apart.
const kMiB = 1024 * 1024;
const sample = (usedBytes, capBytes, hits, misses, hitsKnown = true) => ({usedBytes, capBytes, hits, misses, hitsKnown});
// A row with the reference sequence's column widths (11 and 19 characters).
const reportRow = (name, hits, peak) => `  ${name.padEnd(11)}   ${hits.padEnd(19)}   ${peak}`;

test('test_slide_report_reference_sequence', () => {
	const {Pvue} = pvue();
	const report = new Pvue.SlideReport();
	report.opened('slides/a.svs', 1000, ['Server TBF', 'Server PBF', 'Browser TBF', 'Browser PBF']);
	report.action(false, 1100);
	report.shown(true, 1412);
	report.action(true, 2000);
	report.action(false, 2100);
	report.action(false, 2120);
	report.shown(false, 2150);
	report.shown(true, 2185);
	report.action(false, 3000);
	report.action(true, 3061);
	report.action(false, 4000);
	report.shown(true, 4240);
	report.action(false, 5000);
	report.shown(true, 5396);
	report.action(false, 6000);
	report.cache(0, sample(64172851, 256 * kMiB, 4210, 302));
	report.cache(0, sample(30000000, 256 * kMiB, 5000, 310));
	report.cacheReset(0);
	report.cache(0, sample(1000, 256 * kMiB, 20, 5));
	report.cache(1, sample(0, 0, 0, 0));
	report.cache(2, sample(128 * kMiB, 128 * kMiB, 3, 0));
	const extra = report.addCache('Extra');
	report.cache(extra, sample(kMiB, 10 * kMiB, 0, 0, false));
	assert.equal(report.text(193000), ['Slide report: slides/a.svs (open 3 min 12 s)',
		'Open → first display: 412 ms',
		'Display after a user action: 8 actions, 2 served from the shown image',
		'  4 waits: mean 196 ms, median 163 ms, p95 396 ms, max 396 ms, 1 unfinished',
		reportRow('Cache', 'Hits', 'Peak'),
		reportRow('Server TBF', '94.0% (5,020 / 315)', '61.2 / 256.0 MiB (23.9%)'),
		reportRow('Server PBF', 'off', 'off'),
		reportRow('Browser TBF', '100.0% (3 / 0)', '128.0 / 128.0 MiB (100.0%)'),
		reportRow('Browser PBF', '-', '-'),
		reportRow('Extra', 'n/a', '1.0 / 10.0 MiB (10.0%)')].join('\n'));
});

test('test_slide_report_waits', () => {
	const {Pvue} = pvue();
	const report = new Pvue.SlideReport();
	report.opened('w', 0, []);
	report.shown(true, 10);
	let t = 100;
	for (let wait = 1; wait <= 20; ++wait) {
		report.action(true, t);
		report.action(false, t + 1);
		report.action(false, t + 2);
		report.shown(true, t + 1 + wait);
		t += 100;
	}
	const text = report.text(t);
	assert.ok(text.includes('60 actions, 20 served from the shown image'), text);
	assert.ok(text.includes('  20 waits: mean 11 ms, median 11 ms, p95 19 ms, max 20 ms'), text);
	assert.ok(!text.includes('unfinished'), text);
});

test('test_slide_report_open_first_display', () => {
	const {Pvue} = pvue();
	const report = new Pvue.SlideReport();
	report.opened('o', 500, []);
	report.action(false, 600);
	assert.ok(report.text(700).includes('Open → first display: none'));
	report.shown(false, 650);
	report.shown(true, 873.4);
	const text = report.text(900);
	assert.ok(text.includes('Open → first display: 373 ms') && text.includes('0 actions') && text.includes('  no waits'), text);
});

test('test_slide_report_cache_peaks', () => {
	const {Pvue} = pvue();
	const report = new Pvue.SlideReport();
	report.opened('c', 0, ['TBF', 'PBF']);
	report.cache(0, sample(8 * kMiB, 32 * kMiB, 1, 3));
	report.cache(0, sample(2 * kMiB, 32 * kMiB, 2, 3));
	report.cache(1, sample(0, 0, 0, 0));
	const text = report.text(0);
	assert.ok(text.includes('40.0% (2 / 3)') && text.includes('8.0 / 32.0 MiB (25.0%)'), text);
	assert.ok(text.includes(`  PBF     off${' '.repeat(13)}off`), text);
});

test('test_slide_report_cache_set', () => {
	const {Pvue} = pvue();
	const rows = names => {
		const report = new Pvue.SlideReport();
		report.opened('s', 0, names);
		return report.text(0).split('\n').length - 5;
	};
	assert.equal(rows(['TBF (compressed)', 'PBF (decoded)']), 2);
	assert.equal(rows(['Server TBF', 'Server PBF', 'Browser TBF', 'Browser PBF']), 4);
	const report = new Pvue.SlideReport();
	report.opened('s', 0, ['Server TBF']);
	assert.equal(report.addCache('Browser TBF'), 1);
	assert.ok(report.text(0).includes('  Server TBF    -      -\n  Browser TBF   -      -'), report.text(0));
});
