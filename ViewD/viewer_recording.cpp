// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "viewer_recording.h"

#include "pvue/recording.h"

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


// Pvue's rule (recording.h), which ViewW's server applies to the page's recordings.
QString recording_fits ( const ViewerRecording &recording, const std::vector<PlaneInfo> &planes )
{
	const auto plane_of = [] ( const PlaneInfo &plane ) {
		return pyra::pvue::RecordedPlane{ plane.plane.channel.toStdString(), plane.plane.zlevel, plane.plane.display,
			plane.z_is_index, plane.bounds.x(), plane.bounds.y(), plane.bounds.width(), plane.bounds.height() };
	};
	auto recorded = pyra::pvue::Recording{};
	recorded.source = recording.source.toStdString();
	for (const auto &plane : recording.planes)
		recorded.planes.push_back( plane_of( plane ) );
	for (const auto &request : recording.requests)
		recorded.requests.push_back( { request.xywh.x(), request.xywh.y(), request.xywh.width(), request.xywh.height(),
			request.mpp, request.plane.channel.toStdString(), request.plane.zlevel, request.plane.display } );
	auto slide = std::vector<pyra::pvue::RecordedPlane>{};
	for (const auto &plane : planes)
		slide.push_back( plane_of( plane ) );
	return QString::fromStdString( pyra::pvue::recording_fits( recorded, slide ) );
}

} // namespace pyra::test
