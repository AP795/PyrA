// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// display_icc_rgba against a direct skcms conversion: the embedded ICC fixture
// profile written by pyra_standalone (write_icc_fixtures) and matrix/TRC
// profiles built here with chosen gammas.

#include "display_icc.h"
#include "display_rgba.h"

#include <pyra/pyra.h>
#include <skcms.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

bool run_case ( const char *name, void ( *test )() );

namespace {

std::filesystem::path g_output;

// Largest difference allowed against skcms, per 8-bit component.
constexpr auto kIccTolerance = 1;
// A coverage-scaled or premultiplied pixel rounds once more.
constexpr auto kIccScaledTolerance = 2;
// Samples per axis of the 8-bit cube compared with skcms (0, 3, ... 255).
constexpr auto kCubeStride = 3;
constexpr auto kCubeSide = 255 / kCubeStride + 1;
// Samples per axis of the 16-bit cube.
constexpr auto kDeepSide = 37;
constexpr auto kTimingWidth = 1920u;
constexpr auto kTimingHeight = 1080u;
constexpr auto kTimingRuns = 20;


void require ( bool condition, const std::string &message )
{
	if (!condition) throw std::runtime_error( message );
}


void put32 ( std::vector<uint8_t> *bytes, size_t pos, uint32_t value )
{
	for (auto i = 0; i < 4; ++i)
		( *bytes )[pos + i] = uint8_t( value >> ( 24 - 8 * i ) );
}


void put_tag ( std::vector<uint8_t> *bytes, size_t pos, const char *signature )
{
	std::memcpy( bytes->data() + pos, signature, 4 );
}


uint32_t s15fixed16 ( double value )
{
	return uint32_t( int32_t( std::lround( value * 65536 ) ) );
}


// An ICC v2 display profile with sRGB primaries (D50-adapted) and one gamma
// curve shared by R, G and B.
std::vector<uint8_t> gamma_profile ( double gamma )
{
	constexpr double kPrimaries[3][3] = {
		{ 0.4360747, 0.2225045, 0.0139322 },
		{ 0.3850649, 0.7168786, 0.0971045 },
		{ 0.1430804, 0.0606169, 0.7141733 } };
	constexpr auto kHeader = size_t{ 128 };
	constexpr auto kTags = 6u;
	constexpr auto kXyzSize = size_t{ 20 };
	constexpr auto kCurvSize = size_t{ 14 };
	const auto data = kHeader + 4 + kTags * 12;
	const auto curv = data + 3 * kXyzSize;
	auto bytes = std::vector<uint8_t>( ( curv + kCurvSize + 3 ) / 4 * 4 );
	put32( &bytes, 0, uint32_t( bytes.size() ) );
	put32( &bytes, 8, 0x02100000 );
	put_tag( &bytes, 12, "mntr" );
	put_tag( &bytes, 16, "RGB " );
	put_tag( &bytes, 20, "XYZ " );
	put_tag( &bytes, 36, "acsp" );
	put32( &bytes, 68, s15fixed16( 0.9642 ) );
	put32( &bytes, 72, s15fixed16( 1.0 ) );
	put32( &bytes, 76, s15fixed16( 0.8249 ) );
	put32( &bytes, kHeader, kTags );
	const char *xyz_tags[3] = { "rXYZ", "gXYZ", "bXYZ" };
	const char *trc_tags[3] = { "rTRC", "gTRC", "bTRC" };
	for (auto c = 0u; c < 3; ++c) {
		const auto entry = kHeader + 4 + c * 24;
		const auto xyz = data + c * kXyzSize;
		put_tag( &bytes, entry, xyz_tags[c] );
		put32( &bytes, entry + 4, uint32_t( xyz ) );
		put32( &bytes, entry + 8, uint32_t( kXyzSize ) );
		put_tag( &bytes, entry + 12, trc_tags[c] );
		put32( &bytes, entry + 16, uint32_t( curv ) );
		put32( &bytes, entry + 20, uint32_t( kCurvSize ) );
		put_tag( &bytes, xyz, "XYZ " );
		for (auto k = 0u; k < 3; ++k)
			put32( &bytes, xyz + 8 + 4 * k, s15fixed16( kPrimaries[c][k] ) );
	}
	put_tag( &bytes, curv, "curv" );
	put32( &bytes, curv + 8, 1 );
	const auto fixed = uint16_t( std::lround( gamma * 256 ) );
	bytes[curv + 12] = uint8_t( fixed >> 8 );
	bytes[curv + 13] = uint8_t( fixed );
	return bytes;
}


// The profile pyra_standalone embeds in icc_rgb8.ptf.
std::vector<uint8_t> fixture_profile ()
{
	auto *context = static_cast<pyra_context *>( nullptr );
	require( pyra_context_create( nullptr, &context, nullptr ) == PYRA_OK, "context failed" );
	auto *wsi = static_cast<pyra_wsi *>( nullptr );
	const auto path = ( g_output / "icc_rgb8.ptf" ).u8string();
	auto profile = std::vector<uint8_t>{};
	if (pyra_open( context, reinterpret_cast<const char *>( path.c_str() ), &wsi, nullptr ) == PYRA_OK) {
		const uint8_t *bytes = nullptr;
		auto size = size_t{};
		if (pyra_get_level_icc_profile( wsi, 0, 0, &bytes, &size, nullptr ) == PYRA_OK && bytes)
			profile.assign( bytes, bytes + size );
		pyra_close( wsi, nullptr );
	}
	pyra_context_destroy( context, nullptr );
	require( !profile.empty(), "icc_rgb8.ptf has no profile (run pyra_standalone first)" );
	return profile;
}


struct NamedProfile {
	std::string name;
	std::vector<uint8_t> bytes;
};


std::vector<NamedProfile> test_profiles ()
{
	return { { "fixture", fixture_profile() }, { "gamma 1.0", gamma_profile( 1.0 ) },
		{ "gamma 1.8", gamma_profile( 1.8 ) }, { "gamma 2.2", gamma_profile( 2.2 ) } };
}


skcms_ICCProfile parsed ( const std::vector<uint8_t> &bytes )
{
	auto profile = skcms_ICCProfile{};
	require( skcms_Parse( bytes.data(), bytes.size(), &profile ), "skcms cannot parse the test profile" );
	return profile;
}


// Direct skcms conversion, the reference display_icc_rgba is held to.
std::vector<unsigned char> skcms_reference ( const void *source, skcms_PixelFormat format,
	const std::vector<uint8_t> &bytes, size_t count )
{
	const auto profile = parsed( bytes );
	auto out = std::vector<unsigned char>( count * 4 );
	require( skcms_Transform( source, format, skcms_AlphaFormat_Opaque, &profile, out.data(),
		skcms_PixelFormat_RGBA_8888, skcms_AlphaFormat_Opaque, skcms_sRGB_profile(), count ),
		"skcms reference transform failed" );
	return out;
}


struct Raster {
	std::vector<unsigned char> samples;
	std::vector<uint8_t> coverage;
	pyra_image_layout layout{};
};


Raster rgb8_raster ( uint32_t width, uint32_t height )
{
	auto raster = Raster{};
	raster.layout.struct_size = sizeof( raster.layout );
	raster.layout.pixel_format = PYRA_PIXEL_RGB8;
	raster.layout.width = width;
	raster.layout.height = height;
	raster.layout.row_stride_bytes = size_t( width ) * 3;
	raster.samples.resize( raster.layout.row_stride_bytes * height );
	raster.coverage.assign( size_t( width ) * height, 255 );
	return raster;
}


std::vector<unsigned char> convert ( const Raster &raster, const std::vector<uint8_t> &profile, double range,
	bool premultiplied = false )
{
	auto color = pyra_image_color_info{};
	color.struct_size = sizeof( color );
	color.coverage = const_cast<uint8_t *>( raster.coverage.data() );
	color.coverage_capacity_bytes = raster.coverage.size();
	color.icc_profile = profile.data();
	color.icc_profile_size = profile.size();
	color.max_sample_value = range;
	color.premultiplied = premultiplied ? 1 : 0;
	auto out = std::vector<unsigned char>( size_t( raster.layout.width ) * raster.layout.height * 4 );
	require( pyra::pvue::display_icc_rgba( raster.samples.data(), raster.layout, color, out.data() ),
		"display_icc_rgba refused the profile" );
	return out;
}


void require_close ( const std::vector<unsigned char> &actual, const std::vector<unsigned char> &expected,
	int tolerance, const std::string &what )
{
	require( actual.size() == expected.size(), what + ": size differs" );
	auto worst = 0;
	auto at = size_t{};
	for (auto i = size_t{}; i < actual.size(); ++i) {
		const auto difference = std::abs( int( actual[i] ) - int( expected[i] ) );
		if (difference > worst) {
			worst = difference;
			at = i;
		}
	}
	require( worst <= tolerance, std::format( "{}: pixel {} component {} is {} rather than {}", what, at / 4, at % 4,
		actual[at], expected[at] ) );
}


void test_display_icc_lut_matches_skcms ()
{
	auto raster = rgb8_raster( kCubeSide * kCubeSide, kCubeSide );
	auto *sample = raster.samples.data();
	for (auto r = 0; r < kCubeSide; ++r)
		for (auto g = 0; g < kCubeSide; ++g)
			for (auto b = 0; b < kCubeSide; ++b) {
				*sample++ = uint8_t( r * kCubeStride );
				*sample++ = uint8_t( g * kCubeStride );
				*sample++ = uint8_t( b * kCubeStride );
			}
	const auto count = raster.coverage.size();
	for (const auto &profile : test_profiles())
		require_close( convert( raster, profile.bytes, 255 ),
			skcms_reference( raster.samples.data(), skcms_PixelFormat_RGB_888, profile.bytes, count ),
			kIccTolerance, profile.name );
}


void test_display_icc_deep_matches_skcms ()
{
	auto raster = Raster{};
	raster.layout.struct_size = sizeof( raster.layout );
	raster.layout.pixel_format = PYRA_PIXEL_RGB16;
	raster.layout.width = kDeepSide * kDeepSide;
	raster.layout.height = kDeepSide;
	raster.layout.row_stride_bytes = size_t( raster.layout.width ) * 3 * sizeof( uint16_t );
	const auto count = size_t( raster.layout.width ) * raster.layout.height;
	raster.samples.resize( count * 3 * sizeof( uint16_t ) );
	raster.coverage.assign( count, 255 );
	auto values = std::vector<uint16_t>( count * 3 );
	auto normalized = std::vector<float>( count * 3 );
	const auto level = [] ( int i ) { return uint16_t( std::lround( 65535.0 * i / ( kDeepSide - 1 ) ) ); };
	auto i = size_t{};
	for (auto r = 0; r < kDeepSide; ++r)
		for (auto g = 0; g < kDeepSide; ++g)
			for (auto b = 0; b < kDeepSide; ++b)
				for (const auto v : { level( r ), level( g ), level( b ) }) {
					values[i] = v;
					normalized[i++] = float( v / 65535.0 );
				}
	std::memcpy( raster.samples.data(), values.data(), raster.samples.size() );
	for (const auto &profile : test_profiles())
		require_close( convert( raster, profile.bytes, 65535 ),
			skcms_reference( normalized.data(), skcms_PixelFormat_RGB_fff, profile.bytes, count ),
			kIccTolerance, profile.name );
}


void test_display_icc_coverage_scales_to_black ()
{
	const auto profile = gamma_profile( 1.8 );
	auto raster = rgb8_raster( 3, 1 );
	std::fill( raster.samples.begin(), raster.samples.end(), uint8_t{ 200 } );
	raster.coverage = { 0, 128, 255 };
	const auto out = convert( raster, profile, 255 );
	for (auto c = 0; c < 3; ++c) {
		require( out[c] == 0, "uncovered pixel is not black" );
		const auto full = int( out[8 + c] );
		require( std::abs( int( out[4 + c] ) - ( full * 128 + 127 ) / 255 ) <= kIccTolerance,
			"partly covered pixel is not scaled by its coverage" );
	}
	for (auto p = 0; p < 3; ++p)
		require( out[p * 4 + 3] == 255, "output is not opaque" );
}


void test_display_icc_premultiplied_unpremultiplies ()
{
	const auto profile = gamma_profile( 2.2 );
	auto straight = rgb8_raster( 256, 1 );
	auto premultiplied = rgb8_raster( 256, 1 );
	constexpr auto kAlpha = 160;
	for (auto x = 0u; x < 256; ++x)
		for (auto c = 0u; c < 3; ++c) {
			const auto v = ( x + 85 * c ) % 256;
			straight.samples[x * 3 + c] = uint8_t( v );
			premultiplied.samples[x * 3 + c] = uint8_t( ( v * kAlpha + 127 ) / 255 );
		}
	std::fill( straight.coverage.begin(), straight.coverage.end(), uint8_t{ kAlpha } );
	std::fill( premultiplied.coverage.begin(), premultiplied.coverage.end(), uint8_t{ kAlpha } );
	require_close( convert( premultiplied, profile, 255, true ), convert( straight, profile, 255 ),
		kIccScaledTolerance, "premultiplied" );
}


void test_display_icc_frame_timing ()
{
	const auto profile = fixture_profile();
	auto raster = rgb8_raster( kTimingWidth, kTimingHeight );
	for (auto y = 0u; y < kTimingHeight; ++y)
		for (auto x = 0u; x < kTimingWidth; ++x) {
			auto *p = raster.samples.data() + ( size_t( y ) * kTimingWidth + x ) * 3;
			p[0] = uint8_t( x * 255 / ( kTimingWidth - 1 ) );
			p[1] = uint8_t( y * 255 / ( kTimingHeight - 1 ) );
			p[2] = uint8_t( ( x + y ) & 0xff );
		}
	auto color = pyra_image_color_info{};
	color.struct_size = sizeof( color );
	color.coverage = raster.coverage.data();
	color.coverage_capacity_bytes = raster.coverage.size();
	color.icc_profile = profile.data();
	color.icc_profile_size = profile.size();
	color.max_sample_value = 255;
	auto out = std::vector<unsigned char>( raster.coverage.size() * 4 );
	const auto median_ms = [&] ( auto &&work ) {
		work();
		auto times = std::vector<double>{};
		for (auto run = 0; run < kTimingRuns; ++run) {
			const auto start = std::chrono::steady_clock::now();
			work();
			times.push_back( std::chrono::duration<double, std::milli>( std::chrono::steady_clock::now() - start ).count() );
		}
		std::sort( times.begin(), times.end() );
		return times[times.size() / 2];
	};
	const auto managed = median_ms( [&] {
		require( pyra::pvue::display_icc_rgba( raster.samples.data(), raster.layout, color, out.data() ),
			"display_icc_rgba refused the profile" );
	} );
	const auto plain = median_ms( [&] {
		pyra::pvue::display_rgba( raster.samples.data(), raster.layout, 255, out.data() );
	} );
	std::cout << std::format( "  {}x{} RGB8, median of {}: display_icc_rgba {:.2f} ms, display_rgba {:.2f} ms\n",
		kTimingWidth, kTimingHeight, kTimingRuns, managed, plain );
}

} // namespace


bool run_display_icc_tests ( const std::filesystem::path &output )
{
	g_output = output;
	auto passed = true;
	passed &= run_case( "test_display_icc_lut_matches_skcms", test_display_icc_lut_matches_skcms );
	passed &= run_case( "test_display_icc_deep_matches_skcms", test_display_icc_deep_matches_skcms );
	passed &= run_case( "test_display_icc_coverage_scales_to_black", test_display_icc_coverage_scales_to_black );
	passed &= run_case( "test_display_icc_premultiplied_unpremultiplies", test_display_icc_premultiplied_unpremultiplies );
	passed &= run_case( "test_display_icc_frame_timing", test_display_icc_frame_timing );
	return passed;
}
