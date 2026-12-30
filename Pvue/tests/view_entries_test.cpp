// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// The plane list both viewers show (view_entries).

#include "pvue/pvue_view.h"
#include "pvue/view_entries.h"

#include <cmath>
#include <format>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

bool run_case ( const char *name, void ( *test )() );

namespace {

using pyra::pvue::PlaneDesc;

constexpr auto kNoZ = std::numeric_limits<double>::quiet_NaN();

void require ( bool condition, const std::string &message )
{
	if (!condition) throw std::runtime_error( message );
}


std::string labels ( const pyra::pvue::ViewList &list )
{
	auto text = std::string{};
	for (const auto &entry : list.entries)
		text += entry.key + "=" + list.channels.at( entry.channel_index ).label + " · " +
			pyra::pvue::z_label( entry.z, entry.z_is_index ) + "; ";
	return text;
}


PlaneDesc gray ( const char *channel, double z )
{
	return { channel, PYRA_PIXEL_GRAY8, 255, z };
}


void test_view_entries_composites_lead_per_z ()
{
	const auto planes = std::vector<PlaneDesc>{ gray( "R", 0 ), gray( "G", 0 ), gray( "B", 0 ), gray( "R", 2 ),
		gray( "G", 2 ), gray( "B", 2 ) };
	const auto list = pyra::pvue::view_entries( planes, false, 4 );
	const auto expected = std::string( "display:0=Colour (R, G, B) · Z 0 µm; display:3=Colour (R, G, B) · Z 2 µm; "
		"0=R · Z 0 µm; 1=G · Z 0 µm; 2=B · Z 0 µm; 3=R · Z 2 µm; 4=G · Z 2 µm; 5=B · Z 2 µm; " );
	require( labels( list ) == expected, "entries " + labels( list ) );
	require( list.preferred == 1 && list.entries[1].display && list.entries[1].reference == 3 &&
		list.entries[1].channel == pyra::pvue::kColourChannel, "the composite at the default plane's Z was not preferred" );
}


void test_view_entries_composite_at_default_z_of_other_channel ()
{
	const auto planes = std::vector<PlaneDesc>{ gray( "R", 0 ), gray( "G", 0 ), gray( "B", 0 ), gray( "R", 1.5 ),
		gray( "G", 1.5 ), gray( "B", 1.5 ), gray( "DAPI", 1.5 ) };
	const auto list = pyra::pvue::view_entries( planes, false, 6 );
	require( list.preferred == 1 && list.entries[1].display && list.entries[1].z == 1.5,
		std::format( "preferred {} of {}", list.preferred, labels( list ) ) );
}


void test_view_entries_plain_plane_default ()
{
	const auto list = pyra::pvue::view_entries( { { "", PYRA_PIXEL_RGB8, 255, 0 }, gray( "DAPI", 0 ) }, false, 1 );
	require( labels( list ) == "0=Default · Z 0 µm; 1=DAPI · Z 0 µm; " && list.preferred == 1, labels( list ) );
}


void test_view_entries_index_only_positions ()
{
	const auto list = pyra::pvue::view_entries( { gray( "", kNoZ ), gray( "", kNoZ ), gray( "", kNoZ ) }, false, 1 );
	require( labels( list ) == "0=Default · Z plane 1; 1=Default · Z plane 2; 2=Default · Z plane 3; " &&
		list.preferred == 1 && list.entries[2].z_is_index && list.entries[2].z == 2, labels( list ) );
}


void test_view_entries_gallery_has_no_composite ()
{
	const auto list = pyra::pvue::view_entries( { gray( "R", 0 ), gray( "G", 0 ), gray( "B", 0 ) }, true, 0 );
	require( list.entries.size() == 3 && !list.entries[0].display && list.preferred == 0, labels( list ) );
}


void test_view_entries_default_out_of_range ()
{
	const auto list = pyra::pvue::view_entries( { gray( "A", 0 ), gray( "B", 0 ) }, false, 9 );
	require( list.preferred == 0, "an unknown default plane did not fall back to the first" );
}


std::string channels ( const pyra::pvue::ViewList &list )
{
	auto text = std::string{};
	for (const auto &channel : list.channels) {
		text += channel.label + ":";
		for (const auto entry : channel.entries)
			text += std::format( " {}", entry );
		text += "; ";
	}
	return text;
}


// Planes come in any order; each channel lists its own by ascending Z.
void test_view_channels_group_and_sort ()
{
	const auto stack = pyra::pvue::view_entries( { gray( "G", 9 ), gray( "DAPI", 2 ), gray( "G", -3 ), gray( "G", 2 ) },
		false, 0 );
	require( channels( stack ) == "G: 2 3 0; DAPI: 1; ", channels( stack ) );
	const auto colour = pyra::pvue::view_entries( { gray( "R", 0 ), gray( "G", 0 ), gray( "B", 0 ), gray( "", 0 ) },
		false, 0 );
	require( channels( colour ) == "Colour (R, G, B): 0; R: 1; G: 2; B: 3; Default: 4; ", channels( colour ) );
	require( pyra::pvue::view_entries( { gray( "", 0 ), gray( "", 2 ) }, false, 0 ).channels.size() == 1,
		"an unnamed stack is not one channel" );
}


void test_entry_in_channel_keeps_focus ()
{
	using pyra::pvue::entry_in_channel;
	const auto list = pyra::pvue::view_entries( { gray( "A", 0 ), gray( "A", 2 ), gray( "A", 7 ), gray( "B", 0 ),
		gray( "B", 4 ), gray( "B", 8 ), gray( "C", 0 ) }, false, 0 );
	require( entry_in_channel( list, 2, 1 ) == 5 && entry_in_channel( list, 0, 1 ) == 3, "not the nearest Z" );
	require( entry_in_channel( list, 1, 1 ) == 3, "of two equally near positions, not the lower" );
	require( entry_in_channel( list, 2, 2 ) == 6 && entry_in_channel( list, 2, 0 ) == 2, "the focus was not kept" );
}


// Positions known only by the plane's index cannot be compared between
// channels: the same step of the stack is.
void test_entry_in_channel_index_only_positions ()
{
	const auto list = pyra::pvue::view_entries( { gray( "A", kNoZ ), gray( "A", kNoZ ), gray( "A", kNoZ ),
		gray( "B", kNoZ ), gray( "B", kNoZ ) }, false, 0 );
	require( pyra::pvue::entry_in_channel( list, 1, 1 ) == 4 && pyra::pvue::entry_in_channel( list, 3, 0 ) == 0,
		"not the same step of the stack" );
	require( pyra::pvue::entry_in_channel( list, 2, 1 ) == 4, "a step past the stack is not its last" );
}


void test_z_label_forms ()
{
	require( pyra::pvue::z_label( 2, false ) == "Z 2 µm" && pyra::pvue::z_label( -0.25, false ) == "Z -0.25 µm" &&
		pyra::pvue::z_label( 4, true ) == "Z plane 5", "Z labels differ from ViewW's" );
}

} // namespace


bool run_view_entries_tests ()
{
	auto passed = true;
	passed &= run_case( "test_view_entries_composites_lead_per_z", test_view_entries_composites_lead_per_z );
	passed &= run_case( "test_view_entries_composite_at_default_z_of_other_channel",
		test_view_entries_composite_at_default_z_of_other_channel );
	passed &= run_case( "test_view_entries_plain_plane_default", test_view_entries_plain_plane_default );
	passed &= run_case( "test_view_entries_index_only_positions", test_view_entries_index_only_positions );
	passed &= run_case( "test_view_entries_gallery_has_no_composite", test_view_entries_gallery_has_no_composite );
	passed &= run_case( "test_view_entries_default_out_of_range", test_view_entries_default_out_of_range );
	passed &= run_case( "test_view_channels_group_and_sort", test_view_channels_group_and_sort );
	passed &= run_case( "test_entry_in_channel_keeps_focus", test_entry_in_channel_keeps_focus );
	passed &= run_case( "test_entry_in_channel_index_only_positions", test_entry_in_channel_index_only_positions );
	passed &= run_case( "test_z_label_forms", test_z_label_forms );
	return passed;
}
