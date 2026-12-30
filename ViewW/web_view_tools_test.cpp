// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "web_view_tools_test.h"

#include "web_server.h"

#include <httplib.h>
#include <pyra/pyra.h>

#include <atomic>
#include <cstdint>
#include <format>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <vector>

namespace {

constexpr auto kNarrow = std::string_view( "&low=0.2&high=0.6&gamma=0.8" );


void require ( bool condition, const std::string &message )
{
	if (!condition) throw std::runtime_error( message );
}


// The page's browser session on the test server.
struct Browser {
	httplib::Client client_;
	httplib::Headers headers_;
	Browser ( int port, const std::string &cookie, const std::string &token ) : client_( "127.0.0.1", port ),
		headers_{ { "Cookie", cookie }, { "X-Pyra-Session", token } } { client_.set_read_timeout( 15, 0 ); }

	httplib::Response get ( const std::string &url ) {
		const auto response = client_.Get( url, headers_ );
		require( bool( response ), "No answer from " + url );
		return *response;
	}
	std::string body ( const std::string &url ) {
		const auto response = get( url );
		require( response.status == 200, std::format( "{}: {} {}", url, response.status, response.body ) );
		return response.body;
	}
	// Opens an image; returns "generation=N".
	std::string open ( const char *path ) {
		const auto response = client_.Post( "/api/open", headers_, httplib::Params{ { "path", path } } );
		require( response && response->status == 200, response ? response->body : "Open failed" );
		const auto marker = std::string_view( "\"generation\":" );
		const auto at = response->body.find( marker );
		require( at != std::string::npos, "Open response has no generation" );
		return std::format( "generation={}", std::stoull( response->body.substr( at + marker.size() ) ) );
	}
	// The cache figures: their text changes with any tile read or found.
	std::string cache () { return body( "/api/cache" ); }
};


double json_number ( const std::string &json, const std::string &key )
{
	const auto at = json.find( "\"" + key + "\":" );
	require( at != std::string::npos, "No " + key + " in " + json );
	return std::stod( json.substr( at + key.size() + 3 ) );
}


void check_labels ( Browser &browser )
{
	const auto check = [&browser] ( const char *file, const char *kind, uint32_t width, uint32_t height ) {
		const auto label = browser.get( "/api/label?" + browser.open( file ) );
		require( label.status == 200 && label.get_header_value( "X-Pyra-Label" ) == kind &&
			label.get_header_value( "Content-Type" ) == "image/jpeg", std::string( file ) + " gave no " + kind );
		auto w = 0u, h = 0u;
		auto rgb = std::vector<unsigned char>( size_t( width ) * height * 3 );
		const auto image = pyra_image_buffer{ sizeof( pyra_image_buffer ), PYRA_PIXEL_RGB8, rgb.data(), rgb.size(),
			size_t( width ) * 3 };
		require( pyra_decode_image( label.body.data(), label.body.size(), &image, &w, &h, nullptr ) == PYRA_OK &&
			w == width && h == height, std::string( file ) + ": the label has another size" );
	};
	check( "label.ptf", "label", 60, 40 );
	check( "macro.ptf", "macro", 150, 50 );
	const auto none = browser.get( "/api/label?" + browser.open( "coarse.ptf" ) );
	require( none.status == 204 && none.body.empty(), "A slide without a label gave one" );
}


// The text names the raw sample the default render shows, whatever the contrast
// on display, and an overview in between does not replace the view's samples.
void check_pixels ( Browser &browser )
{
	const auto version = browser.open( "images/rgb8/rgb8.glr" );
	const auto view = version + "&plane=0&x=0&y=0&width=3&height=2&mpp=1";
	const auto pixel = [&] ( const std::string &rest ) { return browser.body( "/api/pixel?" + version + rest ); };
	require( pixel( "&plane=0&x=1.5&y=0.5" ) == "{\"text\":\"\"}", "A pixel was read before any view" );
	const auto raw = browser.body( "/api/render?" + view );
	const auto sample = [&raw] ( size_t i ) { return int( static_cast<unsigned char>( raw[4 + i] ) ); };
	const auto expected = std::format( "R {} G {} B {}\"", sample( 0 ), sample( 1 ), sample( 2 ) );
	const auto text = pixel( "&plane=0&x=1.5&y=0.5" );
	require( text.starts_with( "{\"text\":\"x 1, y 0" ) && text.find( expected ) != std::string::npos,
		text + " instead of " + expected );
	require( browser.body( "/api/render?" + view + std::string( kNarrow ) ) != raw, "The contrast changed nothing" );
	browser.body( "/api/render?" + version + "&plane=0&overview=1" );
	require( pixel( "&plane=0&x=1.5&y=0.5" ) == text, "The contrast or the overview changed the pixel value" );
	require( pixel( "&plane=0&x=-5&y=0.5" ) == "{\"text\":\"\"}", "A pixel outside the slide has a value" );
	require( pixel( "&plane=0&display=1&x=1.5&y=0.5" ) == "{\"text\":\"\"}", "Another view's pixel was given" );
}


// A contrast change gives what a fresh render gives, without reading the cache.
void check_recolour ( Browser &browser )
{
	const auto contrast = std::string( kNarrow );
	const auto check = [&] ( const char *file, const char *plane ) {
		const auto view = std::format( "/api/render?{}&{}&x=0&y=0&width=16&height=16&mpp=1", browser.open( file ), plane );
		const auto fresh = browser.body( view + contrast );
		const auto neutral = browser.body( view );
		require( fresh != neutral, std::string( file ) + ": the contrast changed nothing" );
		const auto before = browser.cache();
		require( browser.body( view + contrast + "&recolour=1" ) == fresh, std::string( file ) + ": recolouring differs" );
		require( browser.body( view + "&recolour=1" ) == neutral, std::string( file ) + ": the default did not return" );
		require( browser.cache() == before, std::string( file ) + ": recolouring read tiles" );
	};
	check( "images/rgb8/rgb8.glr", "plane=0" );
	check( "channels_rgb16.ptf", "plane=0" );
	check( "channels_rgb.ptf", "plane=1&display=1" );
}


void check_auto ( Browser &browser )
{
	const auto version = browser.open( "channels_rgb16.ptf" );
	const auto view = version + "&plane=0&x=0&y=0&width=16&height=16&mpp=1";
	require( browser.body( "/api/contrast?" + view ) == "{\"contrast\":null}", "Auto answered before any view" );
	browser.body( "/api/render?" + view );
	const auto found = browser.body( "/api/contrast?" + view + "&low=0&high=1&gamma=2" );
	const auto low = json_number( found, "low" );
	const auto high = json_number( found, "high" );
	require( 0 <= low && low < high && high <= 1 && json_number( found, "gamma" ) == 2, "Auto gave " + found );
	require( browser.get( "/api/render?" + view + "&low=0.5&high=0.5&gamma=1" ).status == 400 &&
		browser.get( "/api/render?" + view + "&low=0.5" ).status == 400, "An invalid contrast was accepted" );
}


// The pointer keeps asking while views render: neither fails the other.
void check_pixels_while_rendering ( Browser &browser, int port, const std::string &cookie, const std::string &token )
{
	const auto version = browser.open( "channels_rgb.ptf" );
	auto stop = std::atomic<bool>( false );
	auto refused = std::atomic<int>( 0 );
	auto asked = std::atomic<int>( 0 );
	auto pointer = std::thread( [&] {
		auto other = Browser( port, cookie, token );
		while (!stop) {
			const auto answer = other.client_.Get( "/api/pixel?" + version + "&plane=0&x=1&y=1", other.headers_ );
			++asked;
			if (!answer || answer->status != 200) ++refused;
		}
	} );
	auto failed = 0;
	for (auto i = 0; i < 100 || asked < 20; ++i) {
		const auto answer = browser.client_.Get( std::format( "/api/render?{}&plane=0&x={}&y=0&width=16&height=16&mpp=1",
			version, i % 8 ), browser.headers_ );
		if (!answer || answer->status != 200) ++failed;
	}
	stop = true;
	pointer.join();
	require( failed == 0 && refused == 0, std::format( "{} renders and {} of {} pixel requests failed", failed,
		refused.load(), asked.load() ) );
}

} // namespace


void run_view_tools_tests ( const WebTestRun &run, int port, const std::string &cookie, const std::string &token )
{
	auto browser = Browser( port, cookie, token );
	run( "test_web_label_macro_and_none", [&] { check_labels( browser ); } );
	run( "test_web_pixel_reads_held_view", [&] { check_pixels( browser ); } );
	run( "test_web_recolour_equals_fresh_render", [&] { check_recolour( browser ); } );
	run( "test_web_auto_contrast", [&] { check_auto( browser ); } );
	run( "test_web_pixel_never_fails_a_render", [&] { check_pixels_while_rendering( browser, port, cookie, token ); } );
	run( "test_web_view_tools_refuse_stale_generation", [&] {
		const auto old = browser.open( "label.ptf" );
		browser.open( "coarse.ptf" );
		for (const auto *url : { "/api/label?", "/api/pixel?plane=0&x=0&y=0&", "/api/contrast?plane=0&x=0&y=0&width=1&height=1&mpp=1&" })
			require( browser.get( url + old ).status == pyra::web::kStaleGenerationStatus, std::string( url ) + " served an old slide" );
	} );
}
