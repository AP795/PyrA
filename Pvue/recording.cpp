// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "pvue/recording.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <numeric>
#include <sstream>

namespace pyra::pvue {
namespace {

constexpr auto kRecordingHeader = "pvue-recording 1";
// Margin, in output pixels of each request, by which the part of a recorded
// view on the recorded slide may pass a new slide's plane edge: a difference
// under one output pixel does not show.
constexpr auto kFitMarginPixels = 1.0;
constexpr auto kPercentile = 0.95;

const RecordedPlane *find_plane ( const std::vector<RecordedPlane> &planes, const std::string &channel, double z,
	bool display )
{
	const auto found = std::find_if( planes.begin(), planes.end(), [&] ( const RecordedPlane &plane ) {
		return plane.channel == channel && plane.z == z && plane.display == display;
	} );
	return found == planes.end() ? nullptr : &*found;
}


std::string plane_name ( const RecordedRequest &request )
{
	return std::format( "\"{}\" z={}{}", request.channel.empty() ? std::string( "Default" ) : request.channel, request.z,
		request.display ? " (colour)" : "" );
}


std::string span ( double left, double top, double right, double bottom )
{
	return std::format( "({:.1f}, {:.1f})–({:.1f}, {:.1f}) µm", left, top, right, bottom );
}


// The shortest text reading back as `value`.
std::string number ( double value )
{
	return std::format( "{}", value );
}


bool read_number ( std::istringstream &words, double *value )
{
	auto word = std::string{};
	if (!( words >> word ))
		return false;
	const auto [end, failure] = std::from_chars( word.data(), word.data() + word.size(), *value );
	return failure == std::errc{} && end == word.data() + word.size() && std::isfinite( *value );
}


bool read_flag ( std::istringstream &words, bool *flag )
{
	auto word = std::string{};
	if (!( words >> word ) || ( word != "0" && word != "1" ))
		return false;
	*flag = word == "1";
	return true;
}


// The rest of the line after one separating space: the channel.
std::string rest ( std::istringstream &words )
{
	auto text = std::string{};
	std::getline( words, text );
	return text.empty() ? text : text.substr( 1 );
}

} // namespace


std::string recording_fits ( const Recording &recording, const std::vector<RecordedPlane> &planes )
{
	auto index = std::size_t{ 0 };
	for (const auto &request : recording.requests) {
		++index;
		const auto *before = find_plane( recording.planes, request.channel, request.z, request.display );
		if (!before)
			return "a recorded request refers to a plane the recording does not describe";
		const auto *after = find_plane( planes, request.channel, request.z, request.display );
		if (!after)
			return "this slide has no plane " + plane_name( request );
		if (before->z_is_index != after->z_is_index)
			return std::format( "plane {} gives Z as {} here, as {} in the recording", plane_name( request ),
				after->z_is_index ? "an index" : "µm", before->z_is_index ? "an index" : "µm" );
//
// Only the part of the view on the recorded slide counts: halo and fit margins
// beyond it showed nothing there either.
		const auto left = std::max( request.x, before->x );
		const auto top = std::max( request.y, before->y );
		const auto right = std::min( request.x + request.width, before->x + before->width );
		const auto bottom = std::min( request.y + request.height, before->y + before->height );
		if (right <= left || bottom <= top)
			continue;
		const auto margin = kFitMarginPixels * request.mpp;
		if (left < after->x - margin || top < after->y - margin || right > after->x + after->width + margin ||
			bottom > after->y + after->height + margin)
		{
			return std::format( "recorded view {} showed {} of plane {}; this slide's plane spans {}", index,
				span( left, top, right, bottom ), plane_name( request ),
				span( after->x, after->y, after->x + after->width, after->y + after->height ) );
		}
	}
	return {};
}


std::string recording_text ( const Recording &recording )
{
	auto text = std::string( kRecordingHeader ) + "\nsource " + recording.source + '\n';
	for (const auto &plane : recording.planes)
		text += std::format( "plane {} {} {} {} {} {} {} {}\n", int( plane.display ), int( plane.z_is_index ),
			number( plane.z ), number( plane.x ), number( plane.y ), number( plane.width ), number( plane.height ),
			plane.channel );
	for (const auto &request : recording.requests)
		text += std::format( "request {} {} {} {} {} {} {} {}\n", int( request.display ), number( request.z ),
			number( request.x ), number( request.y ), number( request.width ), number( request.height ),
			number( request.mpp ), request.channel );
	return text;
}


bool parse_recording ( const std::string &text, Recording *recording, std::string *error )
{
	auto lines = std::istringstream( text );
	auto line = std::string{};
	auto parsed = Recording{};
	const auto fail = [error] ( const std::string &reason ) {
		if (error)
			*error = reason;
		return false;
	};
	if (!std::getline( lines, line ) || line != kRecordingHeader)
		return fail( "not a recording (no \"pvue-recording 1\" line)" );
	for (auto number = 2; std::getline( lines, line ); ++number) {
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		if (line.empty())
			continue;
		auto words = std::istringstream( line );
		auto kind = std::string{};
		words >> kind;
		if (kind == "source") {
			parsed.source = rest( words );
		} else if (kind == "plane") {
			auto plane = RecordedPlane{};
			if (!read_flag( words, &plane.display ) || !read_flag( words, &plane.z_is_index ) ||
				!read_number( words, &plane.z ) || !read_number( words, &plane.x ) || !read_number( words, &plane.y ) ||
				!read_number( words, &plane.width ) || !read_number( words, &plane.height ) ||
				!( plane.width > 0 ) || !( plane.height > 0 ))
				return fail( std::format( "line {}: a plane needs display, z_is_index, z, x, y, width, height", number ) );
			plane.channel = rest( words );
			parsed.planes.push_back( std::move( plane ) );
		} else if (kind == "request") {
			auto request = RecordedRequest{};
			if (!read_flag( words, &request.display ) || !read_number( words, &request.z ) ||
				!read_number( words, &request.x ) || !read_number( words, &request.y ) ||
				!read_number( words, &request.width ) || !read_number( words, &request.height ) ||
				!read_number( words, &request.mpp ) || !( request.width > 0 ) || !( request.height > 0 ) ||
				!( request.mpp > 0 ))
				return fail( std::format( "line {}: a request needs display, z, x, y, width, height, mpp", number ) );
			request.channel = rest( words );
			parsed.requests.push_back( std::move( request ) );
		} else {
			return fail( std::format( "line {}: unknown entry \"{}\"", number, kind ) );
		}
	}
	*recording = std::move( parsed );
	return true;
}


TimingStats summarize_timings ( std::vector<double> milliseconds )
{
	auto stats = TimingStats{};
	if (milliseconds.empty())
		return stats;
	std::sort( milliseconds.begin(), milliseconds.end() );
	stats.count = milliseconds.size();
	stats.total_ms = std::accumulate( milliseconds.begin(), milliseconds.end(), 0.0 );
	stats.mean_ms = stats.total_ms / double( stats.count );
	stats.min_ms = milliseconds.front();
	stats.max_ms = milliseconds.back();
	const auto middle = stats.count / 2;
	stats.median_ms = stats.count % 2 ? milliseconds[middle] : ( milliseconds[middle - 1] + milliseconds[middle] ) / 2;
	stats.p95_ms = milliseconds[std::size_t( std::ceil( kPercentile * double( stats.count ) ) ) - 1];
	stats.renders_per_second = stats.total_ms > 0 ? 1000.0 * double( stats.count ) / stats.total_ms : 0.0;
	return stats;
}


std::string replay_run_text ( const ReplayRun &run )
{
	const auto &timing = run.timing;
	return std::format( "Recorded: {}   Attempted: {}\nFailed: {}   Incomplete: {}\nCancelled: {}\n\n"
		"Render calls (all attempts):\nTotal: {:.3f} ms\nMean: {:.3f} ms\nMedian: {:.3f} ms\nP95: {:.3f} ms\n"
		"Min / max: {:.3f} / {:.3f} ms\nThroughput: {:.2f} renders/s\n\nReplay wall time: {:.3f} ms\n", run.recorded,
		timing.count, run.failed, run.incomplete, run.cancelled ? "yes" : "no", timing.total_ms, timing.mean_ms,
		timing.median_ms, timing.p95_ms, timing.min_ms, timing.max_ms, timing.renders_per_second, run.wall_ms );
}

} // namespace pyra::pvue
