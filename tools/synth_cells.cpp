// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT
// synth_zstack_tif: synthetic bright-field IHC z-stack as plain TIFF files.
//
//   synth_zstack_tif <name> [--size WxH] [--mpp X] [--z N] [--z-step UM]
//       [--focus 0..1] [--nucleus UM] [--spacing UM] [--positive 0..100]
//       [--tumour 0..100] [--lymphocytes 0..100] [--seed N] [--threads N]
//   synth_zstack_tif --help
//
// Writes one RGB 8-bit LZW TIFF (horizontal predictor, 64-row strips) per focal
// plane:
//
//   <name>_p<step>n<nucleus>s<spacing>o<positive%>t<tumour%>l<lymphocytes%>_<zz>.tif
//
// e.g. slide_p1n8s12o30t40l40_00.tif with the defaults. The letters are p = plane
// step (um), n = tumour nucleus diameter (um), s = nucleus spacing (um), o =
// DAB-positive tumour nuclei (%), t = tumour area (%), l = lymphocytes among the
// stromal nuclei (%); numbers keep at most two decimals. A .tif/.tiff ending on
// <name> is dropped. Every parameter, the size, pixel size, focus and seed
// included, is in each file's ImageDescription. Existing files are replaced.
//
//
// Exit code 0 on success, 1 when writing fails, 2 on bad arguments.

#if defined(_MSC_VER) && __has_include(<tif_config.h>)
// The bundled Windows libtiff ships an unconfigured tiffconf.h that needs its
// internal tif_config.h first; installed libtiff packages need only tiffio.h.
#include <tif_config.h>
#endif
#include <tiffio.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <type_traits>
#include <vector>

namespace {

// ---- Limits and defaults ------------------------------

// Each plane is one classic TIFF: 16384^2 RGB8 is 768 MiB raw, which stays below
// 4 GiB even at LZW's worst-case growth.
constexpr int kImageEdgeMax = 16384;
// Rows per strip; also the height of a render canvas.
constexpr int kStripRows = 64;
constexpr int kZLevelsMax = 16;
// Digits of the plane index in the file name; enough for kZLevelsMax - 1.
constexpr int kZDigits = 2;
static_assert( kZLevelsMax <= 100, "kZDigits too small for kZLevelsMax" );
constexpr double kMppMin = 0.05;
constexpr double kMppMax = 10.0;
constexpr double kZStepMinUm = 0.1;
constexpr double kZStepMaxUm = 5.0;
constexpr double kNucleusDiameterMinUm = 3.0;
constexpr double kNucleusDiameterMaxUm = 40.0;
constexpr double kNucleusSpacingMinUm = 4.0;
constexpr double kNucleusSpacingMaxUm = 200.0;
// Fractions are entered and named as percent.
constexpr double kPercent = 100.0;
// Decimals kept in the file-name tag.
constexpr int kTagDecimals = 2;
constexpr int kThreadsMax = 256;
// Upper bound on the rendered-ahead strips held at once.
constexpr size_t kBatchBytes = size_t{ 256 } << 20;
constexpr int kBatchPerThread = 4;
constexpr uint64_t kDefaultSeed = 0x5EED'CE11'2026ull;
constexpr int kChannels = 3;


struct Spec {
	int width = 4096;
	int height = 4096;
	int z_levels = 4;
	double mpp = 0.5;
	uint64_t seed = kDefaultSeed;
	double z_step_um = 1.0;
// 0 = in focus at z 0, 1 = at the last plane.
	double focus_fraction = 5.0 / 12.0;
	double nucleus_diameter_um = 8.0;
	double nucleus_spacing_um = 12.0;
// The three fractions are 0..1 here; the command line takes percent.
	double positive_fraction = 0.3;
	double tumour_fraction = 0.4;
	double lymphocyte_fraction = 0.4;
};



// Stain absorbance vectors, unit length, per unit concentration. DAB is Ruifrok &
// Johnston's; hematoxylin is fitted to the blue nuclei of a real slide, which
// absorb more red than green - greyer than Ruifrok's violet.
struct Od3 {
	float r, g, b;
};
constexpr Od3 kHematoxylin{ 0.750f, 0.600f, 0.280f };
constexpr Od3 kDab{ 0.268f, 0.570f, 0.776f };
// Illumination of an empty field, per channel.
constexpr float kLight[3] = { 250.0f, 249.0f, 247.0f };
// Amplitude of the per-pixel sensor noise, grey levels.
constexpr float kSensorNoise = 1.5f;

// Defocus blur sigma per micron of focus error, and the spread of the cells' own
// depths around the in-focus depth.
constexpr double kDefocusSigmaPerUm = 1.4;
constexpr double kCellDepthSpreadUm = 0.5;
// Defocus blur stops growing here.
constexpr double kBlurSigmaMaxUm = 6.0;
// Gaussian stand-in for the pixel's own footprint, in pixels.
constexpr double kPixelSigma = 0.5;
// Optical blur of an in-focus object, microns.
constexpr double kOpticalSigmaUm = 0.35;

// Tissue layout, microns.
constexpr double kTissueFeatureUm = 500.0;
constexpr double kNestFeatureUm = 140.0;
constexpr double kClusterFeatureUm = 90.0;
constexpr double kFlowFeatureUm = 250.0;
constexpr double kFibreAlongUm = 14.0;
constexpr double kFibreAcrossUm = 1.6;
constexpr double kChromatinUm = 0.9;
// Low-frequency fields are sampled no further apart than this and interpolated.
constexpr double kFieldSampleUm = 16.0;
// Half-width of the soft edge of tumour nests, in nest-field units.
constexpr double kNestEdge = 0.06;
// Positive-cell clustering: contrast window of the cluster field, symmetric
// about 0.5 so the positive rate averages to the requested fraction.
constexpr double kClusterContrast = 0.15;

// Share of the grid squares holding a nucleus inside tumour nests and in stroma.
// The grid pitch is spacing * sqrt(kTumourOccupancy), so a nest holds exactly
// one nucleus per spacing^2.
constexpr double kTumourOccupancy = 0.85;
constexpr double kStromaOccupancy = 0.4;
// Tumour nuclei: semi-major axis spread around its mean, and minor/major ratio.
constexpr double kTumourSizeJitter = 0.18;
constexpr double kTumourAspectMin = 0.7;
// Background positivity of the stromal nuclei.
constexpr double kFibroPositiveRate = 0.04;
constexpr double kLymphoPositiveRate = 0.08;

// Tumour cytoplasm halo radius relative to its nucleus, and its own softness.
constexpr double kHaloScale = 1.9;
constexpr double kHaloSoftUm = 0.8;
// Largest fibroblast semi-axis, microns.
constexpr double kFibroLengthMaxUm = 7.0;

// Field salts, so independent fields do not share a lattice.
enum Salt : uint64_t {
	kSaltTissue = 1, kSaltNest, kSaltCluster, kSaltFlow, kSaltFibre, kSaltChromatin,
	kSaltCell, kSaltSensor
};


uint64_t mix64 ( uint64_t x ) noexcept
{
	x ^= x >> 30;
	x *= 0xBF58476D1CE4E5B9ull;
	x ^= x >> 27;
	x *= 0x94D049BB133111EBull;
	x ^= x >> 31;
	return x;
}


uint64_t hash3 ( uint64_t seed, uint64_t salt, int64_t a, int64_t b ) noexcept
{
	auto h = mix64( seed ^ ( salt * 0x9E3779B97F4A7C15ull ) );
	h = mix64( h ^ ( static_cast<uint64_t>( a ) * 0xD6E8FEB86659FD93ull ) );
	return mix64( h ^ ( static_cast<uint64_t>( b ) * 0xA0761D6478BD642Full ) );
}


double unit ( uint64_t h ) noexcept
{
	return static_cast<double>( h >> 11 ) * ( 1.0 / 9007199254740992.0 );
}


// Smooth value noise in [0, 1) with unit lattice spacing.
double value_noise ( uint64_t seed, uint64_t salt, double x, double y ) noexcept
{
	const auto fx = std::floor( x );
	const auto fy = std::floor( y );
	const auto ix = static_cast<int64_t>( fx );
	const auto iy = static_cast<int64_t>( fy );
	auto tx = x - fx;
	auto ty = y - fy;
	tx = tx * tx * ( 3.0 - 2.0 * tx );
	ty = ty * ty * ( 3.0 - 2.0 * ty );
	const auto v00 = unit( hash3( seed, salt, ix, iy ) );
	const auto v10 = unit( hash3( seed, salt, ix + 1, iy ) );
	const auto v01 = unit( hash3( seed, salt, ix, iy + 1 ) );
	const auto v11 = unit( hash3( seed, salt, ix + 1, iy + 1 ) );
	const auto top = v00 + ( v10 - v00 ) * tx;
	const auto bottom = v01 + ( v11 - v01 ) * tx;
	return top + ( bottom - top ) * ty;
}


double fbm ( uint64_t seed, uint64_t salt, double x, double y, int octaves ) noexcept
{
	auto sum = 0.0;
	auto weight = 0.0;
	auto amplitude = 1.0;
	for (auto i = 0; i < octaves; ++i) {
		sum += amplitude * value_noise( seed, salt + 100 * i, x, y );
		weight += amplitude;
		amplitude *= 0.5;
		x *= 2.03;
		y *= 2.03;
	}
	return sum / weight;
}


double smoothstep ( double lo, double hi, double x ) noexcept
{
	const auto t = std::clamp( ( x - lo ) / ( hi - lo ), 0.0, 1.0 );
	return t * t * ( 3.0 - 2.0 * t );
}


// Quantile of the two-octave fbm used by the nest field. Its distribution does
// not depend on the seed or salt, so one sorted sample serves every slide.
double nest_field_quantile ( double p )
{
	static const auto sorted = [] {
		constexpr auto kSamples = 1 << 16;
		constexpr auto kSpan = 4096.0;
		auto values = std::vector<double>( kSamples );
		for (auto i = 0; i < kSamples; ++i) {
			const auto x = kSpan * unit( hash3( kDefaultSeed, 7, i, 0 ) );
			const auto y = kSpan * unit( hash3( kDefaultSeed, 7, i, 1 ) );
			values[i] = fbm( kDefaultSeed, 11, x, y, 2 );
		}
		std::sort( values.begin(), values.end() );
		return values;
	}();
	const auto at = std::clamp( p, 0.0, 1.0 ) * static_cast<double>( sorted.size() - 1 );
	return sorted[static_cast<size_t>( std::lround( at ) )];
}


// Everything that depends only on the slide, not on the canvas.
struct SlideFrame {
	uint64_t seed = 0;
	double centre_x_um = 0.0;
	double centre_y_um = 0.0;
	double half_diagonal_um = 1.0;
	double focus_um = 0.0;
	double pitch_um = 1.0;
	double tumour_axis_um = 1.0;		// mean tumour semi-major axis
	double reach_um = 0.0;				// largest object extent from its centre
	double positive_fraction = 0.0;
	double tumour_fraction = 0.0;
	double nest_threshold = 0.5;
	double lymphocyte_fraction = 0.0;
};


SlideFrame make_frame ( const Spec &spec )
{
	auto frame = SlideFrame{};
	frame.seed = spec.seed;
	frame.centre_x_um = 0.5 * spec.width * spec.mpp;
	frame.centre_y_um = 0.5 * spec.height * spec.mpp;
	frame.half_diagonal_um = std::max( 1.0, std::hypot( frame.centre_x_um, frame.centre_y_um ) );
	frame.focus_um = spec.focus_fraction * ( spec.z_levels - 1 ) * spec.z_step_um;
	frame.pitch_um = spec.nucleus_spacing_um * std::sqrt( kTumourOccupancy );
// Equivalent diameter 2*sqrt(a*b) with b = a*w, w uniform in [kTumourAspectMin, 1]:
// its mean is 2*a_mean*E[sqrt(w)].
	const auto mean_sqrt_aspect = ( 1.0 - std::pow( kTumourAspectMin, 1.5 ) ) /
		( 1.5 * ( 1.0 - kTumourAspectMin ) );
	frame.tumour_axis_um = 0.5 * spec.nucleus_diameter_um / mean_sqrt_aspect;
	frame.reach_um = std::max( kHaloScale * frame.tumour_axis_um * ( 1.0 + kTumourSizeJitter ),
		kFibroLengthMaxUm );
	frame.positive_fraction = spec.positive_fraction;
	frame.tumour_fraction = spec.tumour_fraction;
	frame.nest_threshold = nest_field_quantile( 1.0 - spec.tumour_fraction );
	frame.lymphocyte_fraction = spec.lymphocyte_fraction;
	return frame;
}


// Tissue presence in [0, 1]: a noisy blob biased towards the slide centre, so
// even a small slide shows tissue and a large one has white margins.
double tissue_at ( const SlideFrame &frame, double u, double v ) noexcept
{
	const auto radial = std::hypot( u - frame.centre_x_um, v - frame.centre_y_um ) /
		frame.half_diagonal_um;
	const auto n = fbm( frame.seed, kSaltTissue, u / kTissueFeatureUm, v / kTissueFeatureUm, 3 ) +
		0.35 * ( 0.55 - radial );
	return smoothstep( 0.36, 0.42, n );
}


// Tumour nest membership in [0, 1]; its mean over the slide is tumour_fraction.
double nest_at ( const SlideFrame &frame, double u, double v ) noexcept
{
	if (frame.tumour_fraction <= 0.0 || frame.tumour_fraction >= 1.0)
		return frame.tumour_fraction <= 0.0 ? 0.0 : 1.0;
	return smoothstep( frame.nest_threshold - kNestEdge, frame.nest_threshold + kNestEdge,
		fbm( frame.seed, kSaltNest, u / kNestFeatureUm, v / kNestFeatureUm, 2 ) );
}


// Positive rate of the tumour nuclei at (u, v): positive_fraction modulated by
// a cluster field symmetric about 0.5, so it stays in [0, 1] and averages to
// positive_fraction while the positive cells still gather in patches.
double positive_rate_at ( const SlideFrame &frame, double u, double v ) noexcept
{
	const auto p = frame.positive_fraction;
	const auto s = smoothstep( 0.5 - kClusterContrast, 0.5 + kClusterContrast,
		fbm( frame.seed, kSaltCluster, u / kClusterFeatureUm, v / kClusterFeatureUm, 2 ) );
	return p + std::min( p, 1.0 - p ) * ( 2.0 * s - 1.0 );
}


double flow_at ( const SlideFrame &frame, double u, double v ) noexcept
{
	return 2.0 * std::numbers::pi *
		fbm( frame.seed, kSaltFlow, u / kFlowFeatureUm, v / kFlowFeatureUm, 2 );
}


enum class CellKind { Tumour, Fibroblast, Lymphocyte };


struct Cell {
	CellKind kind = CellKind::Tumour;
	bool positive = false;
	double x = 0.0, y = 0.0;		// centre, microns
	double a = 0.0, b = 0.0;		// semi-axes, microns
	double cos_t = 1.0, sin_t = 0.0;
	float hematoxylin = 0.0f;
	float dab = 0.0f;
	float halo_hematoxylin = 0.0f;
	float halo_dab = 0.0f;
	double depth_um = 0.0;
};


// The cell owned by grid square (gx, gy), if any. Pure function of the seed.
bool cell_at ( const SlideFrame &frame, int64_t gx, int64_t gy, Cell *cell )
{
	auto r = [&, n = uint64_t{ 0 }] () mutable {
		return unit( hash3( frame.seed, kSaltCell + 1000 * ++n, gx, gy ) );
	};
	*cell = Cell{};
	cell->x = ( static_cast<double>( gx ) + 0.1 + 0.8 * r() ) * frame.pitch_um;
	cell->y = ( static_cast<double>( gy ) + 0.1 + 0.8 * r() ) * frame.pitch_um;
	const auto tissue = tissue_at( frame, cell->x, cell->y );
	const auto nest = nest_at( frame, cell->x, cell->y );
	const auto tumour = r() < nest;
	const auto density = tumour ? kTumourOccupancy : kStromaOccupancy;
	if (r() >= tissue * density)
		return false;

	auto angle = 0.0;
	auto positive_rate = 0.0;
	if (tumour) {
		cell->a = frame.tumour_axis_um * ( 1.0 + kTumourSizeJitter * ( 2.0 * r() - 1.0 ) );
		cell->b = cell->a * ( kTumourAspectMin + ( 1.0 - kTumourAspectMin ) * r() );
		angle = std::numbers::pi * r();
		cell->hematoxylin = static_cast<float>( 0.38 + 0.3 * r() );
		positive_rate = positive_rate_at( frame, cell->x, cell->y );
	} else if (r() >= frame.lymphocyte_fraction) {
		cell->kind = CellKind::Fibroblast;
		cell->a = 3.5 + ( kFibroLengthMaxUm - 3.5 ) * r();
		cell->b = 1.2 + 0.8 * r();
		angle = flow_at( frame, cell->x, cell->y ) + 0.8 * ( r() + r() + r() - 1.5 );
		cell->hematoxylin = static_cast<float>( 0.55 + 0.35 * r() );
		positive_rate = kFibroPositiveRate;
	} else {
		cell->kind = CellKind::Lymphocyte;
		cell->a = 2.2 + 0.7 * r();
		cell->b = cell->a * ( 0.85 + 0.15 * r() );
		angle = std::numbers::pi * r();
		cell->hematoxylin = static_cast<float>( 0.95 + 0.35 * r() );
		positive_rate = kLymphoPositiveRate;
	}
	cell->positive = r() < positive_rate;
	if (cell->positive) {
		cell->dab = static_cast<float>( 0.9 + 0.9 * r() );
		cell->hematoxylin *= 0.5f;
	}
	if (tumour) {
		cell->halo_hematoxylin = 0.03f;
		cell->halo_dab = cell->dab > 0.0f ? 0.12f : 0.06f;
	}
	cell->cos_t = std::cos( angle );
	cell->sin_t = std::sin( angle );
	cell->depth_um = frame.focus_um + kCellDepthSpreadUm * ( r() - 0.5 );
	return true;
}


// One canvas's working state: absorbance accumulators plus where it sits.
struct Canvas {
	int x0 = 0, y0 = 0, w = 0, h = 0;
	double metric = 1.0;		// microns per pixel
	double z_um = 0.0;
	std::vector<float> hematoxylin;
	std::vector<float> dab;

	double u ( int x ) const noexcept { return ( x0 + x + 0.5 ) * metric; }
	double v ( int y ) const noexcept { return ( y0 + y + 0.5 ) * metric; }
};


// Blur sigma for an object at `depth_um`, in microns, including the pixel's own
// footprint.
double blur_sigma_um ( const Canvas &canvas, double depth_um ) noexcept
{
	const auto defocus = std::min( kBlurSigmaMaxUm,
		kDefocusSigmaPerUm * std::abs( canvas.z_um - depth_um ) );
	const auto pixel = kPixelSigma * canvas.metric;
	return std::sqrt( defocus * defocus + pixel * pixel + kOpticalSigmaUm * kOpticalSigmaUm );
}


// Stroma: pale absorbance with fibres along the flow field. Low-frequency
// fields come from a coarse grid anchored at the canvas origin, interpolated.
void paint_background ( const SlideFrame &frame, Canvas *canvas )
{
	const auto step = std::max( 1, static_cast<int>( kFieldSampleUm / canvas->metric ) );
	const auto gw = canvas->w / step + 2;
	const auto gh = canvas->h / step + 2;
	auto tissue = std::vector<double>( static_cast<size_t>( gw ) * gh );
	auto nest = std::vector<double>( tissue.size() );
	auto flow_c = std::vector<double>( tissue.size() );
	auto flow_s = std::vector<double>( tissue.size() );
	for (auto gy = 0; gy < gh; ++gy) {
		for (auto gx = 0; gx < gw; ++gx) {
			const auto u = canvas->u( gx * step );
			const auto v = canvas->v( gy * step );
			const auto i = static_cast<size_t>( gy ) * gw + gx;
			tissue[i] = tissue_at( frame, u, v );
			nest[i] = nest_at( frame, u, v );
			const auto flow = flow_at( frame, u, v );
			flow_c[i] = std::cos( flow );
			flow_s[i] = std::sin( flow );
		}
	}
	const auto sigma = blur_sigma_um( *canvas, frame.focus_um );
	const auto fibre_gain = 0.8 * std::exp( -( sigma * sigma ) / ( kFibreAcrossUm * kFibreAcrossUm ) );
	for (auto y = 0; y < canvas->h; ++y) {
		const auto gy = y / step;
		const auto fy = static_cast<double>( y % step ) / step;
		for (auto x = 0; x < canvas->w; ++x) {
			const auto gx = x / step;
			const auto fx = static_cast<double>( x % step ) / step;
			auto lerp = [&] ( const std::vector<double> &f ) {
				const auto i = static_cast<size_t>( gy ) * gw + gx;
				const auto top = f[i] + ( f[i + 1] - f[i] ) * fx;
				const auto bottom = f[i + gw] + ( f[i + gw + 1] - f[i + gw] ) * fx;
				return top + ( bottom - top ) * fy;
			};
			const auto t = lerp( tissue );
			if (t <= 0.0)
				continue;
			const auto u = canvas->u( x );
			const auto v = canvas->v( y );
			const auto c = lerp( flow_c );
			const auto s = lerp( flow_s );
			const auto along = ( u * c + v * s ) / kFibreAlongUm;
			const auto across = ( -u * s + v * c ) / kFibreAcrossUm;
			const auto fibre = 1.0 + fibre_gain *
				( 2.0 * fbm( frame.seed, kSaltFibre, along, across, 2 ) - 1.0 );
			const auto n = lerp( nest );
			const auto i = static_cast<size_t>( y ) * canvas->w + x;
			canvas->hematoxylin[i] += static_cast<float>( t * 0.07 * fibre * ( 1.0 - 0.4 * n ) );
			canvas->dab[i] += static_cast<float>( t * ( 0.1 * fibre * ( 1.0 - n ) + 0.1 * n ) );
		}
	}
}


// Gaussian-blurred ellipse, accumulated into the canvas as absorbance.
struct Blob {
	double x, y, a, b, cos_t, sin_t, sigma_um;
	float hematoxylin, dab;
	bool textured;
};


void splat ( const SlideFrame &frame, const Blob &blob, Canvas *canvas )
{
	const auto m = canvas->metric;
	const auto reach = ( blob.a + 3.0 * blob.sigma_um ) / m + 1.0;
	const auto cx = blob.x / m - canvas->x0 - 0.5;
	const auto cy = blob.y / m - canvas->y0 - 0.5;
	const auto xa = std::max( 0, static_cast<int>( std::floor( cx - reach ) ) );
	const auto xb = std::min( canvas->w, static_cast<int>( std::ceil( cx + reach ) ) + 1 );
	const auto ya = std::max( 0, static_cast<int>( std::floor( cy - reach ) ) );
	const auto yb = std::min( canvas->h, static_cast<int>( std::ceil( cy + reach ) ) + 1 );
	if (xa >= xb || ya >= yb)
		return;
	const auto edge_scale = 1.0 / ( std::numbers::sqrt2 * blob.sigma_um );
	const auto peak = std::erf( blob.a * edge_scale ) * std::erf( blob.b * edge_scale );
	const auto texture_gain = blob.textured
		? 0.45 * std::exp( -( blob.sigma_um * blob.sigma_um ) / ( kChromatinUm * kChromatinUm ) )
		: 0.0;
	for (auto y = ya; y < yb; ++y) {
		const auto dy = canvas->v( y ) - blob.y;
		for (auto x = xa; x < xb; ++x) {
			const auto dx = canvas->u( x ) - blob.x;
			const auto p = dx * blob.cos_t + dy * blob.sin_t;
			const auto q = -dx * blob.sin_t + dy * blob.cos_t;
			const auto radial = std::hypot( p, q );
			const auto scaled = std::hypot( p / blob.a, q / blob.b );
			const auto distance = scaled > 1e-9 ? radial * ( 1.0 - 1.0 / scaled ) : -blob.b;
			auto cover = 0.5 * std::erfc( distance * edge_scale ) * peak;
			if (cover < 1e-3)
				continue;
			if (texture_gain > 0.0) {
				cover *= 1.0 + texture_gain * ( 2.0 * value_noise( frame.seed, kSaltChromatin,
					canvas->u( x ) / kChromatinUm, canvas->v( y ) / kChromatinUm ) - 1.0 );
			}
			const auto i = static_cast<size_t>( y ) * canvas->w + x;
			canvas->hematoxylin[i] += static_cast<float>( cover * blob.hematoxylin );
			canvas->dab[i] += static_cast<float>( cover * blob.dab );
		}
	}
}


void paint_cells ( const SlideFrame &frame, Canvas *canvas )
{
	const auto max_defocus = std::min( kBlurSigmaMaxUm, kDefocusSigmaPerUm *
		( std::abs( canvas->z_um - frame.focus_um ) + kCellDepthSpreadUm ) );
	const auto reach_um = frame.reach_um + 3.0 * ( std::hypot( max_defocus, kOpticalSigmaUm ) +
		kHaloSoftUm + kPixelSigma * canvas->metric ) + frame.pitch_um;
	const auto u0 = canvas->x0 * canvas->metric - reach_um;
	const auto u1 = ( canvas->x0 + canvas->w ) * canvas->metric + reach_um;
	const auto v0 = canvas->y0 * canvas->metric - reach_um;
	const auto v1 = ( canvas->y0 + canvas->h ) * canvas->metric + reach_um;
	const auto gx0 = static_cast<int64_t>( std::floor( u0 / frame.pitch_um ) );
	const auto gx1 = static_cast<int64_t>( std::floor( u1 / frame.pitch_um ) );
	const auto gy0 = static_cast<int64_t>( std::floor( v0 / frame.pitch_um ) );
	const auto gy1 = static_cast<int64_t>( std::floor( v1 / frame.pitch_um ) );
	auto cell = Cell{};
	for (auto gy = gy0; gy <= gy1; ++gy) {
		for (auto gx = gx0; gx <= gx1; ++gx) {
			if (!cell_at( frame, gx, gy, &cell ))
				continue;
			const auto sigma = blur_sigma_um( *canvas, cell.depth_um );
			if (cell.halo_dab > 0.0f) {
				const auto halo_sigma = std::hypot( sigma, kHaloSoftUm );
				splat( frame, Blob{ cell.x, cell.y, cell.a * kHaloScale, cell.b * kHaloScale,
					cell.cos_t, cell.sin_t, halo_sigma, cell.halo_hematoxylin, cell.halo_dab, false },
					canvas );
			}
			splat( frame, Blob{ cell.x, cell.y, cell.a, cell.b, cell.cos_t, cell.sin_t, sigma,
				cell.hematoxylin, cell.dab, true }, canvas );
		}
	}
}


uint8_t to_byte ( float value ) noexcept
{
	return static_cast<uint8_t>( std::clamp( std::lround( value ), 0l, 255l ) );
}


// Absorbance to RGB8, interleaved, rows of canvas.w pixels. Level 0 only: the
// sensor-noise salt.
void develop ( const SlideFrame &frame, const Canvas &canvas, int z, uint8_t *out )
{
	const auto salt = kSaltSensor + static_cast<uint64_t>( z );
	for (auto y = 0; y < canvas.h; ++y) {
		auto *row = out + static_cast<size_t>( y ) * canvas.w * kChannels;
		for (auto x = 0; x < canvas.w; ++x) {
			const auto i = static_cast<size_t>( y ) * canvas.w + x;
			const auto h = canvas.hematoxylin[i];
			const auto d = canvas.dab[i];
			const auto noise = kSensorNoise * static_cast<float>(
				2.0 * unit( hash3( frame.seed, salt, canvas.x0 + x, canvas.y0 + y ) ) - 1.0 );
			auto *px = row + static_cast<size_t>( x ) * kChannels;
			px[0] = to_byte( kLight[0] * std::exp( -( kHematoxylin.r * h + kDab.r * d ) ) + noise );
			px[1] = to_byte( kLight[1] * std::exp( -( kHematoxylin.g * h + kDab.g * d ) ) + noise );
			px[2] = to_byte( kLight[2] * std::exp( -( kHematoxylin.b * h + kDab.b * d ) ) + noise );
		}
	}
}


// Rows [y0, y0 + rows) of focal plane z, full width, into `out` (RGB8).
void render_strip ( const Spec &spec, const SlideFrame &frame, int z, int y0, int rows,
	std::vector<uint8_t> *out )
{
	auto canvas = Canvas{};
	canvas.x0 = 0;
	canvas.y0 = y0;
	canvas.w = spec.width;
	canvas.h = rows;
	canvas.metric = spec.mpp;
	canvas.z_um = z * spec.z_step_um;
	const auto pixels = static_cast<size_t>( canvas.w ) * canvas.h;
	canvas.hematoxylin.assign( pixels, 0.0f );
	canvas.dab.assign( pixels, 0.0f );
	paint_background( frame, &canvas );
	paint_cells( frame, &canvas );
	out->resize( pixels * kChannels );
	develop( frame, canvas, z, out->data() );
}


// ---- Names and validation ----------------------------------------------------

// At most kTagDecimals decimals, trailing zeros and point dropped: 1, 0.5, 12.25.
std::string format_tag_number ( double value )
{
	const auto scale = std::pow( 10.0, kTagDecimals );
	auto text = std::format( "{:.{}f}", std::round( value * scale ) / scale, kTagDecimals );
	if (text.find( '.' ) != std::string::npos) {
		text.erase( text.find_last_not_of( '0' ) + 1 );
		if (text.back() == '.')
			text.pop_back();
	}
	return text == "-0" ? "0" : text;
}


// p<step>n<nucleus>s<spacing>o<positive%>t<tumour%>l<lymphocytes%>
std::string format_tag ( const Spec &spec )
{
	return std::format( "p{}n{}s{}o{}t{}l{}", format_tag_number( spec.z_step_um ),
		format_tag_number( spec.nucleus_diameter_um ), format_tag_number( spec.nucleus_spacing_um ),
		format_tag_number( kPercent * spec.positive_fraction ),
		format_tag_number( kPercent * spec.tumour_fraction ),
		format_tag_number( kPercent * spec.lymphocyte_fraction ) );
}


std::filesystem::path plane_path ( const std::filesystem::path &base, const std::string &tag, int z )
{
	auto path = base;
	path += std::format( "_{}_{:0{}}.tif", tag, z, kZDigits );
	return path;
}


// <name> without a .tif/.tiff ending.
std::filesystem::path base_path ( const char *name )
{
	auto path = std::filesystem::path( name );
	auto extension = path.extension().string();
	std::transform( extension.begin(), extension.end(), extension.begin(),
		[] ( unsigned char ch ) { return static_cast<char>( std::tolower( ch ) ); } );
	if (extension == ".tif" || extension == ".tiff")
		path.replace_extension();
	return path;
}


bool spec_valid ( const Spec &spec, std::string *error )
{
	auto in_range = [] ( double value, double lo, double hi ) {
		return std::isfinite( value ) && value >= lo && value <= hi;
	};
	if (spec.width < 1 || spec.height < 1 || spec.width > kImageEdgeMax || spec.height > kImageEdgeMax)
		*error = std::format( "--size: 1..{} pixels per edge", kImageEdgeMax );
	else if (spec.z_levels < 1 || spec.z_levels > kZLevelsMax)
		*error = std::format( "--z: 1..{} planes", kZLevelsMax );
	else if (!in_range( spec.mpp, kMppMin, kMppMax ))
		*error = std::format( "--mpp: {}..{} microns per pixel", kMppMin, kMppMax );
	else if (!in_range( spec.z_step_um, kZStepMinUm, kZStepMaxUm ))
		*error = std::format( "--z-step: {}..{} um", kZStepMinUm, kZStepMaxUm );
	else if (!in_range( spec.focus_fraction, 0.0, 1.0 ))
		*error = "--focus: 0..1 of the stack height";
	else if (!in_range( spec.nucleus_diameter_um, kNucleusDiameterMinUm, kNucleusDiameterMaxUm ))
		*error = std::format( "--nucleus: {}..{} um", kNucleusDiameterMinUm, kNucleusDiameterMaxUm );
	else if (!in_range( spec.nucleus_spacing_um, kNucleusSpacingMinUm, kNucleusSpacingMaxUm ))
		*error = std::format( "--spacing: {}..{} um", kNucleusSpacingMinUm, kNucleusSpacingMaxUm );
	else if (!in_range( spec.positive_fraction, 0.0, 1.0 ))
		*error = std::format( "--positive: 0..{} %", kPercent );
	else if (!in_range( spec.tumour_fraction, 0.0, 1.0 ))
		*error = std::format( "--tumour: 0..{} %", kPercent );
	else if (!in_range( spec.lymphocyte_fraction, 0.0, 1.0 ))
		*error = std::format( "--lymphocytes: 0..{} %", kPercent );
	else
		return true;
	return false;
}


// ---- TIFF writing --------------------------------------------------------------

// The last libtiff error of this thread; libtiff reports through a callback.
thread_local std::string g_tiff_error;


void on_tiff_error ( const char *module, const char *format, va_list args )
{
	char text[1024];
	std::vsnprintf( text, sizeof( text ), format, args );
	g_tiff_error = module ? std::format( "{}: {}", module, text ) : std::string( text );
}


struct TiffCloser {
	void operator() ( TIFF *tif ) const noexcept { TIFFClose( tif ); }
};
using TiffPtr = std::unique_ptr<TIFF, TiffCloser>;


TiffPtr open_tiff ( const std::filesystem::path &path )
{
#ifdef _WIN32
	return TiffPtr( TIFFOpenW( path.wstring().c_str(), "w" ) );
#else
	return TiffPtr( TIFFOpen( path.string().c_str(), "w" ) );
#endif
}


std::string describe ( const Spec &spec, const std::string &tag, int z )
{
	return std::format( "Synthetic bright-field IHC z-stack plane (synth_zstack_tif). tag={} "
		"plane={}/{} z_um={} size={}x{} mpp={} z_step_um={} focus={} nucleus_um={} spacing_um={} "
		"positive_pct={} tumour_pct={} lymphocytes_pct={} seed=0x{:X}", tag, z, spec.z_levels,
		z * spec.z_step_um, spec.width, spec.height, spec.mpp, spec.z_step_um, spec.focus_fraction,
		spec.nucleus_diameter_um, spec.nucleus_spacing_um, kPercent * spec.positive_fraction,
		kPercent * spec.tumour_fraction, kPercent * spec.lymphocyte_fraction, spec.seed );
}


bool set_tags ( TIFF *tif, const Spec &spec, const std::string &description )
{
	const auto per_cm = static_cast<float>( 1e4 / spec.mpp );
	return TIFFSetField( tif, TIFFTAG_IMAGEWIDTH, static_cast<uint32_t>( spec.width ) ) &&
		TIFFSetField( tif, TIFFTAG_IMAGELENGTH, static_cast<uint32_t>( spec.height ) ) &&
		TIFFSetField( tif, TIFFTAG_BITSPERSAMPLE, uint16_t{ 8 } ) &&
		TIFFSetField( tif, TIFFTAG_SAMPLESPERPIXEL, static_cast<uint16_t>( kChannels ) ) &&
		TIFFSetField( tif, TIFFTAG_PHOTOMETRIC, uint16_t{ PHOTOMETRIC_RGB } ) &&
		TIFFSetField( tif, TIFFTAG_PLANARCONFIG, uint16_t{ PLANARCONFIG_CONTIG } ) &&
		TIFFSetField( tif, TIFFTAG_ORIENTATION, uint16_t{ ORIENTATION_TOPLEFT } ) &&
		TIFFSetField( tif, TIFFTAG_COMPRESSION, uint16_t{ COMPRESSION_LZW } ) &&
		TIFFSetField( tif, TIFFTAG_PREDICTOR, uint16_t{ PREDICTOR_HORIZONTAL } ) &&
		TIFFSetField( tif, TIFFTAG_ROWSPERSTRIP, static_cast<uint32_t>( kStripRows ) ) &&
		TIFFSetField( tif, TIFFTAG_RESOLUTIONUNIT, uint16_t{ RESUNIT_CENTIMETER } ) &&
		TIFFSetField( tif, TIFFTAG_XRESOLUTION, per_cm ) &&
		TIFFSetField( tif, TIFFTAG_YRESOLUTION, per_cm ) &&
		TIFFSetField( tif, TIFFTAG_SOFTWARE, "synth_zstack_tif" ) &&
		TIFFSetField( tif, TIFFTAG_IMAGEDESCRIPTION, description.c_str() );
}


// Renders strips [first, first + n) of plane z on `threads` threads.
void render_batch ( const Spec &spec, const SlideFrame &frame, int z, int first, int n, int threads,
	std::vector<std::vector<uint8_t>> *strips )
{
	auto next = std::atomic<int>{ 0 };
	auto work = [&] {
		for (auto i = next++; i < n; i = next++) {
			const auto y0 = ( first + i ) * kStripRows;
			render_strip( spec, frame, z, y0, std::min( kStripRows, spec.height - y0 ), &( *strips )[i] );
		}
	};
	auto workers = std::vector<std::jthread>{};
	for (auto t = 1; t < std::min( threads, n ); ++t)
		workers.emplace_back( work );
	work();
}


// Tags and pixels of plane z into an open file; `tif` is closed on success.
bool write_strips ( TiffPtr tif, const std::filesystem::path &path, const Spec &spec,
	const SlideFrame &frame, const std::string &tag, int z, int threads, std::string *error )
{
	if (!set_tags( tif.get(), spec, describe( spec, tag, z ) )) {
		*error = std::format( "{}: cannot set TIFF tags: {}", path.string(), g_tiff_error );
		return false;
	}
	const auto strip_count = ( spec.height + kStripRows - 1 ) / kStripRows;
	const auto strip_bytes = static_cast<size_t>( spec.width ) * kStripRows * kChannels;
	const auto batch = static_cast<int>( std::clamp<size_t>( kBatchBytes / strip_bytes, 1,
		static_cast<size_t>( kBatchPerThread ) * threads ) );
	auto strips = std::vector<std::vector<uint8_t>>( static_cast<size_t>( batch ) );
	for (auto first = 0; first < strip_count; first += batch) {
		const auto n = std::min( batch, strip_count - first );
		render_batch( spec, frame, z, first, n, threads, &strips );
		for (auto i = 0; i < n; ++i) {
			auto &data = strips[i];
			if (TIFFWriteEncodedStrip( tif.get(), static_cast<uint32_t>( first + i ), data.data(),
				static_cast<tmsize_t>( data.size() ) ) < 0)
			{
				*error = std::format( "{}: writing strip {} failed: {}", path.string(), first + i, g_tiff_error );
				return false;
			}
		}
		std::fprintf( stderr, "\rplane %d/%d: %d / %d strips", z + 1, spec.z_levels, first + n, strip_count );
	}
	std::fputc( '\n', stderr );
	if (!TIFFFlush( tif.get() )) {
		*error = std::format( "{}: flush failed: {}", path.string(), g_tiff_error );
		return false;
	}
	tif.reset();
	return true;
}


// Writes plane z to `path`; a file this call created is removed when it fails.
bool write_plane ( const std::filesystem::path &path, const Spec &spec, const SlideFrame &frame,
	const std::string &tag, int z, int threads, std::string *error )
{
	g_tiff_error.clear();
	auto tif = open_tiff( path );
	if (!tif) {
		*error = std::format( "cannot create {}: {}", path.string(), g_tiff_error );
		return false;
	}
	if (write_strips( std::move( tif ), path, spec, frame, tag, z, threads, error ))
		return true;
	auto ec = std::error_code{};
	std::filesystem::remove( path, ec );
	return false;
}


// ---- Command line --------------------------------------------------------------

void usage ( std::ostream &out )
{
	const auto d = Spec{};
	auto pct = [] ( double fraction ) { return format_tag_number( kPercent * fraction ); };
	struct Row {
		const char *flag;
		std::string help;
		std::string value;
	};
	const Row rows[] = {
		{ "--size WxH", std::format( "image size, 1..{} per edge", kImageEdgeMax ),
			std::format( "{}x{}", d.width, d.height ) },
		{ "--mpp X", std::format( "microns per pixel, {}..{}", kMppMin, kMppMax ), std::format( "{}", d.mpp ) },
		{ "--z N", std::format( "focal planes, 1..{}", kZLevelsMax ), std::format( "{}", d.z_levels ) },
		{ "--z-step UM", std::format( "plane step, {}..{} um  [p]", kZStepMinUm, kZStepMaxUm ),
			format_tag_number( d.z_step_um ) },
		{ "--focus F", "in-focus depth, 0..1 of the stack", std::format( "{:.4}", d.focus_fraction ) },
		{ "--nucleus UM", std::format( "tumour nucleus diameter, {}..{} um  [n]", kNucleusDiameterMinUm,
			kNucleusDiameterMaxUm ), format_tag_number( d.nucleus_diameter_um ) },
		{ "--spacing UM", std::format( "tumour nucleus spacing, {}..{} um  [s]", kNucleusSpacingMinUm,
			kNucleusSpacingMaxUm ), format_tag_number( d.nucleus_spacing_um ) },
		{ "--positive PCT", "DAB-positive tumour nuclei, 0..100  [o]", pct( d.positive_fraction ) },
		{ "--tumour PCT", "tumour area, 0..100  [t]", pct( d.tumour_fraction ) },
		{ "--lymphocytes PCT", "lymphocytes among stromal nuclei, 0..100  [l]", pct( d.lymphocyte_fraction ) },
		{ "--seed N", "random seed, decimal or 0x hex", std::format( "0x{:X}", d.seed ) },
		{ "--threads N", std::format( "render threads, 1..{}", kThreadsMax ), "all cores" },
	};
	out << "usage: synth_zstack_tif <name> [options]\n"
		"Writes <name>_<tag>_<zz>.tif, one LZW RGB TIFF per focal plane, with\n"
		"tag = p<z-step>n<nucleus>s<spacing>o<positive>t<tumour>l<lymphocytes>.\n";
	for (const auto &row : rows)
		out << std::format( "  {:<19}{:<48}default {}\n", row.flag, row.help, row.value );
}


template <typename T>
std::optional<T> parse_number ( std::string_view text, int base = 10 )
{
	auto value = T{};
	const auto *end = text.data() + text.size();
	auto result = std::from_chars_result{};
	if constexpr (std::is_floating_point_v<T>)
		result = std::from_chars( text.data(), end, value );
	else
		result = std::from_chars( text.data(), end, value, base );
	if (text.empty() || result.ec != std::errc{} || result.ptr != end)
		return std::nullopt;
	return value;
}


struct Options {
	const char *name = nullptr;
	Spec spec;
	int threads = static_cast<int>( std::max( 1u, std::thread::hardware_concurrency() ) );
};


// One `--flag value` pair; false with *error set when the flag or value is bad.
bool apply_option ( std::string_view key, std::string_view value, Options *options, std::string *error )
{
	auto &spec = options->spec;
	auto bad = [&] ( const char *what ) {
		*error = std::format( "{}: expected {}, got '{}'", key, what, value );
		return false;
	};
	auto real = [&] ( double *field, double scale ) {
		const auto number = parse_number<double>( value );
		if (!number)
			return bad( "a number" );
		*field = *number / scale;
		return true;
	};
	auto integer = [&] ( int *field ) {
		const auto number = parse_number<int>( value );
		if (!number)
			return bad( "an integer" );
		*field = *number;
		return true;
	};
	if (key == "--size") {
		const auto x = value.find( 'x' );
		const auto w = x == std::string_view::npos ? std::nullopt : parse_number<int>( value.substr( 0, x ) );
		const auto h = x == std::string_view::npos ? std::nullopt : parse_number<int>( value.substr( x + 1 ) );
		if (!w || !h)
			return bad( "WxH" );
		spec.width = *w;
		spec.height = *h;
		return true;
	}
	if (key == "--z") return integer( &spec.z_levels );
	if (key == "--threads") return integer( &options->threads );
	if (key == "--mpp") return real( &spec.mpp, 1.0 );
	if (key == "--z-step") return real( &spec.z_step_um, 1.0 );
	if (key == "--focus") return real( &spec.focus_fraction, 1.0 );
	if (key == "--nucleus") return real( &spec.nucleus_diameter_um, 1.0 );
	if (key == "--spacing") return real( &spec.nucleus_spacing_um, 1.0 );
	if (key == "--positive") return real( &spec.positive_fraction, kPercent );
	if (key == "--tumour") return real( &spec.tumour_fraction, kPercent );
	if (key == "--lymphocytes") return real( &spec.lymphocyte_fraction, kPercent );
	if (key == "--seed") {
		const auto hex = value.starts_with( "0x" ) || value.starts_with( "0X" );
		const auto number = parse_number<uint64_t>( hex ? value.substr( 2 ) : value, hex ? 16 : 10 );
		if (!number)
			return bad( "an unsigned integer" );
		spec.seed = *number;
		return true;
	}
	*error = std::format( "unknown option '{}'", key );
	return false;
}


bool parse_args ( int argc, char **argv, Options *options, std::string *error )
{
	for (auto i = 1; i < argc; ++i) {
		const auto arg = std::string_view( argv[i] );
		if (!arg.starts_with( "--" )) {
			if (options->name) {
				*error = std::format( "more than one output name: '{}' and '{}'", options->name, arg );
				return false;
			}
			options->name = argv[i];
			continue;
		}
		if (i + 1 >= argc) {
			*error = std::format( "{}: missing value", arg );
			return false;
		}
		if (!apply_option( arg, argv[++i], options, error ))
			return false;
	}
	if (!options->name) {
		*error = "missing output name";
		return false;
	}
	if (options->threads < 1 || options->threads > kThreadsMax) {
		*error = std::format( "--threads: 1..{}", kThreadsMax );
		return false;
	}
	return spec_valid( options->spec, error );
}

} // namespace


int main ( int argc, char **argv )
{
	if (argc == 2 && ( std::string_view( argv[1] ) == "--help" || std::string_view( argv[1] ) == "-h" )) {
		usage( std::cout );
		return 0;
	}
	auto options = Options{};
	auto error = std::string{};
	if (!parse_args( argc, argv, &options, &error )) {
		std::cerr << "synth_zstack_tif: " << error << "\n\n";
		usage( std::cerr );
		return 2;
	}
	TIFFSetErrorHandler( on_tiff_error );
	TIFFSetWarningHandler( nullptr );
	const auto &spec = options.spec;
	const auto base = base_path( options.name );
	const auto tag = format_tag( spec );
	auto ec = std::error_code{};
	if (base.has_parent_path())
		std::filesystem::create_directories( base.parent_path(), ec );
	const auto frame = make_frame( spec );
	for (auto z = 0; z < spec.z_levels; ++z) {
		const auto path = plane_path( base, tag, z );
		if (!write_plane( path, spec, frame, tag, z, options.threads, &error )) {
			std::cerr << "\nsynth_zstack_tif: " << error << '\n';
			return 1;
		}
		std::cout << path.string() << '\n';
	}
	return 0;
}
