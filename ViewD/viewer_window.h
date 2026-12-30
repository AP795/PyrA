// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

#include "render_evaluator.h"

#include "pvue/contrast.h"
#include "pvue/slide_report.h"

#include <QElapsedTimer>
#include <QMainWindow>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <map>
#include <memory>
#include <optional>
#include <thread>

class QAction;
class QComboBox;
class QDockWidget;
class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QSlider;
class QSpinBox;
class QSplitter;

namespace pyra::test {

class Viewport;
class Minimap;
class CacheUsageWidget;
class ContrastWidget;
class LabelWidget;

class ViewerWindow : public QMainWindow {
public:
	explicit ViewerWindow ( const QString &image_directory = {} );
	~ViewerWindow () override;
	void open ( const QString &path, pyra_backend backend = PYRA_BACKEND_NATIVE );
// keep_view: a reopen of the open slide keeps the plane and the view.
	void open ( const QString &path, const pyra_context_options &options, const ViewerRecording &saved = {},
		bool keep_view = false );
	ViewerSession session_for_exit ();
	void smoke_test ( const QString &output_directory );
	void report_message ( const QString &message );
	const QString &last_loaded_image () const { return last_loaded_image_; }
	int view_halo_percent () const;
	void set_view_halo_percent ( int percent );
// Settings: show the slide report in a dialog when a slide closes. The report
// is written to the log and the Inspector whether or not it is shown.
	bool slide_report_enabled () const { return slide_report_enabled_; }
	void set_slide_report_enabled ( bool enabled ) { slide_report_enabled_ = enabled; }
	const QString &last_slide_report () const { return last_slide_report_; }
// Settings: the zoom factor of a +/- key press or a wheel notch (pvue::nav_zoom_step).
	double zoom_step () const;
	void set_zoom_step ( double step );
	bool apply_icc () const { return apply_icc_; }
	void set_apply_icc ( bool enabled );
// The reader options of the next open: the cache sizes and type are Settings'.
	const pyra_context_options &reader_options () const { return reader_options_; }
	void set_reader_options ( const pyra_context_options &options ) { reader_options_ = options; }

protected:
	void closeEvent ( QCloseEvent *event ) override;
// Opens one dropped file, whenever the Open button would open one.
	void dragEnterEvent ( QDragEnterEvent *event ) override;
	void dropEvent ( QDropEvent *event ) override;

private:
	std::optional<RenderRequest> current_view () const;
	void report_action ();
	void sample_caches ( const CacheUsage &usage );
	void finish_report ( double t_ms, bool wait );
	void settings_dialog ();
	void clear_caches ( uint32_t caches );
	double now_ms () const;
	void select_plane ( int index, bool preserve_view = false );
	void update_z_slider ( int index );
	void open_dialog ( pyra_backend backend );
	void generate_dialog ();
	void make_gallery ();
	void update_readouts ();
	void generation_finished ( const QString &path, const QString &error, bool open_result );
	void schedule_render ();
	void dispatch_render ();
	void update_controls ();
	void record ();
	void stop ();
	void replay ();
	void show_replay_report ( const QString &text );
	void smoke_frame ();
	bool smoke_minimap ( bool drag );
	void smoke_finish ( int code );
// viewer_tools.cpp
	bool can_open () const;
	pyra::pvue::Contrast view_contrast () const;
	void show_contrast_controls ();
	void contrast_changed ();
	void recolour_view ();
	void recolour_overview ();
	void auto_contrast ();
	void read_pixel ();
	void load_label ();

	Viewport *viewport_ = nullptr;
	Minimap *minimap_ = nullptr;
	CacheUsageWidget *cache_usage_ = nullptr;
	ContrastWidget *contrast_ = nullptr;
	LabelWidget *label_ = nullptr;
	QComboBox *channels_ = nullptr;
	QAction *channels_action_ = nullptr;
	QSpinBox *halo_ = nullptr;
	QWidget *z_control_ = nullptr;
	QSlider *z_slider_ = nullptr;
	QLabel *z_label_ = nullptr;
	QPlainTextEdit *metadata_ = nullptr;
	QPlainTextEdit *report_ = nullptr;
	QDockWidget *inspector_ = nullptr;
	QSplitter *inspector_splitter_ = nullptr;
	QProgressBar *busy_ = nullptr;
	QLabel *zoom_readout_ = nullptr;
	QLabel *position_readout_ = nullptr;
	QLabel *pixel_readout_ = nullptr;
	QAction *open_ = nullptr;
	QAction *generate_ = nullptr;
	QAction *make_gallery_ = nullptr;
	QAction *fit_ = nullptr;
	QAction *native_ = nullptr;
	QAction *record_ = nullptr;
	QAction *stop_ = nullptr;
	QAction *replay_ = nullptr;
	QAction *settings_ = nullptr;
	QThread thread_;
	QObject *worker_ = nullptr;
	std::shared_ptr<RenderEvaluator> evaluator_;
	QTimer debounce_;
	QTimer overview_delay_;
// The slide's plane list, one PlaneInfo per entry, and the entry shown. The
// focus is the entry last chosen by its Z: a channel without that position shows
// its nearest, and the next channel starts from the focus again.
	pyra::pvue::ViewList views_;
	std::vector<PlaneInfo> plane_info_;
	int view_ = -1;
	int focus_ = -1;
	std::optional<RenderRequest> pending_;
	std::optional<RenderRequest> active_request_;
	std::optional<RenderRequest> displayed_request_;
	std::optional<RenderRequest> latest_view_;
// The contrast of each channel (or composite) while its slide is open, and what
// the images on screen were made with.
	std::map<QString, pyra::pvue::Contrast> contrasts_;
	std::optional<RenderRequest> shown_request_;
	pyra::pvue::Contrast shown_contrast_;
	pyra::pvue::Contrast overview_contrast_;
	std::optional<QPointF> pointer_;	// its last plane position (µm)
	bool recolouring_ = false;
	bool reading_pixel_ = false;
	bool pixel_wanted_ = false;
	bool label_wanted_ = false;
	std::optional<pyra::pvue::HaloFailure> halo_failure_;
	std::size_t recorded_count_ = 0;
	bool recording_fits_ = true;	// the held recording fits the open slide (Replay)
// The saved recording until a slide opens and takes it (a failed startup open
// leaves it for the next Open).
	ViewerRecording saved_recording_;
	unsigned generation_ = 0;
	std::atomic<unsigned> overview_generation_{ 0 };
	bool opening_ = false;
	bool overview_loading_ = false;
	bool rendering_ = false;
	bool recording_ = false;
	bool stopping_ = false;
	bool replaying_ = false;
	bool closing_ = false;
	bool generating_ = false;
	std::atomic<bool> generation_cancel_{ false };
	std::jthread generator_;
	QString smoke_output_;
	QString image_directory_;
	QString last_loaded_image_;
	pyra_context_options reader_options_ = pyra::test::reader_options();
	pyra::pvue::SlideReport slide_report_;
	QElapsedTimer clock_;
	QString last_slide_report_;
	bool slide_report_enabled_ = false;
	bool apply_icc_ = false;
	bool report_frame_pending_ = false;
	int smoke_step_ = -1;
};

} // namespace pyra::test
