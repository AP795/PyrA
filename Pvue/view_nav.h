// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// Pvue's navigation: how a viewer fits, zooms, pans and shows a plane at 1:1,
// and how its minimap maps to the plane. ViewD's viewport and minimap use it;
// ViewW's page has the JS twin in web/pvue_view.js (Pvue.Nav), and
// tests/vectors/view_nav.txt holds the cases both test suites check.
//
// Sizes are device pixels (a viewer accounts for its display's pixel ratio, so
// 1:1 is one source pixel per physical pixel); positions are microns. The view
// is its centre and its microns per device pixel.

#include <cstdint>
#include <string>

namespace pyra::pvue {

// Zoom step of a key press or wheel notch; Settings choose it within its bounds.
inline constexpr auto kZoomStepDefault = 1.25;
inline constexpr auto kZoomStepMin = 1.05;
inline constexpr auto kZoomStepMax = 3.0;
// The finest view: this many device pixels per source pixel. The coarsest: this
// many times the fit (or native, when coarser) mpp.
inline constexpr auto kZoomInLimit = 64.0;
inline constexpr auto kZoomOutLimit = 64.0;
// A wheel event zooms by at most this many notches.
inline constexpr auto kWheelMaxNotches = 10.0;
// An arrow key pans by this fraction of the viewport.
inline constexpr auto kKeyPanFraction = 0.25;


// The plane navigated: its bounds and native mpp.
struct NavPlane {
	double x = 0;
	double y = 0;
	double width = 0;
	double height = 0;
	double native_mpp = 1;
};

struct NavView {
	double cx = 0;
	double cy = 0;
	double mpp = 1;
};


// A zoom step within [kZoomStepMin, kZoomStepMax]; the default for a non-number.
double nav_zoom_step ( double step );

// The zoom factor (mpp multiplier) of `notches` wheel notches, positive zooming
// out: step^notches, at most kWheelMaxNotches either way.
double nav_wheel_factor ( double step, double notches );

// The mpp showing all of `plane` in a viewport of `width` x `height`.
double nav_fit_mpp ( const NavPlane &plane, double width, double height );

// The view's centre kept on the plane.
NavView nav_clamp ( const NavView &view, const NavPlane &plane );

NavView nav_fit ( const NavPlane &plane, double width, double height );

// 1:1: one source pixel per device pixel, same centre.
NavView nav_native ( const NavView &view, const NavPlane &plane );

// Zooms by `factor` (mpp multiplier) about the point (dx, dy) device pixels from
// the viewport's centre, which stays over the same micron; mpp kept within the
// zoom limits.
NavView nav_zoom ( const NavView &view, const NavPlane &plane, double width, double height, double factor,
	double dx, double dy );

// The image dragged by (dx, dy) device pixels.
NavView nav_pan ( const NavView &view, const NavPlane &plane, double dx, double dy );


// A minimap's picture of the plane: the plane scaled to fit `width` x `height`
// and centred there (position relative to that area), `scale` pixels per micron.
struct MinimapBox {
	double x = 0;
	double y = 0;
	double width = 0;
	double height = 0;
	double scale = 0;
	bool valid () const { return scale > 0; }
};

MinimapBox minimap_box ( double plane_width, double plane_height, double width, double height );

// The plane position under the minimap point (px, py), kept on the plane.
void minimap_metric ( const MinimapBox &box, const NavPlane &plane, double px, double py, double *mx, double *my );


// The readouts both viewers show: zoom against 1:1 ("100.0%"), the view's
// resolution to four significant digits ("0.2500 µm/px"), and a position
// ("1234.5, -6.0 µm"). Rounded half up in integers, as the JS twin.
std::string zoom_text ( double native_mpp, double mpp );
std::string resolution_text ( double mpp );
std::string position_text ( double x, double y );

} // namespace pyra::pvue
