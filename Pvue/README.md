<!--
PyrA Project, Git ap795/PyrA
Copyright (c) 2026 Alexandre Papine
SPDX-License-Identifier: MIT
-->

# Pvue

Pvue is the display layer viewers share above PyrA's reader. A server only sends
a slide's geometry and its tiles as they are stored; Pvue, in the viewer, decides
which planes make the picture, renders them and turns them into RGBA8. The PyrA
Web Viewer (`ViewW/`, through the browser client) and the desktop viewer
(`ViewD/`, natively) both display through it.

Pvue reads pixels through the public C API only (`pyra_get_image`), so the same
code renders a slide opened from its file and the browser client's remote
("sister") slide, which holds the stored tiles a server sent. Core's internal
headers supply the composition rule (`compose_rgb_from_channels`,
`narrow_to_8bit`), header-only; Core itself knows nothing of Pvue.

| Part | Files |
|---|---|
| Display rule | `view_compose.h/.cpp`, `display_rgba.h` |
| Analysis-plane display (window, gamma, palette, superposition) | `plane_display.h/.cpp` |
| Contrast, Auto, their texts | `contrast.h/.cpp` |
| View limits and defaults | `pvue_view.h` |
| Frame rules (halo, halo retry, coverage, overview) | `view_frame.h/.cpp` |
| Navigation, minimap mapping, readouts | `view_nav.h/.cpp` |
| Plane list, its channels and the focus kept between them | `view_entries.h/.cpp` |
| Cache use and its panel text | `pvue_cache.h`, `cache_text.h/.cpp` |
| Recording, fit rule, replay report | `recording.h/.cpp` |
| Synthetic-slide codecs | `synthetic_codecs.h` |
| What a server agrees on | `pvue_http.h` |
| Slide report | `slide_report.h/.cpp` |
| Settings (texts, bounds, apply rule) | `settings.h/.cpp` |
| Browser client (WebAssembly) | `wasm/pvue_client.cpp` |
| Browser page side | `web/pvue_worker.js`, `web/pvue_view.js`, `web/pvue_settings.js` |

## One viewer behaviour, two viewers

ViewD and ViewW behave alike because what they share lives here once. ViewD
calls it in C++. ViewW gets it one of two ways:

- **From its server, as data:** the plane list, its channels and
  the entry each shows at a given focus (`view_entries`, `entry_in_channel`,
  `/api/open` "views", "channels"), the view limits (`pvue_view.h`), the
  navigation limits (`view_nav.h`, `/api/state` "nav"), the recording fit and
  the replay report (`recording`, `/api/recording/*`), the texts and limits of the
  contrast controls (`contrast.h`, `/api/state` "contrast").
- **As a JS twin in `web/pvue_view.js`,** for maths that runs on every pointer
  event, with or without the client: the frame rules (`Pvue.haloRequest`,
  `coversRect`, `servesRect`, `haloRetry`, `viewRequest`, `overviewRect`), navigation (`Pvue.nav`), the
  readouts (`zoomText`, `resolutionText`, `positionText`) and the cache panel's
  text (`cacheText`, `cacheTitle`, `levelText`), and the contrast controls
  (`contrastRules`, `recolourRequest`). Each twin is locked to its C++
  by one case file in `tests/vectors/` (`view_frame.txt`, `view_nav.txt`,
  `cache_text.txt`, `contrast.txt`), which both `pyra_pvue` and `pyra_pvue_view` check: a case
  states its input and the exact result, so a change to one side fails the
  other's suite. The slide report keeps its reference sequence the same way.

The page scripts stay plain JavaScript, served and embedded as written, and are
type-checked against `web/pvue_types.d.ts`: the shapes of views, the worker's
messages both ways, the WebAssembly exports, `settings_json()` and
`nav_limits_json()`, and the `Pvue` global, which each script's export object
must satisfy. `tsc` (`npm install -g typescript`) reads `web/jsconfig.json` (page
scripts) and `web/jsconfig.worker.json` (the worker: the DOM and worker
libraries exclude each other) and emits nothing; CTest runs both
(`pyra_pvue_typecheck`, `pyra_pvue_worker_typecheck`) where `tsc` is found.
The checker sees only the JavaScript side, so a change to a C++ producer named
in `pvue_types.d.ts` is mirrored there by hand.

Figures shown as text are rounded half up in integer arithmetic on both sides,
so the digits match whatever the language's own rounding.

Navigation (`view_nav.h`): sizes are device pixels, so 1:1 is one source pixel
per physical pixel. A key press or wheel notch zooms by the zoom step (1.25 by
default, 1.05 to 3, each viewer's Settings or the WSIA `zoom_step` cfg key), and
a wheel zooms about the mouse. The view stays between 64 device pixels per source
pixel and the fit, or 1:1 for a plane smaller than the viewport. The viewport's
edges stay on the plane; an axis along which the whole plane shows is centred
(`nav_clamp`, `nav_constrain`). The WSIA viewers (wsia, wsia_web) navigate
through the same functions, and the WSIA desktop minimap maps a point with
`minimap_box` / `minimap_metric`; WSIA compiles `view_nav.cpp`, `view_recipe.cpp` and
`plane_display.cpp`.

## The display rule

`display_recipe(planes, gallery, reference)` names the planes of the view around
the plane the viewer has chosen (`reference`):

- a named grey channel (Gray8/Gray16) is composed with the channels named R, G
  and B (ASCII, any case, the first of each) at its own focal position, when all
  three exist: `Channels`, in R, G, B order;
- any other plane is displayed on its own: `Rgb8` as stored, `Rgb16` narrowed
  from its range, `Gray` scaled from its range, `None` for other formats (shown
  by `display_rgba`, Float32 included);
- a gallery (property `gallery.members`) is `Gallery`, single planes only: its
  fields are composed per acquired field, from tile coverage the rule does not
  see yet.

`display_composites(planes, gallery)` lists the slide's distinct `Channels`
recipes in plane order, each once whichever of its planes was chosen; a
composite's reference is its R plane (`planes[0]`). Viewers list these colour
views ahead of the planes using `view_entries`. ViewW receives this catalogue at
open, so its colour entries are available with HTTP fallback and browser rendering.

`render_display(wsi, recipe, view, frame)` renders each recipe plane and composes
a `Channels` recipe through `compose_rgb_from_channels`; it is INCOMPLETE when any
plane is, and the missing tiles of all three accumulate. `render_plane` renders
one plane through `display_rgba`, plane_display's identity window: integer
samples give Core's `narrow_to_8bit` (`test_display_rgba_equals_narrow_to_8bit`).

### Analysis planes

`plane_display.h` is how every viewer shows an analysis plane: WSIA's desktop
view, wsia_web and the browser client. On plain data (a buffer and its
`pyra_image_layout`), `plane_display_rgba` maps a plane through a
`DisplayWindow` (low, high, gamma) and an optional 256-entry palette to RGBA8;
`superpose_rgba` adds grey planes, each lit in its channel colour (pure R, G and
B give the composite `compose_display` makes). The rules are inline, so a host's
own tables are built from them, not from a copy (WSIA's `priml::Lookup` is
`window_table`):

- **window** (`window_to_8bit`): `(v - low) * 255 / (high - low)`, raised to
  gamma on 0..1, truncated; non-finite samples are black. Float samples are
  windowed directly, gamma included; integer samples through `window_table`,
  whose window is at least one unit wide. `max_sample` caps integer samples.
- **palette** (`palette_colour`): the entry for value v gives the hue, v the
  brightness of its largest component; a grey palette shows grey.
- **superposition** (`channel_contribution`): `(colour * v + 127) / 255` per
  plane, summed and clamped.
- **autoscale** (`plane_stats`, `autoscale_window`): the finite minimum and
  maximum, computed once and carried with the plane.

The cases are in `tests/vectors/plane_display.txt`.

### Embedded ICC profiles

**Settings → Apply embedded ICC profile** converts profiled RGB slide views
and their overviews to sRGB. It defaults to off, and each viewer remembers the
setting. Changing it refreshes the current view and reuses the tile caches.
The checkbox is unchecked and disabled when the selected view has no usable
profile. Your saved choice returns when you select a profiled view.

The desktop viewer, the HTTP renderer and the WebAssembly client share one
conversion, within one 8-bit code of skcms. Views without a usable profile,
grey planes and channel composites display as before. To leave it out, build
with `-DPYRA_PVUE_WITH_ICC=OFF`. See [ICC display](../docs/icc-display.md) for
where profiles come from, how the conversion works and what it excludes.

## Contrast and pixel value

A `Frame` keeps the native samples of its last render and what they are (its
`content`). Two tools use them, without reading a tile again:

- **Contrast** (`contrast.h`). A `Contrast` is a low and a high end, as fractions
  of the plane's full range, and a gamma: below 1 brightens, above 1 darkens.
  `render_plane` and `render_display` take one, and `recolour_frame` gives the
  held samples another, with the pixels a fresh render would give. The default
  contrast takes the plain display path, so its output is that path's to the byte.
  - A dragged Gamma control sticks at 0.45, 1 and 2.22 (1/0.45). Keys pass these
    stops one step at a time, and each stop's own step gives its exact value.
  - A colour composite has one contrast for its three channels.
  - With an embedded ICC profile, the contrast is applied to the profile's sRGB
    output, not to the samples the profile reads.
  - `ContrastScale` says what the controls show: sample values for one plane, %
    for a composite (`ViewEntry::contrast`).
  - **Auto** (`frame_auto_contrast`) fits low and high to the samples of the
    visible part of the slide. It leaves out 0.1 % at each end, so a hot pixel or a
    dust speck does not set them, and uses one window for R, G and B, which keeps
    the colour balance.
- **Pixel value** (`frame_pixel_text`): `x 12034, y 8551 · 1874`, or `R 201 G 187
  B 214`: the native pixel at a position and its raw sample, before contrast and
  ICC. Zoomed out, the sample is the displayed resolution's, marked `≈`. The text
  is empty off the slide and while the frame misses tiles.

A viewer keeps one frame for its view and another for its overview, so that an
overview does not replace the samples being read. A frame borrows its slide's
ICC profile: drop it before closing the slide.

A viewer keeps a contrast per channel or composite while the slide is open. The
overview follows after `kContrastOverviewDelayMs` without a change. Contrast is
not recorded, and a replay runs at the default one, so its timings compare.

## Serving the client

A server feeds the client with two routes of its own naming and the constants
of `pvue_http.h`:

- the geometry blob (`pyra_get_geometry`, or Core's `serialize_remote_geometry`).
  Both carry every reader property, which ViewW's metadata panel lists. A server
  sharing slides with browsers it does not fully trust passes
  `pyra::pvue::client_property` (`view_compose.h`) as the serializer's filter.
  The blob then carries only `kClientPropertyKeys`, the properties the client
  reads, and scanner, container and study identifiers stay on the server;
- one stored tile (`pyra_read_encoded_tile`, or `read_remote_tile`), an empty
  body for a sparse tile.

Both are addressed by a slide generation and immutable
(`kImmutableCacheSeconds`); a stale generation is answered 410. Every response
carries `Cross-Origin-Opener-Policy: same-origin` and
`Cross-Origin-Embedder-Policy: require-corp`: the client's decode threads share
WebAssembly memory, which a browser allows only on a cross-origin isolated page
in a secure context. The optional server render route can use the same Pvue
recipe for a single plane or a composite selected with `display=true`. When
available, the worker can decode a lossless HTJ2K frame of the server render.

A server sends stored tiles through its compressed cache (TBF), which keeps the
reader's default: a tile read from the file stays in a slot, so a tile asked
again (another browser, or one whose own cache evicted it) is copied from there.
Missing coarse levels are built through it at open, and a gallery member must
fit it. The server's decoded-tile cache (PBF) defaults to
`kServerDecodedCacheMiB`, 0, for native slides. Server fallback decodes afresh
with this setting.

## The page side

Load `pvue_view.js` (a classic script defining `globalThis.Pvue`), then:

```js
const client = new Pvue.PvueClient({
	workerUrl: 'pvue_worker.js', clientUrl: 'pvue_client.js',
	urls: {geometry: '/api/geometry?generation={generation}',
		tile: '/api/raw-tile?generation={generation}&level={level}&tile={tile}',
		render: '/api/render'},
	headers: {'X-Pyra-Session': token}, tbfMiB: 256, pbfMiB: 256, topology: 0,
	threads: navigator.hardwareConcurrency,
	onOpened: composites => {}, onFrame: message => {}, onError: message => {}});
client.open(generation);
client.send({epoch, generation, plane, display: true, x, y, width, height, mpp});
```

- `tbfMiB` and `pbfMiB` are the client's compressed and decoded cache budgets
  (`pbfMiB` 0: none; each at most `kClientCacheMaxMiB`), `topology` its cache
  layout (0 arena, 1 per level); they apply at the next `open`.
  `clear(caches)` empties the open slide's caches (1 compressed, 2 decoded;
  `pvue_client_clear`, `pyra_clear_cache`) and answers through `onCache`, or
  `onClearFailed(reason)`.
- URL templates take `{generation}`, `{level}` and `{tile}`; `render` gets the
  query appended. The worker sends `headers` with every request; cookies go with
  them as usual for same-origin requests.
- `onOpened` receives the slide's distinct colour composites,
  `[{reference, planes: [r, g, b]}]`.
- A request with `display: true` renders the display view around `plane`. The
  worker posts the final frame, placed by its request's rectangle in microns.
  The `complete` flag reports whether all required pixels were rendered.
- A frame comes as `message.bitmap`, an `ImageBitmap` ready to draw. The worker
  uploads the frame to a WebGL2 texture straight from the WebAssembly memory (no
  copy, shared memory included), draws it texel for texel and transfers it.
  Without WebGL2 in workers, above the texture size limit, after a lost context,
  or with the option `frameBitmaps: false`, it comes as RGBA8 `message.pixels`
  (`width` x `height`), and the page makes the image. A frame the client drops
  (older than the one shown, or of a closed slide) has its bitmap closed.
- A request with `icc: true` asks Pvue to apply the embedded RGB profile. Both
  HTTP fallback paths send the request as `icc=1` to the render route.
- A request's `contrast` (`{low, high, gamma}`, the default when absent) is
  applied by whichever side renders it. `Pvue.recolourRequest(frame, view, halo)`
  gives the request for a view that differs from the shown frame by its contrast
  only: with its `recolour: true`, the side holding that very view colours it
  again without a tile.
- `autoContrast(view)` and `pixelText(view, x, y)` ask the samples of the view the
  browser rendered last; they resolve to null and to '' when it holds none of that
  plane. A frame the server rendered is asked of the server instead.
- Requests travel in lanes (`send(request, 'render', 'overview')` for a minimap):
  a newer request supersedes an older one of its lane between passes, and passes
  of different lanes never overlap. A new slide open cancels the prior slide's
  fetches and runs reader replacement in the same queue as tile insertion.
- `cacheUsage()` asks for the client's cache usage; `onCache` receives
  `{compressed, decoded}`, each `{bytes, cap}` (allocated tile storage and its
  budget), absent before a slide is open.
- `start()` starts the worker and its module before any slide (`open` does it
  too). `started` turns true (`onStarted`) once the module and its decode threads
  run; otherwise `startFailed` holds the reason (`onStartFailed`): not
  cross-origin isolated, no WebAssembly SIMD, or threads that did not start within
  20 s (the Claude app's browser pane starts none). Only a started client
  renders.
- `usable(request)` says whether the browser renders it, `decodes(request)`
  whether it can decode the server's frame of the requested view. A failure is
  remembered per plane or per composite (`viewKey`).
- `Pvue.haloRequest(view, halo, maxEdge)`, `Pvue.servesView` and
  `Pvue.needsRender` are the frame rules: a view plus its halo band, reused until
  half the halo is used up.
- `Pvue.haloRetry(frame, view)` and `Pvue.viewRequest(view, halo, maxEdge,
  failure)` (C++ `halo_retry`, `view_request`, `HaloFailure`) are the rule for an
  incomplete halo frame. A halo frame holds about twice the tiles of its view,
  so a tile cache too small for it may still hold the view alone. A viewer
  retries an incomplete frame that was larger than its view as the view alone,
  once, and remembers the mpp and halo at which it failed: later views there are
  requested without a halo, and another zoom or halo setting tries the halo
  again. A frame of the view's own size failed for another reason and is not
  retried. ViewD, ViewW and WSIA Web use it; WSIA Web also forgets the failure
  when its browser caches are reopened.
- `Pvue.backdropRects(bounds, imageWidth, imageHeight, view)` and
  `Pvue.placedRect(frame, view)` (C++ `backdrop_rects`, `placed_rect`) say where
  a viewer draws: the low-resolution image of `bounds` under the frame, only its
  part inside the view, so the area no frame covers yet (a pan's new edge, a zoom
  out) shows the coarse image rather than the background; and the frame at its
  own rectangle. ViewD, ViewW and WSIA's web viewer (whose backdrop is its
  minimap image) draw by them.

## Settings

Every viewer's Settings dialog follows one model, `settings.h`:

- **Texts.** `settings_text(SettingsText)` holds every hint and label once:
  the cache hint, TBF/PBF, cache type, resets, report, ICC, OpenSlide, no slide,
  zoom step, halo, Cancel/Apply. ViewD's Qt dialog calls it. A server sends the
  texts to its page with the bounds as `settings_json()`. ViewW's `/api/state`
  has `settings`, and WSIA's web viewer has `SETTINGS`. No JS copy of a text
  exists.
- **Bounds.** TBF at least `kCacheTbfMinMiB` (1), PBF at least
  `kCachePbfMinMiB` (0), at most `kCacheMaxMiB` for a reader or
  `kClientCacheMaxMiB` for the browser client (`cache_size_valid`).
- **Halo clamp.** `view_halo_setting` turns a halo percent into a setting: it
  rounds into 0..`kViewHaloMaxPercent`, and anything that is not a number gives
  the default.
- **Apply rule.** `settings_apply(before, after, reset_compressed,
  reset_decoded, slide_open)` decides, per reader:
  - with no open slide, nothing happens now;
  - a new size or type reopens the slide, with every cache empty;
  - otherwise the checked caches are reset in place.

`Pvue.settingsRules(settings_json)` (`pvue_view.js`) is the JS twin. The
vectors in `tests/vectors/settings.txt` pin both sides and every text key.

`web/pvue_settings.js` is the browser dialog:

- `Pvue.settingsDialogHtml(settings, layout)` builds the
  `<dialog id="settings-dialog">` content from a layout. The layout lists the
  cache columns (ViewW: Server and Browser; WSIA's web viewer: Browser only,
  since its server slide is shared by every user) and the fields (checkbox,
  number, select).
- `Pvue.readSettings` reads the values back, and `Pvue.fillCacheColumn` fills
  one column.

ViewD and WSIA desktop share the Qt cache and zoom fields in
`ViewD/settings_widgets.h`. WSIA's caches are a process-wide override of its
configuration, because its display and its in-process analyses share one session
per slide. A new size reaches the open slide at once and a new type at its next
open. Its halo sizes the buffer rendered around a minimap glide.

The element ids are the ones ViewW has always used (`settings-server-tbf`,
`settings-zoom-step`, ...). The component stores nothing: each viewer keeps its
own settings.

## The slide report

`slide_report.h` (`pyra::pvue::SlideReport`) keeps what a viewer reports when
a slide closes; `Pvue.SlideReport` in `pvue_view.js` is its JS twin for the
page, with the same methods and text. A shared event sequence is checked
against one expected text in both test suites (`pyra_pvue`, `pyra_pvue_view`),
so the two cannot drift apart. ViewD uses the C++ class, ViewW's page the JS one;
the browser client is optional and lives in a worker, so the page keeps its own.

- `opened(path, t, caches)` starts the report: times are milliseconds on the
  caller's monotonic clock, and `caches` names the viewer's caches, one report
  row each, in order (ViewD: its context's TBF and PBF; ViewW: the server's and
  the browser's). `add_cache(name)` appends one later (a client that starts after
  the open).
- `action(covered, t)`: a user action. Covered (the displayed complete frame
  covers its view): served from the shown image. Otherwise a wait starts, unless
  one runs. `shown(covers_current, t)`: a frame was displayed; one complete and
  covering the current view ends the wait. One wait is one sample; actions before
  the slide's first display belong to the open and are not counted.
- `cache(index, {used_bytes, cap_bytes, hits, misses, hits_known})`: a reading;
  the peak is the largest `used_bytes` seen, the hit ratio
  `hits / (hits + misses)`, rounded down. `cache_reset(index)` carries the
  counts so far when a cache is reset and its counters restart.
- `text(t)`:

```
Slide report: slides/a.svs (open 3 min 12 s)
Open → first display: 412 ms
Display after a user action: 8 actions, 3 served from the shown image
  4 waits: mean 196 ms, median 163 ms, p95 396 ms, max 396 ms, 1 unfinished
  Cache        Hits                  Peak
  Server TBF   94.0% (5,020 / 315)   61.2 / 256.0 MiB (23.9%)
  Server PBF   off                   off
```

  A cache with a zero budget is "off", one whose backend counts no lookups
  (OpenSlide) "n/a", one never read "-". The p95 is the nearest-rank value.

## Building the client

The client is a separate Emscripten build of this tree (Windows paths shown;
any host with emsdk works):

```powershell
. C:\c\emsdk\emsdk_env.ps1
emcmake cmake -G Ninja -S Deps -B ../out/Pyra/build/wasm-deps -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=../out/Pyra/build/wasm-deps/install
cmake --build ../out/Pyra/build/wasm-deps
cmake --install ../out/Pyra/build/wasm-deps
emcmake cmake -G Ninja -S . -B ../out/Pyra/build/wasm -DCMAKE_BUILD_TYPE=Release -DPYRA_LINUX_SDK=../out/Pyra/build/wasm-deps/install -DPYR_WITH_OPENJPH=ON -DPYR_WITH_JXL=ON -DPYR_WITH_DCMTK=OFF -DPYR_WITH_CZI=OFF -DPYRA_WITH_OPENSLIDE=OFF -DPYRA_BUILD_BRIDGE=OFF -DPYRA_BUILD_WEB_TEST=OFF -DPYRA_BUILD_GUI_TEST=OFF -DBUILD_TESTING=OFF -DPYRA_ENABLE_IPO=OFF -DPYRA_ENABLE_AVX2=OFF
cmake --build ../out/Pyra/build/wasm --target pvue_client
```

It was developed with emsdk 4.0.20. The codec SDK includes the bundled libjxl
0.11.0 (`Deps/libjxl`), so JPEG XL needs no separate step. Every object of the
client is built with threads (`-pthread`, libjxl's
`JPEGXL_ENABLE_WASM_THREADS`), as WebAssembly shared memory requires; libjxl
itself runs single-threaded per tile, the client's pool decoding tiles in
parallel. For a client without JPEG XL, pass `-DPYRA_DEPENDENCY_JXL=OFF` to the
SDK and `-DPYR_WITH_JXL=OFF` to the client; its JPEG XL planes are then
rendered by the server.

The SDK and the client are built with WebAssembly SIMD (`-msimd128`), which
Highway (libjxl), OpenJPH and the compiler's autovectorizer use. Measured
against the same client without it (median client time of the four-view pass,
3-5 runs): lossy JPEG XL 191 to 145 ms; lossless JPEG XL 187 to 180 ms, JPEG
2000 508 to 494 ms, and JPEG XR, JPEG, HTJ2K and NDPI within run-to-run noise;
the client grew from 3.06 to 3.18 MB. A browser without wasm SIMD
(Chrome < 91, Firefox < 89, Safari < 16.4) cannot compile the module and gets
server rendering, like a page that is not cross-origin isolated.

The build writes `pvue_client.js` and `pvue_client.wasm` to `<wasm build>/Pvue/wasm`,
with the libjxl notices in `third-party/`. Each `.js` loads only its own `.wasm`,
so copy them together. Rebuild them after changing what the client contains:
- the geometry and tile formats (`Core/remote_pyramid.*`, the CZI sub-block
  descriptor, synthetic-tile encodings);
- the exports `pvue_worker.js` calls (`Pvue/wasm/CMakeLists.txt`);
- decoding, rendering or display code (`Pvue/view_compose.*`);
- the tile caches (`Core/wsi_cache.h`, `Core/wsi_buffers.cpp`).

No native build rebuilds the client. A native viewer configured with
`PYRA_WEB_CLIENT_DIR` pointing into a Ninja build of this tree warns on every
build when any source, header, library or CMake file of the client is newer than
`pvue_client.wasm`, and lists them (`ViewW/check_client.cmake`, about 0.4 s). A
client copied from elsewhere is not checked.

A geometry version mismatch makes the client refuse the slide, and the server
renders instead.
`node Pvue/wasm/pvue_client_test.cjs <wasm build>/Pvue/wasm/pvue_client.js
http://127.0.0.1:PORT SLIDE...` compares the client's renders with a running
PyrA_Web_Viewer's, and on a slide with R, G and B channels checks that the
colour composite carries each channel's own render.

