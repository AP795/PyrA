// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// Pvue's frame rules: the rectangle a viewer renders for a view (the view plus
// its halo band), when a rendered frame still serves the view, and the
// overview (minimap) request. The browser page has their JS twin in
// web/pvue_view.js (Pvue.haloRequest, coversView, servesView, overviewRequest);
// tests/vectors/view_frame.txt holds the cases both test suites check.
//
// A rectangle says nothing of its plane: a caller compares planes (and
// whatever else names a frame) itself.

#include "pvue_view.h"
#include "view_compose.h"

namespace pyra::pvue {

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


// The overview of a plane whose bounds are `bounds` (its mpp ignored): the
// whole plane, its longest edge kOverviewEdge pixels.
ViewRect overview_view ( const ViewRect &bounds, uint32_t overview_edge = kOverviewEdge );

} // namespace pyra::pvue
