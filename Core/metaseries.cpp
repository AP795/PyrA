// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "metaseries.h"

#include "img_tiff.h"
#include "pyr_rt.h"
#include "pyr_text.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cwctype>
#include <format>
#include <map>
#include <utility>
#include <vector>

namespace priml {

namespace {

// Pixel sizes closer than this (relative) are the same: MetaMorph writes them as
// rounded floats, as the .IMD and the TIFF tags do (gallery_scan.cpp).
constexpr double kMetaSeriesMppRelativeTolerance = 1e-4;

constexpr std::string_view kMetaDataOpen = "<MetaData>";
constexpr std::string_view kSiteWord = "Site";
constexpr std::string_view kCopyOfPrefix = "Copy of ";


bool set_error_local ( std::string *error, const std::string &message )
{
	if (error)
		*error = message;
	return false;
}


std::string utf8_local ( const std::filesystem::path &path )
{
	const auto u8 = path.u8string();
	return std::string( reinterpret_cast<const char *>( u8.data() ), u8.size() );
}


bool is_tiff_path_local ( const std::filesystem::path &path )
{
	auto ext = path.extension().wstring();
	for (auto &c : ext)
		c = (wchar_t)std::towlower( c );
	return ext == L".tif" || ext == L".tiff";
}


// The XML character references MetaMorph writes: CR/LF as numeric references and
// the five named entities.
std::string decode_entities_local ( std::string_view text )
{
	auto out = std::string{};
	out.reserve( text.size() );
	for (auto i = std::size_t{ 0 }; i < text.size(); ++i) {
		if (text[i] != '&') {
			out.push_back( text[i] );
			continue;
		}
		const auto end = text.find( ';', i );
		if (end == std::string_view::npos || end - i > 8) {
			out.push_back( text[i] );
			continue;
		}
		const auto entity = text.substr( i + 1, end - i - 1 );
		auto decoded = std::string{};
		if (entity == "amp") decoded = "&";
		else if (entity == "lt") decoded = "<";
		else if (entity == "gt") decoded = ">";
		else if (entity == "quot") decoded = "\"";
		else if (entity == "apos") decoded = "'";
		else if (entity.size() > 1 && entity[0] == '#') {
			auto code = 0;
			const auto hex = entity[1] == 'x' || entity[1] == 'X';
			const auto digits = entity.substr( hex ? 2 : 1 );
			const auto [ptr, ec] = std::from_chars( digits.data(),
				digits.data() + digits.size(), code, hex ? 16 : 10 );
			if (ec == std::errc{} && ptr == digits.data() + digits.size() &&
				code > 0 && code < 128)
			{
				decoded = std::string( 1, (char)code );
			}
		}
		if (decoded.empty()) {
			out.push_back( text[i] );
			continue;
		}
		out += decoded;
		i = end;
	}
	return out;
}


// The value of attribute `name` inside one element's text, or nothing.
bool attribute_local ( std::string_view element, std::string_view name,
	std::string *out )
{
	const auto key = std::string( name ) + "=\"";
	auto at = std::size_t{ 0 };
	while (( at = element.find( key, at ) ) != std::string_view::npos) {
		if (at == 0 || element[at - 1] == ' ' || element[at - 1] == '\t' ||
			element[at - 1] == '\n' || element[at - 1] == '\r')
		{
			const auto begin = at + key.size();
			const auto end = element.find( '"', begin );
			if (end == std::string_view::npos)
				return false;
			*out = decode_entities_local( element.substr( begin, end - begin ) );
			return true;
		}
		at += key.size();
	}
	return false;
}


// Every <prop> and <custom-prop> element, id -> value. A later duplicate id
// (PlaneInfo after the set's own) wins.
std::map<std::string, std::string> properties_local ( std::string_view xml )
{
	auto props = std::map<std::string, std::string>{};
	auto at = std::size_t{ 0 };
	while (( at = xml.find( '<', at ) ) != std::string_view::npos) {
		const auto rest = xml.substr( at + 1 );
		const auto is_prop = rest.starts_with( "prop " ) || rest.starts_with( "custom-prop " );
		if (!is_prop) {
			++at;
			continue;
		}
		const auto end = xml.find( '>', at );
		if (end == std::string_view::npos)
			break;
		const auto element = xml.substr( at, end - at );
		auto id = std::string{};
		auto value = std::string{};
		if (attribute_local( element, "id", &id ) &&
			attribute_local( element, "value", &value ))
		{
			props[id] = std::move( value );
		}
		at = end + 1;
	}
	return props;
}


bool to_double_local ( std::string_view text, double *out )
{
	const auto trimmed = trim_ascii_copy( text );
	if (trimmed.empty())
		return false;
	const auto [ptr, ec] = std::from_chars( trimmed.data(),
		trimmed.data() + trimmed.size(), *out );
	return ec == std::errc{} && std::isfinite( *out );
}


const std::string *find_local ( const std::map<std::string, std::string> &props,
	std::string_view id )
{
	const auto it = props.find( std::string( id ) );
	return it == props.end() ? nullptr : &it->second;
}


// "Plate Name: test 190225" from the free-text Description.
std::string description_line_local ( const std::string &description,
	std::string_view label )
{
	auto at = std::size_t{ 0 };
	while (at < description.size()) {
		auto end = description.find_first_of( "\r\n", at );
		if (end == std::string::npos)
			end = description.size();
		const auto line = std::string_view( description ).substr( at, end - at );
		if (line.starts_with( label ))
			return trim_ascii_copy( line.substr( label.size() ) );
		at = end + 1;
	}
	return {};
}


// "A01 : Site 7" -> ("A01", 7). A label without a site is site 1.
void parse_stage_label_local ( std::string_view label, std::string *well, int *site )
{
	const auto colon = label.find( ':' );
	*well = trim_ascii_copy( label.substr( 0, colon ) );
	*site = 1;
	if (colon == std::string_view::npos)
		return;
	const auto rest = trim_ascii_copy( label.substr( colon + 1 ) );
	if (!rest.starts_with( kSiteWord ))
		return;
	const auto digits = trim_ascii_copy( std::string_view( rest ).substr( kSiteWord.size() ) );
	auto value = 0;
	const auto [ptr, ec] = std::from_chars( digits.data(), digits.data() + digits.size(), value );
	if (ec == std::errc{} && value > 0)
		*site = value;
}


// "20261209 15:35:36.010" -> "20261209153536.010".
std::string dicom_datetime_local ( std::string_view time )
{
	auto out = std::string{};
	for (const auto c : time) {
		if (c == ' ' || c == ':')
			continue;
		out.push_back( c );
	}
	return out.size() >= 14 ? out : std::string{};
}

} // namespace


bool parse_metaseries_description ( std::string_view description,
	MetaSeriesPlane *out )
{
	if (!out)
		return false;
	*out = MetaSeriesPlane{};
	const auto trimmed = trim_ascii_copy( description.substr( 0,
		(std::min)( description.size(), std::size_t{ 64 } ) ) );
	if (!trimmed.starts_with( kMetaDataOpen ))
		return false;
	const auto props = properties_local( description );

	const auto *cal_state = find_local( props, "spatial-calibration-state" );
	const auto *cal_x = find_local( props, "spatial-calibration-x" );
	const auto *cal_y = find_local( props, "spatial-calibration-y" );
	const auto *units = find_local( props, "spatial-calibration-units" );
	const auto *stage_x = find_local( props, "stage-position-x" );
	const auto *stage_y = find_local( props, "stage-position-y" );
	if (!cal_x || !cal_y || !stage_x || !stage_y)
		return false;
	if (cal_state && !equals_ignore_ascii_case( *cal_state, "on" ))
		return false;
	if (units && !equals_ignore_ascii_case( *units, "um" ) &&
		!equals_ignore_ascii_case( *units, "micron" ) &&
		!equals_ignore_ascii_case( *units, "microns" ))
	{
		return false;
	}
	if (!to_double_local( *cal_x, &out->mpp_x ) || !to_double_local( *cal_y, &out->mpp_y ) ||
		!( out->mpp_x > 0.0 ) || !( out->mpp_y > 0.0 ) ||
		!to_double_local( *stage_x, &out->stage_x_um ) ||
		!to_double_local( *stage_y, &out->stage_y_um ))
	{
		return false;
	}

	if (const auto *label = find_local( props, "stage-label" ))
		parse_stage_label_local( *label, &out->well, &out->site );
	if (const auto *text = find_local( props, "Description" ))
		out->plate = description_line_local( *text, "Plate Name:" );

	if (const auto *illum = find_local( props, "_IllumSetting_" ); illum && !illum->empty())
		out->channel = trim_ascii_copy( *illum );
	if (const auto *wavelength = find_local( props, "wavelength" ))
		(void)to_double_local( *wavelength, &out->wavelength_nm );
	if (out->channel.empty()) {
		if (const auto *name = find_local( props, "image-name" ); name && !name->empty()) {
			auto channel = std::string_view( *name );
			if (channel.starts_with( kCopyOfPrefix ))
				channel.remove_prefix( kCopyOfPrefix.size() );
			out->channel = trim_ascii_copy( channel );
		}
	}
	if (out->channel.empty() && out->wavelength_nm > 0.0)
		out->channel = std::format( "{:.0f}nm", out->wavelength_nm );

	auto bits = 0.0;
	if (const auto *camera = find_local( props, "Camera Bit Depth" );
		camera && to_double_local( *camera, &bits ))
	{
		out->camera_bits = (int)std::lround( bits );
	}

//
// Brightfield only when a transmitted-light shutter is stated open; a set that
// says nothing about it is a fluorescence set, which is what MetaXpress records.
	for (const auto &[id, value] : props) {
		if (id.starts_with( "Shutter" ) && id.find( "Transmitted" ) != std::string::npos &&
			equals_ignore_ascii_case( trim_ascii_copy( value ), "open" ))
		{
			out->fluorescence = false;
		}
	}
	if (const auto *time = find_local( props, "acquisition-time-local" ))
		out->acquisition_datetime = dicom_datetime_local( *time );
	return true;
}


bool read_metaseries_plane ( const std::filesystem::path &path, MetaSeriesPlane *out )
{
	if (!out || !is_tiff_path_local( path ))
		return false;
	auto description = std::string{};
	if (!tiff_image_description( path, &description ) ||
		!parse_metaseries_description( description, out ))
	{
		return false;
	}
	auto info = TiffImageInfo{};
	if (!tiff_image_info( path, &info ))
		return false;
	out->width = info.size.w;
	out->height = info.size.h;
	return out->width > 0 && out->height > 0;
}


bool is_metaseries_member ( const std::filesystem::path &path )
{
	if (!is_tiff_path_local( path ))
		return false;
	auto description = std::string{};
	auto plane = MetaSeriesPlane{};
	return tiff_image_description( path, &description ) &&
		parse_metaseries_description( description, &plane );
}


std::string metaseries_slide_name ( const MetaSeriesPlane &plane,
	const std::filesystem::path &path )
{
	if (!plane.plate.empty() && !plane.well.empty())
		return plane.plate + "_" + plane.well;
	auto stem = utf8_local( path.stem() );
//
// "{plate}_{well}_s{site}{guid}": everything before the last "_s" followed by a
// digit.
	for (auto at = stem.size(); at >= 2; --at) {
		const auto i = at - 2;
		if (stem[i] == '_' && ( stem[i + 1] == 's' || stem[i + 1] == 'S' ) &&
			i + 2 < stem.size() && std::isdigit( (unsigned char)stem[i + 2] ))
		{
			return stem.substr( 0, i );
		}
	}
	return plane.well.empty() ? stem : plane.well;
}


bool scan_metaseries_file_set ( const std::filesystem::path &directory,
	std::string_view slide_name, IpxLayout *out, std::string *error )
{
	if (error)
		error->clear();
	if (!out)
		return set_error_local( error, "layout output is null" );
	*out = IpxLayout{};

	struct Member {
		std::filesystem::path path;
		MetaSeriesPlane plane;
		std::string slide;
	};
	auto members = std::vector<Member>{};
	auto source_directory = directory;
	auto candidates = std::vector<std::filesystem::path>{ directory };
	for (auto name : kIpxSourceSubdirectories)
		candidates.push_back( directory / std::filesystem::path( name ) );
	auto ec = std::error_code{};
	for (const auto &candidate : candidates) {
		for (const auto &entry : std::filesystem::directory_iterator( candidate, ec )) {
			if (ec)
				break;
			if (!entry.is_regular_file( ec ) || !is_tiff_path_local( entry.path() ))
				continue;
			auto member = Member{ entry.path(), {}, {} };
			if (!read_metaseries_plane( member.path, &member.plane ))
				continue;
			member.slide = metaseries_slide_name( member.plane, member.path );
			if (!slide_name.empty() && !equals_ignore_ascii_case( member.slide, slide_name ))
				continue;
			members.push_back( std::move( member ) );
		}
		ec.clear();
		if (!members.empty()) {
			source_directory = candidate;
			break;
		}
	}
	if (members.empty())
		return set_error_local( error, "no MetaSeries members in " + utf8_local( directory ) );
	out->members_present = true;

	const auto resolved_name = slide_name.empty() ? members.front().slide
		: std::string( slide_name );
	auto mpp = 0.0;
	auto by_site = std::map<int, std::size_t>{};
	auto fields = std::vector<IpxField>{};
	auto channels = std::vector<std::string>{};
	auto earliest = std::string{};
	for (const auto &member : members) {
		if (member.slide != members.front().slide)
			continue;
		const auto &plane = member.plane;
		const auto file = utf8_local( member.path.filename() );
		if (std::abs( plane.mpp_x - plane.mpp_y ) >
			kMetaSeriesMppRelativeTolerance * plane.mpp_x)
		{
			return set_error_local( error, std::format(
				"'{}' states non-square pixels ({:.6g} x {:.6g} um)", file,
				plane.mpp_x, plane.mpp_y ) );
		}
		if (mpp == 0.0) {
			mpp = plane.mpp_x;
		} else if (std::abs( plane.mpp_x - mpp ) > kMetaSeriesMppRelativeTolerance * mpp) {
			return set_error_local( error, std::format(
				"'{}' is {:.6g} um/px but the set is {:.6g} um/px - "
				"a mixed-resolution file-set cannot be converted without resampling",
				file, plane.mpp_x, mpp ) );
		}
		if (plane.camera_bits > kMetaSeriesMaxCameraBits) {
			return set_error_local( error, std::format(
				"'{}' comes from a {}-bit camera; field-set channels are displayed "
				"against the {}-bit range", file, plane.camera_bits,
				kMetaSeriesMaxCameraBits ) );
		}
		if (plane.channel.empty())
			return set_error_local( error, "'" + file + "' names no channel" );

		auto it = by_site.find( plane.site );
		if (it == by_site.end()) {
			it = by_site.emplace( plane.site, fields.size() ).first;
			auto field = IpxField{};
			field.scene_id = (std::uint32_t)plane.site;
			field.own_name = std::format( "s{}", plane.site );
			field.width = plane.width;
			field.height = plane.height;
//
// The stage names the field's centre.
			field.origin_x_um = plane.stage_x_um - 0.5 * plane.width * mpp;
			field.origin_y_um = plane.stage_y_um - 0.5 * plane.height * mpp;
			fields.push_back( std::move( field ) );
		}
		auto &field = fields[it->second];
		if (field.width != plane.width || field.height != plane.height) {
			return set_error_local( error, std::format(
				"site {} channel '{}' ('{}') is {}x{}, its other channels {}x{}",
				plane.site, plane.channel, file, plane.width, plane.height,
				field.width, field.height ) );
		}
		if (const auto previous = field.planes.find( plane.channel );
			previous != field.planes.end())
		{
			return set_error_local( error, std::format(
				"site {} repeats channel '{}': '{}' and '{}'", plane.site, plane.channel,
				utf8_local( previous->second.filename() ), file ) );
		}
		field.planes[plane.channel] = member.path;
		if (std::find( channels.begin(), channels.end(), plane.channel ) == channels.end())
			channels.push_back( plane.channel );
		const auto [entry, inserted] = out->channel_fluorescence.try_emplace(
			plane.channel, plane.fluorescence );
		if (!inserted && entry->second != plane.fluorescence)
			return set_error_local( error, "inconsistent fluorescence within channel '" +
				plane.channel + "'" );
		out->fluorescence = out->fluorescence || plane.fluorescence;
		if (!plane.acquisition_datetime.empty() &&
			( earliest.empty() || plane.acquisition_datetime < earliest ))
		{
			earliest = plane.acquisition_datetime;
		}
	}
	std::sort( channels.begin(), channels.end(),
		[] ( const std::string &a, const std::string &b ) {
			return lower_ascii_copy( a ) < lower_ascii_copy( b );
		} );

	out->valid = true;
	out->source = FieldSetSource::MetaSeries;
	out->slide_name = resolved_name;
	out->acquisition_datetime = earliest;
	out->directory = directory;
	out->source_directory = source_directory;
	out->mpp = mpp;
	out->stated_mpp = mpp;
	out->mpp_source = "metaseries";
	out->max_pixel_value = pixel_max_16;
	out->channels = std::move( channels );
	out->fields = std::move( fields );
	place_ipx_fields( out );

	auto covered = 0.0;
	for (const auto &field : out->fields)
		covered += (double)field.width * field.height;
	pyr::plog( "metaseries: scanned '%s' - %zu field(s), %zu channel(s), "
		"%.8g um/px stated, mosaic %dx%d px, %.1f%% covered\n",
		out->slide_name.c_str(), out->fields.size(), out->channels.size(),
		out->mpp, out->size.w, out->size.h,
		100.0 * covered / ( (double)out->size.w * out->size.h ) );
	return true;
}

} // namespace priml
