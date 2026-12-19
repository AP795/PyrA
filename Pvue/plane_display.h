// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// Pvue's analysis-plane display: one plane of any sample format to top-down
// RGBA8 through a contrast window, a gamma, an optional 256-entry palette, or
// several planes superposed in their channel colours. One definition for every
// viewer that shows analysis planes - WSIA's desktop view, a server's frames and
// the browser client - so all show the same pixels. display_rgba (display_rgba.h)
// is its identity case: the window 0..range, gamma 1, no palette.
//
// The rules are inline so that a host's own tables (WSIA's priml::Lookup) are
// built from them rather than from a copy. Plain data only: no C API calls.

#include <pyra/pyra.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace pyra::pvue {

// Samples at or below `low` show black, at or above `high` full intensity, and
// in between (value - low) / (high - low) raised to `gamma`. A gamma that is not
// positive is 1.
struct DisplayWindow {
	double low = 0;
	double high = 255;
	double gamma = 1;
};


struct DisplayColour {
	uint8_t r = 0;
	uint8_t g = 0;
	uint8_t b = 0;
};


// How one plane is shown. `palette` is 256 RGB triplets (768 bytes) or null for
// grey. `max_sample` caps integer samples before the window: a sample above it
// shows as max_sample does (0: the format's own maximum, 255 or 65535).
struct PlaneDisplay {
	DisplayWindow window;
	const uint8_t *palette = nullptr;
	int max_sample = 0;
};


// A plane's autoscale statistics: the finite minimum and maximum over every
// sample (every component of an RGB plane). Computed once per plane, they travel
// with it, so every viewer derives the same window.
struct PlaneStats {
	double low = 0;
	double high = 0;
	bool valid = false;
};


// Gammas this close to 1 are 1 (no pow per sample).
inline constexpr double kNeutralGammaTolerance = 1e-6;


// THE windowing rule: a sample's 8-bit display value. The window maps onto
// 0..255 and the result is truncated, as Core's narrow_to_8bit does, so the
// window 0..range gives narrow_to_8bit( value, range ) for every integer sample.
// Non-finite samples show black; an empty or inverted window is one unit wide.
inline uint8_t window_to_8bit ( double value, const DisplayWindow &window )
{
	if (!std::isfinite( value ))
		return 0;
	auto span = window.high - window.low;
	if (!( span > 0 ))
		span = 1;
	auto scaled = ( value - window.low ) * 255.0 / span;
	if (!( scaled > 0 ))
		return 0;
	if (scaled >= 255.0)
		return 255;
	if (window.gamma > 0 && std::abs( window.gamma - 1.0 ) > kNeutralGammaTolerance)
		scaled = std::pow( scaled / 255.0, window.gamma ) * 255.0;
	return uint8_t( std::clamp( scaled, 0.0, 255.0 ) );
}


// The window an integer-sample table uses: integer samples are a whole unit
// apart, so a window narrower than one unit is widened to one.
inline DisplayWindow integer_window ( DisplayWindow window )
{
	if (!( window.high - window.low >= 1.0 ))
		window.high = window.low + 1.0;
	return window;
}


// The display value of every integer sample 0..max_sample under `window`
// (integer_window applied): what a host's lookup table holds.
inline std::vector<uint8_t> window_table ( const DisplayWindow &window, int max_sample )
{
	const auto effective = integer_window( window );
	auto table = std::vector<uint8_t>( size_t( std::max( 0, max_sample ) ) + 1 );
	for (size_t i = 0; i < table.size(); ++i)
		table[i] = window_to_8bit( double( i ), effective );
	return table;
}


// THE palette rule: the entry for display value `value` gives the hue, `value`
// the brightness - the entry is scaled so that its largest component equals
// `value` (rounded). A black entry shows grey. A grey palette therefore shows
// grey whatever its entries.
inline DisplayColour palette_colour ( const uint8_t *entry, uint8_t value )
{
	if (value == 0)
		return {};
	const auto maxc = int( std::max( { entry[0], entry[1], entry[2] } ) );
	if (maxc <= 0)
		return { value, value, value };
	const auto scale = [&] ( uint8_t channel ) {
		return uint8_t( std::clamp( ( int( channel ) * int( value ) + maxc / 2 ) / maxc, 0, 255 ) );
	};
	return { scale( entry[0] ), scale( entry[1] ), scale( entry[2] ) };
}


// The colour of display value `value` through `palette` (null: grey).
inline DisplayColour display_colour ( const uint8_t *palette, uint8_t value )
{
	return palette ? palette_colour( palette + size_t( value ) * 3, value ) : DisplayColour{ value, value, value };
}


// THE superposition rule: channel colour `colour` lit to display value `value`,
// rounded; the caller adds the planes' contributions and clamps to 255.
inline int channel_contribution ( uint8_t colour, uint8_t value )
{
	return ( int( colour ) * int( value ) + 127 ) / 255;
}


// The colour of every integer sample 0..max_sample under `display` (its window
// and palette; its max_sample is not used).
std::vector<DisplayColour> display_colours ( const PlaneDisplay &display, int max_sample );


// The finite minimum and maximum of a plane. Not valid when it has no finite
// sample or an unsupported format.
PlaneStats plane_stats ( const unsigned char *source, const pyra_image_layout &layout );


// The window spanning a plane's statistics, with `gamma`: its autoscale.
inline DisplayWindow autoscale_window ( const PlaneStats &stats, double gamma = 1 )
{
	return stats.valid ? DisplayWindow{ stats.low, stats.high, gamma } : DisplayWindow{ 0, 1, gamma };
}


// A window stated in 0..view_max units of a plane's autoscale view - the 8-bit
// view a host keeps contrast settings against - in the plane's sample units,
// so a float plane is windowed (gamma included) on its own values rather than
// on that quantized view. The view window is integer_window'd first, as a table
// over the view would be. The full view window gives autoscale_window exactly.
inline DisplayWindow window_from_view ( const PlaneStats &stats, DisplayWindow view_window, double view_max = 255 )
{
	view_window = integer_window( view_window );
	const auto base = autoscale_window( stats );
//	std::lerp is exact at 0 and 1: low + span * 1 loses a small high beside a large low.
	return { std::lerp( base.low, base.high, view_window.low / view_max ),
		std::lerp( base.low, base.high, view_window.high / view_max ), view_window.gamma };
}


// Writes width x height RGBA8 pixels to `out` from `source` laid out as `layout`.
// Grey planes (8, 16 bit, float) go through the window and the palette; each
// component of an RGB plane goes through the window, and the palette does not
// apply. False for an unsupported format or a null pointer.
bool plane_display_rgba ( const unsigned char *source, const pyra_image_layout &layout, const PlaneDisplay &display,
	unsigned char *out );


// One plane of a superposition: grey samples, how they are windowed, and the
// colour they light. The display's palette does not apply.
struct ChannelLayer {
	const unsigned char *source = nullptr;
	pyra_image_layout layout{};
	PlaneDisplay display;
	DisplayColour colour;
};


// Planes of one size superposed: each windowed plane lights its colour
// (channel_contribution) and the contributions add, clamped to 255. Layers
// coloured pure red, green and blue give the R/G/B composite. False when there
// is no layer, a layer is not grey, or the sizes differ.
bool superpose_rgba ( const std::vector<ChannelLayer> &layers, unsigned char *out );

} // namespace pyra::pvue
