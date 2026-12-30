// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// What a rendered frame keeps (view_compose.h FrameContent): colouring it again,
// Auto over its visible part, and the pixel under a position.

#include "pvue/view_compose.h"
#include "slides.h"

#include <cmath>
#include <filesystem>
#include <format>
#include <sstream>
#include <string>
#include <vector>

bool run_case ( const char *name, void ( *test )() );

namespace {

namespace pvue = pyra::pvue;
using pyra::pvue::test::g_output;
using pyra::pvue::test::recipe_of;
using pyra::pvue::test::require;
using pyra::pvue::test::Slides;
using pyra::pvue::test::whole;

constexpr auto kContrast = pvue::Contrast{ 0.1, 0.6, 0.5 };
// write_channel_fixture's 12-bit slide: 600 x 400 at 0.5 um, lossless.
constexpr auto kDeep = "channels_rgb16.ptf";
constexpr auto kDeepRange = 4095;

pvue::Frame rendered ( pyra_wsi *wsi, const pvue::DisplayRecipe &recipe, const pvue::ViewRect &view, bool icc,
	const pvue::Contrast &contrast = {} )
{
	auto frame = pvue::Frame{};
	auto error = std::string{};
	require( pvue::render_display( wsi, recipe, view, &frame, &error, icc, contrast ) == PYRA_OK, error );
	return frame;
}


bool deep_fixture () { return std::filesystem::exists( g_output / kDeep ); }


int deep_value ( int channel, int x, int y )
{
	return ( x / 3 + y / 2 + 70 * channel ) * ( kDeepRange / 255 ) % ( kDeepRange + 1 );
}


// A frame coloured again has the pixels of a fresh render at that contrast, and
// the default contrast brings back the first ones.
void check_recolour ( const char *fixture, const pvue::DisplayRecipe &recipe, bool icc )
{
	auto slides = Slides( fixture );
	const auto view = whole( slides.native, 1 );
	auto frame = rendered( slides.native, recipe, view, icc );
	const auto plain = frame.rgba;
	const auto fresh = rendered( slides.native, recipe, view, icc, kContrast );
	require( fresh.rgba != plain, std::format( "{}: the contrast changed nothing", fixture ) );
	require( pvue::recolour_frame( &frame, kContrast ) && frame.rgba == fresh.rgba,
		std::format( "{}: recolouring differs from rendering", fixture ) );
	require( pvue::recolour_frame( &frame, {} ) && frame.rgba == plain,
		std::format( "{}: the default contrast does not restore the frame", fixture ) );
}


void test_recolour_frame_equals_render ()
{
	const auto single = [] ( uint32_t plane ) { return pvue::DisplayRecipe{ pvue::DisplayKind::None, { plane } }; };
	check_recolour( "rgb8.ptf", single( 0 ), false );
	check_recolour( "icc_rgb8.ptf", single( 0 ), true );
	check_recolour( "channels_rgb.ptf", single( 1 ), false );
	check_recolour( "channels_rgb.ptf", { pvue::DisplayKind::Channels, { 1, 2, 3 } }, false );
	if (deep_fixture()) {
		check_recolour( kDeep, single( 1 ), false );
		check_recolour( kDeep, { pvue::DisplayKind::Channels, { 0, 1, 2 } }, false );
		check_recolour( "icc_rgb16.ptf", single( 0 ), true );
	}
	auto empty = pvue::Frame{};
	require( !pvue::recolour_frame( &empty, kContrast ), "a frame without samples was coloured" );
}


// Each component of a composite is its channel through the window of its range.
void test_contrast_maps_samples ()
{
	auto slides = Slides( "channels_rgb.ptf" );
	const auto recipe = recipe_of( slides.native, 1 );
	const auto view = whole( slides.native, 1 );
	const auto frame = rendered( slides.native, recipe, view, false, kContrast );
	const auto window = pvue::contrast_window( kContrast, 255 );
	for (auto i = size_t{}; i < size_t( frame.width ) * frame.height; i += 97)
		for (auto c = 0u; c < 3; ++c)
			require( frame.rgba[i * 4 + c] == pvue::window_to_8bit( frame.channel_samples[c][i], window ),
				std::format( "component {} of pixel {} is not its windowed sample", c, i ) );
}


void test_frame_pixel_text_native ()
{
	if (!deep_fixture()) return;
	auto slides = Slides( kDeep );
//	A view on no pixel boundary: position and value still name one native pixel.
	const auto view = pvue::ViewRect{ 100.13, 50.21, 60, 40, 0.5 };
	const auto plane = rendered( slides.native, { pvue::DisplayKind::None, { 1 } }, view, false, kContrast );
	const auto colour = rendered( slides.native, recipe_of( slides.native, 0 ), view, false );
	for (auto step = 0; step < 60; ++step) {
		const auto px = view.x_um + 0.01 + step, py = view.y_um + 0.3 + step * 0.6;
		const auto text = pvue::frame_pixel_text( plane, px, py );
		auto x = 0, y = 0, value = 0;
		auto name = std::string{}, separator = std::string{};
		auto words = std::istringstream( text );
		words >> name >> x;
		words.ignore() >> name >> y >> separator >> value;
		require( words && text == std::format( "x {}, y {} · {}", x, y, value ), "unreadable: " + text );
		require( std::abs( ( x + 0.5 ) * 0.5 - px ) <= 0.5 && std::abs( ( y + 0.5 ) * 0.5 - py ) <= 0.5,
			"another pixel's position: " + text );
		require( value == deep_value( 1, x, y ), std::format( "{}: stored {}", text, deep_value( 1, x, y ) ) );
		require( pvue::frame_pixel_text( colour, px, py ) == std::format( "x {}, y {} · R {} G {} B {}", x, y,
			deep_value( 0, x, y ), deep_value( 1, x, y ), deep_value( 2, x, y ) ), "the composite's text differs" );
	}
}


void test_frame_pixel_text_coarse_is_marked ()
{
	auto slides = Slides( "channels_rgb.ptf" );
	const auto frame = rendered( slides.native, { pvue::DisplayKind::None, { 0 } }, whole( slides.native, 4 ), false );
	const auto text = pvue::frame_pixel_text( frame, 100, 60 );
	require( text.starts_with( "x 20" ) && text.find( " · ≈ " ) != std::string::npos, "not marked: " + text );
}


void test_frame_pixel_text_outside_is_empty ()
{
	auto slides = Slides( "channels_rgb.ptf" );
//	The frame reaches 20 um past the slide's top left corner.
	const auto view = pvue::ViewRect{ -20, -20, 100, 100, 0.5 };
	const auto frame = rendered( slides.native, { pvue::DisplayKind::None, { 0 } }, view, false );
	require( !pvue::frame_pixel_text( frame, 1, 1 ).empty(), "no text on the slide" );
	require( pvue::frame_pixel_text( frame, -5, 5 ).empty(), "text off the slide" );
	require( pvue::frame_pixel_text( frame, 90, 5 ).empty() && pvue::frame_pixel_text( frame, 5, -30 ).empty(),
		"text outside the frame" );
	require( pvue::frame_pixel_text( frame, std::nan( "" ), 5 ).empty(), "text for no position" );
	require( pvue::frame_pixel_text( pvue::Frame{}, 1, 1 ).empty(), "text without samples" );
}


void test_frame_incomplete_answers_nothing ()
{
	auto slides = Slides( "channels_rgb.ptf" );
	auto frame = pvue::Frame{};
	auto error = std::string{};
	const auto view = whole( slides.remote, 1 );
	require( pvue::render_plane( slides.remote, 0, view, &frame, &error ) == PYRA_INCOMPLETE, "tiles came from nowhere" );
	auto contrast = pvue::Contrast{};
	require( pvue::frame_pixel_text( frame, 10, 10 ).empty() && !pvue::frame_auto_contrast( frame, view, &contrast ),
		"an incomplete frame answered" );
}


// Auto reads the slide inside the visible part only: neither the band rendered
// around it nor the black beyond the slide's edge.
void test_frame_auto_contrast_visible_part ()
{
	if (!deep_fixture()) return;
	auto slides = Slides( kDeep );
	const auto view = pvue::ViewRect{ -50, -50, 200, 200, 0.5 };
	const auto frame = rendered( slides.native, { pvue::DisplayKind::None, { 1 } }, view, false );
	auto contrast = pvue::Contrast{ 0, 1, 2 };
	require( pvue::frame_auto_contrast( frame, { -20, -20, 50, 50, 0.5 }, &contrast ) && contrast.gamma == 2,
		"Auto failed on a complete frame" );
//	Pixels (0, 0) to (59, 59): 1120 at the corner to 1888.
	const auto low = pvue::contrast_step( contrast.low, kDeepRange );
	const auto high = pvue::contrast_step( contrast.high, kDeepRange );
	require( low == deep_value( 1, 0, 0 ) && high <= deep_value( 1, 59, 59 ) && high >= deep_value( 1, 56, 56 ),
		std::format( "Auto gave {} to {}", low, high ) );
	require( !pvue::frame_auto_contrast( frame, { -40, -40, 20, 20, 0.5 }, &contrast ), "Auto read beyond the slide" );
}


// With a profile the window maps its output, so Auto spans that output.
void test_frame_auto_contrast_reads_the_profile_output ()
{
	if (!pvue::kIccSupported) return;
	auto slides = Slides( "icc_rgb8.ptf" );
	auto info = pyra_plane_info{};
	info.struct_size = sizeof( info );
	pyra_get_plane_info( slides.native, 0, &info, nullptr );
	const auto view = pvue::ViewRect{ 300, 0, 8, 8, info.native_mpp };
	const auto raw = rendered( slides.native, { pvue::DisplayKind::None, { 0 } }, view, false );
	const auto managed = rendered( slides.native, { pvue::DisplayKind::None, { 0 } }, view, true );
	require( raw.rgba != managed.rgba, "the profile changed nothing here" );
	auto contrast = pvue::Contrast{};
	require( pvue::frame_auto_contrast( managed, view, &contrast ), "Auto failed" );
	const auto low = pvue::contrast_step( contrast.low, 255 ), high = pvue::contrast_step( contrast.high, 255 );
	require( low <= managed.rgba[0] && managed.rgba[0] <= high,
		std::format( "Auto gave {} to {} around {}", low, high, managed.rgba[0] ) );
}

} // namespace


bool run_frame_content_tests ()
{
	auto passed = true;
	passed &= run_case( "test_recolour_frame_equals_render", test_recolour_frame_equals_render );
	passed &= run_case( "test_contrast_maps_samples", test_contrast_maps_samples );
	passed &= run_case( "test_frame_pixel_text_native", test_frame_pixel_text_native );
	passed &= run_case( "test_frame_pixel_text_coarse_is_marked", test_frame_pixel_text_coarse_is_marked );
	passed &= run_case( "test_frame_pixel_text_outside_is_empty", test_frame_pixel_text_outside_is_empty );
	passed &= run_case( "test_frame_incomplete_answers_nothing", test_frame_incomplete_answers_nothing );
	passed &= run_case( "test_frame_auto_contrast_visible_part", test_frame_auto_contrast_visible_part );
	passed &= run_case( "test_frame_auto_contrast_reads_the_profile_output",
		test_frame_auto_contrast_reads_the_profile_output );
	return passed;
}
