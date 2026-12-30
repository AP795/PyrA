// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "viewer_window.h"

#include "cache_usage_widget.h"
#include "contrast_widget.h"
#include "generate_wsi_dialog.h"
#include "label_widget.h"
#include "minimap.h"
#include "open_wsi_dialog.h"
#include "pvue/settings.h"
#include "settings_dialog.h"
#include "test_fixture.h"
#include "pvue/view_entries.h"
#include "pvue/view_nav.h"
#include "viewer_settings.h"
#include "viewport.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QTextCursor>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <exception>
#include <iostream>
#include <numeric>

namespace pyra::test {

namespace {

// Resolution of the generation progress bar.
constexpr auto kGenerateProgressSteps = 1000;
// The longest gallery manifest path pyra_make_gallery returns here.
constexpr auto kGalleryPathCapacity = 4096;
// The slide report's caches: the reader context's two.
const auto kReportCaches = std::vector<std::string>{ "TBF (compressed)", "PBF (decoded)" };

} // namespace


ViewerWindow::ViewerWindow ( const QString &image_directory )
	: evaluator_( std::make_shared<RenderEvaluator>() ),
	  image_directory_( image_directory.isEmpty() ? ViewerSettings::default_image_directory()
		: image_directory )
{
	setWindowTitle( tr( "Pyra — test viewer" ) );
	resize( 1180, 820 );
	viewport_ = new Viewport( this );
	setCentralWidget( viewport_ );
	setAcceptDrops( true );
	auto *toolbar = addToolBar( tr( "Viewer and performance" ) );
	toolbar->setMovable( false );
	open_ = toolbar->addAction( tr( "Open WSI" ) );
	open_->setShortcut( QKeySequence::Open );
	auto *open_menu = new QMenu( this );
	for (const auto backend : { PYRA_BACKEND_NATIVE, PYRA_BACKEND_OPENSLIDE }) {
		auto info = pyra_backend_info{ sizeof( pyra_backend_info ), 0, nullptr, nullptr };
		pyra_get_backend_info( backend, &info, nullptr );
		auto *action = open_menu->addAction( tr( "%1…" ).arg( QString::fromUtf8( info.name ) ) );
		action->setEnabled( info.available != 0 );
		action->setToolTip( info.available ? QString::fromUtf8( info.version ) :
			tr( "Requires PYRA_WITH_OPENSLIDE=ON" ) );
		connect( action, &QAction::triggered, this, [this, backend] { open_dialog( backend ); } );
	}
	open_menu->addSeparator();
	make_gallery_ = open_menu->addAction( tr( "Make gallery…" ) );
	make_gallery_->setToolTip( tr( "Lay a folder of TIFF images (or an IPX file-set) out as one gallery slide (.glr), "
		"as the web viewer's Make gallery" ) );
	connect( make_gallery_, &QAction::triggered, this, &ViewerWindow::make_gallery );
	open_->setMenu( open_menu );
	if (auto *button = qobject_cast<QToolButton *>( toolbar->widgetForAction( open_ ) )) {
		button->setPopupMode( QToolButton::MenuButtonPopup );
		button->setAccessibleName( tr( "Open WSI and choose reader backend" ) );
	}
	generate_ = toolbar->addAction( tr( "Generate…" ) );
	generate_->setToolTip( tr( "Write a synthetic bright-field z-stack PTF and open it" ) );
	fit_ = toolbar->addAction( tr( "Fit" ) );
	native_ = toolbar->addAction( tr( "1:1" ) );
	toolbar->addSeparator();
// Channels only, and only when there is a choice; the Z slider is by the minimap.
	channels_ = new QComboBox( toolbar );
	channels_->setObjectName( QStringLiteral( "channel" ) );
	channels_->setAccessibleName( tr( "Channel" ) );
	channels_->setToolTip( tr( "Channel shown; the focus and the view stay" ) );
// Resized to each slide's labels; the default fixes the width at first show, when
// the list is still empty, and elides every label.
	channels_->setSizeAdjustPolicy( QComboBox::AdjustToContents );
	channels_action_ = toolbar->addWidget( channels_ );
	channels_action_->setVisible( false );
	halo_ = new QSpinBox( toolbar );
	halo_->setObjectName( QStringLiteral( "viewHalo" ) );
	halo_->setRange( 0, kViewHaloMaxPercent );
	halo_->setValue( kViewHaloDefaultPercent );
	halo_->setPrefix( tr( "Halo " ) );
	halo_->setSuffix( tr( " %" ) );
	halo_->setAccessibleName( tr( "View halo, percent of the view width" ) );
	halo_->setToolTip( tr( "Image rendered around the view on every side, as a percentage of the view width. "
		"Panning reuses it; 0 renders only the visible view." ) );
	toolbar->addWidget( halo_ );
	toolbar->addSeparator();
	record_ = toolbar->addAction( tr( "Record" ) );
	record_->setToolTip( tr( "Start a new in-memory recording of every actual render call" ) );
	stop_ = toolbar->addAction( tr( "Stop" ) );
	stop_->setShortcut( QKeySequence( Qt::Key_Escape ) );
	stop_->setToolTip( tr( "Stop recording, or cancel replay after the current render" ) );
	replay_ = toolbar->addAction( tr( "Replay" ) );
	replay_->setToolTip( tr( "Replay exact recorded requests, preserving existing cache state" ) );
	toolbar->addSeparator();
// The gear of the web viewer's Settings button, as text (U+2699, text presentation).
	settings_ = toolbar->addAction( QString( QChar( 0x2699 ) ) + QChar( 0xFE0E ) );
	settings_->setObjectName( QStringLiteral( "settings" ) );
	settings_->setToolTip( tr( "Settings" ) );
	clock_.start();
	auto *dock = new QDockWidget( tr( "Inspector / performance" ), this );
	auto *splitter = new QSplitter( Qt::Vertical, dock );
	inspector_ = dock;
	inspector_splitter_ = splitter;
	auto *minimap_panel = new QWidget( splitter );
	auto *minimap_layout = new QVBoxLayout( minimap_panel );
	minimap_layout->setContentsMargins( 0, 0, 0, 0 );
	minimap_ = new Minimap( minimap_panel );
	auto *navigator_layout = new QHBoxLayout;
	z_control_ = new QWidget( minimap_panel );
	auto *z_layout = new QVBoxLayout( z_control_ );
	z_layout->setContentsMargins( 0, 0, 0, 0 );
	z_label_ = new QLabel( z_control_ );
	z_label_->setObjectName( QStringLiteral( "zPosition" ) );
	z_label_->setAlignment( Qt::AlignCenter );
	z_slider_ = new QSlider( Qt::Vertical, z_control_ );
	z_slider_->setObjectName( QStringLiteral( "zSlider" ) );
	z_slider_->setAccessibleName( tr( "Focal plane Z" ) );
	z_slider_->setTickPosition( QSlider::TicksRight );
	z_slider_->setTickInterval( 1 );
	z_slider_->setPageStep( 1 );
	z_layout->addWidget( z_label_ );
	z_layout->addWidget( z_slider_, 1, Qt::AlignHCenter );
	z_control_->hide();
	navigator_layout->addWidget( minimap_, 1 );
	navigator_layout->addWidget( z_control_ );
	cache_usage_ = new CacheUsageWidget( minimap_panel );
	contrast_ = new ContrastWidget( minimap_panel );
	minimap_layout->addLayout( navigator_layout, 1 );
	minimap_layout->addWidget( cache_usage_ );
	minimap_layout->addWidget( contrast_ );
	label_ = new LabelWidget( splitter );
	metadata_ = new QPlainTextEdit( splitter );
	report_ = new QPlainTextEdit( splitter );
	metadata_->setReadOnly( true );
	report_->setReadOnly( true );
	metadata_->setAccessibleName( tr( "Slide metadata" ) );
	report_->setAccessibleName( tr( "Performance report" ) );
	report_->setPlainText( tr( "Record → navigate → Stop → Replay\n\n"
		"Choose PyrA native or OpenSlide in Open WSI. Reopen the same WSI with the other reader "
		"to replay the same recording. The recording is kept across slides and restarts; "
		"Replay is available on any slide that holds the recorded views.\n"
		"Replay retains current caches and excludes painting from render timing." ) );
	const auto line = fontMetrics().lineSpacing();
	splitter->setSizes( { line * 18, line * 8, line * 7, line * 10 } );
	dock->setWidget( splitter );
	addDockWidget( Qt::RightDockWidgetArea, dock );
	resizeDocks( { dock }, { fontMetrics().averageCharWidth() * 42 }, Qt::Horizontal );
	toolbar->addSeparator();
	toolbar->addAction( dock->toggleViewAction() );
	busy_ = new QProgressBar( this );
	busy_->setRange( 0, 0 );
	busy_->setTextVisible( false );
	busy_->setAccessibleName( tr( "Background work in progress" ) );
	statusBar()->addPermanentWidget( busy_ );
	debounce_.setSingleShot( true );
	debounce_.setInterval( 0 );
	overview_delay_.setSingleShot( true );
	overview_delay_.setInterval( pyra::pvue::kContrastOverviewDelayMs );
	worker_ = new QObject;
	worker_->moveToThread( &thread_ );
	connect( &thread_, &QThread::finished, worker_, &QObject::deleteLater );
	thread_.start();
	connect( &debounce_, &QTimer::timeout, this, &ViewerWindow::schedule_render );
	connect( viewport_, &Viewport::pointer_moved, this, [this] ( QPointF metric ) {
		position_readout_->setText( QString::fromStdString( pyra::pvue::position_text( metric.x(), metric.y() ) ) );
		pointer_ = metric;
		read_pixel();
	} );
	connect( &overview_delay_, &QTimer::timeout, this, &ViewerWindow::recolour_overview );
	connect( contrast_, &ContrastWidget::contrast_changed, this, &ViewerWindow::contrast_changed );
	connect( contrast_, &ContrastWidget::auto_requested, this, &ViewerWindow::auto_contrast );
	connect( viewport_, &Viewport::view_changed, this, [this] {
		update_readouts();
		minimap_->set_view( viewport_->view_rect() );
		report_action();
		if (!debounce_.isActive())
			debounce_.start();
	} );
	connect( viewport_, &Viewport::frame_shown, this, [this] {
		if (!report_frame_pending_)
			return;
		report_frame_pending_ = false;
		const auto view = current_view();
		slide_report_.shown( displayed_request_ && view && view_request_is_covered( *displayed_request_, *view ),
			now_ms() );
	} );
	connect( settings_, &QAction::triggered, this, &ViewerWindow::settings_dialog );
	connect( minimap_, &Minimap::center_requested, viewport_, &Viewport::center_on );
	connect( open_, &QAction::triggered, this, [this] { open_dialog( reader_options_.backend ); } );
	connect( generate_, &QAction::triggered, this, &ViewerWindow::generate_dialog );
	connect( fit_, &QAction::triggered, viewport_, &Viewport::fit );
	connect( native_, &QAction::triggered, viewport_, &Viewport::native_size );
	connect( channels_, &QComboBox::currentIndexChanged, this, [this] ( int index ) {
		if (focus_ >= 0 && index >= 0 && std::size_t( index ) < views_.channels.size())
			select_plane( int( pyra::pvue::entry_in_channel( views_, std::size_t( focus_ ), std::size_t( index ) ) ), true );
	} );
	connect( z_slider_, &QSlider::valueChanged, this, [this] ( int value ) {
		if (view_ < 0)
			return;
		const auto &stack = views_.channels[views_.entries[view_].channel_index].entries;
		if (value >= 0 && std::size_t( value ) < stack.size()) {
			focus_ = int( stack[value] );
			select_plane( focus_, true );
		}
	} );
// A new halo size applies at once: the shown image is re-rendered with it.
	connect( halo_, &QSpinBox::valueChanged, this, [this] {
		report_action();
		displayed_request_.reset();
		if (!debounce_.isActive())
			debounce_.start();
	} );
	connect( record_, &QAction::triggered, this, &ViewerWindow::record );
	connect( stop_, &QAction::triggered, this, &ViewerWindow::stop );
	connect( replay_, &QAction::triggered, this, &ViewerWindow::replay );
// The web viewer's readouts (Pvue's view_nav.h): zoom against 1:1, resolution
// and the position under the pointer.
	zoom_readout_ = new QLabel( this );
	zoom_readout_->setObjectName( QStringLiteral( "zoomReadout" ) );
	position_readout_ = new QLabel( this );
	position_readout_->setObjectName( QStringLiteral( "positionReadout" ) );
	pixel_readout_ = new QLabel( this );
	pixel_readout_->setObjectName( QStringLiteral( "pixelReadout" ) );
	pixel_readout_->setToolTip( QString::fromUtf8( pyra::pvue::view_text( pyra::pvue::ViewText::PixelHint ) ) );
	statusBar()->addPermanentWidget( pixel_readout_ );
	statusBar()->addPermanentWidget( position_readout_ );
	statusBar()->addPermanentWidget( zoom_readout_ );
	statusBar()->showMessage( tr( "Open a slide. Drag to pan; wheel to zoom; F to fit; 1 for native size." ) );
	update_controls();
}


void ViewerWindow::update_readouts ()
{
	const auto index = view_;
	if (index < 0 || std::size_t( index ) >= plane_info_.size()) {
		zoom_readout_->clear();
		return;
	}
	const auto mpp = viewport_->mpp();
	zoom_readout_->setText( QString::fromStdString( pyra::pvue::zoom_text( plane_info_[index].native_mpp, mpp ) +
		" · " + pyra::pvue::resolution_text( mpp ) ) );
}


// Writes a gallery manifest for a folder of TIFF images (pyra_make_gallery), as
// the web viewer's Make gallery: when no image states its pixel size, it asks
// for one; then offers to open the gallery.
void ViewerWindow::make_gallery ()
{
	const auto folder = QFileDialog::getExistingDirectory( this, tr( "Make gallery" ), image_directory_ );
	if (folder.isEmpty())
		return;
	auto mpp = 0.0;
	for (;;) {
		char manifest[kGalleryPathCapacity] = {};
		auto error = pyra_error{};
		if (pyra_make_gallery( QDir::toNativeSeparators( folder ).toUtf8().constData(), mpp, manifest, sizeof( manifest ),
			&error ) == PYRA_OK)
		{
			const auto path = QString::fromUtf8( manifest );
			report_message( tr( "Gallery written: %1" ).arg( path ) );
			if (QMessageBox::question( this, tr( "Make gallery" ), tr( "Open %1?" ).arg( path ) ) == QMessageBox::Yes)
				open( path, reader_options_ );
			return;
		}
		const auto message = QString::fromUtf8( error.message );
		if (mpp == 0 && message.contains( QRegularExpression( QStringLiteral( "pixel size|microns per pixel" ),
			QRegularExpression::CaseInsensitiveOption ) ))
		{
			auto ok = false;
			mpp = QInputDialog::getDouble( this, tr( "Make gallery" ),
				tr( "No image states its pixel size. Microns per pixel:" ), 1.0, PYRA_SYNTHETIC_MPP_MIN,
				PYRA_SYNTHETIC_MPP_MAX, 4, &ok );
			if (ok)
				continue;
			return;
		}
		QMessageBox::warning( this, tr( "Make gallery" ), message );
		return;
	}
}


ViewerWindow::~ViewerWindow ()
{
	generation_cancel_.store( true );
	if (generator_.joinable())
		generator_.join();
	evaluator_->cancel_replay();
	thread_.quit();
	thread_.wait();
}


int ViewerWindow::view_halo_percent () const
{
	return halo_->value();
}


void ViewerWindow::set_view_halo_percent ( int percent )
{
	halo_->setValue( percent );
}


double ViewerWindow::zoom_step () const
{
	return viewport_->zoom_step();
}


void ViewerWindow::set_zoom_step ( double step )
{
	viewport_->set_zoom_step( step );
}


void ViewerWindow::set_apply_icc ( bool enabled )
{
	if (apply_icc_ == enabled)
		return;
	apply_icc_ = enabled;
	QMetaObject::invokeMethod( worker_, [engine = evaluator_, enabled] { engine->set_apply_icc( enabled ); } );
}


void ViewerWindow::report_message ( const QString &message )
{
	report_->appendPlainText( message );
	statusBar()->showMessage( message );
}


ViewerSession ViewerWindow::session_for_exit ()
{
// Main-thread shutdown barrier. Undispatched navigation is discarded, while
// already queued open/record/render/stop operations precede this snapshot.
	closing_ = true;
	debounce_.stop();
	pending_.reset();
	++generation_;
	overview_generation_.store( generation_, std::memory_order_relaxed );
	evaluator_->cancel_replay();
	auto saved = ViewerSession{};
	QMetaObject::invokeMethod( worker_, [engine = evaluator_, &saved] {
		(void)engine->stop();
		saved.recording = engine->recording();
	}, Qt::BlockingQueuedConnection );
	saved.image = plane_info_.empty() ? QString{} : last_loaded_image_;
	return saved;
}


void ViewerWindow::update_controls ()
{
	settings_->setEnabled( !replaying_ && !closing_ );
	const auto ready = !closing_ && !plane_info_.empty() && !opening_ && !replaying_ && !stopping_;
	open_->setEnabled( can_open() );
	generate_->setEnabled( !closing_ && !generating_ && !recording_ && !replaying_ && !stopping_ );
	make_gallery_->setEnabled( can_open() );
	fit_->setEnabled( ready );
	native_->setEnabled( ready );
	channels_->setEnabled( ready );
	z_slider_->setEnabled( ready );
	viewport_->setEnabled( ready );
	minimap_->setEnabled( ready );
	contrast_->setEnabled( ready );
	record_->setEnabled( ready && !recording_ );
	stop_->setEnabled( recording_ || replaying_ );
	replay_->setEnabled( ready && !recording_ && recorded_count_ > 0 && recording_fits_ );
	busy_->setVisible( generating_ ||
		( !replaying_ && ( opening_ || overview_loading_ || rendering_ || stopping_ ) ) );
}


void ViewerWindow::update_z_slider ( int index )
{
	const auto &entry = views_.entries[index];
	const auto &stack = views_.channels[entry.channel_index].entries;
	const auto blocker = QSignalBlocker( z_slider_ );
	z_slider_->setRange( 0, int( stack.size() ) - 1 );
	z_slider_->setValue( int( std::find( stack.begin(), stack.end(), std::size_t( index ) ) - stack.begin() ) );
	const auto label = QString::fromStdString( pyra::pvue::z_label( entry.z, entry.z_is_index ) );
	z_label_->setText( label );
	z_slider_->setAccessibleDescription( label );
	z_slider_->setToolTip( label );
	z_control_->setVisible( stack.size() > 1 );
}


void ViewerWindow::select_plane ( int index, bool preserve_view )
{
	if (index < 0 || std::size_t( index ) >= plane_info_.size())
		return;
	const auto generation = ++generation_;
	overview_generation_.store( generation, std::memory_order_relaxed );
	pending_.reset();
	debounce_.stop();
	const auto plane = plane_info_[index];
	view_ = index;
	update_z_slider( index );
	displayed_request_.reset();
	active_request_.reset();
	latest_view_.reset();
	shown_request_.reset();
	halo_failure_.reset();
	pixel_readout_->clear();
	show_contrast_controls();
	minimap_->set_plane( plane.bounds );
	viewport_->set_plane( plane.bounds, plane.native_mpp, preserve_view );
	overview_loading_ = true;
	update_controls();
	QMetaObject::invokeMethod( worker_, [this, plane, generation, contrast = view_contrast()] {
		if (generation != overview_generation_.load( std::memory_order_relaxed ))
			return;
		auto overview = evaluator_->overview( plane.plane, contrast );
		const auto usage = evaluator_->cache_usage();
		QMetaObject::invokeMethod( this, [this, overview = std::move( overview ), generation, usage] () mutable {
			if (generation != generation_)
				return;
			overview_loading_ = false;
			cache_usage_->set_usage( usage );
			sample_caches( usage );
			if (overview.incomplete) {
				overview.image = {};
				if (overview.error.isEmpty())
					overview.error = tr( "Incomplete minimap overview." );
			}
			minimap_->set_overview( overview.image, overview.error );
			viewport_->set_overview( overview.image );
			overview_contrast_ = overview.contrast;
			if (overview_contrast_ != view_contrast())
				overview_delay_.start();
			if (!overview.error.isEmpty()) {
				qWarning().noquote() << "Minimap:" << overview.error;
				metadata_->appendPlainText( tr( "Minimap: %1" ).arg( overview.error ) );
				report_->appendPlainText( overview.error );
				statusBar()->showMessage( overview.error );
			}
			update_controls();
		} );
	} );
}


void ViewerWindow::open_dialog ( pyra_backend backend )
{
	auto options = reader_options_;
	options.backend = backend;
	auto dialog = OpenWsiDialog( image_directory_, last_loaded_image_, options, this );
	if (dialog.exec() == QDialog::Accepted)
		open( dialog.path(), dialog.options() );
}


void ViewerWindow::generate_dialog ()
{
	if (generating_ || closing_)
		return;
	auto dialog = GenerateWsiDialog( image_directory_, this );
	if (dialog.exec() != QDialog::Accepted)
		return;
	const auto path = dialog.path();
	if (QFileInfo::exists( path ) && QMessageBox::question( this, tr( "Generate synthetic WSI" ),
		tr( "%1 exists. Replace it?" ).arg( path ) ) != QMessageBox::Yes)
	{
		return;
	}
	auto options = dialog.options();
	const auto dicom = dialog.dicom();
// An untiled TIFF is not a slide PyrA opens directly (it goes through a gallery).
	const auto open_result = !dialog.untiled();
	generating_ = true;
	generation_cancel_.store( false );
	busy_->setRange( 0, kGenerateProgressSteps );
	busy_->setValue( 0 );
	statusBar()->showMessage( tr( "Generating %1…" ).arg( path ) );
	update_controls();
	if (generator_.joinable())
		generator_.join();
	generator_ = std::jthread( [this, path, options, open_result, dicom] () mutable {
		options.progress_user = this;
		options.progress = [] ( void *user, uint64_t done, uint64_t total ) -> int {
			auto *window = static_cast<ViewerWindow *>( user );
			const auto step = std::max<uint64_t>( 1, total / kGenerateProgressSteps );
			if (done % step == 0 || done == total) {
				const auto value = int( done * kGenerateProgressSteps / std::max<uint64_t>( total, 1 ) );
				QMetaObject::invokeMethod( window, [window, value] { window->busy_->setValue( value ); },
					Qt::QueuedConnection );
			}
			return window->generation_cancel_.load() ? 0 : 1;
		};
		auto error = pyra_error{};
		const auto write = dicom ? pyra_make_synthetic_dicom : pyra_make_synthetic;
		const auto status = write( &options, path.toUtf8().constData(), &error );
		const auto message = status == PYRA_OK ? QString{} : QString::fromUtf8( error.message );
		QMetaObject::invokeMethod( this, [this, path, message, open_result] {
			generation_finished( path, message, open_result );
		}, Qt::QueuedConnection );
	} );
}


void ViewerWindow::generation_finished ( const QString &path, const QString &error, bool open_result )
{
	generating_ = false;
	busy_->setRange( 0, 0 );
	update_controls();
	if (!error.isEmpty()) {
		report_message( tr( "Generation failed: %1" ).arg( error ) );
		return;
	}
	report_message( tr( "Generated %1" ).arg( path ) );
	if (open_result)
		open( path, reader_options_ );
}


void ViewerWindow::open ( const QString &path, pyra_backend backend )
{
	auto options = reader_options_;
	options.backend = backend;
	open( path, options );
}


void ViewerWindow::open ( const QString &path, const pyra_context_options &options, const ViewerRecording &saved,
	bool keep_view )
{
	if (!can_open())
		return;
	if (!saved.requests.empty())
		saved_recording_ = saved;
	opening_ = true;
	displayed_request_.reset();
	active_request_.reset();
	latest_view_.reset();
	halo_failure_.reset();
	overview_loading_ = false;
	pending_.reset();
	debounce_.stop();
	const auto generation = ++generation_;
	overview_generation_.store( generation, std::memory_order_relaxed );
	statusBar()->showMessage( tr( "Opening %1…" ).arg( path ) );
	update_controls();
// The open slide closes when the new one opens: a failed open keeps it.
	const auto open_ms = now_ms();
	const auto kept_plane = keep_view ? view_ : -1;
	QMetaObject::invokeMethod( worker_, [this, path, generation, options, saved = saved_recording_, open_ms, kept_plane] {
		auto info = evaluator_->open( path, options );
		auto restored = QString{};
		if (info.error.isEmpty() && !saved.requests.empty()) {
			const auto error = evaluator_->restore_recording( saved );
			info.recorded = evaluator_->recorded().size();
			info.recording_mismatch = evaluator_->recording_mismatch();
			restored = error.isEmpty() ? tr( "Restored %1 recorded requests (recorded on %2)." )
				.arg( qulonglong( info.recorded ) ).arg( saved.source )
				: tr( "Saved recording was not restored: %1" ).arg( error );
			if (!error.isEmpty())
				qWarning().noquote() << restored;
		}
		const auto usage = evaluator_->cache_usage();
		QMetaObject::invokeMethod( this, [this, info = std::move( info ), generation, path, options, restored, usage,
			open_ms, kept_plane] {
			if (generation != generation_)
				return;
			opening_ = false;
			cache_usage_->set_usage( usage );
			if (!info.error.isEmpty()) {
				qWarning().noquote() << "Open failed:" << path << ':' << info.error;
				statusBar()->showMessage( info.error );
				report_->appendPlainText( info.error );
				if (smoke_step_ >= 0)
					smoke_finish( 1 );
			} else {
				metadata_->setPlainText( info.metadata );
				reader_options_ = options;
				saved_recording_ = {};
				recorded_count_ = info.recorded;
				recording_fits_ = info.recording_mismatch.isEmpty();
				const auto message = tr( "Opened with %1 in %2 ms." ).arg( info.backend ).arg( info.open_ms, 0, 'f', 3 );
				const auto fit = info.recorded == 0 ? QString{} : recording_fits_
					? tr( "%1 recorded requests fit this slide; Replay is available." ).arg( qulonglong( info.recorded ) )
					: tr( "%1 recorded requests do not fit this slide: %2. Replay is disabled; the recording is kept." )
						.arg( qulonglong( info.recorded ) ).arg( info.recording_mismatch );
				if (QFileInfo( path ).absoluteFilePath() != last_loaded_image_)
					report_->clear();
				if (slide_report_.is_open())
					finish_report( open_ms, false );
				slide_report_.opened( QFileInfo( path ).absoluteFilePath().toStdString(), open_ms, kReportCaches );
				sample_caches( usage );
				report_->appendPlainText( message );
				report_->appendPlainText( reader_settings_text( reader_options_ ) );
				if (!restored.isEmpty())
					report_->appendPlainText( restored );
				if (!fit.isEmpty())
					report_->appendPlainText( fit );
				qInfo().noquote() << path << ':' << message << fit;
				last_loaded_image_ = QFileInfo( path ).absoluteFilePath();
				plane_info_ = info.planes;
				views_ = info.views;
				focus_ = kept_plane >= 0 && std::size_t( kept_plane ) < plane_info_.size() ? kept_plane
					: info.default_plane_index;
				{
					const auto blocker = QSignalBlocker( channels_ );
					channels_->clear();
					for (const auto &channel : views_.channels)
						channels_->addItem( QString::fromStdString( channel.label ) );
					channels_->setCurrentIndex( int( views_.entries[focus_].channel_index ) );
				}
				channels_action_->setVisible( views_.channels.size() > 1 );
				if (kept_plane < 0)
					contrasts_.clear();
				pointer_.reset();
				position_readout_->clear();
				label_->set_label( {} );
				label_wanted_ = true;
				setWindowTitle( tr( "Pyra — %1 — %2" ).arg( info.backend, path ) );
				select_plane( focus_, kept_plane >= 0 );
			}
			update_controls();
		} );
	} );
}


// The view the viewport shows now, as a render request at the size the viewer
// renders it (kMaxRenderEdge caps the output on each axis).
std::optional<RenderRequest> ViewerWindow::current_view () const
{
	const auto index = view_;
	if (index < 0 || std::size_t( index ) >= plane_info_.size())
		return std::nullopt;
// The viewport's mpp is per device pixel; a view wider than the limit renders
// coarser, as ViewW's page does.
	const auto dpr = viewport_->devicePixelRatioF();
	const auto scale = pyra::pvue::raster_scale( viewport_->width() * dpr, viewport_->height() * dpr );
	return RenderRequest{ viewport_->view_rect(), viewport_->mpp() * scale, plane_info_[index].plane };
}


double ViewerWindow::now_ms () const
{
	return double( clock_.nsecsElapsed() ) / 1e6;
}


// A user action: served when the displayed complete frame covers its view.
// Replayed requests move no view and are not actions.
void ViewerWindow::report_action ()
{
	if (opening_ || replaying_ || closing_ || !slide_report_.is_open())
		return;
	const auto view = current_view();
	slide_report_.action( displayed_request_ && view && view_request_is_covered( *displayed_request_, *view ),
		now_ms() );
}


// The reader context's caches, in kReportCaches order. A figure the backend
// does not keep (OpenSlide) leaves its cache unsampled or its hits unknown.
void ViewerWindow::sample_caches ( const CacheUsage &usage )
{
	if (!usage.stats || !slide_report_.is_open())
		return;
	const auto &stats = *usage.stats;
	const auto sample = [this] ( std::size_t index, uint64_t used, uint64_t cap, uint64_t hits, uint64_t misses ) {
		if (used == PYRA_STAT_UNAVAILABLE)
			return;
		const auto known = hits != PYRA_STAT_UNAVAILABLE && misses != PYRA_STAT_UNAVAILABLE;
		slide_report_.cache( index, { used, cap, known ? hits : 0, known ? misses : 0, known } );
	};
	sample( 0, stats.compressed_cache_used_bytes, usage.options.compressed_cache_bytes,
		stats.compressed_cache_hits, stats.compressed_cache_misses );
	sample( 1, stats.decoded_cache_used_bytes, usage.options.decoded_cache_bytes,
		stats.decoded_cache_hits, stats.decoded_cache_misses );
}


// The open slide's report goes to the log and the Inspector; with the setting
// on it is also shown, modal when the viewer exits (`wait`).
void ViewerWindow::finish_report ( double t_ms, bool wait )
{
	const auto text = QString::fromStdString( slide_report_.text( t_ms ) );
	slide_report_.close();
	last_slide_report_ = text;
	qInfo().noquote() << text;
	report_->appendPlainText( text );
	if (!slide_report_enabled_)
		return;
	auto *dialog = new QDialog( this );
	dialog->setAttribute( Qt::WA_DeleteOnClose );
	dialog->setObjectName( QStringLiteral( "slideReport" ) );
	dialog->setWindowTitle( tr( "Slide report" ) );
	auto *layout = new QVBoxLayout( dialog );
	auto *body = new QPlainTextEdit( text, dialog );
	body->setReadOnly( true );
	body->setLineWrapMode( QPlainTextEdit::NoWrap );
	body->setFont( QFontDatabase::systemFont( QFontDatabase::FixedFont ) );
	const auto metrics = QFontMetrics( body->font() );
	const auto lines = text.split( QLatin1Char( '\n' ) );
	auto widest = 0;
	for (const auto &line : lines)
		widest = std::max( widest, metrics.horizontalAdvance( line ) );
	body->setMinimumSize( widest + 4 * metrics.averageCharWidth(), int( lines.size() + 2 ) * metrics.lineSpacing() );
	auto *buttons = new QDialogButtonBox( QDialogButtonBox::Close, dialog );
	auto *copy = buttons->addButton( tr( "Copy" ), QDialogButtonBox::ActionRole );
	connect( copy, &QPushButton::clicked, dialog, [text] { QGuiApplication::clipboard()->setText( text ); } );
	connect( buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject );
	layout->addWidget( body );
	layout->addWidget( buttons );
	if (wait)
		dialog->exec();
	else
		dialog->show();
}


// Settings, as in the web viewer: a new size or type reopens the open slide
// with every cache empty, keeping the view; otherwise the checked caches are
// reset in place. Without a slide they apply to the next open.
void ViewerWindow::settings_dialog ()
{
	const auto slide_open = !plane_info_.empty() && !opening_ && !last_loaded_image_.isEmpty();
	const auto plane_index = view_;
	const auto icc_available = slide_open && plane_index >= 0 && size_t( plane_index ) < plane_info_.size() &&
		plane_info_[plane_index].icc_available;
	auto dialog = SettingsDialog( reader_options_, slide_report_enabled_, slide_open, zoom_step(), this,
		apply_icc_, icc_available );
	if (dialog.exec() != QDialog::Accepted)
		return;
	const auto choice = dialog.choice();
	const auto next_icc = choice.apply_icc.value_or( apply_icc_ );
	const auto icc_changed = apply_icc_ != next_icc;
	set_apply_icc( next_icc );
	slide_report_enabled_ = choice.slide_report;
	set_zoom_step( choice.zoom_step );
	const auto &next = choice.options;
	const auto cache_choice = [] ( const pyra_context_options &options ) {
		constexpr auto kMiB = 1024.0 * 1024.0;
		return pyra::pvue::CacheChoice { double( options.compressed_cache_bytes ) / kMiB,
			double( options.decoded_cache_bytes ) / kMiB, int( options.cache_topology ) };
	};
	const auto apply = pyra::pvue::settings_apply( cache_choice( reader_options_ ), cache_choice( next ),
		choice.resets & PYRA_CACHE_COMPRESSED, choice.resets & PYRA_CACHE_DECODED, slide_open );
	const auto resized = cache_choice( reader_options_ ) != cache_choice( next );
	reader_options_.compressed_cache_bytes = next.compressed_cache_bytes;
	reader_options_.decoded_cache_bytes = next.decoded_cache_bytes;
	reader_options_.cache_topology = next.cache_topology;
	if (apply.reopen)
		open( last_loaded_image_, reader_options_, {}, true );
	if (resized)
		return;
	if (icc_changed && slide_open)
		select_plane( view_, true );
	clear_caches( ( apply.reset_compressed ? uint32_t( PYRA_CACHE_COMPRESSED ) : 0u ) |
		( apply.reset_decoded ? uint32_t( PYRA_CACHE_DECODED ) : 0u ) );
}


// The checked caches emptied on the worker; the report carries the hits so far.
void ViewerWindow::clear_caches ( uint32_t caches )
{
	if (!caches || opening_ || closing_)
		return;
	const auto generation = generation_;
	QMetaObject::invokeMethod( worker_, [this, caches, generation] {
		const auto before = evaluator_->cache_usage();
		const auto cleared = evaluator_->clear_cache( caches );
		const auto after = evaluator_->cache_usage();
		QMetaObject::invokeMethod( this, [this, caches, generation, before, after, cleared] {
			if (generation != generation_)
				return;
			if (!cleared) {
				report_message( tr( "Caches not reset." ) );
				return;
			}
			sample_caches( before );
			if (caches & PYRA_CACHE_COMPRESSED)
				slide_report_.cache_reset( 0 );
			if (caches & PYRA_CACHE_DECODED)
				slide_report_.cache_reset( 1 );
			cache_usage_->set_usage( after );
			sample_caches( after );
			report_message( tr( "Caches reset; their hit counts restart." ) );
		} );
	} );
}


void ViewerWindow::closeEvent ( QCloseEvent *event )
{
	if (slide_report_.is_open())
		finish_report( now_ms(), true );
	QMainWindow::closeEvent( event );
}


void ViewerWindow::schedule_render ()
{
	if (closing_ || opening_ || replaying_ || stopping_)
		return;
	const auto current = current_view();
	if (!current)
		return;
	const auto view = *current;
	latest_view_ = view;
	if (( displayed_request_ && !view_request_needs_refresh( *displayed_request_, view ) ) ||
		( active_request_ && !view_request_needs_refresh( *active_request_, view ) )) {
		pending_.reset();
		if (smoke_step_ >= 0)
			QTimer::singleShot( 0, this, &ViewerWindow::smoke_frame );
		return;
	}
	pending_ = prepare_view_request( view, halo_->value(), halo_failure_ );
	dispatch_render();
}


void ViewerWindow::dispatch_render ()
{
	if (closing_ || rendering_ || !pending_ || opening_ || replaying_ || stopping_)
		return;
	const auto request = *pending_;
	pending_.reset();
	rendering_ = true;
	active_request_ = request;
	update_controls();
	const auto generation = generation_;
	statusBar()->showMessage( tr( "Rendering…%1" ).arg( recording_ ? tr( " recording" ) : QString{} ) );
	QMetaObject::invokeMethod( worker_, [this, request, generation, contrast = view_contrast()] {
		auto frame = evaluator_->render( request, true, contrast );
		const auto count = evaluator_->recorded().size();
		const auto usage = evaluator_->cache_usage();
		QMetaObject::invokeMethod( this, [this, frame = std::move( frame ), count, generation, usage] {
			rendering_ = false;
			active_request_.reset();
			if (generation == generation_ && !opening_ && !replaying_) {
				cache_usage_->set_usage( usage );
				sample_caches( usage );
				recorded_count_ = count;
				if (frame.incomplete && latest_view_ && view_request_halo_retry( frame.request, *latest_view_ )) {
// Prefetch must not make a renderable visible view fail its working-set budget.
// Retry the exact latest view once and retain that choice at this resolution
// and halo (pyra::pvue::HaloFailure).
					halo_failure_ = pyra::pvue::HaloFailure{ latest_view_->mpp, halo_->value() };
					pending_ = *latest_view_;
					update_controls();
					dispatch_render();
					return;
				}
				const auto keep_displayed = displayed_request_ && latest_view_ &&
					view_request_is_covered( *displayed_request_, *latest_view_ ) &&
					!view_request_is_covered( frame.request, *latest_view_ );
				if (!frame.image.isNull() && !keep_displayed) {
					viewport_->set_frame( frame.image, frame.request.xywh );
					shown_request_ = frame.request;
					shown_contrast_ = frame.contrast;
					if (!frame.incomplete && frame.error.isEmpty()) {
						displayed_request_ = frame.request;
						report_frame_pending_ = true;
					}
				}
				statusBar()->showMessage( tr( "%1 ms | %2 × %3 px | %4 µm/px | recorded: %5%6%7" )
					.arg( frame.render_ms, 0, 'f', 3 ).arg( frame.output.width() )
					.arg( frame.output.height() ).arg( frame.request.mpp )
					.arg( qulonglong( count ) ).arg( recording_ ? tr( " — RECORDING" ) : QString{} )
					.arg( frame.incomplete ? tr( " — INCOMPLETE" ) : QString{} ) );
				if (!frame.error.isEmpty()) {
					qWarning().noquote() << "Render failed:" << frame.error;
					report_->appendPlainText( frame.error );
					statusBar()->showMessage( frame.error );
					displayed_request_.reset();
					shown_request_.reset();
				}
				if (frame.incomplete)
					displayed_request_.reset();
				recolour_view();
				read_pixel();
				if (label_wanted_)
					load_label();
				if (smoke_step_ >= 0) {
					if (!frame.error.isEmpty() || frame.incomplete)
						smoke_finish( 1 );
					else
						smoke_frame();
				}
			}
			update_controls();
			dispatch_render();
		} );
	} );
}


void ViewerWindow::record ()
{
	recording_ = true;
	displayed_request_.reset();
	active_request_.reset();
	recorded_count_ = 0;
	recording_fits_ = true;
	QMetaObject::invokeMethod( worker_, [engine = evaluator_] { engine->record(); } );
	report_->setPlainText( tr( "Recording actual render calls.\nNavigate, then press Stop.\n"
		"Every call retains metric xywh, mpp, channel and Z; dimensions follow from mpp." ) );
	update_controls();
	schedule_render();
}


void ViewerWindow::stop ()
{
	if (replaying_) {
		evaluator_->cancel_replay();
		statusBar()->showMessage( tr( "Stopping after the current render…" ) );
		return;
	}
	if (!recording_)
		return;
	recording_ = false;
	stopping_ = true;
	pending_.reset();
	debounce_.stop();
	update_controls();
	QMetaObject::invokeMethod( worker_, [this] {
		const auto count = evaluator_->stop();
		QMetaObject::invokeMethod( this, [this, count] {
			recorded_count_ = count;
			stopping_ = false;
				report_->setPlainText( tr( "Stopped: %1 render requests recorded in memory.\n"
				"Replay repeats them in order with their original sizes and planes.\n"
				"Existing caches are retained; this is not a cold-cache benchmark." )
				.arg( qulonglong( count ) ) );
			update_controls();
			if (smoke_step_ == 7)
				replay_->trigger();
		} );
	} );
}


void ViewerWindow::replay ()
{
	replaying_ = true;
	pending_.reset();
	debounce_.stop();
	evaluator_->prepare_replay();
	update_controls();
	statusBar()->showMessage( tr( "Replaying %1 requests… Stop cancels after the current render." )
		.arg( qulonglong( recorded_count_ ) ) );
	QMetaObject::invokeMethod( worker_, [this] {
		auto report = evaluator_->replay();
		const auto usage = evaluator_->cache_usage();
		QMetaObject::invokeMethod( this, [this, report = std::move( report ), usage] {
			replaying_ = false;
			cache_usage_->set_usage( usage );
			show_replay_report( report.text() );
			statusBar()->showMessage( tr( "Replay finished: %1 calls, %2 ms total Pyra render time." )
				.arg( qulonglong( report.timing.count ) ).arg( report.timing.total_ms, 0, 'f', 3 ) );
			update_controls();
			if (smoke_step_ >= 0) {
				std::cout << report.text().toStdString() << std::endl;
				const auto ok = report.error.isEmpty() && report.recorded >= 4 &&
					report.timing.count == report.recorded && report.failed == 0 &&
					report.incomplete == 0 && !report.cancelled;
				QTimer::singleShot( 150, this, [this, ok] { smoke_finish( ok ? 0 : 1 ); } );
			}
		} );
	} );
}


void ViewerWindow::show_replay_report ( const QString &text )
{
	qInfo().noquote() << text;
	report_->appendPlainText( QStringLiteral( "\n" ) + text );
	inspector_->show();
	inspector_->raise();
// The report is the splitter's last pane: it takes half of a height too small for
// it, and the others share the rest as they did.
	auto sizes = inspector_splitter_->sizes();
	const auto minimum_report_height = fontMetrics().lineSpacing() * 12;
	if (sizes.back() < minimum_report_height) {
		const auto height = inspector_splitter_->height();
		const auto others = std::max( 1, std::accumulate( sizes.begin(), sizes.end() - 1, 0 ) );
		for (auto &size : sizes)
			size = size * ( height / 2 ) / others;
		sizes.back() = height / 2;
		inspector_splitter_->setSizes( sizes );
	}
	auto cursor = report_->textCursor();
	cursor.setPosition( std::max( 0, int( report_->toPlainText().lastIndexOf( QStringLiteral( "Total:" ) ) ) ) );
	report_->setTextCursor( cursor );
	report_->centerCursor();
}


void ViewerWindow::smoke_test ( const QString &output_directory )
{
	smoke_output_ = output_directory;
	smoke_step_ = 0;
	try {
		open( write_test_wsi( output_directory ) );
	} catch (const std::exception &error) {
		std::cerr << error.what() << '\n';
		smoke_finish( 1 );
	}
	QTimer::singleShot( 30000, this, [this] {
		if (smoke_step_ >= 0) {
			std::cerr << "GUI smoke test timed out\n";
			smoke_finish( 1 );
		}
	} );
}


void ViewerWindow::smoke_frame ()
{
	switch (smoke_step_) {
	case 0:
		if (!minimap_->has_overview()) { smoke_finish( 1 ); return; }
		smoke_step_ = 1;
		record_->trigger();
		break;
	case 1:
		smoke_step_ = 2;
		if (!smoke_minimap( false )) smoke_finish( 1 );
		break;
	case 2:
		smoke_step_ = 3;
		viewport_->zoom( 0.5, viewport_->rect().center() );
		break;
	case 3:
		smoke_step_ = 4;
		if (!smoke_minimap( true )) smoke_finish( 1 );
		break;
	case 4:
		smoke_step_ = 5;
		z_slider_->setValue( 1 );
		break;
	case 5:
		if (!minimap_->has_overview()) { smoke_finish( 1 ); return; }
		smoke_step_ = 6;
		viewport_->zoom( 0.5, viewport_->rect().center() );
		break;
	case 6:
		smoke_step_ = 7;
		stop_->trigger();
		break;
	default: break;
	}
}


bool ViewerWindow::smoke_minimap ( bool drag )
{
	const auto transform = minimap_->mapping();
	const auto mpp = viewport_->mpp();
	const auto first = transform.image.center();
	const auto final = drag ? transform.image.topLeft() +
		QPointF( transform.image.width() * 0.723, transform.image.height() * 0.637 ) : first;
	const auto send = [this] ( QEvent::Type type, QPointF position, Qt::MouseButton button,
		Qt::MouseButtons buttons ) {
		auto event = QMouseEvent( type, position, position, button, buttons, Qt::NoModifier );
		QApplication::sendEvent( minimap_, &event );
	};
	send( QEvent::MouseButtonPress, first, Qt::LeftButton, Qt::LeftButton );
	if (drag)
		send( QEvent::MouseMove, transform.image.bottomRight() + QPointF( 20, 20 ),
			Qt::NoButton, Qt::LeftButton );
	send( QEvent::MouseButtonRelease, final, Qt::LeftButton, Qt::NoButton );
	const auto delta = viewport_->view_rect().center() - viewport_->clamped_center( transform.metric_at( final ) );
	return std::abs( delta.x() ) < 1e-9 && std::abs( delta.y() ) < 1e-9 &&
		viewport_->mpp() == mpp;
}


void ViewerWindow::smoke_finish ( int code )
{
	if (smoke_step_ < 0)
		return;
	if (!grab().save( smoke_output_ + QStringLiteral( "/gui-smoke.png" ) ))
		code = 1;
	smoke_step_ = -1;
	std::cout << "GUI smoke: " << ( code == 0 ? "PASS" : "FAIL" ) << std::endl;
	QApplication::exit( code );
}

} // namespace pyra::test
