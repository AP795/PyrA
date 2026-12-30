// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// Pvue's browser client, compiled to WebAssembly: one remote ("sister") slide
// opened from the server's geometry, fed with the server's stored tiles and
// rendered here by Pvue's display rule (view_compose), which composes channels
// the server sends as they are stored. Flat exports for pvue_worker.js; one
// slide at a time, used from one worker thread.

#include "pvue/cache_text.h"
#include "pvue/contrast.h"
#include "display_rgba.h"
#include "pvue/pvue_cache.h"
#include "pvue/pvue_http.h"
#include "pvue/view_compose.h"

#include <pyra/pyra.h>

#include <emscripten/emscripten.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace {

constexpr uint64_t kBytesPerMiB = uint64_t{ 1024 } * 1024;

struct Client {
	pyra_context *context = nullptr;
	uint64_t compressed_bytes = 0;		// the compressed cache's budget
	uint64_t decoded_bytes = 0;			// the decoded cache's budget (0: none)
	std::array<double, 15> cache{};		// pvue_client_cache's answer
	pyra_wsi *wsi = nullptr;
	std::string error;
	std::vector<pyra_tile_id> missing;
	std::vector<pyra::pvue::PlaneDesc> planes;
	bool gallery = false;
	std::vector<uint32_t> composites;	// display_composites' planes, three per composite
// The last view and the last overview, each with its samples (pvue_client_target
// chooses), and the last frame decoded for the server.
	std::array<pyra::pvue::Frame, 2> frames;
	pyra::pvue::Frame decoded;
	pyra::pvue::Contrast contrast;		// of the next renders and recolours
	size_t target = 0;					// the frame they work on
	const pyra::pvue::Frame *result = &decoded;	// pvue_client_pixels' frame
	std::array<double, 2> window{};		// pvue_client_auto's answer
	std::string text;					// pvue_client_pixel_text's answer
	std::vector<unsigned char> samples;
	pyra::pvue::Frame &frame () { return frames[target]; }
};

Client client;


// The frames go with the slide: they borrow its colour profiles.
void close_slide ()
{
	client.frames = {};
	client.decoded = {};
	client.result = &client.decoded;
	if (client.wsi)
		pyra_close( client.wsi, nullptr );
	if (client.context)
		pyra_context_destroy( client.context, nullptr );
	client.wsi = nullptr;
	client.context = nullptr;
	client.missing.clear();
	client.planes.clear();
	client.composites.clear();
}


int report ( pyra_status status, const pyra_error &error )
{
	client.error = status == PYRA_OK ? std::string{} : std::string( error.message );
	return status;
}


int report ( pyra_status status, const std::string &error )
{
	client.error = status == PYRA_OK ? std::string{} : error;
	return status;
}


pyra::pvue::ViewRect view_rect ( double x, double y, double width, double height, double mpp )
{
	return { x, y, width, height, mpp };
}

} // namespace


extern "C" {

// Opens the slide a geometry blob describes, with budgets of `tbf_mib` for the
// compressed and `pbf_mib` for the decoded tile cache (0: none), laid out as
// `topology` (PYRA_CACHE_ARENA or PYRA_CACHE_PER_LEVEL), and up to `threads`
// decode threads (the
// calling thread included; at most PYRA_CLIENT_MAX_THREADS, the module's pool).
// Returns a pyra_status.
EMSCRIPTEN_KEEPALIVE int pvue_client_open ( const uint8_t *geometry, size_t size, double tbf_mib, double pbf_mib,
	uint32_t topology, uint32_t threads )
{
	close_slide();
	auto options = pyra_context_options{};
	pyra_context_options_init( &options );
	options.decode_threads = std::clamp<uint32_t>( threads, 1, PYRA_CLIENT_MAX_THREADS );
	options.max_image_pixels = uint64_t( pyra::pvue::kMaxRenderEdge ) * pyra::pvue::kMaxRenderEdge;
	options.compressed_cache_bytes = uint64_t( std::max( 1.0, tbf_mib ) ) * kBytesPerMiB;
	options.decoded_cache_bytes = uint64_t( std::max( 0.0, pbf_mib ) ) * kBytesPerMiB;
	options.cache_topology = topology == PYRA_CACHE_PER_LEVEL ? PYRA_CACHE_PER_LEVEL : PYRA_CACHE_ARENA;
	client.compressed_bytes = options.compressed_cache_bytes;
	client.decoded_bytes = options.decoded_cache_bytes;
	auto error = pyra_error{};
	auto status = pyra_context_create( &options, &client.context, &error );
	if (status == PYRA_OK)
		status = pyra_open_remote( client.context, geometry, size, &client.wsi, &error );
	if (status != PYRA_OK) {
		close_slide();
		return report( status, error );
	}
	auto reason = std::string{};
	if (!pyra::pvue::slide_planes( client.wsi, &client.planes, &client.gallery, &reason )) {
		close_slide();
		return report( PYRA_IO_ERROR, reason );
	}
	for (const auto &composite : pyra::pvue::display_composites( client.planes, client.gallery ))
		client.composites.insert( client.composites.end(), composite.planes.begin(), composite.planes.end() );
	return report( PYRA_OK, error );
}


EMSCRIPTEN_KEEPALIVE void pvue_client_close ()
{
	close_slide();
}


// The open slide's colour composites (pyra::pvue::display_composites):
// pvue_client_composite_planes points at their R, G and B plane indices, three
// per composite; the R plane is the composite's reference.
EMSCRIPTEN_KEEPALIVE uint32_t pvue_client_composite_count () { return uint32_t( client.composites.size() / 3 ); }
EMSCRIPTEN_KEEPALIVE const uint32_t *pvue_client_composite_planes () { return client.composites.data(); }


EMSCRIPTEN_KEEPALIVE int pvue_client_put ( uint32_t level, uint32_t tile, const uint8_t *data, size_t size )
{
	auto error = pyra_error{};
	return report( pyra_put_encoded_tile( client.wsi, level, tile, data, size, &error ), error );
}


// Queues up to `capacity` tiles the last renders needed; returns how many.
// pvue_client_missing() points at them as (level, tile) uint32 pairs.
EMSCRIPTEN_KEEPALIVE int pvue_client_take_missing ( uint32_t capacity )
{
	client.missing.resize( capacity );
	auto count = size_t{ 0 };
	auto error = pyra_error{};
	const auto status = pyra_take_missing_tiles( client.wsi, client.missing.data(), capacity, &count, &error );
	client.missing.resize( status == PYRA_OK ? count : 0 );
	return status == PYRA_OK ? int( count ) : -report( status, error );
}


EMSCRIPTEN_KEEPALIVE const pyra_tile_id *pvue_client_missing ()
{
	return client.missing.data();
}


// What the next renders and recolours work on: the view's frame (0) or the
// overview's (1), and the contrast (pyra::pvue::Contrast). Until called, the
// view at the default contrast.
EMSCRIPTEN_KEEPALIVE void pvue_client_target ( uint32_t overview, double low, double high, double gamma )
{
	client.target = overview != 0 ? 1 : 0;
	const auto contrast = pyra::pvue::Contrast{ low, high, gamma };
	client.contrast = pyra::pvue::contrast_valid( contrast ) ? contrast : pyra::pvue::Contrast{};
}


// Renders a rectangle (microns) of one plane at `mpp` to RGBA8. Returns OK,
// INCOMPLETE (missing tiles are background and now queued) or an error.
EMSCRIPTEN_KEEPALIVE int pvue_client_render ( uint32_t plane, double x, double y, double width, double height,
	double mpp, int apply_icc )
{
	auto error = std::string{};
	const auto status = pyra::pvue::render_plane( client.wsi, plane, view_rect( x, y, width, height, mpp ),
		&client.frame(), &error, apply_icc != 0, client.contrast );
	client.result = &client.frame();
	report( status == PYRA_INCOMPLETE ? PYRA_OK : status, error );
	return status;
}


// Renders the display view around `reference`: the composite of its R, G and B
// channels when the slide has them, otherwise the plane itself. Same results as
// pvue_client_render.
EMSCRIPTEN_KEEPALIVE int pvue_client_render_display ( uint32_t reference, double x, double y, double width,
	double height, double mpp, int apply_icc )
{
	const auto recipe = pyra::pvue::display_recipe( client.planes, client.gallery, reference );
	auto error = std::string{};
	const auto status = pyra::pvue::render_display( client.wsi, recipe, view_rect( x, y, width, height, mpp ),
		&client.frame(), &error, apply_icc != 0, client.contrast );
	client.result = &client.frame();
	report( status == PYRA_INCOMPLETE ? PYRA_OK : status, error );
	return status;
}


// The target's last render under the target's contrast, from the samples it
// kept (pyra::pvue::recolour_frame): 1, or 0 when it holds none.
EMSCRIPTEN_KEEPALIVE int pvue_client_recolour ()
{
	client.result = &client.frame();
	return pyra::pvue::recolour_frame( &client.frame(), client.contrast );
}


// Auto over the part of the last view inside a rectangle
// (pyra::pvue::frame_auto_contrast): points at Low and High, or null.
EMSCRIPTEN_KEEPALIVE const double *pvue_client_auto ( double x, double y, double width, double height, double mpp )
{
	auto contrast = pyra::pvue::Contrast{};
	if (!pyra::pvue::frame_auto_contrast( client.frames[0], view_rect( x, y, width, height, mpp ), &contrast ))
		return nullptr;
	client.window = { contrast.low, contrast.high };
	return client.window.data();
}


// The last view's sample at a position (pyra::pvue::frame_pixel_text).
EMSCRIPTEN_KEEPALIVE const char *pvue_client_pixel_text ( double x, double y )
{
	client.text = pyra::pvue::frame_pixel_text( client.frames[0], x, y );
	return client.text.c_str();
}


EMSCRIPTEN_KEEPALIVE int pvue_client_icc_supported ()
{
	return pyra::pvue::kIccSupported;
}


// Decodes a frame the server rendered and encoded (/api/render?encoding=htj2k:
// display RGB8, losslessly) into the RGBA8 pixels pvue_client_pixels returns.
EMSCRIPTEN_KEEPALIVE int pvue_client_decode ( const uint8_t *data, size_t size )
{
	auto error = pyra_error{};
	auto width = uint32_t{ 0 };
	auto height = uint32_t{ 0 };
	auto status = pyra_decode_image( data, size, nullptr, &width, &height, &error );
	if (status != PYRA_OK)
		return report( status, error );
	const auto row = size_t( width ) * 3;
	client.samples.assign( row * height, 0 );
	const auto buffer = pyra_image_buffer{ sizeof( pyra_image_buffer ), PYRA_PIXEL_RGB8,
		client.samples.data(), client.samples.size(), row };
	status = pyra_decode_image( data, size, &buffer, &width, &height, &error );
	if (status != PYRA_OK)
		return report( status, error );
	auto layout = pyra_image_layout{};
	layout.struct_size = sizeof( layout );
	layout.pixel_format = PYRA_PIXEL_RGB8;
	layout.width = width;
	layout.height = height;
	layout.row_stride_bytes = row;
	layout.capacity_bytes = client.samples.size();
	client.decoded.width = width;
	client.decoded.height = height;
	client.decoded.rgba.resize( size_t( width ) * height * 4 );
//	RGB8 at full range: the conversion copies the samples and sets alpha.
	pyra::pvue::display_rgba( client.samples.data(), layout, 255.0, client.decoded.rgba.data() );
	client.result = &client.decoded;
	return report( PYRA_OK, error );
}


EMSCRIPTEN_KEEPALIVE const unsigned char *pvue_client_pixels () { return client.result->rgba.data(); }
EMSCRIPTEN_KEEPALIVE uint32_t pvue_client_width () { return client.result->width; }
EMSCRIPTEN_KEEPALIVE uint32_t pvue_client_height () { return client.result->height; }
EMSCRIPTEN_KEEPALIVE const char *pvue_client_error () { return client.error.c_str(); }


// The open slide's caches, as doubles: compressed bytes in use, budget, hits
// and misses, then the same for decoded, then the tiles each holds, compressed
// and decoded (pvue::cache_use); then a per-level cache's share at the last
// render's level (pvue::level_use): its index (-2 in Arena topology), whether it
// is synthetic, the compressed and decoded tiles held there and the decoded
// slots allocated. Null without an open slide.
EMSCRIPTEN_KEEPALIVE const double *pvue_client_cache ()
{
	if (!client.context)
		return nullptr;
	auto use = pyra::pvue::CacheUse{};
	if (!client.wsi || !pyra::pvue::cache_use( client.context, client.compressed_bytes, client.decoded_bytes, &use ))
		return nullptr;
	client.cache = { double( use.compressed_bytes ), double( use.compressed_cap ), double( use.compressed_hits ),
		double( use.compressed_misses ), double( use.decoded_bytes ), double( use.decoded_cap ), double( use.decoded_hits ),
		double( use.decoded_misses ), double( use.compressed_tiles ), double( use.decoded_tiles ), -2, 0, 0, 0, 0 };
	if (auto level = pyra::pvue::LevelUse{}; pyra::pvue::level_use( client.wsi, -1, &level ))
		std::copy_n( std::array<double, 5>{ double( level.level ), level.synthetic ? 1.0 : 0.0,
			double( level.compressed_tiles ), double( level.decoded_tiles ), double( level.decoded_slots ) }.begin(), 5,
			client.cache.begin() + 10 );
	return client.cache.data();
}



// Empties the open slide's caches named by `caches` (PYRA_CACHE_COMPRESSED |
// PYRA_CACHE_DECODED; pyra_clear_cache). Returns a pyra_status.
EMSCRIPTEN_KEEPALIVE int pvue_client_clear ( uint32_t caches )
{
	if (!client.wsi)
		return report( PYRA_INVALID_ARGUMENT, "No slide is open" );
	auto error = pyra_error{};
	const auto status = pyra_clear_cache( client.wsi, caches, nullptr, &error );
	return status == PYRA_OK ? status : report( status, error );
}

} // extern "C"
