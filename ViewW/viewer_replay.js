// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT
// @ts-check

// Record / Stop / Replay, as in the desktop viewer. Record keeps every view
// request this page sends (viewHooks.sent in viewer.js); Replay sends them again
// one after another, unchanged and without coalescing, and times each from its
// dispatch to its complete frame. The page moves to each recorded view as it is
// sent, so its frame shows where it was recorded, and returns to the view the
// replay started from. The server applies Pvue's rules
// (Pvue/recording.h, ViewD's too): whether the recording fits the open slide
// (/api/recording/check) and the report's text (/api/recording/report). The
// recording is Pvue's recording text, kept in this browser.
'use strict';

const kRecordingStorageKey = 'pyra.recording';
// A replayed view that has not completed by then counts as failed.
const kReplayTimeoutMs = 60000;

const replay = {
	recording: null,		// {source, planes: [...], requests: [...]}
	recording_: false,		// Record is on
	running: false,
	cancel: false,
	fits: false,
	mismatch: '',
	check: 0,
	next: 0,
	wait: null				// {request, resolve}: the replayed view awaited
};

// A plane-list entry as a recording names it, with its plane's bounds.
function recordedEntry(view) {
	return {channel: view.channel, z: view.z, display: Boolean(view.display), z_is_index: Boolean(view.z_is_index),
		x: view.x, y: view.y, width: view.width, height: view.height};
}

function recordingText(recording) {
	const lines = ['pvue-recording 1', `source ${recording.source}`];
	for (const plane of recording.planes)
		lines.push(`plane ${plane.display ? 1 : 0} ${plane.z_is_index ? 1 : 0} ${plane.z} ${plane.x} ${plane.y} ` +
			`${plane.width} ${plane.height} ${plane.channel}`);
	for (const request of recording.requests)
		lines.push(`request ${request.display ? 1 : 0} ${request.z} ${request.x} ${request.y} ${request.width} ` +
			`${request.height} ${request.mpp} ${request.channel}`);
	return `${lines.join('\n')}\n`;
}

function saveRecording() {
	try {
		if (replay.recording) globalThis.localStorage?.setItem(kRecordingStorageKey, JSON.stringify(replay.recording));
	} catch (_) { /* Storage blocked. */ }
}

function loadRecording() {
	try { replay.recording = JSON.parse(globalThis.localStorage?.getItem(kRecordingStorageKey) ?? 'null'); }
	catch (_) { replay.recording = null; }
}

function updateReplayControls() {
	const ready = Boolean(state.image) && !state.opening && !state.generating && !state.analysing;
	$('record').disabled = !ready || replay.recording_ || replay.running;
	$('stop').disabled = !replay.recording_ && !replay.running;
	$('replay').disabled = !ready || replay.recording_ || replay.running || !replay.recording?.requests.length ||
		!replay.fits;
	const message = !state.opening && !replay.recording_ ? replay.mismatch : '';
	$('recording-status').textContent = message;
	$('recording-status').hidden = !message;
	$('replay').title = message || 'Replay the recorded requests one after another, as they were sent';
}

// Whether the held recording fits the open slide: Replay is offered only then.
async function checkRecording() {
	const check = ++replay.check;
	replay.fits = false;
	replay.mismatch = '';
	updateReplayControls();
	if (!replay.recording?.requests.length || !state.image || replay.recording_) return;
	const generation = state.generation;
	try {
		const answer = await (await api('/api/recording/check?' + new URLSearchParams(/** @type {Record<string, any>} */ ({generation})), {method: 'POST',
			body: recordingText(replay.recording)})).json();
		if (check !== replay.check || state.opening || generation !== state.generation) return;
		replay.fits = Boolean(answer.fits);
		if (!replay.fits)
			replay.mismatch = `Recording kept. Replay unavailable on this slide: ${answer.mismatch}`;
	} catch (error) {
		if (check !== replay.check || state.opening || generation !== state.generation) return;
		replay.mismatch = `Recording kept. Compatibility check failed: ${error.message}`;
	}
	updateReplayControls();
}

function startRecording() {
	if ($('record').disabled) return;
	++replay.check;
	replay.fits = false;
	replay.mismatch = '';
	const generation = state.generation;
	replay.recording = {source: state.openOptions?.path || '', planes: state.image.views.map(recordedEntry), requests: []};
	replay.recording_ = true;
	viewHooks.sent = request => {
		if (request.generation !== generation) return;
		const entry = state.image.views.find(view => view.plane === request.plane && Boolean(view.display) === request.display);
		if (!entry) return;
		replay.recording.requests.push({x: request.x, y: request.y, width: request.width, height: request.height,
			mpp: request.mpp, channel: entry.channel, z: entry.z, display: Boolean(entry.display)});
	};
	showStatus('Recording · every view request is kept');
	updateReplayControls();
// A frame of the current view, as the desktop viewer's Record asks for.
	if (state.plane) dispatchView(haloRequest(viewRequest()));
}

function stopRecording(check = true) {
	replay.recording_ = false;
	viewHooks.sent = null;
	saveRecording();
	showStatus(`Recorded ${replay.recording.requests.length} view requests`);
	if (check) checkRecording();
}

// A terminal result, including partial frames, resolves only this request.
function settleReplay(request, outcome, renderer) {
	const pending = replay.wait?.request;
	if (pending && request?.replay === pending.replay && request.generation === pending.generation) {
		const {resolve} = replay.wait;
		replay.wait = null;
		resolve(outcome, renderer);
	}
}

viewHooks.shown = (request, complete, renderer) => settleReplay(request, complete ? 'complete' : 'incomplete', renderer);
viewHooks.failed = request => settleReplay(request, 'failed');
viewHooks.busy = () => replay.running;
viewHooks.controls = updateReplayControls;
viewHooks.beforeOpen = () => {
	++replay.check;
	if (replay.recording_) stopRecording(false);
};
viewHooks.opened = () => { checkRecording(); };
viewHooks.escape = () => {
	if (replay.running) replay.cancel = true;
	else if (replay.recording_) stopRecording();
	else return false;
	return true;
};

// One replayed request: its plane-list entry on this slide, sent as recorded.
function replayView(recorded) {
	const entry = state.image.views.find(view => view.channel === recorded.channel && view.z === recorded.z &&
		Boolean(view.display) === recorded.display);
	if (!entry) return Promise.resolve({outcome: 'failed', ms: 0, renderer: null});
	const request = {epoch: state.epoch, generation: state.generation, plane: entry.plane, display: recorded.display,
		icc: iccEnabled(entry),
		x: recorded.x, y: recorded.y, width: recorded.width, height: recorded.height, mpp: recorded.mpp,
		halo: state.halo, replay: replay.next++};
// The page shows where the recorded view was: centred on the request, at its
// raster's mpp, so its frame lands one raster pixel per canvas pixel as it did
// when recorded (its halo past the canvas). Not constrained: the recorded view
// already was. changed() only redraws while the replay holds the viewer.
	Object.assign(state, {x: recorded.x + recorded.width / 2, y: recorded.y + recorded.height / 2, mpp: recorded.mpp});
	changed();
	return new Promise(resolve => {
		const started = performance.now();
		let renderer = null;
		const timeout = setTimeout(() => {
			if (activeView(request)) state.inflight = null;
			settleReplay(request, 'failed');
		}, kReplayTimeoutMs);
		replay.wait = {request, resolve: (outcome, actualRenderer) => {
			globalThis.clearTimeout?.(timeout);
			resolve({outcome, ms: performance.now() - started, renderer: actualRenderer ?? renderer});
		}};
		renderer = dispatchView(request);
	});
}

async function startReplay() {
	if ($('replay').disabled) return;
	const recorded = replay.recording.requests;
	Object.assign(replay, {running: true, cancel: false});
	cancelRenderTimer();
	updateControls();
	const run = {times: [], failed: 0, incomplete: 0, renderers: new Set()};
	const before = navView();
	const started = performance.now();
	for (let index = 0; index < recorded.length && !replay.cancel; ++index) {
		showStatus(`Replaying ${index + 1} / ${recorded.length}…`);
		const {outcome, ms, renderer} = await replayView(recorded[index]);
		if (renderer) run.renderers.add(renderer);
		if (outcome === 'failed') ++run.failed;
		else run.times.push(ms);
		if (outcome === 'incomplete') ++run.incomplete;
	}
	const cancelled = replay.cancel;
	replay.running = false;
// Back to the view the replay started from; changed() renders it if needed.
	Object.assign(state, before);
	changed();
	updateControls();
	const renderer = run.renderers.size === 1 ? [...run.renderers][0] === 'browser' ? 'the browser client' : 'the server'
		: run.renderers.size ? 'the browser client and the server' : 'none';
	try {
		const answer = await (await api('/api/recording/report', {method: 'POST', body: new URLSearchParams(/** @type {Record<string, any>} */ ({
			recorded: recorded.length, failed: run.failed, incomplete: run.incomplete, cancelled: cancelled ? 1 : 0,
			wall_ms: performance.now() - started, times: run.times.join(','), source: replay.recording.source,
			path: state.openOptions?.path || '', renderer}))})).json();
		showReport(answer.text, 'Replay report');
		showStatus(cancelled ? 'Replay cancelled' : 'Replay finished');
	} catch (error) { showStatus(error.message); }
	changed();
}

$('record').addEventListener('click', startRecording);
$('stop').addEventListener('click', () => viewHooks.escape());
$('replay').addEventListener('click', () => { startReplay().catch(error => showStatus(error.message)); });
loadRecording();
updateReplayControls();
