// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "viewer_recording.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cmath>
#include <utility>

namespace pyra::test {
namespace {

// Version 2 dropped the source size and modification time: a recording fits a
// slide by what it showed, not by its file.
constexpr auto kRecordingVersion = 2;
// Margin, in output pixels of each request, by which the part of a recorded
// view on the recorded slide may pass a new slide's plane edge: a difference
// under one output pixel does not show.
constexpr auto kFitMarginPixels = 1.0;

QJsonArray rectangle_json ( const QRectF &rect )
{
	return { rect.x(), rect.y(), rect.width(), rect.height() };
}


bool read_rectangle ( const QJsonValue &value, QRectF *rect )
{
	const auto values = value.toArray();
	if (values.size() != 4)
		return false;
	for (const auto &part : values)
		if (!part.isDouble() || !std::isfinite( part.toDouble() ))
			return false;
	*rect = QRectF( values[0].toDouble(), values[1].toDouble(), values[2].toDouble(), values[3].toDouble() );
	return rect->width() > 0 && rect->height() > 0 &&
		std::isfinite( rect->right() ) && std::isfinite( rect->bottom() );
}


bool read_plane ( const QJsonObject &object, PlaneSelection *plane )
{
	if (!object["channel"].isString() || !object["z"].isDouble() ||
		!std::isfinite( object["z"].toDouble() ) || ( object.contains( "display" ) && !object["display"].isBool() ))
		return false;
	plane->channel = object["channel"].toString();
	plane->zlevel = object["z"].toDouble();
	plane->display = object["display"].toBool();
	return true;
}


const PlaneInfo *find_plane ( const std::vector<PlaneInfo> &planes, const PlaneSelection &plane )
{
	const auto found = std::find_if( planes.begin(), planes.end(), [&plane] ( const auto &info ) {
		return info.plane == plane;
	} );
	return found == planes.end() ? nullptr : &*found;
}


QString plane_name ( const PlaneSelection &plane )
{
	return QStringLiteral( "\"%1\" z=%2" ).arg( plane.channel.isEmpty() ? QStringLiteral( "Default" ) : plane.channel )
		.arg( plane.zlevel );
}

} // namespace


bool valid_render_request ( const RenderRequest &request )
{
	return std::isfinite( request.mpp ) && request.mpp > 0 &&
		std::isfinite( request.plane.zlevel ) &&
		std::isfinite( request.xywh.x() ) && std::isfinite( request.xywh.y() ) &&
		std::isfinite( request.xywh.width() ) && std::isfinite( request.xywh.height() ) &&
		std::isfinite( request.xywh.right() ) && std::isfinite( request.xywh.bottom() ) &&
		request.xywh.width() > 0 && request.xywh.height() > 0;
}


QByteArray encode_recording ( const ViewerRecording &recording )
{
	auto planes = QJsonArray{};
	for (const auto &plane : recording.planes)
		planes.append( QJsonObject{ { "channel", plane.plane.channel }, { "z", plane.plane.zlevel },
			{ "display", plane.plane.display }, { "bounds", rectangle_json( plane.bounds ) }, { "mpp", double( plane.native_mpp ) },
			{ "format", int( plane.pixel_format ) }, { "z-is-index", plane.z_is_index } } );
	auto requests = QJsonArray{};
	for (const auto &request : recording.requests)
		requests.append( QJsonObject{ { "channel", request.plane.channel }, { "z", request.plane.zlevel },
			{ "display", request.plane.display }, { "rect", rectangle_json( request.xywh ) }, { "mpp", request.mpp } } );
	return QJsonDocument( QJsonObject{ { "version", kRecordingVersion }, { "source", recording.source },
		{ "planes", planes }, { "requests", requests } } ).toJson( QJsonDocument::Compact );
}


bool decode_recording ( const QByteArray &data, ViewerRecording *recording, QString *error )
{
	const auto fail = [error] {
		if (error)
			*error = QStringLiteral( "Invalid saved recording data or version." );
		return false;
	};
	if (!recording)
		return fail();
	const auto document = QJsonDocument::fromJson( data );
	if (!document.isObject())
		return fail();
	const auto object = document.object();
	auto result = ViewerRecording{};
	result.source = object["source"].toString();
	if (object["version"].toInt( -1 ) != kRecordingVersion || result.source.isEmpty() ||
		!object["planes"].isArray() || !object["requests"].isArray())
		return fail();
	for (const auto &value : object["planes"].toArray()) {
		const auto item = value.toObject();
		auto plane = PlaneInfo{};
		plane.native_mpp = float( item["mpp"].toDouble() );
		const auto format = item["format"].toInt();
		if (!read_plane( item, &plane.plane ) || !read_rectangle( item["bounds"], &plane.bounds ) ||
			!std::isfinite( plane.native_mpp ) || plane.native_mpp <= 0 ||
			format < PYRA_PIXEL_RGB8 || format > PYRA_PIXEL_FLOAT32)
			return fail();
		plane.pixel_format = uint32_t( format );
		plane.z_is_index = item["z-is-index"].toBool();
		result.planes.push_back( plane );
	}
	for (const auto &value : object["requests"].toArray()) {
		const auto item = value.toObject();
		auto request = RenderRequest{};
		request.mpp = item["mpp"].toDouble();
		if (!read_plane( item, &request.plane ) || !read_rectangle( item["rect"], &request.xywh ) ||
			!valid_render_request( request ))
			return fail();
		result.requests.push_back( request );
	}
	if (!validate_recording( result ).isEmpty())
		return fail();
	*recording = std::move( result );
	if (error)
		error->clear();
	return true;
}


QString validate_recording ( const ViewerRecording &recording )
{
	for (const auto &request : recording.requests) {
		if (!valid_render_request( request ))
			return QStringLiteral( "A saved render rectangle, MPP or Z value is invalid." );
		if (!find_plane( recording.planes, request.plane ))
			return QStringLiteral( "A recorded request refers to a plane the recording does not describe." );
	}
	return {};
}


QString recording_fits ( const ViewerRecording &recording, const std::vector<PlaneInfo> &planes )
{
	const auto span = [] ( const QRectF &rect ) {
		return QStringLiteral( "(%1, %2)–(%3, %4) µm" ).arg( rect.left(), 0, 'f', 1 ).arg( rect.top(), 0, 'f', 1 )
			.arg( rect.right(), 0, 'f', 1 ).arg( rect.bottom(), 0, 'f', 1 );
	};
	auto number = std::size_t{ 0 };
	for (const auto &request : recording.requests) {
		++number;
		const auto *before = find_plane( recording.planes, request.plane );
		if (!before)
			return QStringLiteral( "a recorded request refers to a plane the recording does not describe" );
		const auto *after = find_plane( planes, request.plane );
		if (!after)
			return QStringLiteral( "this slide has no plane %1" ).arg( plane_name( request.plane ) );
		if (before->z_is_index != after->z_is_index)
			return QStringLiteral( "plane %1 gives Z as %2 here, as %3 in the recording" ).arg( plane_name( request.plane ),
				after->z_is_index ? QStringLiteral( "an index" ) : QStringLiteral( "µm" ),
				before->z_is_index ? QStringLiteral( "an index" ) : QStringLiteral( "µm" ) );
// Only the part of the view on the recorded slide counts: halo and fit margins
// beyond it showed nothing there either.
		const auto shown = request.xywh.intersected( before->bounds );
		if (shown.isEmpty())
			continue;
		const auto margin = kFitMarginPixels * request.mpp;
		if (!after->bounds.adjusted( -margin, -margin, margin, margin ).contains( shown ))
			return QStringLiteral( "recorded view %1 showed %2 of plane %3; this slide's plane spans %4" )
				.arg( qulonglong( number ) ).arg( span( shown ), plane_name( request.plane ), span( after->bounds ) );
	}
	return {};
}

} // namespace pyra::test
