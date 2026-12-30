// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// Types of Pvue's page scripts, for `tsc --noEmit` only: nothing here is served
// or run. The scripts stay plain JavaScript and check themselves against these
// shapes through `// @ts-check` and JSDoc (see jsconfig.json). Each shape names
// the C++ that produces it; the checker sees only the JavaScript side, so a
// change there is mirrored here by hand.

// A rectangle in microns at `mpp` microns per pixel (view_frame.h ViewRect).
interface PvueRect {
	x: number;
	y: number;
	width: number;
	height: number;
	mpp: number;
}

// A view request: which slide and plane, the rectangle, and how it renders.
// `display` asks for the display view around `plane` (a channel composite where
// the slide has one); `halo` is the percent it was haloed with (haloRequest).
interface PvueView extends PvueRect {
	epoch?: number;
	generation: number;
	plane: number;
	display?: boolean;
	icc?: boolean;
	// Absent: the default contrast.
	contrast?: PvueContrast;
	// Only the contrast differs from the frame shown (Pvue.recolourRequest): the
	// renderer that holds that frame colours it again.
	recolour?: boolean;
	halo?: number;
	// Set by PvueClient.send.
	id?: number;
	lane?: PvueLane;
	started?: number;
}

type PvueLane = 'view' | 'overview';

// A failed haloed render (view_frame.h HaloFailure).
interface PvueHaloFailure {
	mpp: number;
	halo: number;
}

// A plane's extent for navigation: a rectangle at its native mpp (view_nav.h NavPlane).
type PvueNavPlane = PvueRect;

// A navigation view, (x, y) its centre in microns (view_nav.h NavView).
interface PvueNavView {
	x: number;
	y: number;
	mpp: number;
}

// view_nav.cpp nav_limits_json.
interface PvueNavLimits {
	zoom_step: number;
	zoom_step_min: number;
	zoom_step_max: number;
	zoom_in_limit: number;
	wheel_max_notches: number;
	key_pan: number;
}

// view_nav.h MinimapBox.
interface PvueMinimapBox {
	x: number;
	y: number;
	width: number;
	height: number;
	scale: number;
}

interface PvueNav {
	limits: PvueNavLimits;
	zoomStep(step: number): number;
	fitMpp(plane: PvueNavPlane, width: number, height: number): number;
	finestMpp(plane: PvueNavPlane): number;
	coarsestMpp(plane: PvueNavPlane, width: number, height: number): number;
	clamp(view: PvueNavView, plane: PvueNavPlane, width: number, height: number): PvueNavView;
	constrain(view: PvueNavView, plane: PvueNavPlane, width: number, height: number): PvueNavView;
	wheelFactor(step: number, notches: number): number;
	fit(plane: PvueNavPlane, width: number, height: number): PvueNavView;
	native(view: PvueNavView, plane: PvueNavPlane, width: number, height: number): PvueNavView;
	zoom(view: PvueNavView, plane: PvueNavPlane, width: number, height: number, factor: number, dx: number,
		dy: number): PvueNavView;
	pan(view: PvueNavView, plane: PvueNavPlane, width: number, height: number, dx: number, dy: number): PvueNavView;
	keyPan: number;
	minimapBox(planeWidth: number, planeHeight: number, width: number, height: number): PvueMinimapBox | null;
	minimapMetric(box: PvueMinimapBox, plane: PvueNavPlane, px: number, py: number): {x: number; y: number};
}

// settings.cpp settings_json.
interface PvueSettingsLimits {
	texts: Record<string, string>;
	tbf_min: number;
	pbf_min: number;
	cache_max_mib: number;
	client_cache_max_mib: number;
	halo_default: number;
	halo_max: number;
}

// A cache column's choice (settings.h CacheChoice).
interface PvueCacheChoice {
	tbf: number;
	pbf: number;
	type: number;
}

// settings.h SettingsApply.
interface PvueSettingsApply {
	reopen: boolean;
	resetCompressed: boolean;
	resetDecoded: boolean;
}

interface PvueSettingsRules {
	limits: PvueSettingsLimits;
	viewHalo(percent: unknown): number;
	cacheSizeValid(field: 'tbf' | 'pbf', mib: number, maxMiB: number): boolean;
	// The resets are truth values: ViewW passes its PYRA_CACHE_* bits.
	apply(before: PvueCacheChoice, after: PvueCacheChoice, resetCompressed: boolean | number,
		resetDecoded: boolean | number, slideOpen: boolean): PvueSettingsApply;
}

// contrast.h Contrast: low and high are fractions of the full range.
interface PvueContrast {
	low: number;
	high: number;
	gamma: number;
}

// contrast.h ContrastScale: how a view's Low and High controls read.
interface PvueContrastScale {
	steps: number;
	percent: boolean;
}

// contrast.cpp contrast_json.
interface PvueContrastLimits {
	texts: Record<string, string>;
	gamma_steps: number;
	gamma_scale: number;
	gamma_stops: number[];
	gamma_stick_steps: number;
	overview_delay_ms: number;
}

interface PvueContrastRules {
	limits: PvueContrastLimits;
	neutral(): PvueContrast;
	step(fraction: number, steps: number): number;
	withLow(contrast: PvueContrast, to: number, steps: number): PvueContrast;
	withHigh(contrast: PvueContrast, to: number, steps: number): PvueContrast;
	withGamma(contrast: PvueContrast, to: number, dragged: boolean): PvueContrast;
	gammaStep(gamma: number): number;
	text(at: number, scale: PvueContrastScale): string;
	gammaText(gamma: number): string;
}

// pvue_settings.js dialog layout.
interface PvueSettingsField {
	id: string;
	kind: 'checkbox' | 'number' | 'select';
	label: string;
	hint?: string;
	step?: number;
	options?: {value: string; label: string}[];
	hidden?: boolean;
}

interface PvueSettingsLayout {
	columns?: {key: string; title: string}[];
	hints?: string[];
	fields?: PvueSettingsField[];
}

interface PvueSettingsRead {
	columns: Record<string, PvueCacheChoice & {resetTbf: boolean; resetPbf: boolean}>;
	fields: Record<string, boolean | number | string>;
}

interface PvueFillOptions {
	maxMiB?: number;
	resets?: boolean;
	disabled?: boolean;
	title?: string;
}

// An element lookup by id, as each viewer passes its own `$`.
type PvueLookup = (id: string) => any;

// A cache's row as /api/cache (ViewW web_server.cpp) and the browser client
// (pvue_client.cpp pvue_client_cache) give it; an absent figure is unknown.
interface PvueCacheRow {
	bytes?: number | null;
	cap?: number | null;
	held?: number | null;
	hits?: number | null;
	misses?: number | null;
	bypassed?: number | null;
}

// The last render's level in a per-level cache (cache_text.h LevelUse).
interface PvueLevelUse {
	level: number;
	synthetic: boolean;
	compressedTiles: number;
	decodedTiles: number;
	decodedSlots: number;
}

interface PvueCacheUsage {
	compressed?: PvueCacheRow;
	decoded?: PvueCacheRow;
	level?: PvueLevelUse | null;
}

// A channel composite (pyra::pvue::display_composites).
interface PvueComposite {
	reference: number;
	planes: number[];
}

// Page -> worker (pvue_worker.js onmessage).
type PvueWorkerTask =
	| {type: 'open'; generation: number; urls: PvueClientUrls; headers?: Record<string, string>; tbfMiB: number;
		pbfMiB: number; topology?: number; threads?: number; bitmaps?: boolean}
	| {type: 'render' | 'server'; request: PvueView}
	| {type: 'cache'}
	// Answered from the held view, by `id`.
	| {type: 'auto'; id: number; request: PvueView}
	| {type: 'pixel'; id: number; request: PvueView; x: number; y: number}
	| {type: 'clear'; caches: number};

// A rendered frame: an ImageBitmap where the worker has WebGL2, else RGBA8 pixels.
interface PvueFrameMessage {
	type: 'frame';
	generation: number;
	request: PvueView;
	width: number;
	height: number;
	bitmap?: ImageBitmap;
	pixels?: ArrayBuffer;
	complete: boolean;
	server?: boolean;
	ms: number;
	decodeMs?: number;
	tiles: number;
	bytes: number;
}

interface PvueErrorMessage {
	type: 'error';
	generation: number;
	// -1: the slide failed to open.
	plane: number;
	display?: boolean;
	lane?: PvueLane;
	request?: PvueView;
	server?: boolean;
	message: string;
	conversion?: boolean;
	bitmap?: undefined;
}

// Worker -> page (PvueClient.message).
type PvueWorkerReply =
	| {type: 'started'; icc: boolean}
	| {type: 'start-failed'; message: string}
	| {type: 'opened'; generation: number; composites: PvueComposite[]; bitmap?: undefined}
	| PvueErrorMessage
	| ({type: 'cache'; generation: number; bitmap?: undefined} & PvueCacheUsage)
	| {type: 'auto'; generation: number; id: number; contrast: PvueContrast | null; bitmap?: undefined}
	| {type: 'pixel'; generation: number; id: number; text: string; bitmap?: undefined}
	| {type: 'clear-failed'; generation: number; message: string; bitmap?: undefined}
	| PvueFrameMessage;

// URL templates with {generation}, {level}, {tile} placeholders.
interface PvueClientUrls {
	geometry: string;
	tile: string;
	render: string;
}

interface PvueClientOptions {
	workerUrl: string;
	clientUrl: string;
	urls: PvueClientUrls;
	headers?: Record<string, string>;
	tbfMiB: number;
	pbfMiB: number;
	topology?: number;
	threads?: number;
	frameBitmaps?: boolean;
	onOpened?: (composites: PvueComposite[]) => void;
	acceptsFrame?: (request: PvueView) => boolean;
	onFrame?: (message: PvueFrameMessage) => void;
	onError?: (message: PvueErrorMessage) => void;
	onCache?: (usage: PvueCacheUsage) => void;
	onClearFailed?: (reason: string) => void;
	onStarted?: () => void;
	onStartFailed?: (reason: string) => void;
}

// slide_report.h's samples.
interface PvueCacheSample {
	usedBytes: number;
	capBytes: number;
	hits: number;
	misses: number;
	hitsKnown?: boolean;
}

// The global the page scripts define: pvue_view.js, extended by pvue_settings.js.
interface PvueApi {
	rasterScale(width: number, height: number, maxEdge: number): number;
	rasterClip(frame: Pick<PvueRect, 'x' | 'y' | 'mpp'>, width: number, height: number,
		bounds: Omit<PvueRect, 'mpp'>): {x0: number; y0: number; x1: number; y1: number} | null;
	// Any rectangle: ViewW passes its requests, wsia_web bare rectangles.
	haloRequest<V extends PvueRect>(view: V, halo: number, maxEdge: number): V & {halo: number};
	coversRect(frame: PvueRect, view: PvueRect): boolean;
	servesRect(frame: PvueRect, view: PvueRect): boolean;
	haloRetry(frame: PvueRect, view: PvueRect): boolean;
	viewRequest<V extends PvueRect>(view: V, halo: number, maxEdge: number, failure: PvueHaloFailure | null):
		V & {halo: number};
	overviewRect(bounds: PvueRect | Omit<PvueRect, 'mpp'>, overviewEdge: number): PvueRect;
	backdropRects(bounds: Omit<PvueRect, 'mpp'>, imageWidth: number, imageHeight: number, view: PvueRect):
		{source: Omit<PvueRect, 'mpp'>; target: Omit<PvueRect, 'mpp'>} | null;
	placedRect(frame: PvueRect, view: PvueRect): Omit<PvueRect, 'mpp'>;
	settingsRules(limits: PvueSettingsLimits): PvueSettingsRules;
	contrastRules(limits: PvueContrastLimits): PvueContrastRules;
	sameContrast(a: PvueContrast | undefined, b: PvueContrast | undefined): boolean;
	coversView(frame: {complete?: boolean; request?: PvueView} | null | undefined, view: PvueView): boolean;
	servesView(prepared: PvueView | null | undefined, view: PvueView, halo: number): boolean;
	needsRender(frame: {complete?: boolean; request?: PvueView} | null | undefined,
		inflight: PvueView | null | undefined, view: PvueView, halo: number): boolean;
	recolourRequest(frame: {complete?: boolean; request?: PvueView} | null | undefined, view: PvueView,
		halo: number): PvueView | null;
	nav(limits: PvueNavLimits): PvueNav;
	wheelNotches(event: {deltaMode: number; deltaY: number}): number;
	zoomText(nativeMpp: number, mpp: number): string;
	resolutionText(mpp: number): string;
	positionText(x: number, y: number): string;
	cacheText(row: PvueCacheRow | null | undefined): string;
	cacheTitle(row: PvueCacheRow | null | undefined, compressed: boolean): string;
	levelText(use: PvueLevelUse): string;
	fillTemplate(template: string, values: Record<string, string | number>): string;
	viewKey(request: {display?: boolean; plane: number}): string;
	PvueClient: PvueClientClass;
	SlideReport: new () => PvueSlideReport;
	// pvue_settings.js.
	settingsDialogHtml(settings: PvueSettingsLimits, layout: PvueSettingsLayout): string;
	readSettings($: PvueLookup, layout: PvueSettingsLayout): PvueSettingsRead;
	fillCacheColumn($: PvueLookup, key: string, values: PvueCacheChoice, options?: PvueFillOptions): void;
}

interface PvueClientClass {
	new (options: PvueClientOptions): PvueClientInstance;
	available(): boolean;
}

interface PvueClientInstance {
	options: PvueClientOptions;
	worker: Worker | null;
	generation: number;
	ready: boolean;
	started: boolean;
	icc: boolean;
	startFailed: string | null;
	composites: PvueComposite[];
	start(): boolean;
	open(generation: number): boolean;
	usable(request: PvueView): boolean;
	decodes(request: PvueView): boolean;
	clear(caches: number): void;
	autoContrast(view: PvueView): Promise<PvueContrast | null>;
	pixelText(view: PvueView, x: number, y: number): Promise<string>;
	cacheUsage(): void;
	send(request: PvueView, type?: 'render' | 'server', lane?: PvueLane): void;
}

interface PvueSlideReport {
	opened(path: string, t: number, names?: string[]): void;
	isOpen(): boolean;
	close(): void;
	addCache(name: string): number;
	action(covered: boolean, t: number): void;
	shown(coversCurrent: boolean, t: number): void;
	cache(index: number, sample: PvueCacheSample): void;
	cacheReset(index: number): void;
	text(t: number): string;
}

declare var Pvue: PvueApi;

// The parts each script defines.
type PvueSettingsApi = Pick<PvueApi, 'settingsDialogHtml' | 'readSettings' | 'fillCacheColumn'>;
type PvueViewApi = Omit<PvueApi, keyof PvueSettingsApi>;

// The Emscripten module of Pvue/wasm (pvue_client.cpp; exports listed in
// wasm/CMakeLists.txt pvue_client_exports). Pointers are byte offsets.
interface PvueClientModule {
	HEAPU8: Uint8Array;
	HEAPU32: Uint32Array;
	HEAPF64: Float64Array;
	UTF8ToString(pointer: number): string;
	_malloc(size: number): number;
	_free(pointer: number): void;
	_pvue_client_open(geometry: number, size: number, tbfMiB: number, pbfMiB: number, topology: number,
		threads: number | undefined): number;
	_pvue_client_close(): void;
	_pvue_client_composite_count(): number;
	_pvue_client_composite_planes(): number;
	_pvue_client_put(level: number, tile: number, data: number, size: number): number;
	_pvue_client_take_missing(capacity: number): number;
	_pvue_client_missing(): number;
	_pvue_client_render(plane: number, x: number, y: number, width: number, height: number, mpp: number,
		icc: number): number;
	_pvue_client_render_display(reference: number, x: number, y: number, width: number, height: number, mpp: number,
		icc: number): number;
	_pvue_client_target?(overview: number, low: number, high: number, gamma: number): void;
	_pvue_client_recolour?(): number;
	_pvue_client_auto?(x: number, y: number, width: number, height: number, mpp: number): number;
	_pvue_client_pixel_text?(x: number, y: number): number;
	_pvue_client_icc_supported?(): number;
	_pvue_client_decode(data: number, size: number): number;
	_pvue_client_pixels(): number;
	_pvue_client_width(): number;
	_pvue_client_height(): number;
	_pvue_client_error(): number;
	_pvue_client_cache?(): number;
	_pvue_client_clear?(caches: number): number;
}

// pvue_client.js, loaded by importScripts in the worker.
declare function createPvueClient(options: {mainScriptUrlOrBlob: string}): Promise<PvueClientModule>;
