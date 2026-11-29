// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

#include <pyra/pyra.h>

namespace pyra::pvue {

bool usable_icc_profile ( const uint8_t *bytes, size_t size );

// Display an RGB raster with its embedded profile. False lets the caller use
// the ordinary display conversion for an unusable profile.
bool display_icc_rgba ( const unsigned char *source, const pyra_image_layout &layout,
	const pyra_image_color_info &color, unsigned char *out );

} // namespace pyra::pvue
