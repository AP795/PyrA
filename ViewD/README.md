<!--
PyrA Project, Git ap795/PyrA
Copyright (c) 2026 Alexandre Papine
SPDX-License-Identifier: MIT
-->

# Test viewer and render evaluator

The optional `PyrA_Desktop_Viewer` application opens slides through PyrA's public C
reader interface. All GUI/evaluator sources live here; the library has no Qt
dependency. The viewer supports mouse dragging, wheel zoom, Fit, 1:1, and
selection of a channel and a focal position. The channel list on the toolbar
appears when the slide has more than one channel. A vertical slider immediately
right of the minimap selects the current channel's available Z positions and
displays Z in micrometres; it is hidden for single-Z channels. Changing either
preserves the view position and zoom. Another channel opens at the focus last
chosen, or at its nearest position when it lacks that one.
ZYP stacks expose every stored focal plane and initially select the central
one. Their uncalibrated positions are labelled as plane numbers, without µm.
The viewer renders through Pvue (`../Pvue/`), the display path ViewW shares, so
both viewers show the same pixels, and it navigates, lists planes, reports
caches and checks recordings by Pvue's rules, so they behave alike (see
[Pvue/README.md](../Pvue/README.md#one-viewer-behaviour-two-viewers)).
Navigation counts device pixels: 1:1 shows one source pixel per physical pixel
at any display scaling. The view's edges stay on the slide, zooming out stops at
the fit, and the wheel zooms about the mouse. **+**, **−** and a wheel
notch zoom by the zoom step (Settings, 1.25 by default; `zoom-step` in the
status file). Where no frame covers the view yet, the minimap's overview is
drawn under it, and past 1:1 the pixels are shown unsmoothed. The status bar
shows the position under the pointer in µm, the zoom against 1:1 and the
resolution. A slide with channels named R, G and B
lists **Colour (R, G, B)** first among its channels (Pvue's
`display_composites`), selected on open; the Z slider steps through them, and
every channel stays listed for single-channel inspection.
**Settings** (the gear, ⚙︎, on the toolbar; its texts, bounds and apply rule
are Pvue's `settings.h`, as in the web viewer) holds what the web viewer's
Settings holds for its server: the TBF and PBF sizes in MiB, the cache type
(Arena: one pool per cache for the whole slide; Per level: one pool per level,
sized to its tiles), a reset per cache, and **Show a slide report when a slide
is closed**. A new size or type reopens the open slide, keeping its plane and
view, with every cache empty; otherwise the checked caches are emptied in place
(`pyra_clear_cache`) and their hit counts restart. Without an open slide the
settings apply to the next one. OpenSlide keeps its own cache: only its PBF
size applies, and nothing resets. The status file keeps `tbf-mib`, `pbf-mib`,
`cache-type` (`arena` or `level`) and `slide-report`; startup opens the last
image with them. A decoded pool's first allocation is 16 MiB
(`pyr::kDecodedInitBytes`), then it grows by half its slots up to the PBF size.
Whenever a slide closes
(another one opens, or the viewer exits), its report (Pvue's `SlideReport`)
is written to the session log and the Inspector; with the option on it is also
shown in a dialog, modal at exit. It gives the time from the open to the first
display, the waits for the display after a user action (a pan, zoom, Fit, 1:1,
plane, Z, halo or window change whose view the shown image does not cover;
the wait ends when the viewport paints a complete frame covering the current
view) with their mean, median, p95 and maximum, and for the TBF and PBF the hit
ratio and the peak occupation, read after every render. Replayed requests are
not user actions; their renders count in the cache figures.
Replay reports include the rendered width and height, or their ranges when
the recorded calls produce different raster sizes.
The inspector displays the slide's metadata, and above it the slide's label, or
its macro image when it has no label. The pane is hidden when the slide has
neither.

**Contrast**, in the inspector, has Low, High and Gamma sliders, **Auto** (fits
Low and High to the visible area) and **Reset**. Dragged, Gamma sticks at 0.45, 1
and 2.22; the arrow keys step past them. A change recolours the image shown
without reading the slide again. Each channel, or colour entry, keeps its own
contrast while the slide is open, and the minimap follows shortly after the
slider rests. Recordings do not hold the contrast; a replay runs at the default.
Beside the position, the status bar shows the native pixel under the pointer and
its raw sample, before contrast and ICC; `≈` marks a value read at a reduced
resolution.
These are Pvue's rules and texts
([Pvue/README.md](../Pvue/README.md#contrast-and-pixel-value)), shared with the
web viewer.

Dropping one slide file on the window opens it with the last used reader, whenever
Open WSI is available. A gallery is dropped as its `.glr` file.
The **Open WSI** menu offers **PyrA native** and **OpenSlide**. Its main button
and Ctrl+O reuse the last successfully selected reader. OpenSlide is disabled
unless the library was built with `PYRA_WITH_OPENSLIDE=ON`; see the
[Windows and Linux dependency setup](../README.md#optional-openslide-backend).
Open WSI includes the file path, reader and decoder thread count; the cache
sizes and type are in Settings. Browse selects the file. PBF 0 disables
retained decoded tiles; TBF must be at least 1 MiB. OpenSlide uses the PBF size
and decoder threads only, since it does not expose the native TBF policy or
Arena/Level selection; its threads read row bands of each view concurrently.
Successful opens retain the selected reader and threads for subsequent opens in
the same viewer session. The options initialize the C API context; changing
them means reopening the slide, which retains the recording and resets
library caches. Replay reports show the actual selected settings rather than
fixed defaults.
The open report shows thread count and cache type. Replay reports additionally
show TBF and PBF hit percentages, with hits and misses counted only during that
replay. A decoded hit bypasses TBF lookup; synthetic overview pixels and reused
assembled frames bypass tile-cache lookup. Ratios are N/A for no lookups or
OpenSlide's unavailable counters; disabled native PBF is identified explicitly.

The inspector's minimap shows a cached thumbnail of the selected plane and
the current viewport outline. Click or drag inside the thumbnail to center
the main view without changing its zoom. Presses in the surrounding letterbox
are ignored; an active drag beyond the thumbnail clamps to the slide edge.
The outline updates immediately, while image rendering uses the existing
coalesced worker path. The final release position retains fractional metric
coordinates.

Immediately below the minimap, the TBF and PBF rows give the web viewer's
Caches panel figures (Pvue's `cache_text`): the MiB in use of the budget, the
tiles held, how full, and the hit ratio since the open, with the average tile
and the lookups in the tooltip; "off" for a zero budget, "—" where the backend
does not say (OpenSlide's TBF). In the Per level cache type a third row gives the
level used by the last main-view render: the TBF tiles held there and the PBF
slots used of those allocated ("awaiting first render" before one; a synthetic
level has no tile cache). The rows refresh after open, overview, viewport
rendering and replay, from statistics collected on the render worker.
Every Open initializes fresh TBF/PBF caches, including reopening the same file.
Pyramid opening and the initial overview/view may immediately populate them;
compatible recorded positions are retained independently of cache contents.

The thumbnail is generated on the worker only when opening a slide or changing
channel/Z, with a maximum edge of 256 pixels. It has its own render cache,
and overview calls are excluded from recording and replay statistics. The
slide's ordinary tile cache is shared, so generating the overview can warm it.

Keyboard: Ctrl+O opens a slide; F fits; 1 selects native resolution; +/- zoom;
arrow keys pan; Escape stops recording or cancels a replay.

## Log files

Each viewer run creates a UTF-8 session log named
`pyra-gui-YYYYMMDD-HHMMSS-mmm-PID.log` in the configured PyrA build tree's
`logs/` directory. The local Windows preset writes to
`out/build/windows-release-local/logs/`. Log paths are independent of the
working directory. Logging starts before Qt initializes and captures stdout,
stderr (including native reader DLL diagnostics), Qt messages, WSI open results
and replay reports. Writes are flushed immediately, and the log can be read
while the viewer is running.

The Windows viewer uses the GUI subsystem, so F5 opens the viewer without a
terminal window. No debugger redirection arguments are needed. An unavailable
log directory produces a startup error dialog instead of silently losing logs.

## Ubuntu 24.04 / WSL setup

Install the development packages inside your Linux distribution:

```sh
sudo apt update
sudo apt install build-essential cmake ninja-build qt6-base-dev qt6-wayland
```

From the PyrA root, build the bundled codec SDK and point CMake at it.

```sh
bash Deps/build.sh
cmake -S . -B out/build/linux-desktop -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DPYRA_BUILD_GUI_TEST=ON \
  -DPYRA_LINUX_SDK="$PWD/out/build/linux-deps/install" \
  -DPYR_WITH_OPENJPH=ON -DPYR_WITH_DCMTK=ON
cmake --build out/build/linux-desktop --parallel 2
ctest --test-dir out/build/linux-desktop --output-on-failure
out/build/linux-desktop/ViewD/PyrA_Desktop_Viewer
```

An optional first argument opens an image immediately. Only the loaders enabled
in the PyrA build are available.

## TIFF images and IPX file-sets

Ordinary TIFF images open as a gallery. Put them in a directory, then run
`pyra_make_gallery <directory> [--mpp X]`, or use **Make gallery…** in either
viewer: in the Qt viewer under **Open WSI**'s menu (choose the folder; when no
image states its pixel size it asks for one, then offers to open the gallery),
in the browser viewer in **Open image**. Then open the `.glr` manifest it wrote. A legacy
IPX file-set (`.ipx` with `.imd` records) becomes a gallery the same way.

## Synthetic z-stacks

**Generate…** in either viewer writes a synthetic bright-field IHC z-stack and
opens it. You set the image size, tile size, pixel size, compression (JPEG,
JPEG 2000, HTJ2K, JPEG XL, JPEG XR; only those this build can encode) and
quality or lossless. Tile size 0 ("None (single image)"; stepping down from
the smallest tile reaches it) writes a plain untiled `.tif` instead: one focal
plane (Z levels fixed at 1), at most 16384 pixels per edge, compressed with
LZW (lossless) or JPEG. It is not opened afterwards; make a gallery of its
folder to view it in PyrA. Under **Focus** you set the number of Z levels, the plane step and
where in the stack the tissue is sharp; it blurs increasingly away from there.
Under **Tissue** you set the tumour nucleus diameter and spacing, and as
percentages the positive tumour nuclei, the tumour area and the lymphocyte
share of stromal nuclei. See `pyra_make_synthetic` in
[docs/c-api.md](../docs/c-api.md).
- **Qt viewer:** writes to the path you give (asking before replacing a file), defaulting to
  `synthetic_cells.ptf` in the image directory, as **PTF** or, in a build with
  DCMTK, **DICOM (.dcm)** (not for an untiled image). The progress bar in the
  status bar tracks the write. Both viewers offer the same codecs per format
  (Pvue's `synthetic_codecs.h`).
- **Browser viewer:** writes into the folder the **Open image** dialog last
  showed. It refuses an existing name and shows tile progress in the dialog,
  where **Cancel** stops the write.
- **Command line:** `pyra_make_synthetic out.ptf [--size WxH] [--tile N] [--z N]
  [--mpp X] [--codec jpeg|jp2k|htj2k|jxl|jxr|lzw] [--quality 1..100|lossless]
  [--z-step UM] [--focus 0..1] [--nucleus UM] [--spacing UM] [--positive 0..1]
  [--tumour 0..1] [--lymphocytes 0..1]` does the same; fractions are 0..1 here.
  `--tile 0 --z 1 --codec lzw|jpeg` writes the untiled TIFF (name it `.tif`).

## Configuration and saved status

Normal startup reads these UTF-8 INI files in order:

1. `~/.config/pyra_gui_test/pyra_gui_test.cfg`
2. `~/.config/pyra_gui_test/pyra_gui_test.sts`

The directory follows Qt's user configuration location, so `XDG_CONFIG_HOME`
overrides `~/.config` when set. File locations do not depend on the current
working directory. A missing config is created with:

```ini
[General]
image-path=/path/to/Pyra/tst_in
```

The generated path comes from `PYRA_VIEWER_IMAGE_DIRECTORY`, which defaults to
the source checkout's `tst_in/`, independent of the working directory. The
previous generated value `~/images` also selects this default. Other `image-path` values override the
Open dialog's initial directory. `~` and `~/...` expand to
the user's home directory. An ordinary relative config path is resolved against
the config directory. Existing user config, including unknown keys/comments,
is left unchanged. INI comments start with `;`.

After a successful image open, normal exit atomically saves its absolute path
and the current recording in the existing status file:

```ini
[General]
last-image=/home/user/images/sample.ndpi
```

The next startup restores this image automatically, with the recorded
requests. Rectangles, MPP, channel/Z, order and duplicates are preserved.
Recording does not resume automatically. The status file stores the recording
as a versioned JSON byte array in the `recording` key, with the slide it was
recorded on and that slide's planes (version 2; a version 1 entry is reported
and dropped).

A recording belongs to no file. It **fits** a slide that is compatible with
the recorded sequence: every recorded request's plane (channel, Z, colour
composite, Z given as an index or in µm) exists on that slide, and the part of
the request's rectangle that lay on the recorded slide's plane lies inside the
new plane, give or take one output pixel at the request's MPP. The part of a
view beyond the recorded slide (halo, fit margins) is ignored: it showed nothing
there either. So a slide cropped slightly differently, or a larger one, fits
when the recorded views stay on it; pixel format and native MPP are not
compared. On
every open (startup, Open WSI, a reopen from Settings) the recording is checked
against the new slide: if it fits, Replay is enabled; if not, the report names
the first mismatch, Replay stays disabled, and the recording is kept for a
later slide that fits and for the next exit. Only **Record** replaces it. A
malformed recording is reported and skipped while the image remains usable.

An explicit command-line image takes precedence and receives the saved
recording on the same terms. Normal exit cancels replay, discards undispatched navigation,
and waits for queued open/render/record operations before saving the authoritative
worker state. Closing during an active recording saves it without requiring Stop.
A failed startup with no open image retains the previous saved session. Missing saved images produce an error in
the viewer while leaving Open available. Malformed config/status is reported
in the viewer and session log; exit-time status write failures are reported in
the session log with the affected path.

Missing status starts with an empty viewer. Relative paths in hand-edited
status are resolved against the already-loaded `image-path`; generated status
always uses absolute paths. Normal exit includes closing the window; forced
process termination cannot save status.

`--smoke-test` bypasses user config and status entirely, so generated fixture
paths cannot replace the remembered image. Settings tests use temporary
directories to check defaults, load order, home/relative paths, command-line
priority, Unicode filenames, config preservation, malformed files, and failed
writes.

From Windows PowerShell, enter your WSL distribution with:

```powershell
wsl -d <distribution> --cd '~'
```

Run the executable as the regular Linux user so it uses the WSLg desktop
session. Open slides through Linux paths; if the distribution restricts its
`/mnt/c` mount, copy them into its own filesystem first.

## Record / Stop / Replay

1. Choose a reader in **Open WSI**, open a slide and press **Record**. This clears the previous workload and
   requests a frame of the current view.
2. Navigate or change channel/Z. Every actual PyrA render invocation is recorded,
   including repeated identical requests. A request retains metric `x, y, w, h`
   in microns, sampling MPP, and channel/Z. Output dimensions are derived from
   the rectangle and MPP by the C interface.
   Preview painting and coalesced navigation events do not invoke the renderer.
3. Press **Stop**. Its position in the serialized worker queue defines the
   recording boundary. Already running/queued calls precede Stop; undispatched
   navigation requests are discarded.
4. Press **Replay**. Requests execute sequentially, without coalescing, sleeping,
   changing their rectangles, or substituting the current window size. The GUI
   remains responsive. Stop cancels between calls, after any running call ends.
5. Choose the other reader in **Open WSI** and reopen the **same file**, or open
   another file the recorded views fit (a copy, a conversion). The recording is
   kept on every open and replays on any slide it fits. Press
   **Replay** again. Both reports remain in the inspector and identify the slide
   recorded on, their backend/version and separate opening time. A failed open
   leaves the current slide and workload usable.

The report includes recorded/attempted counts, failures, incomplete frames,
total render time, mean, median, nearest-rank p95, minimum/maximum, and render
throughput. All attempts contribute to timing statistics; failures/incomplete
frames are reported separately. Wall time is shown separately.
Replay completion reveals the inspector and scrolls to the new report, including
when the inspector was hidden or the report pane was collapsed. Earlier replay
reports remain available. The animated busy indicator is hidden during replay;
the status bar and Stop action still show that replay is active.

Render time measures Pvue's `render_display`: the synchronous `pyra_get_image`
call (tile loading, decoding, caching, resampling, copying pixels to the
caller's buffer) and Pvue's conversion to RGBA8. A colour view is three
`pyra_get_image` calls (R, G, B) and their composition. It excludes the Qt image
copy, painting, interaction delays, the layout query, and slide opening;
reports from before the Pvue path timed `pyra_get_image` alone. Requests contain a
plane, metric rectangle, and mpp; raster dimensions follow the C interface's
rounding rule. Replay retains the existing slide and tile-cache state, so it
is **not a cold-cache benchmark** and does not flush the OS
page cache. Replays are a workload evaluator, not evidence of a speedup without
a comparable baseline.

A recording survives opening other slides and normal application
exit/startup through the per-user status file; it replays on any slide it fits.
Pressing Record starts a new workload and clears the report. The viewer writes no recording/configuration sidecars beside
slide files. The C wrapper uses request-local assembled rasters. The GUI retains
one prepared display image: the view plus a halo band on every side, capped per
axis within the existing 4096-pixel edge limit. The toolbar's **Halo** box sets the
band as a percentage of the view's raster width, 0-50% (default 20%; 0 renders
only the visible view). A change re-renders the shown image at once, and the value
is kept in the status file as `view-halo`.
Panning reuses that image while channel/Z and mpp match. Once the view has used up
half of the image's actual halo on any side, a fresh image centred on the view is
rendered, so it normally arrives before the halo's edge comes into view. Without a
halo (capped, or the exact-view retry below) the image is refreshed when the view
leaves it.
Navigation is coalesced without waiting for mouse motion to stop. At most one
render is active and one latest view is pending. These caller-owned display
images are outside the C context's tile-cache caps.
If the expanded request is incomplete, the viewer retries the exact visible
rectangle and disables overscan at that resolution for the current plane.

Recordings contain actual renders, including their prepared rectangles and
whether the plane entry is a colour view; pans served entirely by the existing
image do not add a call. Every frame is Pvue's RGBA8 (`display_rgba`: 8-bit
samples as stored, wider ones scaled by the plane's maximum sample value), shown
as a `Format_RGBX8888` image. Unsupported compression appears in the status
bar and inspector with its codec/build requirement.

The GUI links the shared C reader library and Pvue's static `pyra_pvue`. Its synthetic PTF writer runs in the
separate `pyra_fixture_writer` executable beside the GUI and evaluator tests.

## Automated checks and GUI smoke mode

The evaluator tests use synthetic multi-plane images to verify exact request
order/duplicates, sizes, plane selection, recording boundaries, restart/reset,
cancellation, grayscale display range, the colour composite of `channels_rgb.ptf`
against its R, G and B planes, and known timing statistics.

CTest also runs an offscreen GUI smoke test that opens a synthetic slide,
operates Record/pan/zoom/Stop/Replay, and saves a screenshot under
`PYRA_TEST_OUTPUT_DIRECTORY/ViewD/gui/`. It does not require a desktop session.
The workflow also clicks/drags the minimap, checks the exact final center and
preserved zoom, and switches focal planes to exercise thumbnail replacement.
Dedicated minimap tests cover wide/tall letterboxing, nonzero/negative origins,
fractional coordinates at large slide extents, viewport outlines, ignored
letterbox presses, and cancelled drag state. Evaluator tests verify that
thumbnail calls do not enter recordings or replay.

To test the actual WSLg window with the same automated workflow:

```sh
QT_QPA_PLATFORM=xcb out/build/linux-desktop/ViewD/PyrA_Desktop_Viewer --smoke-test \
  out/build/linux-desktop/test_out/ViewD/wslg
```

The window closes after the checks and screenshot. Synthetic tests do not
establish performance on real SVS/NDPI/DICOM/CZI slides.

OpenSlide exposes one unnamed RGB8 brightfield plane; native channel/Z stacks
and deep grayscale planes are not interchangeable workloads. Both readers
default to a 32 MiB PBF budget and four decoder threads; native also defaults to
32 MiB TBF. Open WSI can change these values. Context operations serialize;
within one call, native threads decode tiles and OpenSlide threads read row
bands. Opening, overview generation
and the initial view can warm these caches before replay. Compare repeated runs
in both reader orders; reopening does not flush the OS file cache. Backend
sampling/decoder differences can change pixels even with matching geometry.
