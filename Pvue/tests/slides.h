// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// The fixture slides pyra_standalone writes, opened for Pvue's render tests.

#include "pvue/view_compose.h"

#include <pyra/pyra.h>

#include <filesystem>
#include <format>
#include <stdexcept>
#include <string>
#include <vector>

namespace pyra::pvue::test {

// The test output folder, where pyra_standalone wrote the fixtures.
inline std::filesystem::path g_output;

inline void require ( bool condition, const std::string &message )
{
	if (!condition) throw std::runtime_error( message );
}


inline void append ( void *user, const void *data, size_t size )
{
	static_cast<std::string *>( user )->assign( static_cast<const char *>( data ), size );
}


// A context with one slide opened from a fixture, and its remote sister opened
// from the slide's geometry, holding no tile yet.
struct Slides {
	pyra_context *context = nullptr;
	pyra_wsi *native = nullptr;
	pyra_wsi *remote = nullptr;

	explicit Slides ( const char *name ) {
		require( pyra_context_create( nullptr, &context, nullptr ) == PYRA_OK, "context failed" );
		const auto path = ( g_output / name ).u8string();
		require( pyra_open( context, reinterpret_cast<const char *>( path.c_str() ), &native, nullptr ) == PYRA_OK,
			std::format( "{} does not open (run pyra_standalone first)", name ) );
		auto geometry = std::string{};
		require( pyra_get_geometry( native, append, &geometry, nullptr ) == PYRA_OK, "no geometry" );
		require( pyra_open_remote( context, geometry.data(), geometry.size(), &remote, nullptr ) == PYRA_OK,
			"the geometry does not open remotely" );
	}
	~Slides () {
		if (remote) pyra_close( remote, nullptr );
		if (native) pyra_close( native, nullptr );
		if (context) pyra_context_destroy( context, nullptr );
	}
	Slides ( const Slides & ) = delete;
	Slides &operator= ( const Slides & ) = delete;

// Puts every tile the remote slide's renders asked for, read from the native
// slide as the server sends it; false when none was missing.
	bool feed () {
		auto ids = std::vector<pyra_tile_id>( 256 );
		auto count = size_t{};
		require( pyra_take_missing_tiles( remote, ids.data(), ids.size(), &count, nullptr ) == PYRA_OK, "take failed" );
		for (auto i = size_t{}; i < count; ++i) {
			auto bytes = std::string{};
			require( pyra_read_encoded_tile( native, ids[i].level_index, ids[i].tile_index, append, &bytes, nullptr ) == PYRA_OK,
				"tile read failed" );
			require( pyra_put_encoded_tile( remote, ids[i].level_index, ids[i].tile_index, bytes.data(), bytes.size(), nullptr ) ==
				PYRA_OK, "tile put failed" );
		}
		return count > 0;
	}
};


inline pyra::pvue::ViewRect whole ( pyra_wsi *wsi, double scale )
{
	auto info = pyra_plane_info{};
	info.struct_size = sizeof( info );
	require( pyra_get_plane_info( wsi, 0, &info, nullptr ) == PYRA_OK, "no plane" );
	return { info.bounds.x_um, info.bounds.y_um, info.bounds.width_um, info.bounds.height_um, info.native_mpp * scale };
}


inline pyra::pvue::DisplayRecipe recipe_of ( pyra_wsi *wsi, uint32_t reference )
{
	auto planes = std::vector<pyra::pvue::PlaneDesc>{};
	auto gallery = false;
	auto error = std::string{};
	require( pyra::pvue::slide_planes( wsi, &planes, &gallery, &error ), error );
	return pyra::pvue::display_recipe( planes, gallery, reference );
}

} // namespace pyra::pvue::test
