// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// Pvue's contrast controls against tests/vectors/contrast.txt, the cases
// web/pvue_view_test.cjs checks on the JS twin (Pvue.contrastRules), and Auto.

#include "pvue/contrast.h"
#include "vectors.h"

#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

bool run_case ( const char *name, void ( *test )() );

namespace {

namespace pvue = pyra::pvue;
using pyra::pvue::test::near;
using pyra::pvue::test::read_vectors;

void require ( bool condition, const std::string &message )
{
	if (!condition) throw std::runtime_error( message );
}


void test_contrast_control_vectors ()
{
	constexpr auto kFile = "contrast.txt";
	for (const auto &v : read_vectors( kFile, "step" ))
		require( pvue::contrast_step( v.number( 0 ), int( v.number( 1 ) ) ) == int( v.results()[0] ), "failed: " + v.line );
	for (const auto *kind : { "low", "high" })
		for (const auto &v : read_vectors( kFile, kind )) {
			const auto steps = int( v.number( 2 ) );
			auto contrast = pvue::Contrast{ v.number( 0 ) / steps, v.number( 1 ) / steps, 1 };
			contrast = v.kind == "low" ? pvue::contrast_with_low( contrast, int( v.number( 3 ) ), steps )
				: pvue::contrast_with_high( contrast, int( v.number( 3 ) ), steps );
			const auto expected = v.results();
			require( pvue::contrast_step( contrast.low, steps ) == int( expected[0] ) &&
				pvue::contrast_step( contrast.high, steps ) == int( expected[1] ) && pvue::contrast_valid( contrast ),
				"failed: " + v.line );
		}
	for (const auto *kind : { "gamma", "gamma_drag" })
		for (const auto &v : read_vectors( kFile, kind )) {
			const auto contrast = pvue::contrast_with_gamma( {}, int( v.number( 0 ) ), v.kind == "gamma_drag" );
			require( near( contrast.gamma, v.results()[0] ) && pvue::contrast_valid( contrast ), "failed: " + v.line );
		}
	for (const auto &v : read_vectors( kFile, "gamma_step" ))
		require( pvue::gamma_step( v.number( 0 ) ) == int( v.results()[0] ), "failed: " + v.line );
}


void test_contrast_text_vectors ()
{
	for (const auto &v : read_vectors( "contrast.txt", "value_text" ))
		require( pvue::contrast_text( int( v.number( 0 ) ), { int( v.number( 1 ) ), v.number( 2 ) != 0 } ) == v.result,
			"failed: " + v.line );
	for (const auto &v : read_vectors( "contrast.txt", "gamma_text" ))
		require( pvue::gamma_text( v.number( 0 ) ) == v.result, "failed: " + v.line );
	const auto json = pvue::contrast_json();
	auto keys = std::set<std::string>{};
	for (const auto &v : read_vectors( "contrast.txt", "text" )) {
		auto found = false;
		for (auto i = 0; i < int( pvue::ViewText::Count ) && !found; ++i)
			found = v.words[0] == pvue::view_text_key( pvue::ViewText( i ) ) &&
				v.result == pvue::view_text( pvue::ViewText( i ) );
		require( found, "no such text: " + v.line );
		require( json.find( "\"" + v.words[0] + "\":\"" + v.result ) != std::string::npos, "not in contrast_json: " + v.line );
		keys.insert( v.words[0] );
	}
	require( keys.size() == size_t( pvue::ViewText::Count ), "a text has no vector" );
	for (const auto *bound : { "\"gamma_steps\":70", "\"gamma_stops\":[0.45,1,2.2222222222222223]", "\"gamma_stick_steps\":4" })
		require( json.find( bound ) != std::string::npos, std::string( "contrast_json lacks " ) + bound + ": " + json );
}


void test_contrast_scale_by_format ()
{
	const auto grey = pvue::contrast_scale( PYRA_PIXEL_GRAY16, 4095, false );
	require( grey.steps == 4095 && !grey.percent, "a 12-bit plane does not read in sample values" );
	require( pvue::contrast_scale( PYRA_PIXEL_GRAY16, 4095, true ).percent, "a composite does not read in percent" );
	require( pvue::contrast_scale( PYRA_PIXEL_FLOAT32, 1, false ).percent, "float samples do not read in percent" );
	require( pvue::contrast_scale( PYRA_PIXEL_GRAY8, std::numeric_limits<double>::quiet_NaN(), false ).percent,
		"an unknown range is not read in percent" );
}


void test_contrast_valid_bounds ()
{
	const auto nan = std::numeric_limits<double>::quiet_NaN();
	require( pvue::contrast_valid( {} ), "the default contrast is refused" );
	for (const auto &bad : { pvue::Contrast{ 0.5, 0.5, 1 }, pvue::Contrast{ 0.6, 0.5, 1 }, pvue::Contrast{ -0.1, 1, 1 },
		pvue::Contrast{ 0, 1.1, 1 }, pvue::Contrast{ 0, 1, 0 }, pvue::Contrast{ 0, 1, 6 }, pvue::Contrast{ nan, 1, 1 },
		pvue::Contrast{ 0, 1, nan } })
		require( !pvue::contrast_valid( bad ), "an invalid contrast was accepted" );
}


template <typename Sample>
pyra_image_layout grey_layout ( uint32_t width, uint32_t height )
{
	auto layout = pyra_image_layout{};
	layout.pixel_format = sizeof( Sample ) == 1 ? PYRA_PIXEL_GRAY8 : sizeof( Sample ) == 2 ? PYRA_PIXEL_GRAY16
		: PYRA_PIXEL_FLOAT32;
	layout.width = width;
	layout.height = height;
	layout.row_stride_bytes = width * sizeof( Sample );
	return layout;
}


template <typename Sample>
pvue::Contrast auto_of ( const std::vector<Sample> &samples, uint32_t width, double range, uint32_t x0, uint32_t x1 )
{
	const auto height = uint32_t( samples.size() / width );
	auto gathered = pvue::AutoContrast{};
	gathered.add( reinterpret_cast<const unsigned char *>( samples.data() ), grey_layout<Sample>( width, height ), range,
		x0, 0, x1, height );
	auto contrast = pvue::Contrast{ 0, 1, 2 };
	require( gathered.result( int( range ), &contrast ), "Auto found no sample" );
	require( contrast.gamma == 2, "Auto changed gamma" );
	return contrast;
}


void test_auto_contrast_ignores_hot_pixels ()
{
//	A ramp 1000..1999 over 100 x 100, five hot and five dead pixels: 0.05 % each.
	auto samples = std::vector<uint16_t>( 10000 );
	for (size_t i = 0; i < samples.size(); ++i)
		samples[i] = uint16_t( 1000 + i / 10 );
	for (auto i = 0; i < 5; ++i) {
		samples[size_t( 500 + i * 1000 )] = 4095;
		samples[size_t( 700 + i * 1000 )] = 0;
	}
	const auto contrast = auto_of( samples, 100, 4095, 0, 100 );
	const auto low = pvue::contrast_step( contrast.low, 4095 );
	const auto high = pvue::contrast_step( contrast.high, 4095 );
	require( low >= 1000 && low <= 1002 && high >= 1997 && high <= 1999,
		"Auto gave " + std::to_string( low ) + " to " + std::to_string( high ) );
}


void test_auto_contrast_only_the_rectangle ()
{
//	The left half dark, the right half 200: the right half alone is flat there.
	auto samples = std::vector<uint8_t>( 100 * 20 );
	for (size_t i = 0; i < samples.size(); ++i)
		samples[i] = i % 100 < 50 ? 0 : 200;
	const auto all = auto_of( samples, 100, 255, 0, 100 );
	require( pvue::contrast_step( all.low, 255 ) == 0 && pvue::contrast_step( all.high, 255 ) == 200, "Auto misses a half" );
	const auto right = auto_of( samples, 100, 255, 50, 100 );
	require( pvue::contrast_step( right.high, 255 ) - pvue::contrast_step( right.low, 255 ) == 1 &&
		pvue::contrast_step( right.low, 255 ) == 200, "a flat view gave no window at its value" );
}


void test_auto_contrast_without_samples ()
{
	auto contrast = pvue::Contrast{};
	require( !pvue::AutoContrast{}.result( 255, &contrast ) && contrast.neutral(), "Auto invented a window" );
	const auto samples = std::vector<float>( 4, std::numeric_limits<float>::quiet_NaN() );
	auto gathered = pvue::AutoContrast{};
	gathered.add( reinterpret_cast<const unsigned char *>( samples.data() ), grey_layout<float>( 2, 2 ), 1, 0, 0, 2, 2 );
	require( !gathered.result( 1000, &contrast ), "Auto counted samples that are not numbers" );
}

} // namespace


bool run_contrast_tests ()
{
	auto passed = true;
	passed &= run_case( "test_contrast_control_vectors", test_contrast_control_vectors );
	passed &= run_case( "test_contrast_text_vectors", test_contrast_text_vectors );
	passed &= run_case( "test_contrast_scale_by_format", test_contrast_scale_by_format );
	passed &= run_case( "test_contrast_valid_bounds", test_contrast_valid_bounds );
	passed &= run_case( "test_auto_contrast_ignores_hot_pixels", test_auto_contrast_ignores_hot_pixels );
	passed &= run_case( "test_auto_contrast_only_the_rectangle", test_auto_contrast_only_the_rectangle );
	passed &= run_case( "test_auto_contrast_without_samples", test_auto_contrast_without_samples );
	return passed;
}
