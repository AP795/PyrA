// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// MetaSeries (MetaXpress) TIFF file-sets: description parsing, the well scan, its
// refusals, and the gallery handoff. Fixtures are small synthetic TIFFs whose
// ImageDescription copies the shape of a real MetaXpress 6.7 file.

#include "pyr/gallery_scan.h"
#include "pyr/metaseries.h"
#include "pyr/tiff_inc.h"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr int kFieldPx = 64;
constexpr double kStatedMpp = 0.5;
constexpr double kStepUm = 28.0;


void require ( bool condition, const std::string &message )
{
	if (!condition)
		throw std::runtime_error( message );
}


struct SiteSpec {
	std::string plate = "plate 1";
	std::string well = "A01";
	int site = 1;
	std::string illum = "FITC";
	double mpp = kStatedMpp;
	double stage_x = 0.0;
	double stage_y = 0.0;
	int camera_bits = 12;
	int width = kFieldPx;
	int height = kFieldPx;
};


std::string description_of ( const SiteSpec &s )
{
	return std::format(
		"<MetaData>\n"
		"<prop id=\"Description\" type=\"string\" value=\"Plate Name: {}&#13;&#10;Folder Name: comet&#13;&#10;Bit Depth: 12-bit Monochrome\"/>\n"
		"<prop id=\"MetaDataVersion\" type=\"float\" value=\"1\"/>\n"
		"<PlaneInfo>\n"
		"<prop id=\"spatial-calibration-state\" type=\"bool\" value=\"on\"/>\n"
		"<prop id=\"spatial-calibration-x\" type=\"float\" value=\"{}\"/>\n"
		"<prop id=\"spatial-calibration-y\" type=\"float\" value=\"{}\"/>\n"
		"<prop id=\"spatial-calibration-units\" type=\"string\" value=\"um\"/>\n"
		"<prop id=\"image-name\" type=\"string\" value=\"Copy of {}\"/>\n"
		"<prop id=\"acquisition-time-local\" type=\"time\" value=\"20261209 15:35:{:02}.010\"/>\n"
		"<prop id=\"stage-position-x\" type=\"float\" value=\"{}\"/>\n"
		"<prop id=\"stage-position-y\" type=\"float\" value=\"{}\"/>\n"
		"<prop id=\"stage-label\" type=\"string\" value=\"{} : Site {}\"/>\n"
		"<prop id=\"wavelength\" type=\"float\" value=\"536\"/>\n"
		"<prop id=\"_IllumSetting_\" type=\"string\" value=\"{}\"/>\n"
		"<custom-prop id=\"Camera Bit Depth\" type=\"float\" value=\"{}\"/>\n"
		"<custom-prop id=\"Shutter, ImageXpress Micro Transmitted Light\" type=\"string\" value=\"Closed\"/>\n"
		"</PlaneInfo>\n"
		"<SetInfo>\n<prop id=\"number-of-planes\" type=\"int\" value=\"1\"/>\n</SetInfo>\n"
		"</MetaData>\n",
		s.plate, s.mpp, s.mpp, s.illum, s.site % 60, s.stage_x, s.stage_y, s.well, s.site,
		s.illum, s.camera_bits );
}


void write_tiff ( const std::filesystem::path &path, int width, int height,
	const std::string &description )
{
	std::filesystem::create_directories( path.parent_path() );
#ifdef _WIN32
	auto file = std::unique_ptr<TIFF, decltype( &TIFFClose )>( TIFFOpenW( path.c_str(), "w" ), TIFFClose );
#else
	auto file = std::unique_ptr<TIFF, decltype( &TIFFClose )>( TIFFOpen( path.c_str(), "w" ), TIFFClose );
#endif
	require( file != nullptr, "cannot create " + path.string() );
	auto *tif = file.get();
	TIFFSetField( tif, TIFFTAG_IMAGEWIDTH, (uint32_t)width );
	TIFFSetField( tif, TIFFTAG_IMAGELENGTH, (uint32_t)height );
	TIFFSetField( tif, TIFFTAG_BITSPERSAMPLE, (uint16_t)16 );
	TIFFSetField( tif, TIFFTAG_SAMPLESPERPIXEL, (uint16_t)1 );
	TIFFSetField( tif, TIFFTAG_PHOTOMETRIC, (uint16_t)PHOTOMETRIC_MINISBLACK );
	TIFFSetField( tif, TIFFTAG_PLANARCONFIG, (uint16_t)PLANARCONFIG_CONTIG );
	TIFFSetField( tif, TIFFTAG_COMPRESSION, (uint16_t)COMPRESSION_NONE );
	TIFFSetField( tif, TIFFTAG_ROWSPERSTRIP, (uint32_t)height );
	if (!description.empty())
		TIFFSetField( tif, TIFFTAG_IMAGEDESCRIPTION, description.c_str() );
	auto pixels = std::vector<uint16_t>( (size_t)width * height );
	for (auto i = size_t{ 0 }; i < pixels.size(); ++i)
		pixels[i] = (uint16_t)( 40 + ( i * 37 ) % 400 );
	require( TIFFWriteEncodedStrip( tif, 0, pixels.data(),
		(tmsize_t)( pixels.size() * sizeof( uint16_t ) ) ) > 0, "cannot write strip" );
	require( TIFFWriteDirectory( tif ) != 0, "cannot finish page" );
}


void write_site ( const std::filesystem::path &dir, const SiteSpec &s )
{
	const auto name = std::format( "{}_{}_s{}{}_GUID.tif", s.plate, s.well, s.site,
		s.illum == "FITC" ? "" : "_w2" );
	write_tiff( dir / name, s.width, s.height, description_of( s ) );
}


// A 2 x 2 grid of A01 sites (site 1..4, row-major), stage step kStepUm.
void write_grid ( const std::filesystem::path &dir, const std::string &well = "A01",
	double origin_x = 1000.0 )
{
	for (auto site = 1; site <= 4; ++site) {
		auto s = SiteSpec{};
		s.well = well;
		s.site = site;
		s.stage_x = origin_x + ( ( site - 1 ) % 2 ) * kStepUm;
		s.stage_y = 2000.0 + ( ( site - 1 ) / 2 ) * kStepUm;
		write_site( dir, s );
	}
}


std::filesystem::path fresh_dir ( const std::filesystem::path &root, const char *name )
{
	const auto dir = root / name;
	std::filesystem::remove_all( dir );
	std::filesystem::create_directories( dir );
	return dir;
}


void test_metaseries_parse_plane ()
{
	auto s = SiteSpec{};
	s.site = 7;
	s.stage_x = 17293.6;
	s.stage_y = -37433.6;
	auto plane = priml::MetaSeriesPlane{};
	require( priml::parse_metaseries_description( description_of( s ), &plane ), "not parsed" );
	require( std::abs( plane.mpp_x - kStatedMpp ) < 1e-12 && std::abs( plane.mpp_y - kStatedMpp ) < 1e-12,
		"calibration" );
	require( std::abs( plane.stage_x_um - 17293.6 ) < 1e-9 && std::abs( plane.stage_y_um + 37433.6 ) < 1e-9,
		"stage position (negative allowed)" );
	require( plane.plate == "plate 1", "plate '" + plane.plate + "'" );
	require( plane.well == "A01" && plane.site == 7, "stage label" );
	require( plane.channel == "FITC", "channel '" + plane.channel + "'" );
	require( plane.camera_bits == 12, "camera bits" );
	require( plane.fluorescence, "fluorescence" );
	require( plane.acquisition_datetime == "20261209153507.010",
		"datetime '" + plane.acquisition_datetime + "'" );
	require( !priml::parse_metaseries_description( "<ImageJ>nothing</ImageJ>", &plane ),
		"a foreign description parsed" );
}


void test_metaseries_scan_one_well_of_two ( const std::filesystem::path &root )
{
	const auto dir = fresh_dir( root, "two_wells" );
	write_grid( dir, "A01" );
	write_grid( dir, "A02", 9000.0 );
	auto layout = priml::IpxLayout{};
	auto error = std::string{};
	require( priml::scan_metaseries_file_set( dir, "plate 1_A01", &layout, &error ), error );
	require( layout.source == priml::FieldSetSource::MetaSeries, "source" );
	require( layout.slide_name == "plate 1_A01", "slide '" + layout.slide_name + "'" );
	require( layout.fields.size() == 4, std::format( "{} fields", layout.fields.size() ) );
	require( layout.channels == std::vector<std::string>{ "FITC" }, "channels" );
	require( layout.mpp == kStatedMpp && layout.stated_mpp == kStatedMpp &&
		layout.mpp_source == "metaseries", "pixel size" );
	const auto step_px = (int)std::lround( kStepUm / kStatedMpp );
	require( layout.size.w == step_px + kFieldPx && layout.size.h == step_px + kFieldPx,
		std::format( "mosaic {}x{}", layout.size.w, layout.size.h ) );
//
// The stage names the centre; the first field's top-left is half a field before it.
	require( std::abs( layout.origin_x_um - ( 1000.0 - 0.5 * kFieldPx * kStatedMpp ) ) < 1e-9,
		"origin is the field centre minus half a field" );
	require( layout.fields[0].own_name == "s1" && layout.fields[3].own_name == "s4" &&
		layout.fields[3].rect.tl.x == step_px && layout.fields[3].rect.tl.y == step_px,
		"site placement (+x right, +y down)" );
	require( layout.acquisition_datetime == "20261209153501.010", "earliest acquisition" );
}


void test_metaseries_scan_channels_by_illum ( const std::filesystem::path &root )
{
	const auto dir = fresh_dir( root, "two_channels" );
	write_grid( dir );
	for (auto site = 1; site <= 4; ++site) {
		auto s = SiteSpec{};
		s.site = site;
		s.illum = "DAPI";
		s.stage_x = 1000.0 + ( ( site - 1 ) % 2 ) * kStepUm;
		s.stage_y = 2000.0 + ( ( site - 1 ) / 2 ) * kStepUm;
		write_site( dir, s );
	}
	auto layout = priml::IpxLayout{};
	auto error = std::string{};
	require( priml::scan_metaseries_file_set( dir, {}, &layout, &error ), error );
	require( layout.fields.size() == 4, "fields" );
	require( layout.channels == std::vector<std::string>{ "DAPI", "FITC" }, "channels" );
	for (const auto &field : layout.fields)
		require( field.planes.size() == 2, "a field lacks a channel" );
}


void expect_refusal ( const std::filesystem::path &dir, const std::string &needle )
{
	auto layout = priml::IpxLayout{};
	auto error = std::string{};
	require( !priml::scan_metaseries_file_set( dir, {}, &layout, &error ), "not refused" );
	require( layout.members_present, "a refused set must say members were present" );
	require( error.find( needle ) != std::string::npos, "reason '" + error + "'" );
}


void test_metaseries_refuse_mixed_mpp ( const std::filesystem::path &root )
{
	const auto dir = fresh_dir( root, "mixed_mpp" );
	write_grid( dir );
	auto s = SiteSpec{};
	s.site = 5;
	s.mpp = 0.65;
	write_site( dir, s );
	expect_refusal( dir, "mixed-resolution" );
}


void test_metaseries_refuse_bit_depth ( const std::filesystem::path &root )
{
	const auto dir = fresh_dir( root, "deep_camera" );
	auto s = SiteSpec{};
	s.camera_bits = 16;
	write_site( dir, s );
	expect_refusal( dir, "16-bit camera" );
}


void test_metaseries_not_a_member ( const std::filesystem::path &root )
{
	const auto dir = fresh_dir( root, "plain" );
	write_tiff( dir / "plain.tif", kFieldPx, kFieldPx, "" );
	write_tiff( dir / "imagej.tif", kFieldPx, kFieldPx, "ImageJ=1.54\nunit=micron\n" );
	require( !priml::is_metaseries_member( dir / "plain.tif" ) &&
		!priml::is_metaseries_member( dir / "imagej.tif" ), "a plain TIFF is a member" );
	auto layout = priml::IpxLayout{};
	auto error = std::string{};
	require( !priml::scan_metaseries_file_set( dir, {}, &layout, &error ) &&
		!layout.members_present, "a directory of plain TIFFs holds a set" );
}


void test_metaseries_gallery_handoff ( const std::filesystem::path &root )
{
	const auto dir = fresh_dir( root, "gallery_well" );
	write_grid( dir );
	auto prepared = 0;
	auto options = priml::GalleryScanOptions{};
	options.prepare_field_set = [&prepared] ( priml::IpxLayout *layout, std::string * ) {
		++prepared;
		return layout->source == priml::FieldSetSource::MetaSeries;
	};
	auto manifest = priml::GalleryManifest{};
	auto report = priml::GalleryScanReport{};
	auto error = std::string{};
	require( priml::scan_gallery_directory( dir, options, &manifest, &report, &error ), error );
	require( prepared == 1, "the host hook was not called once" );
	require( manifest.members.size() == 4 && manifest.members[0].zone == "s1" &&
		manifest.members[3].zone == "s4", "zones named by site" );
	require( manifest.members[0].channel == "FITC", "channel" );
	require( manifest.mpp == kStatedMpp && manifest.mpp_source == "metaseries", "pixel size" );
	require( report.manifest_path.filename() == "plate 1_A01.glr",
		"manifest '" + report.manifest_path.filename().string() + "'" );
}

} // namespace


int main ( int argc, char **argv )
{
	if (argc != 2)
		return 2;
	const auto root = std::filesystem::path( argv[1] );
	std::filesystem::create_directories( root );
	auto failed = 0;
	const auto run = [&failed] ( const char *name, const std::function<void()> &test ) {
		const auto start = std::chrono::steady_clock::now();
		auto passed = true;
		try { test(); }
		catch (const std::exception &error) {
			std::cerr << name << ": " << error.what() << '\n';
			++failed;
			passed = false;
		}
		const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
			std::chrono::steady_clock::now() - start ).count();
		std::cout << name << ": " << ( passed ? "PASS" : "FAIL" ) << " (" << elapsed << " us)\n";
	};
	run( "test_metaseries_parse_plane", test_metaseries_parse_plane );
	run( "test_metaseries_scan_one_well_of_two", [&] { test_metaseries_scan_one_well_of_two( root ); } );
	run( "test_metaseries_scan_channels_by_illum", [&] { test_metaseries_scan_channels_by_illum( root ); } );
	run( "test_metaseries_refuse_mixed_mpp", [&] { test_metaseries_refuse_mixed_mpp( root ); } );
	run( "test_metaseries_refuse_bit_depth", [&] { test_metaseries_refuse_bit_depth( root ); } );
	run( "test_metaseries_not_a_member", [&] { test_metaseries_not_a_member( root ); } );
	run( "test_metaseries_gallery_handoff", [&] { test_metaseries_gallery_handoff( root ); } );
	return failed == 0 ? 0 : 1;
}
