// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

#include "render_evaluator.h"
#include "pvue/view_nav.h"
#include "viewer_recording.h"

#include <QString>
#include <QStringList>

namespace pyra::test {

class ViewerSettings {
public:
	explicit ViewerSettings ( const QString &directory = default_directory() );
	static QString default_directory ();
	static QString default_image_directory ();
	QStringList load ();
	QString config_path () const;
	QString status_path () const;
	const QString &image_directory () const { return image_directory_; }
	const QString &last_image () const { return last_image_; }
	QString startup_image ( const QString &explicit_image = {} ) const;
	void image_loaded ( const QString &path );
	void session_saved ( ViewerSession session );
	const ViewerRecording &recording () const { return recording_; }
	int view_halo_percent () const { return view_halo_percent_; }
	void set_view_halo_percent ( int percent );
	bool slide_report () const { return slide_report_; }
	void set_slide_report ( bool show ) { slide_report_ = show; }
	bool apply_icc () const { return apply_icc_; }
	void set_apply_icc ( bool enabled ) { apply_icc_ = enabled; }
	double zoom_step () const { return zoom_step_; }
	void set_zoom_step ( double step );
// The reader options with the saved cache sizes and type (Settings).
	pyra_context_options reader_options () const;
	void set_reader_options ( const pyra_context_options &options );
	bool save_status ( QString *error = nullptr ) const;

private:
	QString directory_;
	QString image_directory_;
	QString last_image_;
	ViewerRecording recording_;
	int view_halo_percent_ = kViewHaloDefaultPercent;
	bool slide_report_ = false;
	bool apply_icc_ = false;
	double zoom_step_ = pyra::pvue::kZoomStepDefault;
	uint64_t tbf_mib_ = 0;
	uint64_t pbf_mib_ = 0;
	uint32_t cache_topology_ = PYRA_CACHE_ARENA;
};

} // namespace pyra::test
