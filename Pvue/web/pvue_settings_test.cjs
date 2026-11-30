// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const test = require('node:test');
const vm = require('node:vm');

// Loads pvue_view.js and pvue_settings.js as a page would.
function pvue() {
	const context = vm.createContext({});
	for (const file of ['pvue_view.js', 'pvue_settings.js'])
		vm.runInContext(fs.readFileSync(path.join(__dirname, file), 'utf8'), context);
	return vm.runInContext('Pvue', context);
}

// settings_json() as the C++ writes it: the texts are the vectors' (the C++
// test pins each to settings_text), the bounds settings.h's.
function settingsJson() {
	const lines = fs.readFileSync(path.join(__dirname, '..', 'tests', 'vectors', 'settings.txt'), 'utf8').split(/\r?\n/);
	const texts = {};
	for (const line of lines.filter(line => line.startsWith('text '))) {
		const arrow = line.indexOf('->');
		texts[line.slice(5, arrow).trim()] = line.slice(arrow + 2).trim();
	}
	return {texts, tbf_min: 1, pbf_min: 0, cache_max_mib: 1048576, client_cache_max_mib: 768, halo_default: 20, halo_max: 50};
}

// ViewW's layout: both cache columns, the report, ICC and the zoom step.
const viewW = {
	columns: [{key: 'server', title: 'server'}, {key: 'browser', title: 'browser'}],
	hints: ['cache_hint', 'server_reset_hint', 'remembered_browser'],
	fields: [{id: 'report', kind: 'checkbox', label: 'report', hint: 'report_hint_web'},
		{id: 'icc', kind: 'checkbox', label: 'icc', hidden: true},
		{id: 'zoom-step', kind: 'number', label: 'zoom_step', hint: 'zoom_step_hint', step: 0.05}]
};

// A fake document: elements by id, with the properties the helpers set.
function elements(ids) {
	const map = new Map(ids.map(id => [id, {id, value: '', checked: false, disabled: false, title: '', max: undefined}]));
	return id => {
		if (!map.has(id)) throw new Error(`no element ${id}`);
		return map.get(id);
	};
}

const idsOf = html => [...html.matchAll(/ id="([^"]+)"/g)].map(match => match[1]);

test('test_settings_dialog_builds_columns_and_fields', () => {
	const Pvue = pvue();
	const html = Pvue.settingsDialogHtml(settingsJson(), viewW);
	const ids = idsOf(html);
	for (const side of ['server', 'browser'])
		for (const name of ['tbf', 'pbf', 'type', 'reset-tbf', 'reset-pbf'])
			assert.ok(ids.includes(`settings-${side}-${name}`), `settings-${side}-${name}`);
	for (const id of ['settings-form', 'settings-close', 'settings-report', 'settings-icc', 'settings-icc-label',
		'settings-zoom-step', 'settings-note', 'settings-error', 'settings-cancel', 'settings-apply'])
		assert.ok(ids.includes(id), id);
	assert.match(html, /id="settings-icc-label" hidden/);
	assert.match(html, /TBF · MiB/);
	assert.match(html, /<option value="1">Per level<\/option>/);
	assert.match(html, /This browser remembers the settings\./);
});

test('test_settings_dialog_texts_all_from_settings_json', () => {
	const Pvue = pvue();
	const settings = settingsJson();
	const html = Pvue.settingsDialogHtml(settings, viewW);
	// A key missing from settings_json() would be shown as the key itself.
	for (const key of ['cache_hint', 'tbf', 'cache_type', 'reset_tbf', 'report', 'zoom_step', 'title', 'apply'])
		assert.ok(!html.includes(`>${key}<`) && !html.includes(` ${key}<`), key);
	assert.equal(new Set(idsOf(html)).size, idsOf(html).length, 'ids are unique');
});

test('test_settings_dialog_read_returns_values', () => {
	const Pvue = pvue();
	const html = Pvue.settingsDialogHtml(settingsJson(), viewW);
	const $ = elements(idsOf(html));
	Object.assign($('settings-browser-tbf'), {value: '512'});
	Object.assign($('settings-browser-pbf'), {value: '0'});
	Object.assign($('settings-browser-type'), {value: '1'});
	Object.assign($('settings-browser-reset-pbf'), {checked: true});
	Object.assign($('settings-server-reset-tbf'), {checked: true, disabled: true});
	Object.assign($('settings-report'), {checked: true});
	Object.assign($('settings-zoom-step'), {value: '1.5'});
	const read = Pvue.readSettings($, viewW);
	assert.deepEqual(JSON.parse(JSON.stringify(read.columns.browser)),
		{tbf: 512, pbf: 0, type: 1, resetTbf: false, resetPbf: true});
	assert.equal(read.columns.server.resetTbf, false, 'a disabled reset does not count');
	assert.deepEqual(JSON.parse(JSON.stringify(read.fields)), {report: true, icc: false, 'zoom-step': 1.5});
});

test('test_settings_dialog_disabled_column_note', () => {
	const Pvue = pvue();
	const html = Pvue.settingsDialogHtml(settingsJson(), viewW);
	const $ = elements(idsOf(html));
	Pvue.fillCacheColumn($, 'browser', {tbf: 256, pbf: 256, type: 0}, {maxMiB: 768, disabled: true, title: 'not running'});
	Pvue.fillCacheColumn($, 'server', {tbf: 32, pbf: 0, type: 1}, {maxMiB: 1048576, resets: false});
	assert.equal($('settings-browser-tbf').disabled, true);
	assert.equal($('settings-browser-reset-pbf').title, 'not running');
	assert.equal($('settings-browser-tbf').max, 768);
	assert.deepEqual([$('settings-server-tbf').value, $('settings-server-type').value], ['32', '1']);
	assert.equal($('settings-server-tbf').disabled, false);
	assert.equal($('settings-server-reset-tbf').disabled, true, 'resets need an open slide');
});
