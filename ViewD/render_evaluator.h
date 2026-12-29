// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

#include "viewer_recording.h"
#include "pvue/pvue_view.h"
#include "pvue/recording.h"
#include "pvue/view_compose.h"
#include "pvue/view_frame.h"

#include <QImage>
#include <QRectF>
#include <QSize>
#include <QString>

#include <atomic>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace pyra::test {

// Pvue's view limits (pvue_view.h), as the ints Qt geometry takes.
inline constexpr auto kMaxRenderEdge = int( pyra::pvue::kMaxRenderEdge );
inline constexpr auto kOverviewEdge = int( pyra::pvue::kOverviewEdge );
using pyra::pvue::kColourChannel;
using pyra::pvue::kViewHaloDefaultPercent;
using pyra::pvue::kViewHaloMaxPercent;

struct CacheUsage {
	pyra_context_options options = reader_options();
	std::optional<pyra_context_stats> stats;
	std::optional<pyra_cache_usage> occupancy;
	bool image_open = false;
};

// Pvue's frame rules (view_frame.h) on the viewer's requests, which also name
// their plane. GUI-owned prepared images are bounded by kMaxRenderEdge on both
// axes; halo_percent is clamped to 0..kViewHaloMaxPercent. A `failure` at the
// view's mpp and halo gives the view alone (pyra::pvue::view_request).
RenderRequest prepare_view_request ( const RenderRequest &view, int halo_percent,
	const std::optional<pyra::pvue::HaloFailure> &failure = {} );
// An incomplete frame of the view's plane is retried as the bare view
// (pyra::pvue::halo_retry).
bool view_request_halo_retry ( const RenderRequest &incomplete, const RenderRequest &view );
bool view_request_is_covered ( const RenderRequest &prepared, const RenderRequest &view );
// True unless the prepared image still serves the view (pyra::pvue::view_served).
bool view_request_needs_refresh ( const RenderRequest &prepared, const RenderRequest &view );

struct OpenInfo {
	QString error;
	QString metadata;
	std::vector<PlaneInfo> planes;
	QString backend;
	double open_ms = 0;
	std::size_t recorded = 0;
// Empty when the held recording fits the opened slide (or there is none);
// otherwise why not. A recording that does not fit is kept, but not replayed.
	QString recording_mismatch;
	int default_plane_index = 0;
};

struct RenderResult {
	RenderRequest request;
	QSize output;
	QImage image;
	QString error;
	double render_ms = 0.0;
	bool incomplete = false;
};

// Pvue's timing summary (recording.h), which ViewW's replay report uses too.
using pyra::pvue::TimingStats;
using pyra::pvue::summarize_timings;
QString reader_settings_text ( const pyra_context_options &options );
QString cache_report_text ( const pyra_context_options &options, const pyra_context_stats &stats );

struct ReplayReport {
	QString error;
	pyra_context_options options = reader_options();
	QString backend;
	double open_ms = 0;
	TimingStats timing;
	pyra_context_stats cache = { sizeof( pyra_context_stats ), 0, 0, 0, 0, 0, 0, 0,
		PYRA_STAT_UNAVAILABLE, PYRA_STAT_UNAVAILABLE, PYRA_STAT_UNAVAILABLE, PYRA_STAT_UNAVAILABLE };
	std::size_t recorded = 0;
	QString recorded_on;
	std::size_t failed = 0;
	std::size_t incomplete = 0;
	bool cancelled = false;
	double wall_ms = 0.0;
	QImage last_image;
	RenderRequest last_request;
	QSize minimum_output;
	QSize maximum_output;
	QString text () const;
};

// The GUI dispatches every method except cancel_replay on one worker thread.
// Record/Stop are ordered with render calls on that same thread. Views render
// through Pvue (pyra::pvue::render_display), the display path ViewW shares; the
// plane list starts with the slide's colour composites.
class RenderEvaluator {
public:
	explicit RenderEvaluator ( pyra_backend backend = PYRA_BACKEND_NATIVE );
	explicit RenderEvaluator ( const pyra_context_options &options );
	~RenderEvaluator ();
	RenderEvaluator ( const RenderEvaluator & ) = delete;
	RenderEvaluator &operator= ( const RenderEvaluator & ) = delete;
	OpenInfo open ( const QString &path, pyra_backend backend = PYRA_BACKEND_NATIVE );
	OpenInfo open ( const QString &path, const pyra_context_options &options );
	RenderResult render ( const RenderRequest &request, bool display = true );
	RenderResult overview ( const PlaneSelection &plane );
	void set_apply_icc ( bool enabled ) { apply_icc_ = enabled; }
	void record ();
	std::size_t stop ();
	ReplayReport replay ();
	void cancel_replay () noexcept;
	void prepare_replay () noexcept;
	ViewerRecording recording () const;
	CacheUsage cache_usage () const;
// Empties the open slide's chosen caches (PYRA_CACHE_COMPRESSED and/or
// PYRA_CACHE_DECODED); their hit counts restart. False without a native slide.
	bool clear_cache ( uint32_t caches );
// Holds a saved recording, whichever slide is open. Empty unless the recording
// is malformed; recording_mismatch() then says whether it fits the open slide.
	QString restore_recording ( const ViewerRecording &recording );
	const std::vector<RenderRequest> &recorded () const { return recorded_; }
	const QString &recording_mismatch () const { return mismatch_; }

private:
	enum class RenderPurpose { Viewport, Overview };
	OpenInfo load ( const QString &path );
	void add_colour_planes ( OpenInfo *info ) const;
	RenderResult render_frame ( const RenderRequest &request, bool display, RenderPurpose purpose );

	pyra_context *context_ = nullptr;
	pyra_context_options options_ = reader_options();
	pyra_wsi *wsi_ = nullptr;
	std::vector<PlaneInfo> planes_;
	std::vector<pyra::pvue::PlaneDesc> descs_;	// the planes as Pvue's display rule sees them
	bool gallery_ = false;
	bool apply_icc_ = false;
	pyra::pvue::Frame frame_;					// render scratch, reused on the worker thread
	std::vector<RenderRequest> recorded_;
	std::vector<PlaneInfo> recorded_planes_;	// the planes at Record time
	QString recorded_source_;					// the slide recorded on
	QString mismatch_;							// why the recording does not fit the open slide
	QString path_;
	int32_t last_view_level_ = -1;
	QString backend_description_;
	double open_ms_ = 0;
	bool recording_ = false;
	std::atomic<bool> cancel_{ false };
};

} // namespace pyra::test
