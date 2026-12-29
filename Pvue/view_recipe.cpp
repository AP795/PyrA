// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// The display rule proper (view_compose.h): which planes make the picture, and
// their composition. It calls no C API function - it only uses its types - so
// that a host reading slides through the C++ reader (WSIA) compiles the same
// rule without the C API library. The renders over a pyra_wsi are in
// view_compose.cpp.

#include "pvue/view_compose.h"

#include "pyr/pyr.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace pyra::pvue {

namespace {

bool is_gray ( pyra_pixel_format format )
{
	return format == PYRA_PIXEL_GRAY8 || format == PYRA_PIXEL_GRAY16;
}


// The same focal position: equal, or both unknown (index-only stacks).
bool same_z ( double left, double right )
{
	return left == right || ( std::isnan( left ) && std::isnan( right ) );
}

} // namespace


DisplayRecipe display_recipe ( const std::vector<PlaneDesc> &planes, bool gallery, uint32_t reference )
{
	if (reference >= planes.size())
		return {};
	const auto &chosen = planes[reference];
	if (gallery)
		return { DisplayKind::Gallery, { reference } };
	if (!chosen.channel.empty() && is_gray( chosen.format )) {
		uint32_t slots[3] = {};
		bool found[3] = {};
		for (auto i = uint32_t{ 0 }; i < planes.size(); ++i) {
			const auto &plane = planes[i];
			if (plane.channel.empty() || !is_gray( plane.format ) || !same_z( plane.z, chosen.z ))
				continue;
			if (const auto slot = priml::rgb_channel_index( plane.channel ); slot >= 0 && !found[slot]) {
				found[slot] = true;
				slots[slot] = i;
			}
		}
		if (found[0] && found[1] && found[2])
			return { DisplayKind::Channels, { slots[0], slots[1], slots[2] } };
		return { DisplayKind::Gray, { reference } };
	}
	switch (chosen.format) {
		case PYRA_PIXEL_RGB8: return { DisplayKind::Rgb8, { reference } };
		case PYRA_PIXEL_RGB16: return { DisplayKind::Rgb16, { reference } };
		case PYRA_PIXEL_GRAY8:
		case PYRA_PIXEL_GRAY16: return { DisplayKind::Gray, { reference } };
		default: return { DisplayKind::None, { reference } };
	}
}


std::vector<DisplayRecipe> display_composites ( const std::vector<PlaneDesc> &planes, bool gallery )
{
	auto found = std::vector<DisplayRecipe>{};
	for (auto i = uint32_t{ 0 }; i < planes.size(); ++i) {
		auto recipe = display_recipe( planes, gallery, i );
		if (!recipe.composite())
			continue;
		const auto known = std::any_of( found.begin(), found.end(), [&recipe] ( const DisplayRecipe &other ) {
			return other.planes == recipe.planes;
		} );
		if (!known)
			found.push_back( std::move( recipe ) );
	}
	return found;
}


bool compose_display ( const std::array<ChannelRaster, 3> &channels, std::vector<unsigned char> *rgba, uint32_t *width,
	uint32_t *height )
{
	const auto w = channels[0].width;
	const auto h = channels[0].height;
	if (w == 0 || h == 0)
		return false;
	auto pixels = std::array<priml::Pwhl<uint16_t>, 3>{};
	auto named = std::vector<priml::NamedChannelPixels>{};
	static constexpr const char *kNames[3] = { "R", "G", "B" };
	for (auto c = 0; c < 3; ++c) {
		const auto &channel = channels[c];
		if (!is_gray( channel.format ) || channel.width != w || channel.height != h || !channel.data)
			return false;
		pixels[c] = priml::Pwhl<uint16_t>( priml::Dim2D<int>{ int( w ), int( h ) }, priml::uninit );
		for (auto y = 0u; y < h; ++y) {
			const auto *row = channel.data + size_t( y ) * channel.row_stride_bytes;
			auto *out = pixels[c].rowp( int( y ) );
			if (channel.format == PYRA_PIXEL_GRAY16)
				std::memcpy( out, row, size_t( w ) * sizeof( uint16_t ) );
			else
				std::copy_n( row, w, out );
		}
		named.push_back( { kNames[c], &pixels[c], int( std::lround( channel.range ) ) } );
	}
	const auto composed = priml::compose_rgb_from_channels( named );
	if (!composed.is_set())
		return false;
	*width = w;
	*height = h;
	rgba->resize( size_t( w ) * h * 4 );
	for (auto y = 0u; y < h; ++y) {
		const auto *row = composed.rowp( int( y ) );
		auto *out = rgba->data() + size_t( y ) * w * 4;
		for (auto x = 0u; x < w; ++x, out += 4) {
			out[0] = row[x].r;
			out[1] = row[x].g;
			out[2] = row[x].b;
			out[3] = 255;
		}
	}
	return true;
}

} // namespace pyra::pvue
