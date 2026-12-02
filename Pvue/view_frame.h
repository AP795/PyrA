// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// Pvue's frame rules: the rectangle a viewer renders for a view (the view plus
// its halo band), when a rendered frame still serves the view, and the
// overview (minimap) request, and where the overview and a frame are drawn in a
// view. The browser page has their JS twins in web/pvue_view.js
// (Pvue.rasterScale, rasterClip, haloRequest, coversRect, servesRect, haloRetry,
// viewRequest, overviewRect, backdropRects, placedRect); tests/vectors/view_frame.txt holds
// the cases both suites check.
//
// A rectangle says nothing of its plane: a caller compares planes (and
// whatever else names a frame) itself.

#include "pvue_view.h"
#include "view_compose.h"

#include <optional>

namespace pyra::pvue {

// Coarsen the raster by this factor to fit the edge limit. Callers give the
// size in their chosen output pixels and round for their own raster grid.
double raster_scale ( double width, double height, uint32_t max_edge = kMaxRenderEdge );


struct RasterClip {
	int x0, y0, x1, y1;
};

// Keep the part of the frame inside bounds, rounding the bounds outward to
// half-open raster edges. An empty intersection keeps no pixels.
std::optional<RasterClip> raster_clip ( const ViewRect &frame, int width, int height, const ViewRect &bounds );


// The view plus a band of `halo_percent` of the view's raster width on every
// side, capped per axis so that the raster stays within `max_edge` pixels. A
// negative halo is none; a view already beyond `max_edge` gets no band.
ViewRect halo_view ( const ViewRect &view, int halo_percent, uint32_t max_edge = kMaxRenderEdge );


// `frame` holds all of `view`, at the same mpp.
bool view_covered ( const ViewRect &frame, const ViewRect &view );


// A frame rendered by halo_view still serves `view` until the view has used up
// half of the frame's actual halo on any side, so the next frame arrives before
// the halo's edge comes into view. Without a halo, until the view leaves it.
bool view_served ( const ViewRect &frame, const ViewRect &view );


// A halo frame holds about twice the tiles of its view (20%): a tile cache too
// small for it can leave it incomplete where the view alone would fit. The
// viewer then renders the view alone and remembers the resolution and halo at
// which that happened (HaloFailure), so that later views there are rendered
// without a halo; another halo setting or resolution tries the halo again.
struct HaloFailure {
	double mpp = 0.0;
	int halo_percent = 0;
};


// An incomplete frame is retried as the bare `view`: same mpp, and the frame
// was larger than the view on some axis (it carried a halo band). A frame of
// the view's own size failed for another reason than its halo.
bool halo_retry ( const ViewRect &incomplete, const ViewRect &view );


// The rectangle to render for `view`: the view alone where `failure` names its
// mpp and `halo_percent`, else halo_view( view, halo_percent, max_edge ).
ViewRect view_request ( const ViewRect &view, int halo_percent, const std::optional<HaloFailure> &failure,
	uint32_t max_edge = kMaxRenderEdge );


// The overview of a plane whose bounds are `bounds` (its mpp ignored): the
// whole plane, its longest edge kOverviewEdge pixels.
ViewRect overview_view ( const ViewRect &bounds, uint32_t overview_edge = kOverviewEdge );


// A rectangle in pixels of an image or of a view's raster.
struct PixelRect {
	double x = 0.0;
	double y = 0.0;
	double width = 0.0;
	double height = 0.0;
};


// The backdrop under a view's frame: the part of `view` inside `bounds` (the
// world rectangle an overview image of `image_width` x `image_height` pixels
// shows), as `source` pixels of that image and `target` pixels of the view's
// raster (view.mpp per pixel). `shown` false: the view and bounds do not meet.
struct BackdropRects {
	bool shown = false;
	PixelRect source;
	PixelRect target;
};

BackdropRects backdrop_rects ( const ViewRect &bounds, double image_width, double image_height,
	const ViewRect &view );


// Where a frame rendered for `frame` lands in the raster of `view`.
PixelRect placed_rect ( const ViewRect &frame, const ViewRect &view );

} // namespace pyra::pvue
