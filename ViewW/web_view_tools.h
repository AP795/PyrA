// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// The page's image tools: the slide label, the pixel under the pointer and Auto
// contrast (GET /api/label, /api/pixel, /api/contrast), and the parameters they
// share with /api/render. The last two read the samples of the view the server
// rendered last, never the slide, so the caches and their figures are left alone.

#include "pvue/contrast.h"
#include "pvue/view_compose.h"

#include <pyra/pyra.h>

#include <string>

namespace httplib { struct Request; struct Response; }

namespace pyra::web {

// A finite real parameter; throws std::invalid_argument, naming it.
double parameter ( const httplib::Request &request, const char *name );

// x, y, width, height (microns) and mpp; throws std::invalid_argument.
pvue::ViewRect view_parameters ( const httplib::Request &request );

// low, high and gamma; the default contrast when absent.
pvue::Contrast contrast_parameters ( const httplib::Request &request );


// The view the server rendered last, with its samples; as a browser session
// keeps it. A composite holds three channels' samples beside its pixels.
struct HeldView {
	pvue::Frame frame;
	bool held = false;					// `frame` answers what follows
	uint32_t plane = 0;
	bool composite = false;
	bool icc = false;
	pvue::ViewRect view;
	bool shows ( uint32_t shown_plane, bool shown_composite ) const {
		return held && plane == shown_plane && composite == shown_composite;
	}
	bool same ( uint32_t shown_plane, bool shown_composite, bool shown_icc, const pvue::ViewRect &shown_view ) const;
};


// The label as a JPEG, header X-Pyra-Label "label" or "macro"; 204 No Content
// for a slide with neither.
void label_response ( pyra_wsi *wsi, httplib::Response &response );

// {"text":"x 12034, y 8551 · 1874"} for the plane at x, y (microns); empty text
// when the server does not hold that plane's view or shows nothing there.
std::string pixel_json ( const HeldView &view, uint32_t plane, bool composite, const httplib::Request &request );

// {"contrast":{"low","high","gamma"}} fitted to the held view inside the
// request's; {"contrast":null} when it cannot tell.
std::string auto_contrast_json ( const HeldView &view, uint32_t plane, bool composite,
	const httplib::Request &request );

} // namespace pyra::web
