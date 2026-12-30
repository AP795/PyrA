// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// A viewer's plane list: the slide's colour composites first (display_composites),
// then every plane, each with the label both viewers show, and the entry a
// first open selects. ViewD builds its list from it; ViewW's server sends it
// to the page with /api/open.

#include "view_compose.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace pyra::pvue {

struct ViewEntry {
	std::string key;				// "display:<reference>" for a composite, "<plane>" for a plane
	uint32_t reference = 0;			// the plane shown, a composite's R plane
	bool display = false;			// a colour composite (render_display around `reference`)
	std::string channel;			// kColourChannel for a composite; empty for an unnamed plane
	double z = 0;					// µm, or the plane's index when z_is_index
	bool z_is_index = false;
	std::size_t channel_index = 0;	// its channel in ViewList::channels
	bool icc_available = false;
	ContrastScale contrast;			// how its Low and High controls read
};

// What the channel list offers: a channel, or the colour composite, at every
// focal position it has. The Z slider steps through `entries`.
struct ViewChannel {
	std::string label;				// "Colour (R, G, B)", "DAPI", "Default" for an unnamed channel
	std::vector<std::size_t> entries;	// indexes into ViewList::entries, by ascending Z
};

struct ViewList {
	std::vector<ViewEntry> entries;
	std::vector<ViewChannel> channels;	// in the order of their first entries
	std::size_t preferred = 0;		// the entry a first open selects
};


// "Z 2 µm", or "Z plane 3" for a position known only by its (0-based) index.
std::string z_label ( double z, bool z_is_index );


// The list around `default_plane` (the slide's pyra.default-plane-index; 0
// without one). A first open selects the colour composite at the default
// plane's focal position, else the first composite, else the default plane.
ViewList view_entries ( const std::vector<PlaneDesc> &planes, bool gallery, uint32_t default_plane );


// The entry to show when `channel` is chosen while the focus is at `entry`:
// that entry in its own channel, else the nearest Z (the lower of two equally
// near), or the same step of the stack when either position is only an index.
std::size_t entry_in_channel ( const ViewList &list, std::size_t entry, std::size_t channel );

} // namespace pyra::pvue
