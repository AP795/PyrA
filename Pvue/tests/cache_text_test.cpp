// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// The cache panel's text against tests/vectors/cache_text.txt, the cases
// web/pvue_view_test.cjs checks on the JS twin.

#include "pvue/cache_text.h"
#include "vectors.h"

#include <format>
#include <stdexcept>
#include <string>

bool run_case ( const char *name, void ( *test )() );

namespace {

using pyra::pvue::test::Vector;

void require_text ( const std::string &text, const Vector &vector )
{
	if (text != vector.result)
		throw std::runtime_error( std::format( "{}\n  gave \"{}\"", vector.line, text ) );
}


pyra::pvue::CacheRow row ( const Vector &v, std::size_t at )
{
	return { v.stat( at ), v.stat( at + 1 ), v.stat( at + 2 ), v.stat( at + 3 ), v.stat( at + 4 ), v.stat( at + 5 ) };
}


void test_cache_text_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "cache_text.txt", "cache" ))
		require_text( pyra::pvue::cache_text( row( v, 0 ) ), v );
}


void test_cache_title_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "cache_text.txt", "title" ))
		require_text( pyra::pvue::cache_title( row( v, 1 ), v.words.at( 0 ) == "c" ), v );
}


void test_cache_level_text_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "cache_text.txt", "level" ))
		require_text( pyra::pvue::level_text( { int32_t( v.number( 0 ) ), v.number( 1 ) != 0, v.stat( 2 ), v.stat( 3 ),
			v.stat( 4 ) } ), v );
}

} // namespace


bool run_cache_text_tests ()
{
	auto passed = true;
	passed &= run_case( "test_cache_text_vectors", test_cache_text_vectors );
	passed &= run_case( "test_cache_title_vectors", test_cache_title_vectors );
	passed &= run_case( "test_cache_level_text_vectors", test_cache_level_text_vectors );
	return passed;
}
