// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "pvue/contrast.h"

#include "text_table.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>

namespace pyra::pvue {

namespace {

// Auto's histogram: one bin per 16-bit step of a plane's range, so that every
// integer sample of up to 16 bits has a bin of its own.
constexpr auto kAutoBins = size_t{ 65536 };

// In ViewText order.
constexpr auto kTexts = std::array<TextEntry, size_t( ViewText::Count )>{ {
	{ "contrast", "Contrast" },
	{ "low", "Low" },
	{ "high", "High" },
	{ "gamma", "Gamma" },
	{ "auto", "Auto" },
	{ "reset", "Reset" },
	{ "low_hint", "Samples at or below this value are shown black." },
	{ "high_hint", "Samples at or above this value are shown at full brightness." },
	{ "gamma_hint", "Below 1 brightens the middle tones, above 1 darkens them." },
	{ "auto_hint", "Fits Low and High to the samples in view, leaving out the darkest and brightest 0.1 %." },
	{ "reset_hint", "Shows the full range, without contrast." },
	{ "auto_unavailable", "Auto needs a complete view: wait for the image, then try again." },
	{ "label", "Label" },
	{ "macro", "Macro" },
	{ "pixel_hint", "Pixel and stored sample under the pointer, before contrast and colour profile. "
		"≈: zoomed out, the sample is the shown resolution's." },
} };


uint32_t components ( pyra_pixel_format format )
{
	return format == PYRA_PIXEL_RGB8 || format == PYRA_PIXEL_RGB16 ? 3 : 1;
}

} // namespace


const char *view_text_key ( ViewText text )
{
	const auto index = size_t( text );
	return index < kTexts.size() ? kTexts[index].key : "";
}


const char *view_text ( ViewText text )
{
	const auto index = size_t( text );
	return index < kTexts.size() ? kTexts[index].text : "";
}


ContrastScale contrast_scale ( pyra_pixel_format format, double range, bool composite )
{
	if (composite || format == PYRA_PIXEL_FLOAT32 || !std::isfinite( range ) || range < 1)
		return {};
	return { int( std::lround( range ) ), false };
}


int contrast_step ( double fraction, int steps )
{
	return int( std::lround( std::clamp( fraction, 0.0, 1.0 ) * steps ) );
}


Contrast contrast_with_low ( Contrast contrast, int step, int steps )
{
	const auto limit = std::max( 0, contrast_step( contrast.high, steps ) - 1 );
	contrast.low = double( std::clamp( step, 0, limit ) ) / steps;
	return contrast;
}


Contrast contrast_with_high ( Contrast contrast, int step, int steps )
{
	const auto limit = std::min( steps, contrast_step( contrast.low, steps ) + 1 );
	contrast.high = double( std::clamp( step, limit, steps ) ) / steps;
	return contrast;
}


int gamma_step ( double gamma )
{
	if (!( gamma > 0 ) || !std::isfinite( gamma ))
		return 0;
	const auto step = std::lround( std::log10( gamma ) * kContrastGammaScale );
	return int( std::clamp<long>( step, -kContrastGammaSteps, kContrastGammaSteps ) );
}


Contrast contrast_with_gamma ( Contrast contrast, int step, bool dragged )
{
	const auto clamped = std::clamp( step, -kContrastGammaSteps, kContrastGammaSteps );
	const auto reach = dragged ? kContrastGammaStickSteps : 0;
	contrast.gamma = std::pow( 10.0, clamped / kContrastGammaScale );
	for (const auto stop : kContrastGammaStops)
		if (std::abs( clamped - gamma_step( stop ) ) <= reach)
			contrast.gamma = stop;
	return contrast;
}


std::string contrast_text ( int step, const ContrastScale &scale )
{
	return scale.percent ? std::format( "{:.1f} %", 100.0 * step / scale.steps ) : std::to_string( step );
}


std::string gamma_text ( double gamma )
{
	return std::format( "{:.2f}", gamma );
}


bool contrast_valid ( const Contrast &contrast )
{
	const auto limit = std::pow( 10.0, kContrastGammaSteps / kContrastGammaScale );
	return std::isfinite( contrast.low ) && std::isfinite( contrast.high ) && std::isfinite( contrast.gamma ) &&
		contrast.low >= 0 && contrast.low < contrast.high && contrast.high <= 1 &&
		contrast.gamma >= 1 / limit * ( 1 - kNeutralGammaTolerance ) &&
		contrast.gamma <= limit * ( 1 + kNeutralGammaTolerance );
}


DisplayWindow contrast_window ( const Contrast &contrast, double range )
{
	if (!std::isfinite( range ) || range <= 0)
		range = 1;
	return { contrast.low * range, contrast.high * range, contrast.gamma };
}


void AutoContrast::add ( const unsigned char *source, const pyra_image_layout &layout, double range, uint32_t x0,
	uint32_t y0, uint32_t x1, uint32_t y1 )
{
	if (!source || !std::isfinite( range ) || range <= 0)
		return;
	bins_.resize( kAutoBins );
	x1 = std::min( x1, layout.width );
	y1 = std::min( y1, layout.height );
	const auto scale = double( kAutoBins - 1 ) / range;
	const auto per_pixel = components( layout.pixel_format );
	const auto gather = [&] ( auto sample ) {
		using Sample = decltype( sample );
		for (auto y = y0; y < y1; ++y) {
			const auto *row = source + size_t( y ) * layout.row_stride_bytes;
			for (auto i = size_t( x0 ) * per_pixel; i < size_t( x1 ) * per_pixel; ++i) {
				std::memcpy( &sample, row + i * sizeof( Sample ), sizeof( Sample ) );
				const auto value = double( sample );
				if (!std::isfinite( value ))
					continue;
				++bins_[size_t( std::clamp( value * scale, 0.0, double( kAutoBins - 1 ) ) + 0.5 )];
				++count_;
			}
		}
	};
	switch (layout.pixel_format) {
		case PYRA_PIXEL_RGB16:
		case PYRA_PIXEL_GRAY16: gather( uint16_t{} ); break;
		case PYRA_PIXEL_FLOAT32: gather( float{} ); break;
		default: gather( uint8_t{} ); break;
	}
}


bool AutoContrast::result ( int steps, Contrast *contrast ) const
{
	if (count_ == 0 || steps < 1)
		return false;
	const auto tail = uint64_t( double( count_ ) * kAutoContrastTail );
	const auto edge = [&] ( auto first, auto last ) {
		auto seen = uint64_t{};
		for (auto bin = first; bin != last; ++bin)
			if (( seen += *bin ) > tail)
				return size_t( bin - first );
		return size_t{};
	};
	const auto fraction = [] ( size_t bin ) { return double( bin ) / double( kAutoBins - 1 ); };
	auto low = contrast_step( fraction( edge( bins_.begin(), bins_.end() ) ), steps );
	auto high = contrast_step( fraction( kAutoBins - 1 - edge( bins_.rbegin(), bins_.rend() ) ), steps );
// A flat view has no contrast to stretch: one step around its value.
	if (high <= low) {
		high = std::min( steps, low + 1 );
		low = high - 1;
	}
	contrast->low = double( low ) / steps;
	contrast->high = double( high ) / steps;
	return true;
}


std::string contrast_json ()
{
	auto stops = std::string{};
	for (const auto stop : kContrastGammaStops)
		stops += std::format( "{}{}", stops.empty() ? "" : ",", stop );
	return std::format( "{{\"texts\":{},\"gamma_steps\":{},\"gamma_scale\":{},\"gamma_stops\":[{}],"
		"\"gamma_stick_steps\":{},\"overview_delay_ms\":{}}}", text_table_json( kTexts ), kContrastGammaSteps,
		kContrastGammaScale, stops, kContrastGammaStickSteps, kContrastOverviewDelayMs );
}

} // namespace pyra::pvue
