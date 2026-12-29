// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "web_recording.h"

#include "pvue/recording.h"
#include "pvue/view_entries.h"
#include "web_server.h"

#include <httplib.h>

#include <charconv>
#include <cmath>
#include <format>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace pyra::web {
namespace {

// The most render timings a replay report takes.
constexpr auto kMaxReplayTimes = 1000000u;

// The open slide's plane list as a recording names it (view_entries), with each
// entry's plane bounds.
std::vector<pvue::RecordedPlane> slide_entries ( pyra_wsi *wsi )
{
	auto descs = std::vector<pvue::PlaneDesc>{};
	auto gallery = false;
	auto reason = std::string{};
	if (!pvue::slide_planes( wsi, &descs, &gallery, &reason ))
		throw std::runtime_error( reason );
	auto entries = std::vector<pvue::RecordedPlane>{};
	for (const auto &entry : pvue::view_entries( descs, gallery, 0 ).entries) {
		auto info = pyra_plane_info{};
		info.struct_size = sizeof( info );
		auto error = pyra_error{};
		if (pyra_get_plane_info( wsi, entry.reference, &info, &error ) != PYRA_OK)
			throw std::runtime_error( error.message );
		entries.push_back( { entry.channel, entry.z, entry.display, entry.z_is_index, info.bounds.x_um, info.bounds.y_um,
			info.bounds.width_um, info.bounds.height_um } );
	}
	return entries;
}


uint64_t count ( const httplib::Request &request, const char *name )
{
	const auto text = request.get_param_value( name );
	auto value = uint64_t{};
	const auto [end, failure] = std::from_chars( text.data(), text.data() + text.size(), value );
	if (failure != std::errc{} || end != text.data() + text.size())
		throw std::invalid_argument( std::format( "{} must be a count", name ) );
	return value;
}


double milliseconds ( std::string_view text, const char *name )
{
	auto value = 0.0;
	const auto [end, failure] = std::from_chars( text.data(), text.data() + text.size(), value );
	if (failure != std::errc{} || end != text.data() + text.size() || !std::isfinite( value ) || value < 0)
		throw std::invalid_argument( std::format( "{} must be milliseconds", name ) );
	return value;
}

} // namespace


std::string recording_check_json ( pyra_wsi *wsi, const std::string &body )
{
	auto recording = pvue::Recording{};
	auto error = std::string{};
	if (!pvue::parse_recording( body, &recording, &error ))
		throw std::invalid_argument( "Invalid recording: " + error );
	const auto mismatch = pvue::recording_fits( recording, slide_entries( wsi ) );
	return mismatch.empty() ? std::string( "{\"fits\":true}" )
		: "{\"fits\":false,\"mismatch\":" + json_string( mismatch ) + "}";
}


std::string replay_report_json ( const httplib::Request &request )
{
	auto times = std::vector<double>{};
	const auto values = request.get_param_value( "times" );
	const auto list = std::string_view( values );
	for (auto start = size_t{}; start < list.size();) {
		auto end = list.find( ',', start );
		if (end == std::string_view::npos)
			end = list.size();
		times.push_back( milliseconds( list.substr( start, end - start ), "times" ) );
		if (times.size() > kMaxReplayTimes)
			throw std::invalid_argument( "Too many render timings" );
		start = end + 1;
	}
	auto run = pvue::ReplayRun{};
	run.recorded = std::size_t( count( request, "recorded" ) );
	run.timing = pvue::summarize_timings( std::move( times ) );
	run.failed = std::size_t( count( request, "failed" ) );
	run.incomplete = std::size_t( count( request, "incomplete" ) );
	run.cancelled = request.get_param_value( "cancelled" ) == "1";
	run.wall_ms = milliseconds( request.get_param_value( "wall_ms" ), "wall_ms" );
	const auto source = request.get_param_value( "source" );
	const auto text = std::format( "Recorded on: {}\nReplayed on: {}\nRendered by: {}\n", source.empty() ? "N/A" : source,
		request.get_param_value( "path" ), request.get_param_value( "renderer" ) ) + pvue::replay_run_text( run ) +
		"Render timing covers each request from its dispatch to its complete frame in the page:\n"
		"in the browser, the tiles fetched, decoded and rendered;\n"
		"from the server, its render and transfer.\n"
		"Replay keeps the caches as they are.\n";
	return "{\"text\":" + json_string( text ) + "}";
}

} // namespace pyra::web
