// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT
// @ts-check

// The page's image tools: contrast, the pixel under the pointer and the slide
// label. The rules and texts are Pvue's (pvue/contrast.h, ViewD's too): the
// server sends the texts (config.contrast) and Pvue.contrastRules moves the
// controls. The samples stay with the renderer that drew the shown frame, the
// browser client or the server, and that one answers for them.
'use strict';

const kContrastControls = ['low', 'high', 'gamma'];

const tools = {
	rules: /** @type {PvueContrastRules | null} */ (null),
// The contrast of each channel (or composite) while its slide is open; none for
// the default. A channel's focal positions share it.
	contrasts: /** @type {Map<string, PvueContrast>} */ (new Map()),
	overviewTimer: null,
	gammaDragged: false,	// the Gamma control moves by the pointer, not by keys
	pointer: null,			// its last plane position, {x, y} in microns
	reading: false,			// a pixel is being read;
	wanted: false,			// the pointer has moved since
	labelWanted: false,
	labelUrl: ''
};

function currentContrast() { return tools.contrasts.get(state.plane?.channel) ?? tools.rules.neutral(); }

/** @returns {PvueContrastScale} */
function contrastScale() { return state.plane?.contrast ?? {steps: 1000, percent: true}; }

function showContrast() {
	if (!tools.rules) return;
	const scale = contrastScale();
	const contrast = currentContrast();
	for (const side of ['low', 'high']) {
		const control = $(`contrast-${side}`);
		const step = tools.rules.step(contrast[side], scale.steps);
		control.min = 0;
		control.max = scale.steps;
		control.value = step;
		$(`contrast-${side}-value`).textContent = tools.rules.text(step, scale);
	}
	$('contrast-gamma').value = tools.rules.gammaStep(contrast.gamma);
	$('contrast-gamma-value').textContent = tools.rules.gammaText(contrast.gamma);
	for (const side of kContrastControls)
		$(`contrast-${side}`).setAttribute('aria-valuetext', $(`contrast-${side}-value`).textContent);
}

// The view follows at once, the overview when the contrast has rested.
/** @param {PvueContrast} contrast */
function setContrast(contrast) {
	if (!state.plane || state.opening || viewHooks.busy?.()) return;
	if (Pvue.sameContrast(contrast, undefined)) tools.contrasts.delete(state.plane.channel);
	else tools.contrasts.set(state.plane.channel, contrast);
	showContrast();
	scheduleView();
	clearTimeout(tools.overviewTimer);
	const epoch = state.epoch;
	tools.overviewTimer = setTimeout(() => {
// Another plane has asked for its overview itself, with its contrast.
		if (epoch === state.epoch && state.plane && !state.opening && !viewHooks.busy?.()) requestOverview(false, true);
	}, state.config.contrast.overview_delay_ms);
}

/** @param {PvueView} request @param {Record<string, any>} fields */
async function serverAnswer(path, request, fields) {
	const params = new URLSearchParams(/** @type {Record<string, any>} */ ({generation: request.generation,
		plane: request.plane, display: Boolean(request.display), ...fields}));
	return (await api(`${path}?${params}`)).json();
}

async function autoContrast() {
	const {frame, epoch} = state;
	const view = viewRequest();
	const {x, y, width, height, mpp} = view;
	let found = null;
	if (frame?.complete) {
		found = frame.renderer === 'browser' ? await client.autoContrast(view)
			: (await serverAnswer('/api/contrast', view, {x, y, width, height, mpp, ...currentContrast()})).contrast;
	}
	if (epoch !== state.epoch) return;
	if (found) setContrast(found);
	else showStatus(tools.rules.limits.texts.auto_unavailable);
}

// The sample under the pointer, one request at a time; the last position wins.
function readPixel() {
	const {frame, epoch} = state;
	if (!tools.pointer || !frame || state.opening || viewHooks.busy?.()) { $('pixel').textContent = ''; return; }
	if (tools.reading) { tools.wanted = true; return; }
	tools.reading = true;
	tools.wanted = false;
	const {x, y} = tools.pointer;
	const answer = frame.renderer === 'browser' ? client.pixelText(frame.request, x, y)
		: serverAnswer('/api/pixel', frame.request, {x, y}).then(reply => reply.text);
	answer.catch(() => '').then(text => {
		tools.reading = false;
		if (epoch === state.epoch) $('pixel').textContent = text;
		if (tools.wanted) readPixel();
	});
}

function hideLabel() {
	$('label-panel').hidden = true;
	if (tools.labelUrl) URL.revokeObjectURL(tools.labelUrl);
	tools.labelUrl = '';
}

// Asked for once the slide's first view is shown.
async function loadLabel() {
	tools.labelWanted = false;
	const generation = state.generation;
	const response = await api(`/api/label?generation=${generation}`);
	const title = tools.rules.limits.texts[response.headers.get('X-Pyra-Label')];
	if (!title) return;
	const image = await response.blob();
	if (generation !== state.generation) return;
	hideLabel();
	tools.labelUrl = URL.createObjectURL(image);
	$('label-title').textContent = title;
	Object.assign($('label-image'), {src: tools.labelUrl, alt: title});
	$('label-panel').hidden = false;
}

function setupTools() {
	const limits = state.config.contrast;
	const {texts} = limits;
	tools.rules = Pvue.contrastRules(limits);
	$('contrast-title').textContent = texts.contrast;
	for (const id of ['auto', 'reset'])
		Object.assign($(`contrast-${id}`), {textContent: texts[id], title: texts[`${id}_hint`]});
	for (const id of kContrastControls) {
		$(`contrast-${id}-name`).textContent = texts[id];
		$(`contrast-${id}`).title = texts[`${id}_hint`];
	}
	Object.assign($('contrast-gamma'), {min: -limits.gamma_steps, max: limits.gamma_steps});
	$('pixel').title = texts.pixel_hint;
	showContrast();
}

viewHooks.configured = setupTools;
viewHooks.contrast = () => tools.contrasts.get(state.plane?.channel);
viewHooks.replaced = reload => {
	if (!reload) tools.contrasts.clear();
	tools.pointer = null;
	tools.labelWanted = true;
	hideLabel();
};
viewHooks.selected = () => {
	$('pixel').textContent = '';
	showContrast();
};
viewHooks.presented = () => {
	readPixel();
	if (tools.labelWanted) loadLabel().catch(error => showStatus(`Label: ${error.message}`));
};
viewHooks.pointer = position => {
	tools.pointer = position;
	readPixel();
};

$('contrast-low').addEventListener('input', () =>
	setContrast(tools.rules.withLow(currentContrast(), Number($('contrast-low').value), contrastScale().steps)));
$('contrast-high').addEventListener('input', () =>
	setContrast(tools.rules.withHigh(currentContrast(), Number($('contrast-high').value), contrastScale().steps)));
$('contrast-gamma').addEventListener('pointerdown', () => { tools.gammaDragged = true; });
$('contrast-gamma').addEventListener('keydown', () => { tools.gammaDragged = false; });
$('contrast-gamma').addEventListener('input', () =>
	setContrast(tools.rules.withGamma(currentContrast(), Number($('contrast-gamma').value), tools.gammaDragged)));
$('contrast-reset').addEventListener('click', () => setContrast(tools.rules.neutral()));
$('contrast-auto').addEventListener('click', () => { autoContrast().catch(error => showStatus(error.message)); });
// The configuration may have arrived before this script.
if (state.config) setupTools();
