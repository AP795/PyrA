// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

#include "pvue/contrast.h"
#include "reader_options.h"

#include <QByteArray>
#include <QRectF>
#include <QString>

#include <vector>

namespace pyra::test {

// One entry of the viewer's plane list: a plane, or (display) the colour
// composite of the R, G and B channels at zlevel (pyra::pvue::display_composites).
struct PlaneSelection {
	QString channel;
	double zlevel = 0;
	bool display = false;

	bool operator== ( const PlaneSelection & ) const = default;
};

struct RenderRequest {
	QRectF xywh;
	double mpp = 1.0;
	PlaneSelection plane;

	bool operator== ( const RenderRequest & ) const = default;
};

struct PlaneInfo {
	PlaneSelection plane;
	QRectF bounds;
	float native_mpp = 1.0f;
	uint32_t index = 0;
	pyra_pixel_format pixel_format = 0;
	double max_sample_value = 1;
	bool z_is_index = false;
	bool icc_available = false;
	pyra::pvue::ContrastScale contrast;	// how the Low and High controls read
};

// The render requests of one Record, with the planes and the slide they were
// recorded on. A recording belongs to no file: it replays on any slide it fits.
struct ViewerRecording {
	QString source;
	std::vector<PlaneInfo> planes;
	std::vector<RenderRequest> requests;
};

// What the exit saves: the open image (empty when none) and the recording held.
struct ViewerSession {
	QString image;
	ViewerRecording recording;
};

bool valid_render_request ( const RenderRequest &request );
QByteArray encode_recording ( const ViewerRecording &recording );
bool decode_recording ( const QByteArray &data, ViewerRecording *recording, QString *error );
// Empty when every request is valid and its plane is among the recorded planes.
QString validate_recording ( const ViewerRecording &recording );
// Empty when the recording fits a slide with these planes: every recorded
// request's plane (channel, Z, colour composite, Z as index) exists there, and
// the part of the request's rectangle on the recorded plane lies inside the new
// plane, give or take one output pixel. Otherwise the first mismatch, for the
// report.
QString recording_fits ( const ViewerRecording &recording, const std::vector<PlaneInfo> &planes );

} // namespace pyra::test
