// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// Pvue's frame rules against tests/vectors/view_frame.txt, the cases
// web/pvue_view_test.cjs checks on the JS twin.

#include "vectors.h"
#include "view_frame.h"

#include <stdexcept>
#include <string>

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


void test_view_frame_overview_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_frame.txt", "overview" )) {
		const auto overview = pyra::pvue::overview_view(
			{ v.number( 0 ), v.number( 1 ), v.number( 2 ), v.number( 3 ), 0 }, uint32_t( v.number( 4 ) ) );
		require( near( overview.mpp, v.results()[0] ) && overview.x_um == v.number( 0 ) &&
			overview.width_um == v.number( 2 ), "failed: " + v.line );
	}
}

} // namespace


bool run_view_frame_tests ()
{
	auto passed = true;
	passed &= run_case( "test_view_frame_halo_vectors", test_view_frame_halo_vectors );
	passed &= run_case( "test_view_frame_covered_vectors", test_view_frame_covered_vectors );
	passed &= run_case( "test_view_frame_served_vectors", test_view_frame_served_vectors );
	passed &= run_case( "test_view_frame_overview_vectors", test_view_frame_overview_vectors );
	return passed;
}
