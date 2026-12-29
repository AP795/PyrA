// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "pvue/view_nav.h"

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


// One axis of nav_clamp: the centre of a viewport `span` wide kept so that both
// its edges lie on [start, start + length], or the middle when it spans it all.
double clamp_axis ( double centre, double start, double length, double span )
{
	if (span >= length)
		return start + length / 2;
	const auto half = span / 2;
	return std::clamp( centre, start + half, start + length - half );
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


double nav_finest_mpp ( const NavPlane &plane )
{
	return plane.native_mpp / kZoomInLimit;
}


double nav_coarsest_mpp ( const NavPlane &plane, double width, double height )
{
	return std::max( nav_fit_mpp( plane, width, height ), plane.native_mpp );
}


NavView nav_clamp ( const NavView &view, const NavPlane &plane, double width, double height )
{
	return { clamp_axis( view.cx, plane.x, plane.width, width * view.mpp ),
		clamp_axis( view.cy, plane.y, plane.height, height * view.mpp ), view.mpp };
}


NavView nav_constrain ( const NavView &view, const NavPlane &plane, double width, double height )
{
	const auto mpp = std::clamp( view.mpp, nav_finest_mpp( plane ), nav_coarsest_mpp( plane, width, height ) );
	return nav_clamp( { view.cx, view.cy, mpp }, plane, width, height );
}


NavView nav_fit ( const NavPlane &plane, double width, double height )
{
	return { plane.x + plane.width / 2, plane.y + plane.height / 2, nav_fit_mpp( plane, width, height ) };
}


NavView nav_native ( const NavView &view, const NavPlane &plane, double width, double height )
{
	return nav_clamp( { view.cx, view.cy, plane.native_mpp }, plane, width, height );
}


NavView nav_zoom ( const NavView &view, const NavPlane &plane, double width, double height, double factor,
	double dx, double dy )
{
	const auto mpp = std::clamp( view.mpp * factor, nav_finest_mpp( plane ), nav_coarsest_mpp( plane, width, height ) );
	return nav_clamp( { view.cx + dx * ( view.mpp - mpp ), view.cy + dy * ( view.mpp - mpp ), mpp }, plane, width,
		height );
}


NavView nav_pan ( const NavView &view, const NavPlane &plane, double width, double height, double dx, double dy )
{
	return nav_clamp( { view.cx - dx * view.mpp, view.cy - dy * view.mpp, view.mpp }, plane, width, height );
}


std::string nav_limits_json ( double zoom_step )
{
	return std::format( "{{\"zoom_step\":{},\"zoom_step_min\":{},\"zoom_step_max\":{},\"zoom_in_limit\":{},"
		"\"wheel_max_notches\":{},\"key_pan\":{}}}", nav_zoom_step( zoom_step ), kZoomStepMin, kZoomStepMax,
		kZoomInLimit, kWheelMaxNotches, kKeyPanFraction );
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
