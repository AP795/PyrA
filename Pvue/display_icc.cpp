// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "display_icc.h"

#include <skcms.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace pyra::pvue {

namespace {

// A profile is baked once into a grid of sRGB values over its RGB cube and
// displayed by tetrahedral interpolation. kIccLutGrid nodes per axis decide the
// accuracy (within one 8-bit code of skcms) and the size (G^3 x 3 x 2 bytes).
// Nodes sit at (k / (G - 1))^kShaperGamma of the sample range, dense towards
// black: a linear-light source ends in the steep sRGB toe there, which evenly
// spaced nodes miss by up to ten codes.
constexpr auto kIccLutGrid = 33;
constexpr auto kShaperGamma = 2.2;
constexpr auto kIccLutCacheEntries = size_t{ 4 };
// Row threads of one conversion, and the fewest rows worth a thread.
constexpr auto kIccMaxThreads = 8u;
constexpr auto kIccRowsPerThread = 64u;
// Fraction bits of a grid coordinate, and of a stored node value (8.8 sRGB code).
constexpr auto kCoordBits = 8;
constexpr auto kNodeBits = 8;
constexpr auto kCoordOne = 1 << kCoordBits;
constexpr auto kResultShift = kCoordBits + kNodeBits;
constexpr auto kResultRound = 1 << ( kResultShift - 1 );
constexpr auto kNodeScale = 255.0f * ( 1 << kNodeBits );
constexpr auto kGridSpan = kIccLutGrid - 1;
constexpr auto kStrideB = 3;
constexpr auto kStrideG = kIccLutGrid * kStrideB;
constexpr auto kStrideR = kIccLutGrid * kStrideG;
// A grid coordinate packed with its axis stride (fraction order is the sort key).
constexpr auto kStrideBits = 16;
constexpr auto kStrideMask = ( 1 << kStrideBits ) - 1;
static_assert( kStrideR <= kStrideMask, "Grid strides must fit the packed coordinate" );
// Entries of the normalised-sample coordinate table (16-bit sample precision).
constexpr auto kUnitSteps = 65535;


struct IccLut {
	std::vector<uint16_t> nodes;		// R-major RGB, kNodeBits fraction bits
};


struct CachedLut {
	std::vector<uint8_t> profile;
	std::shared_ptr<const IccLut> lut;
};


bool parse_rgb_profile ( const uint8_t *bytes, size_t size, skcms_ICCProfile *profile )
{
	return bytes && skcms_Parse( bytes, size, profile ) && profile->data_color_space == skcms_Signature_RGB;
}


bool to_srgb ( const void *source, skcms_PixelFormat format, const skcms_ICCProfile &profile,
	void *out, skcms_PixelFormat out_format, size_t count )
{
	return skcms_Transform( source, format, skcms_AlphaFormat_Opaque, &profile,
		out, out_format, skcms_AlphaFormat_Opaque, skcms_sRGB_profile(), count );
}


float node_value ( int node )
{
	return float( std::pow( double( node ) / kGridSpan, kShaperGamma ) );
}


std::shared_ptr<const IccLut> bake_lut ( const uint8_t *bytes, size_t size )
{
	auto profile = skcms_ICCProfile{};
	if (!parse_rgb_profile( bytes, size, &profile ))
		return nullptr;
	constexpr auto kNodes = size_t( kIccLutGrid ) * kIccLutGrid * kIccLutGrid;
	auto grid = std::vector<float>( kNodes * 3 );
	auto *node = grid.data();
	for (auto r = 0; r < kIccLutGrid; ++r)
		for (auto g = 0; g < kIccLutGrid; ++g)
			for (auto b = 0; b < kIccLutGrid; ++b) {
				*node++ = node_value( r );
				*node++ = node_value( g );
				*node++ = node_value( b );
			}
	auto srgb = std::vector<float>( grid.size() );
	if (!to_srgb( grid.data(), skcms_PixelFormat_RGB_fff, profile, srgb.data(), skcms_PixelFormat_RGB_fff, kNodes ))
		return nullptr;
	auto lut = std::make_shared<IccLut>();
	lut->nodes.resize( srgb.size() );
	std::transform( srgb.begin(), srgb.end(), lut->nodes.begin(), [] ( float value ) {
		return uint16_t( std::lround( std::clamp( value, 0.0f, 1.0f ) * kNodeScale ) );
	} );
	return lut;
}


// The baked table of a profile, from a small process-wide cache: every viewer
// and server session shares it, whatever Frame it renders into.
std::shared_ptr<const IccLut> profile_lut ( const uint8_t *bytes, size_t size )
{
	static std::mutex mutex;
	static std::vector<CachedLut> cache;
	static size_t next = 0;
	auto guard = std::scoped_lock( mutex );
	for (const auto &entry : cache)
		if (entry.profile.size() == size && std::memcmp( entry.profile.data(), bytes, size ) == 0)
			return entry.lut;
	auto lut = bake_lut( bytes, size );
	if (!lut)
		return nullptr;
	auto entry = CachedLut{ std::vector<uint8_t>( bytes, bytes + size ), lut };
	if (cache.size() < kIccLutCacheEntries)
		cache.push_back( std::move( entry ) );
	else
		cache[next++ % kIccLutCacheEntries] = std::move( entry );
	return lut;
}


// A grid coordinate of a sample in [0, 1], in 1/kCoordOne steps of node spacing.
int grid_coord ( double unit )
{
	const auto shaped = std::pow( std::clamp( unit, 0.0, 1.0 ), 1.0 / kShaperGamma );
	return int( shaped * ( kGridSpan * kCoordOne ) + 0.5 );
}


// Grid coordinates of every 16-bit step of a normalised sample.
const std::vector<uint16_t> &unit_coords ()
{
	static const auto table = [] {
		auto coords = std::vector<uint16_t>( kUnitSteps + 1 );
		for (auto i = 0; i <= kUnitSteps; ++i)
			coords[i] = uint16_t( grid_coord( double( i ) / kUnitSteps ) );
		return coords;
	}();
	return table;
}


struct Axis {
	int offset;		// node offset into the grid
	int key;		// fraction << kStrideBits | stride
};


Axis axis ( int coord, int stride )
{
	const auto node = std::min( coord >> kCoordBits, kGridSpan - 1 );
	return { node * stride, ( coord - node * kCoordOne ) << kStrideBits | stride };
}


// Tetrahedral interpolation: the cube's diagonal walked along the axes in
// decreasing fraction order, each corner weighted by a fraction difference.
// The order comes from a min/max network, without data-dependent branches.
void interpolate ( const uint16_t *nodes, int r, int g, int b, unsigned char *out )
{
	const auto ar = axis( r, kStrideR );
	const auto ag = axis( g, kStrideG );
	const auto ab = axis( b, kStrideB );
	const auto hi = std::max( ar.key, ag.key );
	const auto lo = std::min( ar.key, ag.key );
	const auto lo_hi = std::max( lo, ab.key );
	const auto k2 = std::min( lo, ab.key );
	const auto k0 = std::max( hi, lo_hi );
	const auto k1 = std::min( hi, lo_hi );
	const auto *c0 = nodes + ar.offset + ag.offset + ab.offset;
	const auto *c1 = c0 + ( k0 & kStrideMask );
	const auto *c2 = c1 + ( k1 & kStrideMask );
	const auto *c3 = c0 + kStrideR + kStrideG + kStrideB;
	const auto f0 = k0 >> kStrideBits;
	const auto f1 = k1 >> kStrideBits;
	const auto f2 = k2 >> kStrideBits;
	const auto w0 = kCoordOne - f0;
	const auto w1 = f0 - f1;
	const auto w2 = f1 - f2;
	for (auto c = 0; c < 3; ++c)
		out[c] = uint8_t( ( c0[c] * w0 + c1[c] * w1 + c2[c] * w2 + c3[c] * f2 + kResultRound ) >> kResultShift );
}


// The displayed pixel composited on black by its coverage, as an opaque RGBA.
void finish_pixel ( unsigned char *out, uint8_t alpha )
{
	if (alpha != 255)
		for (auto c = 0; c < 3; ++c)
			out[c] = uint8_t( ( out[c] * alpha + 127 ) / 255 );
	out[3] = 255;
}


void black_pixel ( unsigned char *out )
{
	out[0] = out[1] = out[2] = 0;
	out[3] = 255;
}


// Grid coordinates of the 8-bit sample values.
const std::array<int, 256> &byte_coords ()
{
	static const auto table = [] {
		auto coords = std::array<int, 256>{};
		for (auto v = 0; v < 256; ++v)
			coords[v] = grid_coord( v / 255.0 );
		return coords;
	}();
	return table;
}


// Rows [first, last) of 8-bit samples at full range, not premultiplied.
void display_rgb8 ( const IccLut &lut, const unsigned char *source, const pyra_image_layout &layout,
	const uint8_t *coverage, unsigned char *out, uint32_t first, uint32_t last )
{
	const auto &coords = byte_coords();
	const auto *nodes = lut.nodes.data();
	for (auto y = first; y < last; ++y) {
		const auto *samples = source + size_t( y ) * layout.row_stride_bytes;
		const auto offset = size_t( y ) * layout.width;
		auto *pixel = out + offset * 4;
		for (auto x = 0u; x < layout.width; ++x, samples += 3, pixel += 4) {
			const auto alpha = coverage ? coverage[offset + x] : uint8_t{ 255 };
			if (!alpha) {
				black_pixel( pixel );
				continue;
			}
			interpolate( nodes, coords[samples[0]], coords[samples[1]], coords[samples[2]], pixel );
			finish_pixel( pixel, alpha );
		}
	}
}


float rgb_sample ( const unsigned char *row, bool deep, size_t index )
{
	if (!deep)
		return row[index];
	auto value = uint16_t{};
	std::memcpy( &value, row + index * sizeof( value ), sizeof( value ) );
	return value;
}


// Rows [first, last) of any range, 16-bit or premultiplied samples, normalised
// per pixel.
void display_general ( const IccLut &lut, const unsigned char *source, const pyra_image_layout &layout,
	const pyra_image_color_info &color, unsigned char *out, uint32_t first, uint32_t last )
{
	const auto deep = layout.pixel_format == PYRA_PIXEL_RGB16;
	const auto range = color.max_sample_value;
	const auto *nodes = lut.nodes.data();
	const auto *coords = unit_coords().data();
	const auto coord = [coords] ( float unit ) {
		return int( coords[int( std::clamp( unit, 0.0f, 1.0f ) * kUnitSteps + 0.5f )] );
	};
	for (auto y = first; y < last; ++y) {
		const auto *samples = source + size_t( y ) * layout.row_stride_bytes;
		const auto offset = size_t( y ) * layout.width;
		auto *pixel = out + offset * 4;
		for (auto x = 0u; x < layout.width; ++x, pixel += 4) {
			const auto alpha = color.coverage ? color.coverage[offset + x] : uint8_t{ 255 };
			if (!alpha) {
				black_pixel( pixel );
				continue;
			}
			const auto scale = float( 1.0 / ( range * ( color.premultiplied ? alpha / 255.0 : 1.0 ) ) );
			const auto i = size_t( x ) * 3;
			interpolate( nodes, coord( rgb_sample( samples, deep, i ) * scale ),
				coord( rgb_sample( samples, deep, i + 1 ) * scale ), coord( rgb_sample( samples, deep, i + 2 ) * scale ), pixel );
			finish_pixel( pixel, alpha );
		}
	}
}


// work(first, last) over blocks of at least kIccRowsPerThread rows, on up to
// kIccMaxThreads threads (the caller's among them). Single-threaded in
// WebAssembly: its fixed pthread pool belongs to the tile decoders, and a
// thread beyond it would wait for the browser to start one.
template <typename Work>
void for_row_blocks ( uint32_t rows, const Work &work )
{
#if defined(__EMSCRIPTEN__)
	work( 0u, rows );
#else
	const auto hardware = std::max( 1u, std::thread::hardware_concurrency() );
	const auto blocks = std::min( { hardware, kIccMaxThreads, std::max( 1u, rows / kIccRowsPerThread ) } );
	if (blocks <= 1) {
		work( 0u, rows );
		return;
	}
	const auto row_of = [rows, blocks] ( uint32_t block ) { return uint32_t( uint64_t( rows ) * block / blocks ); };
	auto threads = std::vector<std::jthread>{};
	threads.reserve( blocks - 1 );
	for (auto block = 1u; block < blocks; ++block)
		threads.emplace_back( [&work, first = row_of( block ), last = row_of( block + 1 )] { work( first, last ); } );
	work( 0u, row_of( 1 ) );
#endif
}

} // namespace


bool usable_icc_profile ( const uint8_t *bytes, size_t size )
{
	auto profile = skcms_ICCProfile{};
	const unsigned char sample[3] = {};
	unsigned char out[4] = {};
	return parse_rgb_profile( bytes, size, &profile ) &&
		to_srgb( sample, skcms_PixelFormat_RGB_888, profile, out, skcms_PixelFormat_RGBA_8888, 1 );
}


bool display_icc_rgba ( const unsigned char *source, const pyra_image_layout &layout,
	const pyra_image_color_info &color, unsigned char *out )
{
	const auto range = color.max_sample_value;
	if (!color.icc_profile || !std::isfinite( range ) || range <= 0)
		return false;
	const auto lut = profile_lut( color.icc_profile, color.icc_profile_size );
	if (!lut)
		return false;
	const auto rgb8 = layout.pixel_format != PYRA_PIXEL_RGB16 && range == 255 && !color.premultiplied;
// The coordinate tables are built once, here, before the row threads read them.
	if (rgb8)
		(void)byte_coords();
	else
		(void)unit_coords();
	for_row_blocks( layout.height, [&] ( uint32_t first, uint32_t last ) {
		if (rgb8)
			display_rgb8( *lut, source, layout, color.coverage, out, first, last );
		else
			display_general( *lut, source, layout, color, out, first, last );
	} );
	return true;
}

} // namespace pyra::pvue
