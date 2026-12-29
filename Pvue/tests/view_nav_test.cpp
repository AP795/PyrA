// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// Pvue's navigation against tests/vectors/view_nav.txt, the cases
// web/pvue_view_test.cjs checks on the JS twin.

#include "vectors.h"
#include "pvue/view_nav.h"

#include <format>
#include <stdexcept>
#include <string>

bool run_case ( const char *name, void ( *test )() );

namespace {

using pyra::pvue::NavPlane;
using pyra::pvue::NavView;
using pyra::pvue::test::Vector;
using pyra::pvue::test::near;

void require ( bool condition, const std::string &message )
{
	if (!condition) throw std::runtime_error( message );
}


NavPlane plane ( const Vector &v, std::size_t at )
{
	return { v.number( at ), v.number( at + 1 ), v.number( at + 2 ), v.number( at + 3 ), v.number( at + 4 ) };
}


NavView view ( const Vector &v, std::size_t at )
{
	return { v.number( at ), v.number( at + 1 ), v.number( at + 2 ) };
}


void expect_view ( const NavView &got, const Vector &v )
{
	const auto want = v.results();
	require( near( got.cx, want[0] ) && near( got.cy, want[1] ) && near( got.mpp, want[2] ),
		std::format( "{}\n  gave {} {} {}", v.line, got.cx, got.cy, got.mpp ) );
}


void test_view_nav_fit_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_nav.txt", "fit" ))
		expect_view( pyra::pvue::nav_fit( plane( v, 0 ), v.number( 5 ), v.number( 6 ) ), v );
}


void test_view_nav_zoom_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_nav.txt", "zoom" ))
		expect_view( pyra::pvue::nav_zoom( view( v, 5 ), plane( v, 0 ), v.number( 8 ), v.number( 9 ), v.number( 10 ),
			v.number( 11 ), v.number( 12 ) ), v );
}


void test_view_nav_pan_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_nav.txt", "pan" ))
		expect_view( pyra::pvue::nav_pan( view( v, 5 ), plane( v, 0 ), v.number( 8 ), v.number( 9 ), v.number( 10 ),
			v.number( 11 ) ), v );
}


void test_view_nav_native_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_nav.txt", "native" ))
		expect_view( pyra::pvue::nav_native( view( v, 5 ), plane( v, 0 ), v.number( 8 ), v.number( 9 ) ), v );
}


void test_view_nav_clamp_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_nav.txt", "clamp" ))
		expect_view( pyra::pvue::nav_clamp( view( v, 5 ), plane( v, 0 ), v.number( 8 ), v.number( 9 ) ), v );
}


void test_view_nav_constrain_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_nav.txt", "constrain" ))
		expect_view( pyra::pvue::nav_constrain( view( v, 5 ), plane( v, 0 ), v.number( 8 ), v.number( 9 ) ), v );
}


void test_view_nav_limits_json_has_no_zoom_out_limit ()
{
	const auto json = pyra::pvue::nav_limits_json( 2.0 );
	require( json.find( "\"zoom_step\":2," ) != std::string::npos, "configured step missing: " + json );
	require( json.find( "zoom_out_limit" ) == std::string::npos, "zoom-out limit still sent: " + json );
	require( pyra::pvue::nav_limits_json( 100.0 ).find( "\"zoom_step\":3," ) != std::string::npos,
		"step not clamped" );
}


void test_view_nav_wheel_and_step_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_nav.txt", "wheel" ))
		require( near( pyra::pvue::nav_wheel_factor( v.number( 0 ), v.number( 1 ) ), v.results()[0] ), "failed: " + v.line );
	for (const auto &v : pyra::pvue::test::read_vectors( "view_nav.txt", "step" ))
		require( pyra::pvue::nav_zoom_step( v.number( 0 ) ) == v.results()[0], "failed: " + v.line );
}


void test_view_nav_minimap_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "view_nav.txt", "minimap" )) {
		const auto box = pyra::pvue::minimap_box( v.number( 0 ), v.number( 1 ), v.number( 2 ), v.number( 3 ) );
		const auto want = v.results();
		require( near( box.x, want[0] ) && near( box.y, want[1] ) && near( box.width, want[2] ) &&
			near( box.height, want[3] ) && near( box.scale, want[4] ), "failed: " + v.line );
	}
	for (const auto &v : pyra::pvue::test::read_vectors( "view_nav.txt", "minimetric" )) {
		const auto box = pyra::pvue::MinimapBox{ v.number( 0 ), v.number( 1 ), v.number( 2 ), v.number( 3 ), v.number( 4 ) };
		auto mx = 0.0;
		auto my = 0.0;
		pyra::pvue::minimap_metric( box, plane( v, 5 ), v.number( 10 ), v.number( 11 ), &mx, &my );
		const auto want = v.results();
		require( near( mx, want[0] ) && near( my, want[1] ), std::format( "{}\n  gave {} {}", v.line, mx, my ) );
	}
}


void test_view_nav_readout_vectors ()
{
	const auto check = [] ( const std::string &text, const Vector &v ) {
		require( text == v.result, std::format( "{}\n  gave \"{}\"", v.line, text ) );
	};
	for (const auto &v : pyra::pvue::test::read_vectors( "view_nav.txt", "zoomtext" ))
		check( pyra::pvue::zoom_text( v.number( 0 ), v.number( 1 ) ), v );
	for (const auto &v : pyra::pvue::test::read_vectors( "view_nav.txt", "resolution" ))
		check( pyra::pvue::resolution_text( v.number( 0 ) ), v );
	for (const auto &v : pyra::pvue::test::read_vectors( "view_nav.txt", "position" ))
		check( pyra::pvue::position_text( v.number( 0 ), v.number( 1 ) ), v );
}

} // namespace


bool run_view_nav_tests ()
{
	auto passed = true;
	passed &= run_case( "test_view_nav_fit_vectors", test_view_nav_fit_vectors );
	passed &= run_case( "test_view_nav_zoom_vectors", test_view_nav_zoom_vectors );
	passed &= run_case( "test_view_nav_pan_vectors", test_view_nav_pan_vectors );
	passed &= run_case( "test_view_nav_native_vectors", test_view_nav_native_vectors );
	passed &= run_case( "test_view_nav_clamp_vectors", test_view_nav_clamp_vectors );
	passed &= run_case( "test_view_nav_constrain_vectors", test_view_nav_constrain_vectors );
	passed &= run_case( "test_view_nav_limits_json_has_no_zoom_out_limit", test_view_nav_limits_json_has_no_zoom_out_limit );
	passed &= run_case( "test_view_nav_wheel_and_step_vectors", test_view_nav_wheel_and_step_vectors );
	passed &= run_case( "test_view_nav_minimap_vectors", test_view_nav_minimap_vectors );
	passed &= run_case( "test_view_nav_readout_vectors", test_view_nav_readout_vectors );
	return passed;
}
