# Embedded ICC profiles in the display

How Pvue turns a profiled RGB view into sRGB for the screen. The viewer
setting is described in [the Pvue README](../Pvue/README.md#embedded-icc-profiles).
What the C API returns is described in [the C interface reference](c-api.md).

## Where the profile comes from

PyrA uses the profile of the resolution that supplied the RGB samples:

- TIFF-based slides can carry a profile in each image directory.
- DICOM uses the profile tied to the optical path.
- The OpenSlide backend uses the slide profile and returns premultiplied RGB
  with its coverage.
- The browser client receives the profiles in the geometry blob.

`pyra_get_image_with_color_info` returns the profile, the samples' input
maximum and a coverage mask (one byte per pixel) next to the raw samples.

## Conversion

The conversion is in `Pvue/display_icc.cpp`, shared by the desktop viewer,
the HTTP renderer and the WebAssembly client:

1. The bundled skcms converts each profile once into a 33³ grid of sRGB
   values. Grid nodes are spaced as `u^2.2` of the sample range, which packs
   them towards black, where a linear-light source meets the steep sRGB toe.
2. A process-wide cache keeps the grids of the last four profiles.
3. Each frame is a tetrahedral interpolation in that grid. Samples are
   normalised by the profile's input range before RGB16 is narrowed, and
   premultiplied samples are unpremultiplied first.
4. Each pixel is scaled by its coverage, so uncovered parts of the view are
   black.
5. Rows are split into blocks on up to eight threads. WebAssembly stays on one
   thread, because its pthread pool belongs to the tile decoders.

The result is within one 8-bit code of a direct skcms conversion.
`Pvue/tests/display_icc_test.cpp` checks this with the fixture profile and with
matrix/TRC profiles of gamma 1.0, 1.8 and 2.2, for 8-bit and 16-bit samples.
It also times a 1920×1080 frame against the plain conversion.

The grid size (`kIccLutGrid`), node spacing (`kShaperGamma`), cache size and
thread limits are each one `constexpr` at the top of `display_icc.cpp`.

## What it does not apply to

- Missing, invalid and unsupported profiles use the usual display conversion.
- Grey planes, named-channel composites and individual gallery member profiles
  keep their existing display rules.
- JPEG XL levels use the codec's own colour output.
- Raw API reads, analysis, stored tile delivery and writers use the
  underlying samples.

## Building without it

Configure with `-DPYRA_PVUE_WITH_ICC=OFF` to leave out skcms and the
conversion. A browser client built without ICC sends requests with ICC enabled
to the HTTP renderer.
