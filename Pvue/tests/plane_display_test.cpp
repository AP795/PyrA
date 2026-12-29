// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// The analysis-plane display (plane_display.h): its rules against
// tests/vectors/plane_display.txt, and whole frames against the rules.

#include "pvue/plane_display.h"
#include "vectors.h"
#include "pvue/view_compose.h"

#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

bool run_case ( const char *name, void ( *test )() );

namespace {

using pyra::pvue::DisplayWindow;
using pyra::pvue::PlaneDisplay;

void require ( bool condition, const std::string &message )
{
	if (!condition) throw std::runtime_error( message );
}


pyra_image_layout layout_of ( pyra_pixel_format format, uint32_t width, uint32_t height, size_t sample_bytes,
	size_t samples_per_pixel = 1 )
{
	auto layout = pyra_image_layout{};
	layout.struct_size = sizeof( layout );
	layout.pixel_format = format;
	layout.width = width;
	layout.height = height;
	layout.row_stride_bytes = size_t( width ) * sample_bytes * samples_per_pixel;
	layout.capacity_bytes = layout.row_stride_bytes * height;
	return layout;
}


template <typename Sample>
const unsigned char *bytes ( const std::vector<Sample> &samples )
{
	return reinterpret_cast<const unsigned char *>( samples.data() );
}


// A non-grey palette: entry i = (i, 255 - i, 128).
std::vector<uint8_t> test_palette ()
{
	auto palette = std::vector<uint8_t>( 256 * 3 );
	for (auto i = 0; i < 256; ++i) {
		palette[size_t( i ) * 3] = uint8_t( i );
		palette[size_t( i ) * 3 + 1] = uint8_t( 255 - i );
		palette[size_t( i ) * 3 + 2] = 128;
	}
	return palette;
}


void test_plane_display_window_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "plane_display.txt", "window" )) {
		const auto got = pyra::pvue::window_to_8bit( v.number( 0 ), { v.number( 1 ), v.number( 2 ), v.number( 3 ) } );
		require( got == int( v.results().at( 0 ) ), std::format( "{}\n  gave {}", v.line, got ) );
	}
}


void test_plane_display_palette_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "plane_display.txt", "palette" )) {
		const uint8_t entry[3] = { uint8_t( v.number( 0 ) ), uint8_t( v.number( 1 ) ), uint8_t( v.number( 2 ) ) };
		const auto got = pyra::pvue::palette_colour( entry, uint8_t( v.number( 3 ) ) );
		const auto want = v.results();
		require( got.r == want.at( 0 ) && got.g == want.at( 1 ) && got.b == want.at( 2 ),
			std::format( "{}\n  gave {} {} {}", v.line, got.r, got.g, got.b ) );
	}
}


void test_plane_display_contribution_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "plane_display.txt", "contribution" )) {
		const auto got = pyra::pvue::channel_contribution( uint8_t( v.number( 0 ) ), uint8_t( v.number( 1 ) ) );
		require( got == int( v.results().at( 0 ) ), std::format( "{}\n  gave {}", v.line, got ) );
	}
}


void test_plane_display_view_window_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "plane_display.txt", "view" )) {
		const auto window = pyra::pvue::window_from_view( { v.number( 0 ), v.number( 1 ), true },
			{ v.number( 2 ), v.number( 3 ), 0.7 } );
		const auto want = v.results();
		require( pyra::pvue::test::near( window.low, want.at( 0 ) ) && pyra::pvue::test::near( window.high, want.at( 1 ) ) &&
			window.gamma == 0.7, std::format( "{}\n  gave {} {} gamma {}", v.line, window.low, window.high, window.gamma ) );
	}
}


// The full view window is the autoscale window to the bit, so the default
// contrast shows a float plane exactly as its autoscale does.
void test_plane_display_full_view_window_is_autoscale ()
{
	for (const auto &[low, high] : { std::pair{ -3.5, 12.25 }, std::pair{ 0.1, 0.7 }, std::pair{ -1e6, 3.3e-3 } }) {
		const auto stats = pyra::pvue::PlaneStats{ low, high, true };
		const auto window = pyra::pvue::window_from_view( stats, { 0, 255, 1 } );
		const auto autoscale = pyra::pvue::autoscale_window( stats );
		require( window.low == autoscale.low && window.high == autoscale.high,
			std::format( "{} .. {} became {} .. {}", low, high, window.low, window.high ) );
	}
}


// The identity window of an integer range is Core's narrow_to_8bit for every
// sample; checked against the integer formula itself, not through display_rgba.
void test_plane_display_identity_window_is_integer_narrowing ()
{
	for (const auto range : { 255, 1023, 4095, 65535 }) {
		const auto table = pyra::pvue::window_table( { 0, double( range ), 1 }, 65535 );
		for (auto v = 0; v <= 65535; ++v) {
			const auto want = uint8_t( std::clamp( v * 255 / range, 0, 255 ) );
			require( table[size_t( v )] == want, std::format( "value {} at range {}: {} vs {}", v, range,
				table[size_t( v )], want ) );
		}
	}
}


// Large frames go through a per-value table, small ones sample by sample: the
// two must give the same bytes, palette included.
void test_plane_display_gray16_table_and_direct_agree ()
{
	const auto palette = test_palette();
	auto display = PlaneDisplay{};
	display.window = { 300, 3500, 0.7 };
	display.palette = palette.data();
	display.max_sample = 4095;
	auto large = std::vector<uint16_t>( 65536 );
	for (size_t i = 0; i < large.size(); ++i)
		large[i] = uint16_t( i );
	auto large_rgba = std::vector<unsigned char>( large.size() * 4 );
	require( pyra::pvue::plane_display_rgba( bytes( large ), layout_of( PYRA_PIXEL_GRAY16, 256, 256, 2 ), display,
		large_rgba.data() ), "the large frame was refused" );
	const auto window = pyra::pvue::integer_window( display.window );
	for (auto start = size_t{ 0 }; start < large.size(); start += 16) {
		auto small_rgba = std::vector<unsigned char>( 16 * 4 );
		require( pyra::pvue::plane_display_rgba( bytes( large ) + start * 2, layout_of( PYRA_PIXEL_GRAY16, 16, 1, 2 ),
			display, small_rgba.data() ), "a small frame was refused" );
		for (size_t i = 0; i < 16; ++i) {
			const auto v = std::min( int( large[start + i] ), 4095 );
			const auto colour = pyra::pvue::display_colour( palette.data(), pyra::pvue::window_to_8bit( v, window ) );
			const auto *table_pixel = &large_rgba[( start + i ) * 4];
			const auto *direct_pixel = &small_rgba[i * 4];
			require( table_pixel[0] == colour.r && table_pixel[1] == colour.g && table_pixel[2] == colour.b &&
				table_pixel[3] == 255, std::format( "table path differs at {}", start + i ) );
			require( std::equal( table_pixel, table_pixel + 4, direct_pixel ),
				std::format( "direct path differs at {}", start + i ) );
		}
	}
}


// A sample above max_sample shows as max_sample does.
void test_plane_display_max_sample_caps ()
{
	auto display = PlaneDisplay{};
	display.window = { 0, 8000, 1 };
	display.max_sample = 4095;
	const auto samples = std::vector<uint16_t>{ 4095, 4096, 30000, 65535 };
	auto rgba = std::vector<unsigned char>( samples.size() * 4 );
	pyra::pvue::plane_display_rgba( bytes( samples ), layout_of( PYRA_PIXEL_GRAY16, 4, 1, 2 ), display, rgba.data() );
	const auto want = pyra::pvue::window_to_8bit( 4095, display.window );
	for (size_t i = 0; i < samples.size(); ++i)
		require( rgba[i * 4] == want, std::format( "sample {} shows {} instead of {}", samples[i], rgba[i * 4], want ) );
}


// Float planes: statistics over finite samples only, windowed directly with
// the window's gamma (one quantization).
void test_plane_display_float_autoscale_with_gamma ()
{
	auto samples = std::vector<float>( 1024 );
	for (size_t i = 0; i < samples.size(); ++i)
		samples[i] = -3.5f + 15.75f * float( i ) / float( samples.size() - 1 );
	samples[10] = std::numeric_limits<float>::quiet_NaN();
	samples[11] = std::numeric_limits<float>::infinity();
	const auto layout = layout_of( PYRA_PIXEL_FLOAT32, 64, 16, 4 );
	const auto stats = pyra::pvue::plane_stats( bytes( samples ), layout );
	require( stats.valid && stats.low == -3.5 && stats.high == double( samples.back() ),
		std::format( "stats {} .. {}", stats.low, stats.high ) );
	auto display = PlaneDisplay{};
	display.window = pyra::pvue::autoscale_window( stats, 0.5 );
	auto rgba = std::vector<unsigned char>( samples.size() * 4 );
	pyra::pvue::plane_display_rgba( bytes( samples ), layout, display, rgba.data() );
	auto brightened = 0;
	for (size_t i = 0; i < samples.size(); ++i) {
		const auto want = pyra::pvue::window_to_8bit( samples[i], display.window );
		require( rgba[i * 4] == want && rgba[i * 4 + 1] == want && rgba[i * 4 + 2] == want,
			std::format( "sample {} shows {} instead of {}", samples[i], rgba[i * 4], want ) );
		if (want > pyra::pvue::window_to_8bit( samples[i], pyra::pvue::autoscale_window( stats ) ))
			++brightened;
	}
	require( rgba[10 * 4] == 0 && rgba[11 * 4] == 0, "non-finite samples are not black" );
	require( brightened > 900, std::format( "gamma 0.5 brightened only {} samples", brightened ) );
}


void test_plane_display_float_without_finite_sample_has_no_stats ()
{
	const auto samples = std::vector<float>( 4, std::numeric_limits<float>::quiet_NaN() );
	require( !pyra::pvue::plane_stats( bytes( samples ), layout_of( PYRA_PIXEL_FLOAT32, 4, 1, 4 ) ).valid,
		"an all-NaN plane has statistics" );
}


// Each component of an RGB plane goes through the window; the palette does not.
void test_plane_display_rgb16_components_windowed ()
{
	const auto palette = test_palette();
	auto display = PlaneDisplay{};
	display.window = { 100, 3000, 1.5 };
	display.palette = palette.data();
	const auto samples = std::vector<uint16_t>{ 0, 1500, 4095, 2000, 100, 3000 };
	auto rgba = std::vector<unsigned char>( 2 * 4 );
	pyra::pvue::plane_display_rgba( bytes( samples ), layout_of( PYRA_PIXEL_RGB16, 2, 1, 2, 3 ), display, rgba.data() );
	for (size_t i = 0; i < samples.size(); ++i) {
		const auto want = pyra::pvue::window_to_8bit( samples[i], display.window );
		const auto got = rgba[( i / 3 ) * 4 + i % 3];
		require( got == want, std::format( "component {} = {} shows {} instead of {}", i, samples[i], got, want ) );
	}
}


void test_plane_stats_rgb_covers_every_component ()
{
	const auto samples = std::vector<uint16_t>{ 70, 5, 900, 12, 3000, 44 };
	const auto stats = pyra::pvue::plane_stats( bytes( samples ), layout_of( PYRA_PIXEL_RGB16, 2, 1, 2, 3 ) );
	require( stats.valid && stats.low == 5 && stats.high == 3000, std::format( "stats {} .. {}", stats.low, stats.high ) );
}


// Layers coloured pure red, green and blue under their identity windows are the
// R/G/B composite (compose_display, Core's compose_rgb_from_channels).
void test_superpose_rgb_equals_compose_display ()
{
	for (const auto range : { 1023, 4095 }) {
		constexpr auto w = 64u;
		constexpr auto h = 64u;
		std::array<std::vector<uint16_t>, 3> planes;
		for (auto &plane : planes)
			plane.resize( size_t( w ) * h );
		for (size_t i = 0; i < size_t( w ) * h; ++i) {
			planes[0][i] = uint16_t( i );
			planes[1][i] = uint16_t( 4095 - i );
			planes[2][i] = uint16_t( ( i * 7 ) % 4096 );
		}
		const auto layout = layout_of( PYRA_PIXEL_GRAY16, w, h, 2 );
		auto layers = std::vector<pyra::pvue::ChannelLayer>{};
		auto channels = std::array<pyra::pvue::ChannelRaster, 3>{};
		const pyra::pvue::DisplayColour colours[3] = { { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 } };
		for (auto c = 0; c < 3; ++c) {
			auto display = PlaneDisplay{};
			display.window = { 0, double( range ), 1 };
			layers.push_back( { bytes( planes[c] ), layout, display, colours[c] } );
			channels[c] = { bytes( planes[c] ), layout.row_stride_bytes, w, h, PYRA_PIXEL_GRAY16, double( range ) };
		}
		auto superposed = std::vector<unsigned char>( size_t( w ) * h * 4 );
		require( pyra::pvue::superpose_rgba( layers, superposed.data() ), "the superposition was refused" );
		auto composed = std::vector<unsigned char>{};
		auto cw = 0u;
		auto ch = 0u;
		require( pyra::pvue::compose_display( channels, &composed, &cw, &ch ), "the composition was refused" );
		require( superposed == composed, std::format( "range {}: superposition and composition differ", range ) );
	}
}


void test_superpose_refuses_mismatched_sizes ()
{
	const auto a = std::vector<uint8_t>( 4 );
	const auto b = std::vector<uint8_t>( 6 );
	auto layers = std::vector<pyra::pvue::ChannelLayer>{
		{ a.data(), layout_of( PYRA_PIXEL_GRAY8, 2, 2, 1 ), {}, { 255, 0, 0 } },
		{ b.data(), layout_of( PYRA_PIXEL_GRAY8, 3, 2, 1 ), {}, { 0, 255, 0 } } };
	auto out = std::vector<unsigned char>( 4 * 4 );
	require( !pyra::pvue::superpose_rgba( layers, out.data() ), "layers of different sizes were superposed" );
}


void test_superpose_adds_and_clamps ()
{
	const auto a = std::vector<uint8_t>{ 200, 100 };
	const auto b = std::vector<uint8_t>{ 200, 10 };
	auto layers = std::vector<pyra::pvue::ChannelLayer>{
		{ a.data(), layout_of( PYRA_PIXEL_GRAY8, 2, 1, 1 ), {}, { 255, 128, 0 } },
		{ b.data(), layout_of( PYRA_PIXEL_GRAY8, 2, 1, 1 ), {}, { 255, 0, 100 } } };
	auto out = std::vector<unsigned char>( 2 * 4 );
	require( pyra::pvue::superpose_rgba( layers, out.data() ), "the superposition was refused" );
	const auto want_g = pyra::pvue::channel_contribution( 128, 200 );
	const auto want_b = pyra::pvue::channel_contribution( 100, 200 );
	require( out[0] == 255 && out[1] == want_g && out[2] == want_b && out[3] == 255,
		std::format( "pixel 0 = {} {} {}", out[0], out[1], out[2] ) );
	require( out[4] == 110, std::format( "pixel 1 red = {}, expected 110", out[4] ) );
}

} // namespace


bool run_plane_display_tests ()
{
	auto passed = true;
	passed &= run_case( "test_plane_display_window_vectors", test_plane_display_window_vectors );
	passed &= run_case( "test_plane_display_palette_vectors", test_plane_display_palette_vectors );
	passed &= run_case( "test_plane_display_contribution_vectors", test_plane_display_contribution_vectors );
	passed &= run_case( "test_plane_display_view_window_vectors", test_plane_display_view_window_vectors );
	passed &= run_case( "test_plane_display_full_view_window_is_autoscale",
		test_plane_display_full_view_window_is_autoscale );
	passed &= run_case( "test_plane_display_identity_window_is_integer_narrowing",
		test_plane_display_identity_window_is_integer_narrowing );
	passed &= run_case( "test_plane_display_gray16_table_and_direct_agree",
		test_plane_display_gray16_table_and_direct_agree );
	passed &= run_case( "test_plane_display_max_sample_caps", test_plane_display_max_sample_caps );
	passed &= run_case( "test_plane_display_float_autoscale_with_gamma", test_plane_display_float_autoscale_with_gamma );
	passed &= run_case( "test_plane_display_float_without_finite_sample_has_no_stats",
		test_plane_display_float_without_finite_sample_has_no_stats );
	passed &= run_case( "test_plane_display_rgb16_components_windowed", test_plane_display_rgb16_components_windowed );
	passed &= run_case( "test_plane_stats_rgb_covers_every_component", test_plane_stats_rgb_covers_every_component );
	passed &= run_case( "test_superpose_rgb_equals_compose_display", test_superpose_rgb_equals_compose_display );
	passed &= run_case( "test_superpose_refuses_mismatched_sizes", test_superpose_refuses_mismatched_sizes );
	passed &= run_case( "test_superpose_adds_and_clamps", test_superpose_adds_and_clamps );
	return passed;
}
