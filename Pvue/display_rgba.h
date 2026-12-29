// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// Pvue's one-plane display conversion: a rendered raster in any plane format to
// top-down RGBA8. One definition for the server's fallback /api/render frames
// and the browser client's renders (view_compose.cpp), so both show the same
// pixels. It is plane_display's identity case - the window 0..range, gamma 1, no
// palette - so a plane's native view and its analysis view share one rule:
// native RGB8/Gray8 samples keep their values, wider samples are scaled by the
// plane's advertised maximum sample value and truncated, as Core's
// narrow_to_8bit does.

#include "pvue/plane_display.h"

#include <pyra/pyra.h>

#include <cmath>
#include <cstddef>

namespace pyra::pvue {

// Writes width x height RGBA8 pixels to `out` from `source` laid out as `layout`.
inline void display_rgba ( const unsigned char *source, const pyra_image_layout &layout, double range,
	unsigned char *out )
{
	if (!std::isfinite( range ) || range <= 0)
		range = 1;
//
// 8-bit samples at full range: the window 0..255 maps every sample to itself, so
// copying gives the same bytes at a fraction of the cost, which matters once
// per rendered frame.
	if (range == 255.0 && ( layout.pixel_format == PYRA_PIXEL_RGB8 || layout.pixel_format == PYRA_PIXEL_GRAY8 )) {
		const auto rgb = layout.pixel_format == PYRA_PIXEL_RGB8;
		for (auto y = 0u; y < layout.height; ++y) {
			const auto *row = source + size_t( y ) * layout.row_stride_bytes;
			auto *pixel = out + size_t( y ) * layout.width * 4;
			for (auto x = 0u; x < layout.width; ++x, pixel += 4) {
				const auto *sample = rgb ? row + size_t( x ) * 3 : row + x;
				pixel[0] = sample[0];
				pixel[1] = sample[rgb ? 1 : 0];
				pixel[2] = sample[rgb ? 2 : 0];
				pixel[3] = 255;
			}
		}
		return;
	}
	auto display = PlaneDisplay{};
	display.window = { 0, range, 1 };
	plane_display_rgba( source, layout, display, out );
}

} // namespace pyra::pvue
