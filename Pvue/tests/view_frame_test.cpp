// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// Pvue's frame rules against tests/vectors/view_frame.txt, the cases
// web/pvue_view_test.cjs checks on the JS twin.

#include "vectors.h"
#include "pvue/view_frame.h"

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

bool run_case ( const char *name, void ( *test )() );

namespace {

using pyra::pvue::ViewRect;
using pyra::pvue::test::Vector;
using pyra::pvue::test::near;

void require ( bool condition, const std::string &message )
{
	if (!condition) throw std::runtime_error( message );
}


ViewRect rect ( const Vector &vector, std::size_t at )
{
	return { vector.number( at ), vector.number( at + 1 ), vector.number( at + 2 ), vector.number( at + 3 ),
		vector.number( at + 4 ) };
}


void test_view_frame_scale_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_frame.txt", "scale" )) {
		const auto scale = pyra::pvue::raster_scale( v.number( 0 ), v.number( 1 ), uint32_t( v.number( 2 ) ) );
		require( near( scale, v.results()[0] ), "failed: " + v.line );
	}
}


void test_view_frame_clip_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_frame.txt", "clip" )) {
		const auto clip = pyra::pvue::raster_clip( { v.number( 0 ), v.number( 1 ), 0, 0, v.number( 2 ) },
			int( v.number( 3 ) ), int( v.number( 4 ) ),
			{ v.number( 5 ), v.number( 6 ), v.number( 7 ), v.number( 8 ), 0 } );
		if (v.result == "none") {
			require( !clip, "failed: " + v.line );
			continue;
		}
		const auto expected = v.results();
		require( clip && clip->x0 == expected[0] && clip->y0 == expected[1] &&
			clip->x1 == expected[2] && clip->y1 == expected[3], "failed: " + v.line );
	}
}


void test_view_frame_halo_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_frame.txt", "halo" )) {
		const auto halo = pyra::pvue::halo_view( rect( v, 0 ), int( v.number( 5 ) ), uint32_t( v.number( 6 ) ) );
		const auto expected = v.results();
		require( near( halo.x_um, expected[0] ) && near( halo.y_um, expected[1] ) &&
			near( halo.width_um, expected[2] ) && near( halo.height_um, expected[3] ) && halo.mpp == v.number( 4 ),
			"failed: " + v.line );
	}
}


void test_view_frame_covered_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_frame.txt", "covered" ))
		require( pyra::pvue::view_covered( rect( v, 0 ), rect( v, 5 ) ) == ( v.result == "1" ), "failed: " + v.line );
}


void test_view_frame_served_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_frame.txt", "served" ))
		require( pyra::pvue::view_served( rect( v, 0 ), rect( v, 5 ) ) == ( v.result == "1" ), "failed: " + v.line );
}


void test_view_frame_retry_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_frame.txt", "retry" ))
		require( pyra::pvue::halo_retry( rect( v, 0 ), rect( v, 5 ) ) == ( v.result == "1" ), "failed: " + v.line );
}


void test_view_frame_request_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_frame.txt", "request" )) {
		auto failure = std::optional<pyra::pvue::HaloFailure>{};
		if (v.words.at( 7 ) != "-")
			failure = pyra::pvue::HaloFailure{ v.number( 7 ), int( v.number( 8 ) ) };
		const auto request = pyra::pvue::view_request( rect( v, 0 ), int( v.number( 5 ) ), failure,
			uint32_t( v.number( 6 ) ) );
		const auto expected = v.results();
		require( near( request.x_um, expected[0] ) && near( request.y_um, expected[1] ) &&
			near( request.width_um, expected[2] ) && near( request.height_um, expected[3] ) &&
			request.mpp == v.number( 4 ), "failed: " + v.line );
	}
}


void test_view_frame_overview_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_frame.txt", "overview" )) {
		const auto overview = pyra::pvue::overview_view(
			{ v.number( 0 ), v.number( 1 ), v.number( 2 ), v.number( 3 ), 0 }, uint32_t( v.number( 4 ) ) );
		require( near( overview.mpp, v.results()[0] ) && overview.x_um == v.number( 0 ) &&
			overview.width_um == v.number( 2 ), "failed: " + v.line );
	}
}

bool near_rect ( const pyra::pvue::PixelRect &rect, const std::vector<double> &expected, std::size_t at )
{
	return near( rect.x, expected[at] ) && near( rect.y, expected[at + 1] ) && near( rect.width, expected[at + 2] ) &&
		near( rect.height, expected[at + 3] );
}


void test_view_frame_backdrop_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_frame.txt", "backdrop" )) {
		const auto backdrop = pyra::pvue::backdrop_rects( { v.number( 0 ), v.number( 1 ), v.number( 2 ), v.number( 3 ), 0 },
			v.number( 4 ), v.number( 5 ), rect( v, 6 ) );
		if (v.result == "none") {
			require( !backdrop.shown, "failed: " + v.line );
			continue;
		}
		const auto expected = v.results();
		require( backdrop.shown && near_rect( backdrop.source, expected, 0 ) && near_rect( backdrop.target, expected, 4 ),
			"failed: " + v.line );
	}
}


void test_view_frame_placed_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_frame.txt", "placed" )) {
		const auto placed = pyra::pvue::placed_rect( { v.number( 0 ), v.number( 1 ), v.number( 2 ), v.number( 3 ), 0 },
			{ v.number( 4 ), v.number( 5 ), 0, 0, v.number( 6 ) } );
		require( near_rect( placed, v.results(), 0 ), "failed: " + v.line );
	}
}

} // namespace


bool run_view_frame_tests ()
{
	auto passed = true;
	passed &= run_case( "test_view_frame_scale_vectors", test_view_frame_scale_vectors );
	passed &= run_case( "test_view_frame_clip_vectors", test_view_frame_clip_vectors );
	passed &= run_case( "test_view_frame_halo_vectors", test_view_frame_halo_vectors );
	passed &= run_case( "test_view_frame_covered_vectors", test_view_frame_covered_vectors );
	passed &= run_case( "test_view_frame_served_vectors", test_view_frame_served_vectors );
	passed &= run_case( "test_view_frame_retry_vectors", test_view_frame_retry_vectors );
	passed &= run_case( "test_view_frame_request_vectors", test_view_frame_request_vectors );
	passed &= run_case( "test_view_frame_overview_vectors", test_view_frame_overview_vectors );
	passed &= run_case( "test_view_frame_backdrop_vectors", test_view_frame_backdrop_vectors );
	passed &= run_case( "test_view_frame_placed_vectors", test_view_frame_placed_vectors );
	return passed;
}
