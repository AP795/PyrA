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
| View limits and defaults | `pvue_view.h` |
| Frame rules (halo, coverage, overview) | `view_frame.h/.cpp` |
| Navigation, minimap mapping, readouts | `view_nav.h/.cpp` |
| Plane list | `view_entries.h/.cpp` |
| Cache use and its panel text | `pvue_cache.h`, `cache_text.h/.cpp` |
| Recording, fit rule, replay report | `recording.h/.cpp` |
| Synthetic-slide codecs | `synthetic_codecs.h` |
| What a server agrees on | `pvue_http.h` |
| Slide report | `slide_report.h/.cpp` |
| Browser client (WebAssembly) | `wasm/pvue_client.cpp` |
| Browser page side | `web/pvue_worker.js`, `web/pvue_view.js` |

## One viewer behaviour, two viewers

ViewD and ViewW behave alike because what they share lives here once. ViewD
calls it in C++. ViewW gets it one of two ways:

- **From its server, as data:** the plane list with its labels
  (`view_entries`, `/api/open` "views"), the view limits (`pvue_view.h`), the
  navigation limits (`view_nav.h`, `/api/state` "nav"), the recording fit and
  the replay report (`recording`, `/api/recording/*`).
- **As a JS twin in `web/pvue_view.js`,** for maths that runs on every pointer
  event, with or without the client: the frame rules (`Pvue.haloRequest`,
  `coversRect`, `servesRect`, `overviewRect`), navigation (`Pvue.nav`), the
  readouts (`zoomText`, `resolutionText`, `positionText`) and the cache panel's
  text (`cacheText`, `cacheTitle`, `levelText`). Each twin is locked to its C++
  by one case file in `tests/vectors/` (`view_frame.txt`, `view_nav.txt`,
  `cache_text.txt`), which both `pyra_pvue` and `pyra_pvue_view` check: a case
  states its input and the exact result, so a change to one side fails the
  other's suite. The slide report keeps its reference sequence the same way.

Figures shown as text are rounded half up in integer arithmetic on both sides,
so the digits match whatever the language's own rounding.

Navigation (`view_nav.h`): sizes are device pixels, so 1:1 is one source pixel
per physical pixel; the centre stays on the plane; a key press or wheel notch
zooms by the zoom step (1.25 by default, 1.05 to 3, each viewer's Settings);
the view stays between 64 device pixels per source pixel and 64 times the fit.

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
one plane through `display_rgba`. Both rules scale integer samples identically:
`display_rgba` truncates `v * 255.0 / range`, `narrow_to_8bit` computes
`v * 255 / range` in integers (`test_display_rgba_equals_narrow_to_8bit`).

### Embedded ICC profiles

**Settings → Apply embedded ICC profile** converts profiled RGB slide views
and their overviews to sRGB. It defaults to off, and each viewer remembers the
setting. Changing it refreshes the current view and reuses the tile caches.
The checkbox is unchecked and disabled when the selected view has no usable
profile. Your saved choice returns when you select a profiled view.
Desktop, WebAssembly and HTTP rendering use the same bundled skcms converter.
skcms converts each profile once, into a 33³ grid of sRGB values
(`display_icc.cpp`). Grid nodes are packed towards black (spacing `u^2.2`),
where a linear-light source meets the steep sRGB toe. A process-wide cache
holds the grids of the last four profiles. Each frame is then a tetrahedral
interpolation, split into row blocks on up to eight threads; WebAssembly stays
on one thread. The result is within one 8-bit code of a direct skcms
conversion, which `display_icc_test.cpp` checks with matrix/TRC profiles of
gamma 1.0, 1.8 and 2.2 and with the fixture profile. To omit it, build with `-DPYRA_PVUE_WITH_ICC=OFF`. A browser client built
without ICC uses the HTTP renderer for requests with ICC enabled.

PyrA selects the profile for the resolution that supplied the RGB samples.
TIFF-based slides can carry profiles in image directories. DICOM uses the
profile tied to the optical path. The OpenSlide backend uses the slide profile
and preserves premultiplied coverage. The browser receives the profile in the
geometry blob. Conversion uses the profile's input sample range before RGB16
is narrowed and leaves uncovered parts of the view black.

Missing, invalid and unsupported profiles use the usual display conversion.
Grey planes, named-channel composites and individual gallery member profiles
use their existing display rules. JPEG XL levels use the existing codec output
color path. Raw API reads, analysis, stored tile delivery and writers use the
underlying samples.

## Serving the client

A server feeds the client with two routes of its own naming and the constants
of `pvue_http.h`:

- the geometry blob (`pyra_get_geometry`, or Core's `serialize_remote_geometry`);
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
  worker posts the final RGBA8 frame, placed by its request's rectangle in
  microns. The `complete` flag reports whether all required pixels were rendered.
- A request with `icc: true` asks Pvue to apply the embedded RGB profile. Both
  HTTP fallback paths send the request as `icc=1` to the render route.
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

