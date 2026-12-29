// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// The recording both viewers replay (recording.h): its fit rule, its text and
// the replay report.

#include "pvue/recording.h"

#include <format>
#include <stdexcept>
#include <string>

bool run_case ( const char *name, void ( *test )() );

namespace {

using pyra::pvue::RecordedPlane;
using pyra::pvue::Recording;

void require ( bool condition, const std::string &message )
{
	if (!condition) throw std::runtime_error( message );
}


Recording sample ()
{
	auto recording = Recording{ "slides/a b.ptf" };
	recording.planes = { { "G", 0, false, false, 0, 0, 1000, 500 }, { "Colour (R, G, B)", 0, true, false, 0, 0, 1000, 500 },
		{ "", 2, false, true, 0, 0, 1000, 500 } };
	recording.requests = { { -50, -20, 400, 300, 0.5, "G", 0, false }, { 100, 100, 200, 100, 0.25, "Colour (R, G, B)", 0, true },
		{ 0, 0, 1000, 500, 2, "", 2, false } };
	return recording;
}


void test_recording_text_round_trip ()
{
	const auto recording = sample();
	auto parsed = Recording{};
	auto error = std::string{};
	require( pyra::pvue::parse_recording( pyra::pvue::recording_text( recording ), &parsed, &error ), error );
	require( parsed.source == recording.source && parsed.planes.size() == 3 && parsed.requests.size() == 3 &&
		parsed.planes[1].channel == "Colour (R, G, B)" && parsed.planes[1].display && parsed.planes[2].z_is_index &&
		parsed.planes[2].channel.empty() && parsed.requests[0].x == -50 && parsed.requests[1].mpp == 0.25 &&
		parsed.requests[1].display, "the text did not read back as written" );
}


void test_recording_text_refuses_malformed ()
{
	auto parsed = Recording{};
	auto error = std::string{};
	require( !pyra::pvue::parse_recording( "{\"version\":2}", &parsed, &error ) && !error.empty(),
		"a JSON recording was read as text" );
	require( !pyra::pvue::parse_recording( "pvue-recording 1\nrequest 0 0 0 0 -1 10 1 G\n", &parsed, &error ) &&
		error.find( "line 2" ) != std::string::npos, "a request without a width was accepted: " + error );
	require( !pyra::pvue::parse_recording( "pvue-recording 1\nview 1\n", &parsed, &error ), "an unknown entry was accepted" );
}


void test_recording_fits_its_own_slide_and_reports_mismatch ()
{
	const auto recording = sample();
	require( pyra::pvue::recording_fits( recording, recording.planes ).empty(), "a recording did not fit its own slide" );
	auto smaller = recording.planes;
	smaller[0].width = 300;
	const auto edge = pyra::pvue::recording_fits( recording, smaller );
	require( edge.starts_with( "recorded view 1 showed (0.0, 0.0)–(350.0, 280.0) µm of plane \"G\" z=0" ), edge );
	auto missing = recording.planes;
	missing.erase( missing.begin() + 1 );
	require( pyra::pvue::recording_fits( recording, missing ) == "this slide has no plane \"Colour (R, G, B)\" z=0 (colour)",
		pyra::pvue::recording_fits( recording, missing ) );
	auto micron = recording.planes;
	micron[2].z_is_index = false;
	require( pyra::pvue::recording_fits( recording, micron ).find( "gives Z as µm here" ) != std::string::npos,
		"Z units were not compared" );
}


void test_recording_fits_within_one_output_pixel ()
{
	const auto recording = sample();
	auto planes = recording.planes;
	planes[0].width = 349.6;		// view 1 shows up to 350 µm at 0.5 µm/px: under one pixel short
	require( pyra::pvue::recording_fits( recording, planes ).empty(), "a sub-pixel difference refused the slide" );
}


void test_recording_timing_and_run_text ()
{
	const auto stats = pyra::pvue::summarize_timings( { 100, 2, 4, 1, 3 } );
	require( stats.count == 5 && stats.median_ms == 3 && stats.p95_ms == 100 && stats.min_ms == 1 && stats.total_ms == 110,
		"timing summary" );
	const auto text = pyra::pvue::replay_run_text( { 5, stats, 1, 2, false, 250 } );
	require( text.starts_with( "Recorded: 5   Attempted: 5\nFailed: 1   Incomplete: 2\nCancelled: no\n" ) &&
		text.find( "Median: 3.000 ms\nP95: 100.000 ms\n" ) != std::string::npos &&
		text.ends_with( "Replay wall time: 250.000 ms\n" ), text );
}

} // namespace


bool run_recording_tests ()
{
	auto passed = true;
	passed &= run_case( "test_recording_text_round_trip", test_recording_text_round_trip );
	passed &= run_case( "test_recording_text_refuses_malformed", test_recording_text_refuses_malformed );
	passed &= run_case( "test_recording_fits_its_own_slide_and_reports_mismatch",
		test_recording_fits_its_own_slide_and_reports_mismatch );
	passed &= run_case( "test_recording_fits_within_one_output_pixel", test_recording_fits_within_one_output_pixel );
	passed &= run_case( "test_recording_timing_and_run_text", test_recording_timing_and_run_text );
	return passed;
}
