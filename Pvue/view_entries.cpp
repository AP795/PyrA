// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "pvue/view_entries.h"

#include "pvue/pvue_view.h"

#include <cmath>
#include <format>

namespace pyra::pvue {
namespace {

// The name of an unnamed plane in the list.
constexpr auto kUnnamedChannel = "Default";
constexpr auto kLabelSeparator = " · ";

bool same_position ( double a, double b )
{
	return a == b || ( std::isnan( a ) && std::isnan( b ) );
}


ViewEntry plane_entry ( const PlaneDesc &plane, uint32_t index )
{
	auto entry = ViewEntry{};
	entry.key = std::to_string( index );
	entry.reference = index;
	entry.channel = plane.channel;
	entry.icc_available = plane.icc_available;
	entry.z_is_index = std::isnan( plane.z );
	entry.z = entry.z_is_index ? double( index ) : plane.z;
	entry.label = ( entry.channel.empty() ? std::string( kUnnamedChannel ) : entry.channel ) + kLabelSeparator +
		z_label( entry.z, entry.z_is_index );
	return entry;
}

} // namespace


std::string z_label ( double z, bool z_is_index )
{
	return z_is_index ? std::format( "Z plane {}", int64_t( z ) + 1 ) : std::format( "Z {} µm", z );
}


ViewList view_entries ( const std::vector<PlaneDesc> &planes, bool gallery, uint32_t default_plane )
{
	auto list = ViewList{};
	const auto fallback = default_plane < planes.size() ? default_plane : 0u;
	auto preferred = std::size_t( -1 );
	for (const auto &composite : display_composites( planes, gallery )) {
		const auto reference = composite.planes.front();
		auto entry = plane_entry( planes[reference], reference );
		entry.key = "display:" + entry.key;
		entry.display = true;
		entry.icc_available = false;
		entry.channel = kColourChannel;
		entry.label = std::string( kColourChannel ) + kLabelSeparator + z_label( entry.z, entry.z_is_index );
		if (preferred == std::size_t( -1 ) && !planes.empty() &&
			same_position( planes[reference].z, planes[fallback].z ))
			preferred = list.entries.size();
		list.entries.push_back( std::move( entry ) );
	}
	const auto composites = list.entries.size();
	for (auto i = uint32_t{ 0 }; i < planes.size(); ++i)
		list.entries.push_back( plane_entry( planes[i], i ) );
	if (preferred != std::size_t( -1 ))
		list.preferred = preferred;
	else
		list.preferred = composites > 0 ? 0 : composites + fallback;
	return list;
}

} // namespace pyra::pvue
