// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "pyr/dcm_color.h"
#include "pyr/dcm_series.h"
#include "pyr/dcm_write.h"
#include "pyr/img_codec.h"
#include "pyr/ptf_write.h"
#include "pyr/staging.h"
#include "pyr/tiff_inc.h"
#include "pyr/wsi.h"
#include "pyr/wsi_session.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

bool run_wsi_buffers_tests ( std::ostream &console, std::ostream *file );
bool run_ptf_subset_tests ( const std::filesystem::path &output );
bool run_img_jxr_tests ( const std::filesystem::path &output );

namespace {

constexpr auto kTestEdge = 32;
constexpr auto kGrayValue = uint8_t{ 117 };
constexpr auto kJpegTolerance = 3;

void require ( bool condition, const std::string &message )
{
	if (!condition)
		throw std::runtime_error( message );
}


void test_img_codec_jpeg_round_trip ()
{
	auto source = priml::Pwhl<uint8_t>( { kTestEdge, kTestEdge } );
	std::fill( source.buf.begin(), source.buf.end(), kGrayValue );
	auto encoded = std::vector<uint8_t>{};
	auto error = std::string{};
	auto options = priml::TileEncodeOptions{};
	options.quality = priml::kImageDefaultLossyQuality;
	require( priml::encode_tile( priml::ImgCodec::Jpeg, source, &encoded,
		options, &error ), "JPEG encode: " + error );
	auto decoded = priml::Pwhl<uint8_t>{};
	require( priml::decode_to_image( encoded.data(), encoded.size(), decoded ),
		"JPEG decode failed" );
	require( decoded.w == kTestEdge && decoded.h == kTestEdge,
		"JPEG dimensions changed" );
	for (auto y = 0; y < decoded.h; ++y)
		for (auto x = 0; x < decoded.w; ++x)
			require( std::abs( int( decoded.rowp( y )[x] ) - kGrayValue ) <=
				kJpegTolerance, "JPEG constant image changed beyond tolerance" );
}


#if USE_OPENJPEG
void test_img_codec_jp2k_lossless_round_trip ()
{
	auto source = priml::Pwhl<uint16_t>( { kTestEdge, kTestEdge } );
	for (auto y = 0; y < source.h; ++y)
		for (auto x = 0; x < source.w; ++x)
			source.rowp( y )[x] = static_cast<uint16_t>( y * kTestEdge + x );
	auto encoded = std::vector<uint8_t>{};
	auto error = std::string{};
	require( priml::encode_tile( priml::ImgCodec::Jp2k, source, &encoded,
		{}, &error ), "JPEG 2000 encode: " + error );
	auto decoded = priml::Pwhl<uint16_t>{};
	require( priml::decode_to_image( encoded.data(), encoded.size(), decoded ),
		"JPEG 2000 decode failed" );
	require( priml::are_wh_eq( decoded, source ),
		"JPEG 2000 dimensions changed" );
	for (auto y = 0; y < source.h; ++y)
		for (auto x = 0; x < source.w; ++x)
			require( decoded.rowp( y )[x] == source.rowp( y )[x],
				"Lossless JPEG 2000 changed a sample" );
}
#endif


#if USE_JXL
void test_jxl_destination_stride ()
{
	constexpr auto width = 17;
	constexpr auto height = 11;
	constexpr auto guard = uint16_t{ 0xffff };
	auto source = priml::Pwhl<uint16_t>( { width, height } );
	for (int y = 0; y < height; ++y)
		for (int x = 0; x < width; ++x)
			source.rowp( y )[x] = static_cast<uint16_t>( y * width + x );
	auto bytes = std::vector<uint8_t>{};
	auto error = std::string{};
	auto options = priml::TileEncodeOptions{};
	options.bits_per_sample = 12;
	require( priml::encode_tile( priml::ImgCodec::Jxl, source, &bytes, options, &error ), error );
	for (const int padding : { 0, 3, -1 }) {
		auto buffer = std::vector<uint16_t>( (width + 3) * height + 2, guard );
		auto dst = priml::TileDst<uint16_t>{};
		dst.reserve = [&]( int w, int h, int &stride ) -> uint16_t * {
			require( w == width && h == height, "JXL dimensions changed" );
			stride = width + padding;
			return buffer.data() + 1;
		};
		auto diag = priml::TileDiag{};
		const auto ok = priml::decode_tile( bytes.data(), bytes.size(), priml::ColorHint::FromStream, dst, diag );
		require( ok == (padding >= 0), "JXL destination stride check failed" );
		if (ok)
			for (int y = 0; y < height; ++y)
				for (int x = 0; x < width; ++x) {
					auto &sample = buffer[1 + y * (width + padding) + x];
					require( sample == source.rowp( y )[x], "JXL samples changed" );
					sample = guard;
				}
		require( std::all_of( buffer.begin(), buffer.end(), [=]( auto v ) { return v == guard; } ),
			"JXL wrote outside the supplied rows" );
	}
}
#endif


void test_publication_competing_writers ( const std::filesystem::path &directory )
{
	auto staging = pyr::StagingDirectory{};
	auto ec = std::error_code{};
	require( staging.create( directory, ec ), ec.message() );
	const auto target = staging.path() / "export";
	auto publish = [&]( char id ) {
		const auto source = staging.path() / std::string( 1, id );
		std::ofstream( source ) << id;
		auto result = std::error_code{};
		pyr::publish_file( source, target, pyr::PublishPolicy::Create, result );
		return result;
	};
	auto a = std::async( std::launch::async, publish, 'A' );
	auto b = std::async( std::launch::async, publish, 'B' );
	const auto first = a.get();
	const auto second = b.get();
	require( (!first && second == std::errc::file_exists) || (!second && first == std::errc::file_exists),
		"Concurrent publication did not produce one winner" );
	require( std::ifstream( target ).get() == (first ? 'B' : 'A'), "Published the losing file" );
}


void test_dcm_publication_late_collision ( const std::filesystem::path &directory )
{
	auto staging = pyr::StagingDirectory{};
	auto ec = std::error_code{};
	require( staging.create( directory, ec ), ec.message() );
	const auto target = staging.path() / "entry.dcm";
	const auto auxiliary = priml::dcm_pyramid_aux_directory( target );
	auto stats = priml::DcmWriteStats{};
	stats.representative = staging.path() / "native.dcm";
	stats.instances = { stats.representative, staging.path() / "coarse.dcm" };
	for (const auto &path : stats.instances)
		std::ofstream( path ) << "staged";
	auto error = std::string{};
	auto calls = 0;
	const auto ok = priml::publish_dcm_pyramid( target, &stats, &error, [&] {
		if (++calls == 2) {
			require( std::filesystem::exists( auxiliary / "coarse.dcm" ), "Entry preceded its companions" );
			std::ofstream( target ) << "winner";
		}
		return false;
	} );
	require( !ok && calls == 2 && !error.empty() && std::ifstream( target ).get() == 'w' &&
		!std::filesystem::exists( auxiliary ), "DICOM rollback damaged a competing export or leaked a partial series" );
}


void test_render_beyond_tile_budgets ( const std::filesystem::path &output )
{
	const auto path = ( output / "bounded.ptf" ).string();
	auto error = std::string{};
	auto writer = priml::PtfWriter{};
	require( writer.open( path, &error ), "PTF open: " + error );
	auto spec = priml::PtfLevelSpec{};
	spec.tags.valid = true;
	spec.tags.mpp = 1.0;
	spec.tags.pixel_type = priml::LevelPixelType::Gray8;
	spec.tags.max_pixel_value = 255;
	spec.tile = { kTestEdge, kTestEdge };
	spec.size = { 5 * kTestEdge, 2 * kTestEdge };
	spec.codec = priml::ImgCodec::Jpeg;
	spec.encode.quality = priml::kImageDefaultLossyQuality;
	auto value = []( int x, int y ) { return 20 + 10 * ( x / kTestEdge + 5 * ( y / kTestEdge ) ); };
	auto fetch = priml::PtfTileFetch<uint8_t>(
		[&]( const priml::Rtlbr<int> &box, priml::Pwhl<uint8_t> *tile ) {
			std::fill( tile->buf.begin(), tile->buf.end(), uint8_t( value( box.tl.x, box.tl.y ) ) );
			return true;
		} );
	require( writer.add_level( spec, fetch, &error ) && writer.close( &error ), "PTF write: " + error );

	for (auto topology : { priml::CacheTopology::PerPyramid, priml::CacheTopology::PerLevel }) {
		for (bool decoded : { true, false }) {
			auto pyramid = priml::Ppyr{};
			pyramid.cache_topology = topology;
			pyramid.use_pixbf = decoded;
			pyramid.use_pixbf_auto = false;
			pyramid.pxb_cap_bytes = 3 * kTestEdge * kTestEdge;
			auto loader = priml::WsiLoader::Create( path );
			require( loader && loader->OpenFile<uint8_t>( path, pyramid ), "Cannot open tiled fixture" );
			if (!decoded)
				pyramid.tbf_cap_bytes = pyramid.levels.front().tile_buffer_bytes;
			auto render = priml::Render<uint8_t>{};
			for (bool persistent : { false, true, true }) {
				const auto frame = loader->Generate<uint8_t>( pyramid, persistent ? &render : nullptr,
					1.0f, pyramid.mrct, &spec.size );
				require( frame.w == spec.size.w && frame.h == spec.size.h &&
					!pyramid.stats.incomplete_renders && !pyramid.stats.dropped_tiles,
					"Render larger than the cache lost tiles" );
				for (int y = 0; y < frame.h; ++y)
					for (int x = 0; x < frame.w; ++x)
						require( std::abs( int( frame.rowp( y )[x] ) - value( x, y ) ) <= kJpegTolerance,
							"Earlier batch was lost or misplaced" );
			}
			require( pyramid.pxb.allocated_bytes() <= pyramid.pxb_cap_bytes &&
				pyramid.tbf.allocated_bytes() <= pyramid.tbf_cap_bytes, "Render exceeded budget" );
			for (const auto &tile : pyramid.levels.front().tiles)
				require( tile.pin_count.load() == 0, "Batch leaked pins" );
			loader->Close( pyramid );
		}
	}
}


void test_ptf_write_render_round_trip ( const std::filesystem::path &output )
{
	const auto path = ( output / "standalone.ptf" ).string();
	auto error = std::string{};
	auto writer = priml::PtfWriter{};
	require( writer.open( path, &error ), "PTF open: " + error );
	auto spec = priml::PtfLevelSpec{};
	spec.tags.valid = true;
	spec.tags.mpp = 1.0;
	spec.tags.pixel_type = priml::LevelPixelType::Gray8;
	spec.tags.max_pixel_value = 255;
	spec.size = { kTestEdge, kTestEdge };
	spec.tile = spec.size;
	spec.codec = priml::ImgCodec::Jpeg;
	spec.encode.quality = priml::kImageDefaultLossyQuality;
	auto fetch = priml::PtfTileFetch<uint8_t>(
		[] ( const priml::Rtlbr<int> &, priml::Pwhl<uint8_t> *tile ) {
			std::fill( tile->buf.begin(), tile->buf.end(), kGrayValue );
			return true;
		} );
	require( writer.add_level( spec, fetch, &error ), "PTF write: " + error );
	require( writer.close( &error ), "PTF close: " + error );
	auto pyramid = priml::Ppyr{};
	auto loader = priml::WsiLoader::Create( path );
	require( loader && loader->OpenFile<uint8_t>( path, pyramid ),
		"PTF reader could not open generated file" );
	auto rendered = loader->Generate<uint8_t>( pyramid, nullptr, 1.0f,
		pyramid.mrct, &spec.size );
	loader->Close( pyramid );
	require( rendered.w == kTestEdge && rendered.h == kTestEdge,
		"PTF render dimensions changed" );
	for (auto y = 0; y < rendered.h; ++y)
		for (auto x = 0; x < rendered.w; ++x)
			require( std::abs( int( rendered.rowp( y )[x] ) - kGrayValue ) <=
				kJpegTolerance, "PTF rendered pixels changed beyond tolerance" );
}


// A small slide with a macro, and a label when asked; each pixel of an auxiliary
// image is (x, y, blue), blue telling the two apart (11 the label, 22 the macro).
void write_label_fixture ( const std::filesystem::path &path, bool label )
{
	auto error = std::string{};
	auto writer = priml::PtfWriter{};
	require( writer.open( path.string(), &error ), "Label fixture open: " + error );
	auto spec = priml::PtfLevelSpec{};
	spec.size = { kTestEdge, kTestEdge };
	spec.tile = spec.size;
	spec.tags.valid = true;
	spec.tags.mpp = 1;
	spec.tags.pixel_type = priml::LevelPixelType::Gray8;
	spec.codec = priml::ImgCodec::Jpeg;
	spec.encode.quality = priml::kImageDefaultLossyQuality;
	auto fetch = priml::PtfTileFetch<uint8_t>( [] ( const priml::Rtlbr<int> &, priml::Pwhl<uint8_t> *tile ) {
		std::fill( tile->buf.begin(), tile->buf.end(), kGrayValue );
		return true;
	} );
	require( writer.add_level( spec, fetch, &error ), "Label fixture level: " + error );
	const auto add = [&] ( const char *name, int width, int height, uint8_t blue ) {
		auto image = priml::Pwhl<priml::Rgb>( priml::Dim2D<int>{ width, height }, priml::uninit );
		for (auto y = 0; y < height; ++y)
			for (auto x = 0; x < width; ++x)
				image.rowp( y )[x] = priml::Rgb{ uint8_t( x ), uint8_t( y ), blue };
		require( writer.add_aux( name, image, &error ), "Label fixture image: " + error );
	};
	if (label)
		add( priml::kAuxFrost, 60, 40, 11 );
	add( priml::kAuxMacro, 150, 50, 22 );
	require( writer.close( &error ), "Label fixture close: " + error );
}


void test_wsi_render_shared_slide ( const std::filesystem::path &output )
{
	const auto path = ( output / "standalone.ptf" ).string();
	auto pyramid = priml::Ppyr{};
	auto loader = priml::WsiLoader::Create( path );
	require( loader && loader->OpenFile<uint8_t>( path, pyramid ), "shared slide open failed" );
	constexpr auto kRenders = 16;
	const auto before = pyramid.stats.renders;
	const auto render = [&] {
		for (auto i = 0; i < kRenders; ++i) {
			auto coverage = priml::Rtlbr<float>{};
			const auto image = loader->GenerateSourceGrid<uint8_t>( pyramid, 1.0f, pyramid.mrct, &coverage );
			require( image.is_set() && image.w == kTestEdge && image.h == kTestEdge,
				"shared render returned invalid geometry" );
			for (auto y = 0; y < image.h; ++y)
				for (auto x = 0; x < image.w; ++x)
					require( std::abs( int( image.rowp( y )[x] ) - kGrayValue ) <= kJpegTolerance,
						"shared render returned corrupt pixels" );
		}
	};
	auto first = std::async( std::launch::async, render );
	auto second = std::async( std::launch::async, render );
	first.get();
	second.get();
	require( pyramid.stats.renders - before == 2 * kRenders, "shared render statistics lost updates" );
	loader->Close( pyramid );
}


// A session's clear_cache empties the compressed cache in place: the bytes come
// back, the counts restart, and the next render reads the tile again.
void test_wsi_session_clear_cache_empties_and_restarts_counts ( const std::filesystem::path &output )
{
	const auto path = output / "standalone.ptf";
	auto session = priml::WsiSession{};
	auto config = priml::WsiSessionConfig{};
	config.use_pixbf = false;
	require( session.ensure_open( path, config ), "session open failed" );
	auto &pyramid = session.pyramid();
	const auto render = [&] {
		auto coverage = priml::Rtlbr<float>{};
		const auto image = session.loader()->GenerateSourceGrid<uint8_t>( pyramid, 1.0f, pyramid.mrct, &coverage );
		require( image.is_set(), "session render failed" );
	};
	render();
	render();
	require( pyramid.stats.compressed_cache_hits > 0, "the second render did not hit the compressed cache" );
	require( session.clear_cache( true, false ) > 0, "clearing the compressed cache freed nothing" );
	require( pyramid.stats.compressed_cache_hits == 0 && pyramid.stats.compressed_cache_misses == 0,
		"the compressed counts did not restart" );
	render();
	require( pyramid.stats.compressed_cache_misses > 0 && pyramid.stats.compressed_cache_hits == 0,
		"the render after clearing found the tile still cached" );
	session.close();
	require( session.clear_cache( true, true ) == 0, "a closed session freed bytes" );
}


template <typename Pixel>
void write_color_fixture ( const std::filesystem::path &output,
	const char *name, priml::ImgCodec codec, Pixel value, int range )
{
	auto writer = priml::PtfWriter{};
	auto error = std::string{};
	require( writer.open( ( output / name ).string(), &error ), "Color fixture open: " + error );
	auto spec = priml::PtfLevelSpec{};
	spec.tags.valid = true;
	spec.tags.mpp = 1;
	spec.tags.pixel_type = priml::pixel_type_of<Pixel>::value;
	spec.tags.max_pixel_value = range;
	spec.size = { kTestEdge, kTestEdge };
	spec.tile = spec.size;
	spec.codec = codec;
	spec.encode.quality = priml::kImageDefaultLossyQuality;
	if (codec == priml::ImgCodec::Jp2k)
		spec.encode.quality = priml::kImageLosslessQuality;
	auto fetch = priml::PtfTileFetch<Pixel>(
		[value] ( const priml::Rtlbr<int> &, priml::Pwhl<Pixel> *tile ) {
			std::fill( tile->buf.begin(), tile->buf.end(), value );
			return true;
		} );
	require( writer.add_level( spec, fetch, &error ), "Color fixture level: " + error );
	require( writer.close( &error ), "Color fixture close: " + error );
}


// Standard sRGB primaries with a lifted, linear input curve. A real black
// sample maps to sRGB code 56, which exposes accidental transforms of holes.
std::vector<uint8_t> test_icc_profile ()
{
	auto profile = std::vector<uint8_t>{};
	require( priml::make_dcm_rgb_profile( 255, 255, &profile, nullptr ), "Cannot create ICC fixture profile" );
	const auto read32 = [&] ( size_t pos ) {
		return ( uint32_t( profile[pos] ) << 24 ) | ( uint32_t( profile[pos + 1] ) << 16 ) |
			( uint32_t( profile[pos + 2] ) << 8 ) | profile[pos + 3];
	};
	const auto tags = read32( 128 );
	for (auto i = 0u; i < tags; ++i) {
		const auto entry = 132 + size_t( i ) * 12;
		if (std::string_view( reinterpret_cast<const char *>( profile.data() + entry ), 4 ) != "rTRC")
			continue;
		const auto offset = read32( entry + 4 );
		const auto entries = read32( offset + 8 );
		for (auto j = 0u; j < entries; ++j) {
			const auto linear = 0.04 + 0.96 * j / ( entries - 1 );
			const auto code = uint16_t( std::lround( linear * 65535 ) );
			profile[offset + 12 + 2 * j] = uint8_t( code >> 8 );
			profile[offset + 13 + 2 * j] = uint8_t( code );
		}
		return profile;
	}
	throw std::runtime_error( "Fixture profile has no RGB curve" );
}


template <typename Pixel>
void write_icc_fixture ( const std::filesystem::path &path, priml::ImgCodec codec, Pixel mid,
	int sample_max, std::vector<uint8_t> profile )
{
	auto writer = priml::PtfWriter{};
	auto error = std::string{};
	require( writer.open( path.string(), &error ), error );
	auto spec = priml::PtfLevelSpec{};
	spec.tags.valid = true;
	spec.tags.mpp = 1;
	spec.tags.pixel_type = priml::pixel_type_of<Pixel>::value;
	spec.tags.max_pixel_value = sample_max;
	spec.size = { 2048, 2048 };
	spec.tile = { 256, 256 };
	spec.codec = codec;
	spec.icc_profile = std::move( profile );
	spec.encode.quality = codec == priml::ImgCodec::Jpeg
		? priml::kImageDefaultLossyQuality : priml::kImageLosslessQuality;
	const auto fetch = priml::PtfTileFetch<Pixel>(
		[&] ( const priml::Rtlbr<int> &area, priml::Pwhl<Pixel> *tile ) {
			if (area.tl.x >= spec.size.w / 2)
				return false;
			std::fill( tile->buf.begin(), tile->buf.end(), area.tl.x == 0 ? Pixel{} : mid );
			return true;
		} );
	require( writer.add_level( spec, fetch, &error ), error );
	require( writer.close( &error ), error );
}


// A slide of named monochrome channels (the C API's channel planes), one level
// each, every channel a different gradient so a composite shows which is which.
template <typename Pixel>
void write_channel_fixture ( const std::filesystem::path &output, const char *name,
	const std::vector<std::string> &channels, priml::ImgCodec codec, int range )
{
	auto writer = priml::PtfWriter{};
	auto error = std::string{};
	require( writer.open( ( output / name ).string(), &error ), "Channel fixture open: " + error );
	for (auto c = 0; c < (int)channels.size(); ++c) {
		auto spec = priml::PtfLevelSpec{};
		spec.tags.valid = true;
		spec.tags.mpp = 0.5;
		spec.tags.pixel_type = priml::pixel_type_of<Pixel>::value;
		spec.tags.max_pixel_value = range;
		spec.tags.channel = channels[c];
		spec.size = { 600, 400 };
		spec.tile = { 128, 128 };
		spec.codec = codec;
		spec.encode.quality = codec == priml::ImgCodec::Jp2k ? priml::kImageLosslessQuality
			: priml::kImageDefaultLossyQuality;
		auto fetch = priml::PtfTileFetch<Pixel>( [c, range] ( const priml::Rtlbr<int> &rect, priml::Pwhl<Pixel> *tile ) {
			for (auto y = 0; y < tile->h; ++y)
				for (auto x = 0; x < tile->w; ++x)
					tile->rowp( y )[x] = Pixel( ( ( rect.tl.x + x ) / 3 + ( rect.tl.y + y ) / 2 + 70 * c ) *
						( range / 255 ) % ( range + 1 ) );
			return true;
		} );
		require( writer.add_level( spec, fetch, &error ), "Channel fixture level: " + error );
	}
	require( writer.close( &error ), "Channel fixture close: " + error );
}


template <typename Function>
bool run_case ( const char *name, Function function )
{
	const auto start = std::chrono::steady_clock::now();
	auto passed = true;
	try {
		function();
	} catch (const std::exception &error) {
		std::cerr << name << ": " << error.what() << '\n';
		passed = false;
	}
	const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
		std::chrono::steady_clock::now() - start ).count();
	std::cout << name << ": " << ( passed ? "PASS" : "FAIL" )
		<< " (" << elapsed << " us)\n";
	return passed;
}

} // namespace


int main ( int argc, char **argv )
{
	if (argc != 2) {
		std::cerr << "Usage: pyra_standalone_test <output-directory>\n";
		return 1;
	}
	auto passed = run_wsi_buffers_tests( std::cout, nullptr );
	passed &= run_ptf_subset_tests( std::filesystem::path( argv[1] ) );
	passed &= run_img_jxr_tests( std::filesystem::path( argv[1] ) );
	passed &= run_case( "test_img_codec_jpeg_round_trip",
		test_img_codec_jpeg_round_trip );
#if USE_OPENJPEG
	passed &= run_case( "test_img_codec_jp2k_lossless_round_trip",
		test_img_codec_jp2k_lossless_round_trip );
#endif
#if USE_JXL
	passed &= run_case( "test_jxl_destination_stride", test_jxl_destination_stride );
#endif
	passed &= run_case( "test_publication_competing_writers", [&] {
		test_publication_competing_writers( argv[1] );
	} );
	passed &= run_case( "test_dcm_publication_late_collision", [&] {
		test_dcm_publication_late_collision( argv[1] );
	} );
	passed &= run_case( "test_render_beyond_tile_budgets", [&] {
		test_render_beyond_tile_budgets( std::filesystem::path( argv[1] ) );
	} );
	passed &= run_case( "test_ptf_write_render_round_trip", [&] {
		test_ptf_write_render_round_trip( std::filesystem::path( argv[1] ) );
	} );
	passed &= run_case( "test_wsi_render_shared_slide", [&] {
		test_wsi_render_shared_slide( std::filesystem::path( argv[1] ) );
	} );
	passed &= run_case( "test_wsi_session_clear_cache_empties_and_restarts_counts", [&] {
		test_wsi_session_clear_cache_empties_and_restarts_counts( std::filesystem::path( argv[1] ) );
	} );
	passed &= run_case( "write_unsupported_codec_fixture", [&] {
		const auto output = std::filesystem::path( argv[1] );
		const auto path = output / "unsupported.ptf";
		std::filesystem::copy_file( output / "standalone.ptf", path, std::filesystem::copy_options::overwrite_existing );
		auto handle = priml::TiffHandle{};
		require( handle.open( path.string() ), "Cannot read unsupported-codec fixture directory" );
		const auto offset = TIFFGetStrileOffset( static_cast<TIFF *>( handle.get() ), 0 );
		handle.close();
		auto stream = std::fstream( path, std::ios::in | std::ios::out | std::ios::binary );
		const unsigned char jpeg_ls[] = { 0xff, 0xd8, 0xff, 0xf7 };
		stream.seekp( (std::streamoff)offset );
		stream.write( reinterpret_cast<const char *>( jpeg_ls ), sizeof( jpeg_ls ) );
		require( bool( stream ), "Cannot write unsupported JPEG-LS tile signature" );
	} );
	passed &= run_case( "write_c_api_coarse_fixture", [&] {
		auto writer = priml::PtfWriter{};
		auto error = std::string{};
		require( writer.open( ( std::filesystem::path( argv[1] ) / "coarse.ptf" ).string(), &error ), error );
		auto spec = priml::PtfLevelSpec{};
		spec.size = { 2048, 2048 };
		spec.tile = { 256, 256 };
		spec.tags.valid = true;
		spec.tags.mpp = 1;
		spec.tags.pixel_type = priml::LevelPixelType::Gray8;
		spec.codec = priml::ImgCodec::Jpeg;
		spec.encode.quality = priml::kImageDefaultLossyQuality;
		auto fetch = priml::PtfTileFetch<uint8_t>(
			[] ( const priml::Rtlbr<int> &, priml::Pwhl<uint8_t> *tile ) {
				std::fill( tile->buf.begin(), tile->buf.end(), kGrayValue );
				return true;
			} );
		require( writer.add_level( spec, fetch, &error ), error );
		require( writer.close( &error ), error );
	} );
	passed &= run_case( "write_c_api_label_fixtures", [&] {
		write_label_fixture( std::filesystem::path( argv[1] ) / "label.ptf", true );
		write_label_fixture( std::filesystem::path( argv[1] ) / "macro.ptf", false );
	} );
	passed &= run_case( "write_c_api_color_fixtures", [&] {
		const auto output = std::filesystem::path( argv[1] );
		write_color_fixture( output, "rgb8.ptf", priml::ImgCodec::Jpeg, priml::Rgb8{ 37, 117, 220 }, 255 );
#if USE_OPENJPEG
		write_color_fixture( output, "rgb16.ptf", priml::ImgCodec::Jp2k, priml::Rgb16{ 511, 2048, 4095 }, 4095 );
#endif
	} );
	passed &= run_case( "write_icc_fixtures", [&] {
		const auto output = std::filesystem::path( argv[1] );
		const auto profile = test_icc_profile();
		write_icc_fixture( output / "icc_rgb8.ptf", priml::ImgCodec::Jpeg, priml::Rgb8{ 128, 128, 128 }, 255, profile );
		write_icc_fixture( output / "icc_invalid.ptf", priml::ImgCodec::Jpeg, priml::Rgb8{ 128, 128, 128 }, 255, { 1, 2, 3 } );
#if USE_OPENJPEG
		write_icc_fixture( output / "icc_rgb16.ptf", priml::ImgCodec::Jp2k, priml::Rgb16{ 233, 32768, 65535 }, 65535, profile );
#endif
	} );
	passed &= run_case( "write_c_api_channel_fixtures", [&] {
		const auto output = std::filesystem::path( argv[1] );
		write_channel_fixture<uint8_t>( output, "channels_rgb.ptf", { "DAPI", "R", "G", "B" }, priml::ImgCodec::Jpeg, 255 );
		write_channel_fixture<uint8_t>( output, "channels_two.ptf", { "DAPI", "FITC" }, priml::ImgCodec::Jpeg, 255 );
#if USE_OPENJPEG
		write_channel_fixture<uint16_t>( output, "channels_rgb16.ptf", { "R", "G", "B" }, priml::ImgCodec::Jp2k, 4095 );
#endif
	} );
	return passed ? 0 : 1;
}
