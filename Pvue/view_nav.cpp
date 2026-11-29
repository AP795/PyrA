// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "view_nav.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>

namespace pyra::pvue {
namespace {

// The resolution readout's significant digits, and its most decimals.
constexpr auto kResolutionDigits = 4;
constexpr auto kResolutionMaxDecimals = 6;

// `value` rounded half up to `decimals` decimals, as text.
std::string fixed ( double value, int decimals )
{
	auto scale = int64_t{ 1 };
	for (auto i = 0; i < decimals; ++i)
		scale *= 10;
	const auto units = int64_t( std::floor( value * double( scale ) + 0.5 ) );
	const auto magnitude = std::llabs( units );
	const auto sign = units < 0 ? "-" : "";
	if (decimals == 0)
		return std::format( "{}{}", sign, magnitude );
	return std::format( "{}{}.{:0{}}", sign, magnitude / scale, magnitude % scale, decimals );
}

} // namespace


double nav_zoom_step ( double step )
{
	return std::isfinite( step ) ? std::clamp( step, kZoomStepMin, kZoomStepMax ) : kZoomStepDefault;
}


double nav_wheel_factor ( double step, double notches )
{
	return std::pow( nav_zoom_step( step ), std::clamp( notches, -kWheelMaxNotches, kWheelMaxNotches ) );
}


double nav_fit_mpp ( const NavPlane &plane, double width, double height )
{
	return std::max( plane.width / std::max( 1.0, width ), plane.height / std::max( 1.0, height ) );
}


NavView nav_clamp ( const NavView &view, const NavPlane &plane )
{
	return { std::clamp( view.cx, plane.x, plane.x + plane.width ), std::clamp( view.cy, plane.y, plane.y + plane.height ),
		view.mpp };
}


NavView nav_fit ( const NavPlane &plane, double width, double height )
{
	return { plane.x + plane.width / 2, plane.y + plane.height / 2, nav_fit_mpp( plane, width, height ) };
}


NavView nav_native ( const NavView &view, const NavPlane &plane )
{
	return nav_clamp( { view.cx, view.cy, plane.native_mpp }, plane );
}


NavView nav_zoom ( const NavView &view, const NavPlane &plane, double width, double height, double factor,
	double dx, double dy )
{
	const auto coarsest = std::max( nav_fit_mpp( plane, width, height ), plane.native_mpp ) * kZoomOutLimit;
	const auto mpp = std::clamp( view.mpp * factor, plane.native_mpp / kZoomInLimit, coarsest );
	return nav_clamp( { view.cx + dx * ( view.mpp - mpp ), view.cy + dy * ( view.mpp - mpp ), mpp }, plane );
}


NavView nav_pan ( const NavView &view, const NavPlane &plane, double dx, double dy )
{
	return nav_clamp( { view.cx - dx * view.mpp, view.cy - dy * view.mpp, view.mpp }, plane );
}


MinimapBox minimap_box ( double plane_width, double plane_height, double width, double height )
{
	if (!( plane_width > 0 && plane_height > 0 && width > 0 && height > 0 ))
		return {};
	const auto scale = std::min( width / plane_width, height / plane_height );
	const auto w = plane_width * scale;
	const auto h = plane_height * scale;
	return { ( width - w ) / 2, ( height - h ) / 2, w, h, scale };
}


void minimap_metric ( const MinimapBox &box, const NavPlane &plane, double px, double py, double *mx, double *my )
{
	*mx = plane.x + std::clamp( px - box.x, 0.0, box.width ) / box.scale;
	*my = plane.y + std::clamp( py - box.y, 0.0, box.height ) / box.scale;
}


std::string zoom_text ( double native_mpp, double mpp )
{
	return fixed( 100 * native_mpp / mpp, 1 ) + "%";
}


std::string resolution_text ( double mpp )
{
	const auto magnitude = mpp > 0 ? int( std::floor( std::log10( mpp ) ) ) : 0;
	return fixed( mpp, std::clamp( kResolutionDigits - 1 - magnitude, 0, kResolutionMaxDecimals ) ) + " µm/px";
}


std::string position_text ( double x, double y )
{
	return fixed( x, 1 ) + ", " + fixed( y, 1 ) + " µm";
}

} // namespace pyra::pvue
