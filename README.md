<!--
PyrA Project, Git ap795/PyrA
Copyright (c) 2026 Alexandre Papine
SPDX-License-Identifier: MIT
-->

# PyrA

PyrA is a standalone C++20 library with a public C API for reading and
rendering tiled, multiresolution whole-slide images (WSIs). It is designed
for browsing, processing and analysing multi-gigabyte slides, including
sparse images and slides with multiple channels or focal planes (Z-stacks).

ViewD and ViewW are optional tools for developers integrating or evaluating
PyrA. They demonstrate how to use the core library through its C API and
provide a way to measure and tune tile-cache performance. ViewD uses Qt 6 on
Windows and Linux. ViewW provides a browser interface backed by a local server
that runs without a GUI toolkit. See the [ViewD guide](ViewD/README.md) and
[ViewW guide](ViewW/README.md).

The project is named PyrA. In CMake, use the package name `Pyra` and link
against `Pyra::pyra`. See [Use from CMake](#use-from-cmake).

The library, C API and Python processing bridge are in `Core/`. The viewers
share a display layer that selects and combines image planes. This layer
also includes the browser client. See [the Pvue guide](Pvue/README.md).
Standalone tests, samples and benchmarks are in `Tests/`. Bundled dependency
sources are in [`Deps/`](Deps/README.md).

## Features

- The native reader opens SVS, NDPI, tiled TIFF (`.bif` and `.ptf`) and
  Win300 ZYP (`.zyp`). Optional loaders add DICOM WSI (`.dcm`) and Zeiss CZI
  (`.czi`). Select the optional [OpenSlide backend](#openslide-backend) to
  open additional formats.
- A gallery presents a directory of supported single-page TIFF images or a
  legacy IPX file set as one slide. Each member represents one field of view.
  See [gallery inputs and manifest generation](docs/c-api.md#ordinary-tiff-images-and-ipx-file-sets-galleries).
- Tile encoders include JPEG, JPEG 2000, HTJ2K, JPEG XL and JPEG XR.
  Availability depends on the build and the output format.
- Configurable compressed and decoded tile caches support region rendering
  with parallel decoding.
- The reader supports RGB8, RGB16, Gray8, Gray16 and Float32 pixel formats.
- With DICOM support enabled, `pyra_process` runs a Python script over a slide
  in parallel chunks and stores the result as a new channel. Scripts can use
  libraries such as NumPy and scikit-image. An optional low-resolution pass
  over the whole slide can produce masks and global parameters. See
  [the Python processing bridge guide](docs/python-bridge.md).

The reader retains embedded ICC profiles alongside raw RGB samples. In either
Pvue viewer, **Settings → Apply embedded ICC profile** enables conversion to
sRGB for the display and minimap. The setting defaults to off. See
[Pvue color management](Pvue/README.md#embedded-icc-profiles).

## Build

PyrA requires CMake 3.20 or newer, a C++20 compiler (GCC/G++ 13 or newer on
Linux), libtiff and libjpeg-turbo 3.0 or newer. The default configuration
also requires OpenJPEG 2.x.

Configure from the repository root with a separate build directory, such as
`out/build/local`. On Windows, that directory also holds the generated
Visual Studio projects. CMake installs under `out/install/` by default when
building PyrA as the top-level project. Set `CMAKE_INSTALL_PREFIX` to use a
different location.

The bundled SDK can build libtiff, libjpeg-turbo, OpenJPEG, zlib, OpenJPH,
DCMTK and libjxl from source on Windows and Linux. PyrA compiles jxrlib and
the zstd decoder directly, and the web viewer uses the bundled cpp-httplib.
CMake can also use separately installed codec libraries. See
[the bundled dependency guide](Deps/README.md).

| Option | Default | Requirement |
| --- | --- | --- |
| `PYR_WITH_OPENJPEG` | ON | OpenJPEG 2.x |
| `PYR_WITH_OPENJPH` | OFF | OpenJPH >= 0.33 (HTJ2K) |
| `PYR_WITH_JXL` | OFF | libjxl >= 0.9 (bundled: 0.11.0) |
| `PYR_WITH_DCMTK` | OFF | DCMTK >= 3.7.0 (HTJ2K transfer syntaxes) |
| `PYR_WITH_CZI` | OFF | libCZI, linked dynamically |
| `PYR_WITH_JXR` | ON | Bundled jxrlib (JPEG XR tiles and CZI sub-blocks) |
| `PYR_WITH_ZSTD` | ON | Bundled zstd decoder (CZI sub-blocks) |
| `PYRA_WITH_OPENSLIDE` | OFF | OpenSlide >= 4.0.1, linked dynamically |
| `BUILD_TESTING` | ON | Tests generate their own small images |
| `PYRA_BUILD_GUI_TEST` | OFF | Qt 6 Widgets for the desktop viewer and performance evaluator |
| `PYRA_BUILD_WEB_TEST` | OFF | Localhost browser viewer with cpp-httplib |
| `PYRA_PVUE_WITH_ICC` | ON | Embedded ICC profile conversion to sRGB in the Pvue viewers |
| `PYRA_BUILD_BRIDGE` | ON | Python 3 and NumPy at run time, plus `PYR_WITH_DCMTK` to write DICOM channels |
| `PYRA_ENABLE_IPO` | ON | Compiler and linker support for IPO/LTO |
| `PYRA_ENABLE_AVX2` | OFF | AVX2-capable target CPU |

If a slide needs a known codec that the build lacks, the C API returns
`PYRA_UNSUPPORTED` with the codec name and the build requirement. The
viewer displays that error.

libCZI must be built with a compatible C++ runtime and must remain dynamically
linked.

### Optimization

Release builds enable interprocedural optimization (IPO/LTO) by default
(`/GL` and `/LTCG` with MSVC). Set `-DPYRA_ENABLE_IPO=OFF` to disable it.
This option also lets configuration proceed on toolchains without IPO support.

`PYRA_ENABLE_AVX2` adds `/arch:AVX2` with MSVC or `-mavx2` with GCC/Clang in
Release. The binaries then require an AVX2-capable CPU and operating system,
so the option is off by default for portable distribution.

Both options apply to Release builds of the PyrA library, tests and viewers.
Applications that link against `Pyra::pyra` control their own compiler flags.

### JPEG XL

Enable JPEG XL with `PYR_WITH_JXL`. The bundled libjxl 0.11.0 sources are
in `Deps/libjxl` (BSD-3-Clause), with Brotli, Highway and skcms.
`Deps/build_windows.ps1` builds JPEG XL into
`out/Deps/windows/jxl/{Release,Debug}` by default. Use `Deps/build.sh` on
Linux, or configure `Deps/` with Emscripten for the browser client. Point
CMake to the SDK with `PYRA_WINDOWS_SDK` or `PYRA_LINUX_SDK`.

To use a different static SDK, set `PYRA_JXL_INCLUDE_DIR` to the directory
containing `jxl/decode.h` and `PYRA_JXL_LIBRARY_DIR` to the directory
containing the `jxl`, `jxl_cms`, Brotli and Highway archives. On Windows,
the SDK must match the selected MSVC runtime and build configuration.
Linux builds can also find libjxl 0.9 or newer through pkg-config.

### OpenSlide backend

The C API uses **PyrA native** by default and lets callers select
**OpenSlide** when creating a context. The desktop viewer offers the same
choice in its **Open WSI** menu. To compare readers, record a workload,
reopen the same slide with the other reader and replay the recording.
See [comparison and cache semantics](docs/c-api.md#reader-backends).

On Windows, create the `windows-release-local` user preset before running the
commands below. See [Visual Studio](#visual-studio).

The fetch script downloads the pinned OpenSlide binary build 4.0.1.2
(OpenSlide 4.0.1) and its matching complete sources. It checks both SHA-256
hashes. Normal configuration runs offline.

```powershell
cmake -DPYRA_OPENSLIDE_DEST=out/deps -P cmake/FetchOpenSlide.cmake
cmake --preset windows-release-local `
  -DPYRA_WITH_OPENSLIDE=ON `
  -DPYRA_OPENSLIDE_ROOT="$PWD/out/deps/openslide-bin-4.0.1.2-windows-x64" `
  -DPYRA_OPENSLIDE_SOURCE_ARCHIVE="$PWD/out/deps/openslide-bin-4.0.1.2.tar.gz"
cmake --build --preset windows-release-local
ctest --preset windows-release-local
```

On Linux, install OpenSlide 4.0.1 or newer with its development files, then
add `-DPYRA_WITH_OPENSLIDE=ON` to the Release configuration. If your
distribution's package is older, see [OpenSlide downloads](https://openslide.org/download/).

CMake uses `pkg-config openslide` for discovery. Set `PKG_CONFIG_PATH` for
a custom prefix. For an official binary SDK without a pkg-config file,
set `PYRA_OPENSLIDE_ROOT` to the extracted SDK directory. Keep the
libjpeg-turbo 3 settings from the [Linux setup](ViewD/README.md#ubuntu-2404--wsl-setup).

OpenSlide is LGPL-2.1 and remains a separate shared library. The Windows fetch
includes upstream component notices and complete corresponding sources.
Installation copies the DLL, notices and matching source archive when using
that SDK layout. Distributors of a custom SDK must provide the corresponding
notices and sources. The runtime dependencies of a Linux package are the
distributor's responsibility.
See [upstream's redistribution notes](https://openslide.org/docs/windows/#licensing).

### Visual Studio

Use the CMake that ships with Visual Studio 2026 for its VS 18 generator.
The shared `CMakePresets.json` defines a hidden base preset,
`windows-vs2026-base`. It enables the desktop viewer and configures a
Release build for x64 using the v145 toolset with 64-bit host tools.
It names the build and install directories `out/build/<preset>` and
`out/install/<preset>`.

The explicit host architecture keeps Visual Studio and command-line builds
compatible with the same incremental build state. Automated Windows launchers
must preserve `PROCESSOR_ARCHITECTURE` (`AMD64` on a native x64 OS).
MSBuild falls back to x86 host tools when that value is absent.

In the Git-ignored `CMakeUserPresets.json`, define a configure preset that
inherits `windows-vs2026-base` and sets any machine-specific SDK paths.
Add a build preset and a test preset that refer to it. The commands below
use `windows-release-local` for all three. For a nested checkout
with a shared workspace output directory, the local preset can set
`binaryDir` to `${sourceDir}/../out/Pyra/build/${presetName}` and
`CMAKE_INSTALL_PREFIX` to `${sourceDir}/../out/Pyra/install/${presetName}`.

Configure from PowerShell and open the generated `Pyra.slnx` with
**File > Open > Project/Solution**. Visual Studio keeps its solution state
in the build directory. The desktop viewer is in `ViewD/Release/` in that
build directory.

```powershell
.\Deps\build_windows.ps1 -Configurations Release
cmake --preset windows-release-local
cmake --build --preset windows-release-local
ctest --preset windows-release-local
```

In the nested WSIA workspace, pass `-BuildRoot ../out/Deps` to the SDK build and
set `PYRA_WINDOWS_SDK` to `${sourceDir}/../out/Deps/windows` in the user preset.

SDK libraries must match the runtime of the configuration being built.
The Release preset uses `/MD`. Visual Studio's default `x64-Debug` configuration
supplies no SDK paths and uses a different runtime, so a Debug build needs
Debug-compatible SDK libraries.

## Use from CMake

```cmake
add_subdirectory(path/to/Pyra)
target_link_libraries(my_application PRIVATE Pyra::pyra)
```

`Pyra::pyra` is a shared library exposing `<pyra/pyra.h>`. Its public header
requires no C++ runtime types, Qt headers, codec SDKs, or generated
configuration headers. See [the C interface reference](docs/c-api.md) for
ownership, resource budgets, image layout, errors, and an example.
Diagnostics default to stderr.

After building PyrA in `out/build/local`, install it with the following command.

```sh
cmake --install out/build/local --config Release --prefix out/install/local
```

In the consuming project, use `find_package`.

```cmake
find_package(Pyra CONFIG REQUIRED)
target_link_libraries(my_application PRIVATE Pyra::pyra)
```

Set `CMAKE_PREFIX_PATH` to the installation prefix. Deploy the shared library
and the runtime libraries required by the enabled codecs alongside your
application or on the platform loader's search path. The installed package
exports the public C interface. Source-tree tests use `pyra_core` for access
to the internal C++ codec and PTF writer headers.

## Example viewers and cache tools

Both viewers let developers record a sequence of render requests and replay
it with different tile-cache budgets and layouts. With PyrA's native reader,
the viewers show cache occupancy, hit rates and render timings. When the
optional browser client is active, ViewW shows the browser's tile caches
alongside the server's.

Pan, zoom, the minimap, and channel and focal-plane selection provide ways
to exercise the reader. The default image directory is `tst_in/` in the
source checkout. Set `PYRA_VIEWER_IMAGE_DIRECTORY` in CMake to change it for
both viewers. Set `PYRA_TEST_OUTPUT_DIRECTORY` to choose where generated
test artifacts are stored.

`PyrA_Desktop_Viewer` runs on Windows and Linux. It reads slides through
the C API and generates synthetic images in a separate helper process.
The viewer saves its last successfully opened image in Qt's user
configuration directory (`~/.config/pyra_gui_test/` on Linux) and restores
it on the next normal start. See [the desktop viewer guide](ViewD/README.md)
for build commands, WSLg setup and replay timing.

`PyrA_Web_Viewer` runs without Qt. A local C++ server opens slides through
the C API. It can render views itself or deliver stored tiles to an optional
WebAssembly client that renders and caches them in the browser. See
[browser rendering in ViewW](ViewW/README.md#browser-rendering).

On Linux, build the web viewer with bundled dependencies and run it from
the PyrA source root. Use `--root` to browse a different image directory.
See [the web viewer setup guide](ViewW/README.md#build-and-run-on-linux).

```sh
bash ViewW/build_linux.sh
out/build/linux-web/install/bin/PyrA_Web_Viewer --root /path/to/images
```

Open `http://127.0.0.1:8765/` in your browser.

## Status and validation

PyrA grew out of the slide reader in WSIA, a whole-slide image analysis
application. WSIA now builds its native reader directly from this independent
checkout.

Release testing has covered Windows x64 (MSVC 19.51) and Ubuntu 24.04 x64
(GCC 13). Automated tests use generated images to exercise the reader,
codecs and viewers. The desktop viewer guide describes the
[synthetic smoke checks](ViewD/README.md#automated-checks-and-gui-smoke-mode).

Selected browser rendering checks cover SVS, NDPI and DICOM slides, plus
JPEG XL tiles in PTF. The viewer guide describes those workloads and
measurements. See [browser rendering results](ViewW/README.md#browser-rendering).

## License

PyrA is licensed under the [MIT License](license.md).
Third-party libraries retain their own licenses and distribution requirements.
