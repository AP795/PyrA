// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "pvue/plane_display.h"

#include <cstring>
#include <limits>

namespace pyra::pvue {

namespace {

constexpr auto kGray8Max = 255;
constexpr auto kGray16Max = 65535;


bool is_rgb ( pyra_pixel_format format )
{
	return format == PYRA_PIXEL_RGB8 || format == PYRA_PIXEL_RGB16;
}


bool is_grey ( pyra_pixel_format format )
{
	return format == PYRA_PIXEL_GRAY8 || format == PYRA_PIXEL_GRAY16 || format == PYRA_PIXEL_FLOAT32;
}


bool is_integer ( pyra_pixel_format format )
{
	return format != PYRA_PIXEL_FLOAT32;
}


int format_max ( pyra_pixel_format format )
{
	return format == PYRA_PIXEL_GRAY16 || format == PYRA_PIXEL_RGB16 ? kGray16Max : kGray8Max;
}


bool known_format ( pyra_pixel_format format )
{
	return is_rgb( format ) || is_grey( format );
}


size_t samples_per_pixel ( pyra_pixel_format format )
{
	return is_rgb( format ) ? 3 : 1;
}


// Sample `index` of a row, whatever its width.
double sample_at ( const unsigned char *row, size_t index, pyra_pixel_format format )
{
	if (format == PYRA_PIXEL_RGB16 || format == PYRA_PIXEL_GRAY16) {
		auto value = uint16_t{};
		std::memcpy( &value, row + index * sizeof( value ), sizeof( value ) );
		return value;
	}
	if (format == PYRA_PIXEL_FLOAT32) {
		auto value = float{};
		std::memcpy( &value, row + index * sizeof( value ), sizeof( value ) );
		return value;
	}
	return row[index];
}


// The cap integer samples are clamped to before the window.
int sample_cap ( const PlaneDisplay &display, pyra_pixel_format format )
{
	const auto own = format_max( format );
	return display.max_sample > 0 ? std::min( display.max_sample, own ) : own;
}


// Whether a per-value table costs less than windowing every sample: a table is
// one window evaluation per possible value.
bool table_pays ( const pyra_image_layout &layout, int cap )
{
	return size_t( layout.width ) * layout.height * samples_per_pixel( layout.pixel_format ) > size_t( cap ) + 1;
}


// Grey integer samples through a colour table of cap + 1 entries.
void grey_through_table ( const unsigned char *source, const pyra_image_layout &layout,
	const std::vector<DisplayColour> &colours, int cap, unsigned char *out )
{
	for (auto y = 0u; y < layout.height; ++y) {
		const auto *row = source + size_t( y ) * layout.row_stride_bytes;
		auto *pixel = out + size_t( y ) * layout.width * 4;
		for (auto x = 0u; x < layout.width; ++x, pixel += 4) {
			const auto value = std::min( int( sample_at( row, x, layout.pixel_format ) ), cap );
			const auto &colour = colours[size_t( value )];
			pixel[0] = colour.r;
			pixel[1] = colour.g;
			pixel[2] = colour.b;
			pixel[3] = 255;
		}
	}
}


// Each component of an RGB plane through the window.
void rgb_through_window ( const unsigned char *source, const pyra_image_layout &layout, const PlaneDisplay &display,
	unsigned char *out )
{
	const auto cap = sample_cap( display, layout.pixel_format );
	const auto use_table = table_pays( layout, cap );
	const auto table = use_table ? window_table( display.window, cap ) : std::vector<uint8_t>{};
	const auto window = integer_window( display.window );
	for (auto y = 0u; y < layout.height; ++y) {
		const auto *row = source + size_t( y ) * layout.row_stride_bytes;
		auto *pixel = out + size_t( y ) * layout.width * 4;
		for (auto x = 0u; x < layout.width; ++x, pixel += 4) {
			for (auto c = 0u; c < 3; ++c) {
				const auto value = std::min( int( sample_at( row, size_t( x ) * 3 + c, layout.pixel_format ) ), cap );
				pixel[c] = use_table ? table[size_t( value )] : window_to_8bit( value, window );
			}
			pixel[3] = 255;
		}
	}
}


// Float samples windowed one by one: their values are not countable.
void float_through_window ( const unsigned char *source, const pyra_image_layout &layout,
	const PlaneDisplay &display, unsigned char *out )
{
	auto colours = std::vector<DisplayColour>( size_t( kGray8Max ) + 1 );
	for (auto v = 0; v <= kGray8Max; ++v)
		colours[size_t( v )] = display_colour( display.palette, uint8_t( v ) );
	for (auto y = 0u; y < layout.height; ++y) {
		const auto *row = source + size_t( y ) * layout.row_stride_bytes;
		auto *pixel = out + size_t( y ) * layout.width * 4;
		for (auto x = 0u; x < layout.width; ++x, pixel += 4) {
			const auto &colour = colours[window_to_8bit( sample_at( row, x, layout.pixel_format ), display.window )];
			pixel[0] = colour.r;
			pixel[1] = colour.g;
			pixel[2] = colour.b;
			pixel[3] = 255;
		}
	}
}


// The display value of every sample of a grey layer, row-major, width x height.
std::vector<uint8_t> layer_values ( const ChannelLayer &layer )
{
	const auto &layout = layer.layout;
	auto values = std::vector<uint8_t>( size_t( layout.width ) * layout.height );
	const auto integer = is_integer( layout.pixel_format );
	const auto cap = sample_cap( layer.display, layout.pixel_format );
	const auto use_table = integer && table_pays( layout, cap );
	const auto table = use_table ? window_table( layer.display.window, cap ) : std::vector<uint8_t>{};
	const auto window = integer ? integer_window( layer.display.window ) : layer.display.window;
	for (auto y = 0u; y < layout.height; ++y) {
		const auto *row = layer.source + size_t( y ) * layout.row_stride_bytes;
		auto *out = values.data() + size_t( y ) * layout.width;
		for (auto x = 0u; x < layout.width; ++x) {
			const auto sample = sample_at( row, x, layout.pixel_format );
			if (!integer)
				out[x] = window_to_8bit( sample, window );
			else {
				const auto value = std::min( int( sample ), cap );
				out[x] = use_table ? table[size_t( value )] : window_to_8bit( value, window );
			}
		}
	}
	return values;
}

} // namespace


std::vector<DisplayColour> display_colours ( const PlaneDisplay &display, int max_sample )
{
	const auto values = window_table( display.window, max_sample );
	auto colours = std::vector<DisplayColour>( values.size() );
	for (size_t i = 0; i < values.size(); ++i)
		colours[i] = display_colour( display.palette, values[i] );
	return colours;
}


PlaneStats plane_stats ( const unsigned char *source, const pyra_image_layout &layout )
{
	if (!source || !known_format( layout.pixel_format ))
		return {};
	auto low = std::numeric_limits<double>::infinity();
	auto high = -std::numeric_limits<double>::infinity();
	const auto count = size_t( layout.width ) * samples_per_pixel( layout.pixel_format );
	for (auto y = 0u; y < layout.height; ++y) {
		const auto *row = source + size_t( y ) * layout.row_stride_bytes;
		for (size_t i = 0; i < count; ++i) {
			const auto value = sample_at( row, i, layout.pixel_format );
			if (!std::isfinite( value ))
				continue;
			low = std::min( low, value );
			high = std::max( high, value );
		}
	}
	if (!( high >= low ))
		return {};
	return { low, high, true };
}


bool plane_display_rgba ( const unsigned char *source, const pyra_image_layout &layout, const PlaneDisplay &display,
	unsigned char *out )
{
	if (!source || !out || !known_format( layout.pixel_format ))
		return false;
	if (is_rgb( layout.pixel_format )) {
		rgb_through_window( source, layout, display, out );
		return true;
	}
	if (!is_integer( layout.pixel_format )) {
		float_through_window( source, layout, display, out );
		return true;
	}
	const auto cap = sample_cap( display, layout.pixel_format );
	if (table_pays( layout, cap )) {
		grey_through_table( source, layout, display_colours( display, cap ), cap, out );
		return true;
	}
	const auto window = integer_window( display.window );
	for (auto y = 0u; y < layout.height; ++y) {
		const auto *row = source + size_t( y ) * layout.row_stride_bytes;
		auto *pixel = out + size_t( y ) * layout.width * 4;
		for (auto x = 0u; x < layout.width; ++x, pixel += 4) {
			const auto value = std::min( int( sample_at( row, x, layout.pixel_format ) ), cap );
			const auto colour = display_colour( display.palette, window_to_8bit( value, window ) );
			pixel[0] = colour.r;
			pixel[1] = colour.g;
			pixel[2] = colour.b;
			pixel[3] = 255;
		}
	}
	return true;
}


bool superpose_rgba ( const std::vector<ChannelLayer> &layers, unsigned char *out )
{
	if (layers.empty() || !out)
		return false;
	const auto width = layers.front().layout.width;
	const auto height = layers.front().layout.height;
	for (const auto &layer : layers) {
		if (!layer.source || !is_grey( layer.layout.pixel_format ) || layer.layout.width != width ||
			layer.layout.height != height)
		{
			return false;
		}
	}
	const auto pixels = size_t( width ) * height;
	auto sums = std::vector<int>( pixels * 3 );
	for (const auto &layer : layers) {
		const auto values = layer_values( layer );
		for (size_t i = 0; i < pixels; ++i) {
			sums[i * 3] += channel_contribution( layer.colour.r, values[i] );
			sums[i * 3 + 1] += channel_contribution( layer.colour.g, values[i] );
			sums[i * 3 + 2] += channel_contribution( layer.colour.b, values[i] );
		}
	}
	for (size_t i = 0; i < pixels; ++i) {
		for (auto c = 0; c < 3; ++c)
			out[i * 4 + c] = uint8_t( std::min( sums[i * 3 + c], 255 ) );
		out[i * 4 + 3] = 255;
	}
	return true;
}

} // namespace pyra::pvue
