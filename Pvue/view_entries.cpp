// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "pvue/view_entries.h"

#include "pvue/pvue_view.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace pyra::pvue {
namespace {

// The name of an unnamed channel in the list.
constexpr auto kUnnamedChannel = "Default";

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
	entry.contrast = contrast_scale( plane.format, plane.range, false );
	entry.z_is_index = std::isnan( plane.z );
	entry.z = entry.z_is_index ? double( index ) : plane.z;
	return entry;
}


// Fills `channels` from the entries: a composite and a plane never share one.
void group_channels ( ViewList *list )
{
	for (auto i = std::size_t{ 0 }; i < list->entries.size(); ++i) {
		auto &entry = list->entries[i];
		const auto found = std::find_if( list->channels.begin(), list->channels.end(), [&] ( const ViewChannel &channel ) {
			const auto &first = list->entries[channel.entries.front()];
			return first.channel == entry.channel && first.display == entry.display;
		} );
		entry.channel_index = std::size_t( found - list->channels.begin() );
		if (found == list->channels.end())
			list->channels.push_back( { entry.channel.empty() ? std::string( kUnnamedChannel ) : entry.channel, {} } );
		list->channels[entry.channel_index].entries.push_back( i );
	}
	for (auto &channel : list->channels)
		std::stable_sort( channel.entries.begin(), channel.entries.end(), [&] ( std::size_t a, std::size_t b ) {
			return list->entries[a].z < list->entries[b].z;
		} );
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
		entry.contrast = contrast_scale( planes[reference].format, planes[reference].range, true );
		entry.channel = kColourChannel;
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
	group_channels( &list );
	return list;
}


std::size_t entry_in_channel ( const ViewList &list, std::size_t entry, std::size_t channel )
{
	const auto &focus = list.entries.at( entry );
	const auto &choices = list.channels.at( channel ).entries;
	if (focus.channel_index == channel)
		return entry;
	const auto indexed = focus.z_is_index || std::any_of( choices.begin(), choices.end(), [&list] ( std::size_t i ) {
		return list.entries[i].z_is_index;
	} );
	if (indexed) {
		const auto &stack = list.channels[focus.channel_index].entries;
		const auto step = std::size_t( std::find( stack.begin(), stack.end(), entry ) - stack.begin() );
		return choices[std::min( step, choices.size() - 1 )];
	}
	return *std::min_element( choices.begin(), choices.end(), [&] ( std::size_t a, std::size_t b ) {
		return std::abs( list.entries[a].z - focus.z ) < std::abs( list.entries[b].z - focus.z );
	} );
}

} // namespace pyra::pvue
