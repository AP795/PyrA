// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// MetaXpress / MetaMorph "MetaSeries" TIFFs as a file-set: one well of a plate,
// each TIFF one site (field) in one illumination setting (channel), placed by the
// stage position its ImageDescription states.
//
// The description is MetaMorph's <MetaData> XML: <prop id=".." type=".." value=".."/>
// and <custom-prop .../> elements. Read here, without an XML library:
//
// * spatial-calibration-x/y (um/px), stage-position-x/y (um, the field CENTRE),
//   stage-label ("A01 : Site 7"), _IllumSetting_ / image-name / wavelength
//   (the channel), acquisition-time-local, "Camera Bit Depth", and the
//   transmitted-light shutter (brightfield vs fluorescence).
// * "Plate Name: ..." from the free-text Description property.
//
// Stage +X is image right and +Y image down, as for IPX. One slide is one well:
// a plate folder holds every well, and the stage frame is plate-wide.
//
// The stated calibration may disagree with the stage (measured on a 10x set:
// 0.6711 stated, ~0.651 from the overlaps), so a host measures the pixel size
// from the seams before placing (priml/field_scale.h); this scan places at the
// stated value and records it in IpxLayout::stated_mpp.

#include "ipx_layout.h"

#include <filesystem>
#include <string>
#include <string_view>

namespace priml {

// The 12-bit contract every Gray16 field-set channel is displayed against
// (ipx_channel_range): a camera deeper than this is refused rather than clipped.
inline constexpr int kMetaSeriesMaxCameraBits = 12;


struct MetaSeriesPlane {
	double mpp_x = 0.0;
	double mpp_y = 0.0;
	double stage_x_um = 0.0;
	double stage_y_um = 0.0;
	int width = 0;
	int height = 0;
	std::string plate;
	std::string well;
	int site = 0;
	std::string channel;
	double wavelength_nm = 0.0;
	int camera_bits = 0;
	bool fluorescence = true;
//
// DICOM DT spelling, "YYYYMMDDHHMMSS.fff"; empty when not stated.
	std::string acquisition_datetime;
};


// Parse a MetaSeries ImageDescription. False unless it is <MetaData> XML stating a
// spatial calibration and a stage position.
bool parse_metaseries_description ( std::string_view description,
	MetaSeriesPlane *out );

// Read and parse page 0 of `path`. The size comes from the TIFF header.
bool read_metaseries_plane ( const std::filesystem::path &path, MetaSeriesPlane *out );

// Whether `path` is a TIFF member of a MetaSeries file-set - cheap enough to run
// on every open of a ".tif".
[[nodiscard]] bool is_metaseries_member ( const std::filesystem::path &path );

// "{plate}_{well}", the slide a member belongs to; the file stem before its
// "_s{site}" when the plate is not stated.
[[nodiscard]] std::string metaseries_slide_name ( const MetaSeriesPlane &plane,
	const std::filesystem::path &path );

// Scan `directory` (and the archive subdirectories, as for IPX) for the members of
// slide `slide_name` ("{plate}_{well}"; empty = the first member's). Fields are
// sites, channels the illumination settings, placed at the STATED pixel size.
// False, reason in `error`, when the set is refused: mixed pixel sizes, a site
// repeating a channel, a field whose channels differ in size, or a camera deeper
// than kMetaSeriesMaxCameraBits. out->members_present tells "no set here" from
// "a set that was refused".
bool scan_metaseries_file_set ( const std::filesystem::path &directory,
	std::string_view slide_name, IpxLayout *out, std::string *error = nullptr );

} // namespace priml
