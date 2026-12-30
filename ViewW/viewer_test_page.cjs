// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// The page of the node suites (viewer_test.cjs, viewer_tools_test.cjs): the
// shipped scripts in a minimal DOM.
'use strict';

const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

// What the server's /api/open lists (Pvue's view_entries): the colour
// composites around the `composites` reference planes first, then every plane.
function serverViews(planes, composites = []) {
	const zLabel = plane => plane.z_is_index ? `Z plane ${plane.z + 1}` : `Z ${plane.z} µm`;
	const entry = (plane, display) => ({key: display ? `display:${plane.index}` : String(plane.index), plane: plane.index,
		display, channel: display ? 'Colour (R, G, B)' : plane.channel, z: plane.z, z_is_index: Boolean(plane.z_is_index),
		z_label: zLabel(plane)});
	return [...composites.map(index => entry(planes[index], true)), ...planes.map(plane => entry(plane, false))];
}

// The channels of `views`, which get their "channel_index" and "in_channel":
// what Pvue's view_entries and entry_in_channel answer for positions in µm.
function serverChannels(views) {
	const names = [...new Set(views.map(view => view.channel))];
	const channels = names.map(name => ({label: name || 'Default', views: views.map((view, index) => index)
		.filter(index => views[index].channel === name).sort((a, b) => views[a].z - views[b].z)}));
	views.forEach((view, index) => {
		view.channel_index = names.indexOf(view.channel);
		view.in_channel = channels.map((channel, at) => at === view.channel_index ? index : channel.views.reduce(
			(best, other) => Math.abs(views[other].z - view.z) < Math.abs(views[best].z - view.z) ? other : best));
	});
	return channels;
}

// The /api/open answer for `planes`.
function openAnswer(planes, composites = []) {
	const views = serverViews(planes, composites);
	return {generation: 9, open_ms: 1, planes, properties: [], channels: serverChannels(views), views,
		preferred_view: composites.length ? `display:${composites[0]}` : String(planes[0].index)};
}

// The server's settings_json(): the texts are the Pvue vectors' (the C++ test
// pins each to settings.cpp), the bounds settings.h's.
function settingsJson() {
	const lines = fs.readFileSync(path.join(__dirname, '..', 'Pvue', 'tests', 'vectors', 'settings.txt'), 'utf8').split(/\r?\n/);
	const texts = {};
	for (const line of lines.filter(line => line.startsWith('text '))) {
		const arrow = line.indexOf('->');
		texts[line.slice(5, arrow).trim()] = line.slice(arrow + 2).trim();
	}
	return {texts, tbf_min: 1, pbf_min: 0, cache_max_mib: 1048576, client_cache_max_mib: 768, halo_default: 20, halo_max: 50};
}

// Exercise the shipped script and its event wiring with a minimal DOM. These
// checks do not replace browser layout, painting, or native range-input checks.
async function viewer(dicom = true, {globals = {}, client = false, local = true, responses = {}, initial = ''} = {}) {
	const elements = new Map();
	function element(id) {
		if (!elements.has(id)) elements.set(id, {
			value: '0', width: 640, height: 480, clientWidth: 640, clientHeight: 480,
			listeners: {}, attributes: {}, options: [{}, {}], children: [], classes: new Set(),
			style: {props: {}, setProperty(name, value) { this.props[name] = value; }},
			getBoundingClientRect() { return {left: 0, right: 1000, width: 1000}; },
			classList: {toggle(name, on) { const set = elements.get(id).classes; if (on) set.add(name); else set.delete(name); }},
			addEventListener(name, handler) { this.listeners[name] = handler; },
			close() { this.open = false; }, showModal() { this.open = true; },
			setAttribute(name, value) { this.attributes[name] = value; },
			getContext() { return new Proxy({}, {get: () => () => {}}); },
			replaceChildren(...children) { this.children = children; }
		});
		return elements.get(id);
	}
	const config = {max_edge: 4096, root: '/images', local, initial_image: initial, tbf_mib: 32, pbf_mib: 32, client, server_pbf_mib: 0, client_tbf_mib: 256, client_pbf_mib: 256, client_cache_max_mib: 768, cache_max_mib: 1048576, render_delay_ms: 35, colour_channel: 'Colour (R, G, B)', nav: {zoom_step: 1.25, zoom_step_min: 1.05, zoom_step_max: 3,
		zoom_in_limit: 64, wheel_max_notches: 10, key_pan: 0.25}, settings: settingsJson(), threads: 4, view_halo: 20, view_halo_max: 50, synthetic: {
		codecs: [{id: 1, name: 'JPEG', lossless: false, lossy: true, dicom, tiled: true, untiled: true},
			{id: 4, name: 'JPEG XL', lossless: true, lossy: true, dicom: false, tiled: true, untiled: false},
			{id: 6, name: 'LZW', lossless: true, lossy: false, dicom: false, tiled: false, untiled: true}],
		extensions: {ptf: '.ptf', tiff: '.tif', tiff_alt: '.tiff', dicom: '.dcm'}, untiled_tile: 0,
		width: 4096, height: 4096, tile: 256, z: 4, mpp: 0.5, codec: 1, quality: 90, tile_min: 64,
		tile_max: 2048, tile_step: 16, edge_max: 1048576, untiled_edge_max: 16384, z_max: 16, mpp_min: 0.05, mpp_max: 10,
		z_step: 1, z_step_min: 0.1, z_step_max: 5, focus: 5 / 12, nucleus: 8, nucleus_min: 3, nucleus_max: 40,
		spacing: 12, spacing_min: 4, spacing_max: 200, positive: 0.3, tumour: 0.4, lymphocytes: 0.4}};
// Armed timers are kept so a test can fire them; the script holds the id.
	const timers = [];
	const fetches = [];
// Form bodies sent, as [path, fields]; a function in `responses` answers its
// path with a whole response (a failure, say).
	const posted = [];
	const context = vm.createContext({
		document: {getElementById: element, querySelector: () => ({content: 'test'}),
			addEventListener() {}, createElement: () => ({})},
		window: {devicePixelRatio: 1, addEventListener() {}},
		ResizeObserver: class { observe() {} },
		fetch: async (url, options = {}) => {
			const path = String(url).split('?')[0];
			fetches.push(String(url));
			if (options.body instanceof URLSearchParams) posted.push([path, Object.fromEntries(options.body)]);
			if (typeof responses[path] === 'function') return responses[path](String(url), options);
			return {ok: true, json: async () => path in responses ? responses[path] : config};
		},
		setTimeout: callback => timers.push(callback), clearTimeout() {}, URLSearchParams,
		performance: {now: () => 0}, ImageData: class { constructor(data, width, height) { Object.assign(this, {data, width, height}); } },
		createImageBitmap: async image => ({width: image.width, height: image.height, close() {}}),
		...globals
	});
	vm.runInContext(fs.readFileSync(path.join(__dirname, '..', 'Pvue', 'web', 'pvue_view.js'), 'utf8'), context);
	vm.runInContext(fs.readFileSync(path.join(__dirname, '..', 'Pvue', 'web', 'pvue_settings.js'), 'utf8'), context);
	vm.runInContext(fs.readFileSync(path.join(__dirname, 'viewer.js'), 'utf8'), context);
	await new Promise(setImmediate);
	const runtime = vm.runInContext('({state, selectPlane, updateControls, viewRequest, setGenerating, doOpen, refreshCache, ' +
		'matchingPlane, analyseMessage, analyseTables, updateAnalyseButton, changed, haloRequest, needsRender, pump, ' +
		'dispatchView, showCache, requestOpen, report})', context);
	const planes = [
		{index: 0, channel: 'G', z: 9, mpp: 1, x: 0, y: 0, width: 1000, height: 1000},
		{index: 1, channel: 'DAPI', z: 2, mpp: 1, x: 0, y: 0, width: 1000, height: 1000},
		{index: 2, channel: 'G', z: -3, mpp: 1, x: 0, y: 0, width: 1000, height: 1000},
		{index: 3, channel: 'G', z: 2, mpp: 1, x: 0, y: 0, width: 1000, height: 1000}
	];
	const image = openAnswer(planes);
	const views = image.views.map(view => ({...planes[view.plane], ...view, index: view.plane}));
	Object.assign(runtime.state, {image: {...image, views}, views, channels: image.channels, focus: views[2], busy: true,
		generation: 7});
	runtime.selectPlane(views[2]);
// Chooses as the user does: a channel by its name in the list, a Z by its step.
	const chooseChannel = label => {
		element('channel').value = String(runtime.state.channels.findIndex(channel => channel.label === label));
		element('channel').listeners.change();
	};
	const chooseZ = step => {
		element('z-slider').value = String(step);
		element('z-slider').listeners.input();
	};
	return {...runtime, element, context, timers, fetches, posted, chooseChannel, chooseZ};
}

function renderResponse(incomplete = false) {
	const headers = {'X-Pyra-Width': '1', 'X-Pyra-Height': '1', 'X-Pyra-Render-Ms': '1',
		'X-Pyra-Incomplete': incomplete ? '1' : '0'};
	return {ok: true, headers: {get: name => headers[name]}, arrayBuffer: async () => new Uint8Array(4).buffer};
}

function storage(items = {}) {
	return {items, getItem(key) { return key in this.items ? this.items[key] : null; },
		setItem(key, value) { this.items[key] = String(value); }, removeItem(key) { delete this.items[key]; }};
}

module.exports = {viewer, serverViews, openAnswer, settingsJson, renderResponse, storage};
