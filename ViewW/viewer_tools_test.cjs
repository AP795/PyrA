// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// The page's image tools (viewer_tools.js) over the page's fake DOM: contrast,
// the pixel under the pointer and the slide label.
'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const test = require('node:test');
const vm = require('node:vm');
const {viewer, openAnswer, renderResponse} = require('./viewer_test_page.cjs');

const kTexts = {contrast: 'Contrast', low: 'Low', high: 'High', gamma: 'Gamma', auto: 'Auto', reset: 'Reset',
	auto_unavailable: 'No Auto', label: 'Label', macro: 'Macro', pixel_hint: 'Pixel'};
const kContrast = {texts: kTexts, gamma_steps: 70, gamma_scale: 100, gamma_stops: [0.45, 1, 1 / 0.45], gamma_stick_steps: 4,
	overview_delay_ms: 250};
const settle = async () => { for (let i = 0; i < 6; ++i) await new Promise(setImmediate); };
const plain = value => JSON.parse(JSON.stringify(value));

// A page whose slide the server draws; `asked(path)` lists the parameters of
// each request to it.
async function toolsPage(responses = {}) {
	const calls = [];
	const record = (route, answer) => url => {
		calls.push([route, new URLSearchParams(url.split('?')[1])]);
		return typeof answer === 'function' ? answer() : {ok: true, json: async () => answer};
	};
	const routes = {'/api/render': () => renderResponse(), '/api/pixel': {text: 'x 1, y 2 · 7'},
		'/api/contrast': {contrast: {low: 0.25, high: 0.5, gamma: 1}},
		'/api/label': () => ({ok: true, headers: {get: () => null}}), ...responses};
	const served = Object.fromEntries(Object.entries(routes).map(([route, answer]) => [route, record(route, answer)]));
	const page = await viewer(true, {responses: served,
		globals: {URL: {createObjectURL: () => 'blob:label', revokeObjectURL() {}}}});
	page.state.config.contrast = kContrast;
	vm.runInContext(fs.readFileSync(path.join(__dirname, 'viewer_tools.js'), 'utf8'), page.context);
	page.state.busy = false;
	const open = async (generation, reload = false) => {
		served['/api/open'] = {...openAnswer(page.state.image.planes), generation};
		await page.doOpen({epoch: page.state.epoch, options: {path: 'a.ptf'}, reload});
		await fire();
	};
	const fire = async () => {
		await settle();
		for (let i = 0; i < 4 && page.timers.length; ++i) { page.timers.splice(0).forEach(timer => timer()); await settle(); }
	};
	await open(9);
	const asked = route => calls.filter(call => call[0] === route).map(call => call[1]);
	const views = () => asked('/api/render').filter(params => !params.has('overview'));
	return {...page, open, fire, asked, views, clear: () => { calls.length = 0; }};
}

function slide(page, id, value) {
	page.element(id).value = String(value);
	page.element(id).listeners.input();
}

test('test_tools_contrast_recolours_view_then_overview', async () => {
	const page = await toolsPage();
	const shown = page.state.frame.request;
	page.clear();
	assert.equal(page.element('contrast-high').max, 1000);
	slide(page, 'contrast-high', 500);
	await page.fire();
	const [view] = page.views();
	assert.equal(page.views().length, 1);
	assert.deepEqual(['low', 'high', 'gamma', 'recolour'].map(name => view.get(name)), ['0', '0.5', '1', '1']);
	assert.equal(Number(view.get('x')), shown.x);
	const overview = page.asked('/api/render').filter(params => params.has('overview'));
	assert.deepEqual(overview.map(params => params.get('high')), ['0.5']);
	assert.match(page.element('contrast-high-value').textContent, /50/);
	page.clear();
	page.element('contrast-reset').listeners.click();
	await page.fire();
	assert.equal(page.views()[0].get('high') ?? '1', '1');
	assert.equal(Number(page.element('contrast-high').value), 1000);
});

test('test_tools_contrast_is_per_channel_until_another_slide', async () => {
	const page = await toolsPage();
	page.chooseZ(0);
	await page.fire();
	slide(page, 'contrast-low', 200);
	await page.fire();
	page.clear();
	page.chooseChannel('DAPI');
	await page.fire();
	assert.equal(page.views()[0].has('low'), false);
	assert.equal(Number(page.element('contrast-low').value), 0);
	page.clear();
	page.chooseChannel('G');
	page.chooseZ(2);
	await page.fire();
	assert.equal(page.views()[0].get('low'), '0.2');
	assert.equal(page.views()[0].has('recolour'), false);
	await page.open(10, true);
	assert.equal(page.state.plane.channel, 'G');
	assert.equal(Number(page.element('contrast-low').value), 200);
	await page.open(11);
	assert.equal(Number(page.element('contrast-low').value), 0);
});

// Dragging sticks at a stop; a key steps off it.
test('test_tools_gamma_sticks_when_dragged_only', async () => {
	const page = await toolsPage();
	const gamma = page.element('contrast-gamma');
	const value = page.element('contrast-gamma-value');
	gamma.listeners.pointerdown();
	slide(page, 'contrast-gamma', -32);
	assert.deepEqual([Number(gamma.value), value.textContent], [-35, '0.45']);
	await page.fire();
	page.clear();
	slide(page, 'contrast-gamma', 38);
	await page.fire();
	assert.deepEqual([Number(gamma.value), page.views()[0].get('gamma')], [35, String(1 / 0.45)]);
	gamma.listeners.keydown();
	slide(page, 'contrast-gamma', 36);
	assert.deepEqual([Number(gamma.value), value.textContent], [36, '2.29']);
});

test('test_tools_auto_uses_the_visible_rectangle', async () => {
	const page = await toolsPage();
	const view = plain(page.viewRequest());
	page.element('contrast-auto').listeners.click();
	await page.fire();
	const [asked] = page.asked('/api/contrast');
	assert.deepEqual(['x', 'y', 'width', 'height'].map(name => Number(asked.get(name))),
		[view.x, view.y, view.width, view.height]);
	assert.deepEqual([Number(page.element('contrast-low').value), Number(page.element('contrast-high').value)], [250, 500]);
	const none = await toolsPage({'/api/contrast': {contrast: null}});
	none.element('contrast-auto').listeners.click();
	await settle();
	assert.equal(none.element('status').textContent, 'No Auto');
});

test('test_tools_pixel_keeps_the_latest_position', async () => {
	const page = await toolsPage();
	page.clear();
	for (const clientX of [10, 20, 30]) page.element('view').listeners.pointermove({clientX, clientY: 5});
	await settle();
	assert.equal(page.asked('/api/pixel').length, 2);
	assert.equal(page.element('pixel').textContent, 'x 1, y 2 · 7');
	page.chooseChannel('DAPI');
	assert.equal(page.element('pixel').textContent, '');
	await page.fire();
	assert.equal(page.asked('/api/pixel').at(-1).get('plane'), '1');
	assert.equal(page.element('pixel').textContent, 'x 1, y 2 · 7');
});

test('test_tools_label_shown_with_its_kind_or_hidden', async () => {
	const none = await toolsPage();
	assert.equal(none.element('label-panel').hidden, true);
	const page = await toolsPage({'/api/label': () => ({ok: true, headers: {get: () => 'macro'}, blob: async () => ({})})});
	assert.equal(page.asked('/api/label').length, 1);
	assert.equal(page.element('label-panel').hidden, false);
	assert.equal(page.element('label-title').textContent, 'Macro');
	assert.equal(page.element('label-image').src, 'blob:label');
});
