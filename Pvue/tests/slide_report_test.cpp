// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// SlideReport. The reference sequence and its text are repeated in
// web/pvue_view_test.cjs (test_slide_report_reference_sequence), which keeps
// the JS twin writing the same report.

#include "pvue/slide_report.h"

#include <algorithm>
#include <format>
#include <stdexcept>
#include <string>
#include <vector>

bool run_case ( const char *name, void ( *test )() );

namespace {

using pyra::pvue::CacheSample;
using pyra::pvue::SlideReport;

constexpr auto kMiB = uint64_t{ 1024 } * 1024;


void require ( bool condition, const std::string &message )
{
	if (!condition) throw std::runtime_error( message );
}


void require_text ( const std::string &text, const std::string &expected )
{
	require( text == expected, std::format( "report\n{}\nexpected\n{}", text, expected ) );
}


bool contains ( const std::string &text, const std::string &part )
{
	return text.find( part ) != std::string::npos;
}


// A row with the reference sequence's column widths (11 and 19 characters).
std::string row ( const char *name, const char *hits, const char *peak )
{
	return std::format( "  {:<11}   {:<19}   {}", name, hits, peak );
}


void test_slide_report_reference_sequence ()
{
	auto report = SlideReport{};
	report.opened( "slides/a.svs", 1000, { "Server TBF", "Server PBF", "Browser TBF", "Browser PBF" } );
	report.action( false, 1100 );
	report.shown( true, 1412 );
	report.action( true, 2000 );
	report.action( false, 2100 );
	report.action( false, 2120 );
	report.shown( false, 2150 );
	report.shown( true, 2185 );
	report.action( false, 3000 );
	report.action( true, 3061 );
	report.action( false, 4000 );
	report.shown( true, 4240 );
	report.action( false, 5000 );
	report.shown( true, 5396 );
	report.action( false, 6000 );
	report.cache( 0, { 64172851, 256 * kMiB, 4210, 302 } );
	report.cache( 0, { 30000000, 256 * kMiB, 5000, 310 } );
	report.cache_reset( 0 );
	report.cache( 0, { 1000, 256 * kMiB, 20, 5 } );
	report.cache( 1, { 0, 0, 0, 0 } );
	report.cache( 2, { 128 * kMiB, 128 * kMiB, 3, 0 } );
	const auto extra = report.add_cache( "Extra" );
	report.cache( extra, { kMiB, 10 * kMiB, 0, 0, false } );
	require_text( report.text( 193000 ), std::string( "Slide report: slides/a.svs (open 3 min 12 s)\n"
		"Open → first display: 412 ms\n"
		"Display after a user action: 8 actions, 2 served from the shown image\n"
		"  4 waits: mean 196 ms, median 163 ms, p95 396 ms, max 396 ms, 1 unfinished\n" ) +
		row( "Cache", "Hits", "Peak" ) + "\n" +
		row( "Server TBF", "94.0% (5,020 / 315)", "61.2 / 256.0 MiB (23.9%)" ) + "\n" +
		row( "Server PBF", "off", "off" ) + "\n" +
		row( "Browser TBF", "100.0% (3 / 0)", "128.0 / 128.0 MiB (100.0%)" ) + "\n" +
		row( "Browser PBF", "-", "-" ) + "\n" +
		row( "Extra", "n/a", "1.0 / 10.0 MiB (10.0%)" ) );
}


void test_slide_report_waits ()
{
	auto report = SlideReport{};
	report.opened( "w", 0, {} );
	report.shown( true, 10 );
	auto t = 100.0;
	for (auto wait = 1; wait <= 20; ++wait) {
		report.action( true, t );
		report.action( false, t + 1 );
		report.action( false, t + 2 );
		report.shown( true, t + 1 + wait );
		t += 100;
	}
	const auto text = report.text( t );
	require( contains( text, "60 actions, 20 served from the shown image" ), text );
	require( contains( text, "  20 waits: mean 11 ms, median 11 ms, p95 19 ms, max 20 ms" ), text );
	require( !contains( text, "unfinished" ), text );
}


void test_slide_report_open_first_display ()
{
	auto report = SlideReport{};
	report.opened( "o", 500, {} );
	report.action( false, 600 );
	require( contains( report.text( 700 ), "Open → first display: none" ), report.text( 700 ) );
	report.shown( false, 650 );
	report.shown( true, 873.4 );
	const auto text = report.text( 900 );
	require( contains( text, "Open → first display: 373 ms" ) && contains( text, "0 actions" ) &&
		contains( text, "  no waits" ), text );
}


void test_slide_report_cache_peaks ()
{
	auto report = SlideReport{};
	report.opened( "c", 0, { "TBF", "PBF" } );
	report.cache( 0, { 8 * kMiB, 32 * kMiB, 1, 3 } );
	report.cache( 0, { 2 * kMiB, 32 * kMiB, 2, 3 } );
	report.cache( 1, { 0, 0, 0, 0 } );
	const auto text = report.text( 0 );
	require( contains( text, "40.0% (2 / 3)" ) && contains( text, "8.0 / 32.0 MiB (25.0%)" ), text );
	require( contains( text, "  PBF     off" + std::string( 13, ' ' ) + "off" ), text );
}


void test_slide_report_cache_set ()
{
	const auto rows = [] ( const std::vector<std::string> &names ) {
		auto report = SlideReport{};
		report.opened( "s", 0, names );
		const auto text = report.text( 0 );
		return std::count( text.begin(), text.end(), '\n' ) - 4;
	};
	require( rows( { "TBF (compressed)", "PBF (decoded)" } ) == 2, "two declared caches, two rows" );
	require( rows( { "Server TBF", "Server PBF", "Browser TBF", "Browser PBF" } ) == 4, "four declared caches, four rows" );
	auto report = SlideReport{};
	report.opened( "s", 0, { "Server TBF" } );
	require( report.add_cache( "Browser TBF" ) == 1 && report.cache_count() == 2, "an added cache follows the declared" );
	const auto text = report.text( 0 );
	require( contains( text, "  Server TBF    -      -\n  Browser TBF   -      -" ), text );
}

} // namespace


bool run_slide_report_tests ()
{
	auto passed = true;
	passed &= run_case( "test_slide_report_reference_sequence", test_slide_report_reference_sequence );
	passed &= run_case( "test_slide_report_waits", test_slide_report_waits );
	passed &= run_case( "test_slide_report_open_first_display", test_slide_report_open_first_display );
	passed &= run_case( "test_slide_report_cache_peaks", test_slide_report_cache_peaks );
	passed &= run_case( "test_slide_report_cache_set", test_slide_report_cache_set );
	return passed;
}
