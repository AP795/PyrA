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
		urls, headers: {A: '1'}, tbfMiB: 8, pbfMiB: 0, topology: 1, threads: 2});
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
	assert.equal(client.decodes({...view, display: true}), false);
	assert.equal(errors.length, 1);
});

test('test_pvue_client_drops_older_frames_per_lane', () => {
	const {Pvue} = pvue();
	const frames = [];
	const client = new Pvue.PvueClient({workerUrl: 'w.js', onFrame: message => frames.push(message.request.id)});
	client.open(4);
	const frame = (id, lane) => ({type: 'frame', generation: 4, request: {id, lane}});
	client.message(frame(3, 'view'));
	client.message(frame(2, 'view'));
	client.message(frame(1, 'overview'));
	client.message({...frame(9, 'view'), generation: 3});
	assert.deepEqual(frames, [3, 1]);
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
