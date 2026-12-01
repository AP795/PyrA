// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT
// @ts-check

// Pvue's Settings dialog for a browser viewer (ViewW, WSIA's web viewer): the
// <dialog id="settings-dialog"> markup, built from the texts and bounds a server
// sends as settings_json() (settings.h - the texts ViewD's Qt dialog shows too),
// and the values read back from it. A viewer lays out what it offers - cache
// columns (Server, Browser), checkboxes, numbers, selects - fills the fields, and
// applies what was read through Pvue.settingsRules(...).apply. Nothing here is
// stored: each viewer keeps its own settings.
//
// Element ids: settings-<column>-tbf|pbf|type|reset-tbf|reset-pbf for a cache
// column, settings-<field id> for a field (its <label> settings-<id>-label),
// settings-note, settings-error, settings-close, settings-cancel, settings-apply,
// settings-form.

'use strict';

(function (/** @type {{Pvue: Partial<PvueApi>}} */ global) {

// A cache column's rows: text key, field, input kind.
/** @type {[string, string, 'number' | 'select' | 'checkbox'][]} */
const kCacheRows = [
	['tbf', 'tbf', 'number'],
	['pbf', 'pbf', 'number'],
	['cache_type', 'type', 'select'],
	['reset_tbf', 'reset-tbf', 'checkbox'],
	['reset_pbf', 'reset-pbf', 'checkbox']
];

/** @param {unknown} text */
const escapeHtml = text => String(text).replace(/[&<>"']/g, c =>
	({'&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;'})[c]);

// The dialog's markup. `settings` is settings_json(); `layout`:
// - columns: [{key ('server', 'browser'), title (text key)}], the cache table,
//   none for no table;
// - hints: text keys of the paragraph above the table;
// - fields: [{id, kind: 'checkbox'|'number'|'select', label, hint, step,
//   options: [{value, label}], hidden}] below it; a label or hint is a text key,
//   or the text itself where settings_json() has no such key.
/** @param {PvueSettingsLimits} settings @param {PvueSettingsLayout} layout */
function settingsDialogHtml(settings, layout) {
	/** @param {string} key */
	const text = key => escapeHtml(settings.texts[key] ?? key);
	const parts = ['<form id="settings-form">',
		`<div class="dialog-heading"><h1>${text('title')}</h1><button type="button" id="settings-close" aria-label="Close">×</button></div>`];
	if (layout.hints?.length)
		parts.push(`<p class="hint">${layout.hints.map(text).join(' ')}</p>`);
	const columns = layout.columns ?? [];
	if (columns.length) {
		parts.push('<table class="settings-table"><thead><tr><th></th>',
			...columns.map(column => `<th scope="col">${text(column.title)}</th>`), '</tr></thead><tbody>');
		for (const [label, field, kind] of kCacheRows) {
			parts.push(`<tr><th scope="row">${text(label)}</th>`);
			for (const column of columns) {
				const id = `settings-${column.key}-${field}`;
				const aria = escapeHtml(`${settings.texts[column.title] ?? column.title} ${settings.texts[label] ?? label}`);
				if (kind === 'select')
					parts.push(`<td><select id="${id}" aria-label="${aria}"><option value="0">${text('arena')}</option>` +
						`<option value="1">${text('per_level')}</option></select></td>`);
				else if (kind === 'checkbox')
					parts.push(`<td><input id="${id}" type="checkbox" aria-label="${aria}"></td>`);
				else
					parts.push(`<td><input id="${id}" type="number" min="${field === 'tbf' ? settings.tbf_min : settings.pbf_min}" ` +
						`required aria-label="${aria}"></td>`);
			}
			parts.push('</tr>');
		}
		parts.push('</tbody></table>');
	}
	for (const field of layout.fields ?? []) {
		const id = `settings-${field.id}`;
		const hidden = field.hidden ? ' hidden' : '';
		if (field.kind === 'checkbox')
			parts.push(`<label class="check settings-report" id="${id}-label"${hidden}><input id="${id}" type="checkbox"> ${text(field.label)}</label>`);
		else if (field.kind === 'select')
			parts.push(`<label class="settings-field" id="${id}-label"${hidden}>${text(field.label)} <select id="${id}" aria-label="${text(field.label)}">` +
				field.options.map(option => `<option value="${escapeHtml(option.value)}">${text(option.label)}</option>`).join('') +
				'</select></label>');
		else
			parts.push(`<label class="settings-field" id="${id}-label"${hidden}>${text(field.label)} <input id="${id}" type="number" ` +
				`step="${field.step ?? 1}" required aria-label="${text(field.label)}"></label>`);
		if (field.hint) parts.push(`<p class="hint">${text(field.hint)}</p>`);
	}
	parts.push('<p id="settings-note" class="hint"></p><p id="settings-error" class="error" role="alert"></p>',
		`<div class="dialog-actions"><button type="button" id="settings-cancel">${text('cancel')}</button>` +
		`<button id="settings-apply" type="submit" class="primary">${text('apply')}</button></div></form>`);
	return parts.join('');
}

// The dialog's values: {columns: {key: {tbf, pbf, type, resetTbf, resetPbf}},
// fields: {id: checked | number | value}}. `$` finds an element by id; a reset
// counts only while enabled.
/** @param {PvueLookup} $ @param {PvueSettingsLayout} layout @returns {PvueSettingsRead} */
function readSettings($, layout) {
	/** @type {PvueSettingsRead['columns']} */
	const columns = {};
	for (const column of layout.columns ?? []) {
		/** @param {string} name */
		const field = name => $(`settings-${column.key}-${name}`);
		/** @param {string} name */
		const reset = name => Boolean(field(name).checked && !field(name).disabled);
		columns[column.key] = {tbf: Number(field('tbf').value), pbf: Number(field('pbf').value),
			type: Number(field('type').value), resetTbf: reset('reset-tbf'), resetPbf: reset('reset-pbf')};
	}
	/** @type {PvueSettingsRead['fields']} */
	const fields = {};
	for (const field of layout.fields ?? []) {
		const element = $(`settings-${field.id}`);
		fields[field.id] = field.kind === 'checkbox' ? Boolean(element.checked)
			: field.kind === 'number' ? Number(element.value) : String(element.value);
	}
	return {columns, fields};
}

// Fills a cache column: `values` {tbf, pbf, type}, `maxMiB` for both sizes,
// resets unchecked and enabled only with `resets`; `disabled` with `title` turns
// the whole column off (a browser client that does not run, say).
/** @param {PvueLookup} $ @param {string} key @param {PvueCacheChoice} values @param {PvueFillOptions} options */
function fillCacheColumn($, key, values, {maxMiB, resets = true, disabled = false, title = ''} = {}) {
	for (const name of ['tbf', 'pbf', 'type']) {
		const element = $(`settings-${key}-${name}`);
		element.value = String(values[name]);
		element.disabled = disabled;
		element.title = disabled ? title : '';
	}
	for (const name of ['tbf', 'pbf']) $(`settings-${key}-${name}`).max = maxMiB;
	for (const name of ['reset-tbf', 'reset-pbf']) {
		const element = $(`settings-${key}-${name}`);
		element.checked = false;
		element.disabled = disabled || !resets;
		element.title = disabled ? title : '';
	}
}

// pvue_view.js defined the rest.
global.Pvue = Object.assign(global.Pvue || {}, /** @satisfies {PvueSettingsApi} */ ({settingsDialogHtml, readSettings,
	fillCacheColumn}));

})(typeof globalThis !== 'undefined' ? globalThis : this);
