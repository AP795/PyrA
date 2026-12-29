// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// Pvue's viewer settings against tests/vectors/settings.txt, the cases
// web/pvue_view_test.cjs checks on the JS twin (Pvue.settings).

#include "pvue/settings.h"
#include "vectors.h"

#include <set>
#include <stdexcept>
#include <string>

bool run_case ( const char *name, void ( *test )() );

namespace {

using pyra::pvue::test::Vector;

void require ( bool condition, const std::string &message )
{
	if (!condition) throw std::runtime_error( message );
}


void test_settings_halo_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "settings.txt", "halo" ))
		require( pyra::pvue::view_halo_setting( v.number( 0 ) ) == int( v.results()[0] ), "failed: " + v.line );
}


void test_settings_cache_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "settings.txt", "cache" )) {
		const auto field = v.words[0] == "tbf" ? pyra::pvue::CacheField::Tbf : pyra::pvue::CacheField::Pbf;
		require( pyra::pvue::cache_size_valid( field, v.number( 1 ), v.number( 2 ) ) == ( v.result == "1" ),
			"failed: " + v.line );
	}
}


void test_settings_apply_vectors ()
{
	for (const auto &v : pyra::pvue::test::read_vectors( "settings.txt", "apply" )) {
		const auto before = pyra::pvue::CacheChoice{ v.number( 0 ), v.number( 1 ), int( v.number( 2 ) ) };
		const auto after = pyra::pvue::CacheChoice{ v.number( 3 ), v.number( 4 ), int( v.number( 5 ) ) };
		const auto apply = pyra::pvue::settings_apply( before, after, v.number( 6 ) != 0, v.number( 7 ) != 0,
			v.number( 8 ) != 0 );
		const auto expected = v.results();
		require( apply.reopen == ( expected[0] != 0 ) && apply.reset_compressed == ( expected[1] != 0 ) &&
			apply.reset_decoded == ( expected[2] != 0 ), "failed: " + v.line );
	}
}


// Every text has its vector, and each vector its text: a text renamed or
// reworded on one side fails here.
void test_settings_text_vectors ()
{
	auto keys = std::set<std::string>{};
	for (const auto &v : pyra::pvue::test::read_vectors( "settings.txt", "text" )) {
		auto found = false;
		for (auto i = 0; i < int( pyra::pvue::SettingsText::Count ); ++i) {
			const auto text = pyra::pvue::SettingsText( i );
			if (v.words[0] != pyra::pvue::settings_text_key( text ))
				continue;
			require( v.result == pyra::pvue::settings_text( text ), "failed: " + v.line );
			found = true;
		}
		require( found, "no such text: " + v.line );
		keys.insert( v.words[0] );
	}
	require( keys.size() == size_t( pyra::pvue::SettingsText::Count ), "a text has no vector" );
	const auto json = pyra::pvue::settings_json();
	require( json.find( "\"halo_max\":50" ) != std::string::npos && json.find( "\"tbf_min\":1" ) != std::string::npos,
		"settings_json lacks its bounds: " + json );
}

} // namespace


bool run_settings_tests ()
{
	auto passed = true;
	passed &= run_case( "test_settings_halo_vectors", test_settings_halo_vectors );
	passed &= run_case( "test_settings_cache_vectors", test_settings_cache_vectors );
	passed &= run_case( "test_settings_apply_vectors", test_settings_apply_vectors );
	passed &= run_case( "test_settings_text_vectors", test_settings_text_vectors );
	return passed;
}
