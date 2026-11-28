// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "cache_usage_widget.h"
#include "generate_wsi_dialog.h"
#include "minimap.h"
#include "open_wsi_dialog.h"
#include "settings_dialog.h"
#include "test_fixture.h"
#include "viewer_settings.h"
#include "viewer_window.h"
#include "viewport.h"

#include <QAction>
#include <QApplication>
#include <QColor>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QLabel>
#include <QLocale>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QRegularExpression>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QTextCursor>

#include <cmath>
#include <exception>
#include <iostream>
#include <stdexcept>

namespace {

constexpr auto kWaitLimitMs = 10000;
constexpr auto kPanEvents = 20;
constexpr auto kPanIntervalMs = 10;

void require ( bool condition, const char *message )
{
	if (!condition)
		throw std::runtime_error( message );
}


void pump ( int milliseconds )
{
	auto timer = QElapsedTimer{};
	timer.start();
	while (timer.elapsed() < milliseconds) {
		QCoreApplication::processEvents( QEventLoop::AllEvents, 5 );
		QThread::msleep( 1 );
	}
}


template <typename F>
void wait_for ( F &&ready, const char *message )
{
	auto timer = QElapsedTimer{};
	timer.start();
	while (!ready() && timer.elapsed() < kWaitLimitMs)
		pump( 5 );
	require( ready(), message );
}


struct Controls {
	QAction *record_ = nullptr;
	QAction *stop_ = nullptr;
	QAction *native_ = nullptr;
	QAction *replay_ = nullptr;
	QPlainTextEdit *report_ = nullptr;
	QProgressBar *tbf_ = nullptr;
	QProgressBar *pbf_ = nullptr;
};


Controls controls ( pyra::test::ViewerWindow &window )
{
	auto result = Controls{};
	for (auto *action : window.findChildren<QAction *>()) {
		if (action->text() == QStringLiteral( "Record" )) result.record_ = action;
		if (action->text() == QStringLiteral( "Stop" )) result.stop_ = action;
		if (action->text() == QStringLiteral( "1:1" )) result.native_ = action;
		if (action->text() == QStringLiteral( "Replay" )) result.replay_ = action;
	}
	for (auto *edit : window.findChildren<QPlainTextEdit *>())
		if (edit->accessibleName() == QStringLiteral( "Performance report" )) result.report_ = edit;
	result.tbf_ = window.findChild<QProgressBar *>( QStringLiteral( "tbfCacheAllocation" ) );
	result.pbf_ = window.findChild<QProgressBar *>( QStringLiteral( "pbfCacheAllocation" ) );
	require( result.tbf_ && result.pbf_, "Cache allocation bars are missing" );
	require( result.record_ && result.stop_ && result.native_ && result.replay_ && result.report_, "Viewer controls are missing" );
	return result;
}


void test_cache_usage_known_allocations_and_colors ( const QDir &directory )
{
	auto widget = pyra::test::CacheUsageWidget{};
	auto usage = pyra::test::CacheUsage{};
	usage.image_open = true;
	usage.options.compressed_cache_bytes = 100 * pyra::test::kBytesPerMiB;
	usage.options.decoded_cache_bytes = 200 * pyra::test::kBytesPerMiB;
	usage.stats = pyra_context_stats{ sizeof( pyra_context_stats ) };
	usage.stats->compressed_cache_used_bytes = 25 * pyra::test::kBytesPerMiB;
	usage.stats->compressed_cache_tiles = 25;
	usage.occupancy = pyra_cache_usage{ sizeof( pyra_cache_usage ) };
	usage.occupancy->topology = PYRA_CACHE_ARENA;
	usage.occupancy->compressed_used_slots = 25;
	usage.occupancy->compressed_allocated_slots = 100;
	usage.occupancy->decoded_used_slots = 100;
	usage.occupancy->decoded_allocated_slots = 200;
	widget.set_usage( usage );
	const auto *tbf = widget.findChild<QProgressBar *>( QStringLiteral( "tbfCacheAllocation" ) );
	const auto *pbf = widget.findChild<QProgressBar *>( QStringLiteral( "pbfCacheAllocation" ) );
	require( tbf && pbf && tbf->value() * 4 == tbf->maximum() && pbf->value() * 2 == pbf->maximum(),
		"TBF bytes/budget or PBF occupied/allocated slots were not the bar fractions" );
	require( tbf->accessibleDescription().contains( QStringLiteral( "25 tiles in" ) ) &&
		tbf->accessibleDescription().contains( QStringLiteral( "all levels" ) ) &&
		pbf->accessibleDescription().contains( QStringLiteral( "100 / 200 slots used" ) ) &&
		pbf->accessibleDescription().contains( QStringLiteral( "Arena" ) ),
		"Cache bars omitted tiles, slot counts or scope" );
	widget.resize( 440, widget.sizeHint().height() );
	widget.show();
	pump( 10 );
	const auto image = widget.grab().toImage();
	auto blue = 0;
	auto green = 0;
	for (auto y = 0; y < image.height(); ++y)
		for (auto x = 0; x < image.width(); ++x) {
			const auto pixel = image.pixelColor( x, y );
			blue += pixel == QColor( "#1976d2" );
			green += pixel == QColor( "#2e7d32" );
		}
	require( blue > 0 && green > 0, "TBF blue and PBF green were not painted" );
	require( image.save( directory.filePath( QStringLiteral( "images/cache_usage.png" ) ) ),
		"Cannot save cache usage widget screenshot" );
// The TBF bar follows the bytes held against the budget; the PBF bar does not
// change with byte budgets, only with occupied slots.
	usage.options.compressed_cache_bytes = uint64_t{ 8 } * 1024 * pyra::test::kBytesPerMiB;
	usage.stats->compressed_cache_used_bytes = uint64_t{ 6 } * 1024 * pyra::test::kBytesPerMiB;
	usage.options.decoded_cache_bytes = uint64_t{ 8 } * 1024 * pyra::test::kBytesPerMiB;
	widget.set_usage( usage );
	require( tbf->value() * 4 == 3 * tbf->maximum() && pbf->value() * 2 == pbf->maximum(),
		"TBF did not follow its bytes, or PBF occupancy changed with the byte budget" );
	usage.stats->compressed_cache_used_bytes = usage.options.compressed_cache_bytes;
	usage.occupancy->decoded_used_slots = usage.occupancy->decoded_allocated_slots;
	widget.set_usage( usage );
	pump( 10 );
	for (const auto *bar : { tbf, pbf })
		require( bar->value() == bar->maximum() && bar->geometry().left() > 0 &&
			bar->geometry().right() < widget.width() - 1,
			"Full cache bar has no visible inset from the window edge" );
	require( widget.grab().save( directory.filePath( QStringLiteral( "images/cache_usage_full.png" ) ) ),
		"Cannot save full-cache bar screenshot" );
}


void test_cache_usage_empty_disabled_and_unavailable ()
{
	auto widget = pyra::test::CacheUsageWidget{};
	const auto *tbf = widget.findChild<QProgressBar *>( QStringLiteral( "tbfCacheAllocation" ) );
	const auto *pbf = widget.findChild<QProgressBar *>( QStringLiteral( "pbfCacheAllocation" ) );
	require( tbf && pbf && tbf->accessibleDescription().contains( QStringLiteral( "no image" ) ),
		"Empty viewer displayed stale allocation" );
	auto usage = pyra::test::CacheUsage{};
	usage.image_open = true;
	usage.options.decoded_cache_bytes = 0;
	widget.set_usage( usage );
	require( pbf->value() == 0 && pbf->accessibleDescription().contains( QStringLiteral( "disabled" ) ) &&
		tbf->accessibleDescription().contains( QStringLiteral( "unavailable" ) ),
		"Disabled PBF or missing statistics were shown as measured allocation" );
	usage.options.backend = PYRA_BACKEND_OPENSLIDE;
	usage.options.decoded_cache_bytes = 200 * pyra::test::kBytesPerMiB;
	usage.stats = pyra_context_stats{ sizeof( pyra_context_stats ) };
	usage.stats->decoded_cache_bytes = PYRA_STAT_UNAVAILABLE;
	widget.set_usage( usage );
	require( tbf->value() == 0 && pbf->value() == 0 &&
		tbf->accessibleDescription().contains( QStringLiteral( "unavailable (OpenSlide)" ) ) &&
		pbf->accessibleDescription().contains( QStringLiteral( "200 MiB capacity (OpenSlide)" ) ) &&
		pbf->accessibleDescription().contains( QStringLiteral( "occupancy unavailable" ) ),
		"OpenSlide unknown allocation was displayed as an empty measured cache" );
	usage.options.backend = PYRA_BACKEND_NATIVE;
	usage.occupancy = pyra_cache_usage{ sizeof( pyra_cache_usage ) };
	usage.occupancy->topology = PYRA_CACHE_ARENA;
	usage.occupancy->compressed_used_slots = usage.occupancy->compressed_allocated_slots = 100;
	usage.stats->compressed_cache_used_bytes = usage.options.compressed_cache_bytes;
	widget.set_usage( usage );
	require( tbf->value() == tbf->maximum() && pbf->value() == 0 &&
		!pbf->accessibleDescription().contains( QStringLiteral( "unavailable" ) ),
		"Switching back to native did not clear unavailable state" );
	usage.occupancy->topology = PYRA_CACHE_PER_LEVEL;
	usage.occupancy->level_index = -1;
	widget.set_usage( usage );
	require( pbf->accessibleDescription().contains( QStringLiteral( "awaiting first render" ) ) &&
		tbf->value() == tbf->maximum(),
		"Level mode invented a selected pool before any render, or hid the slide's TBF bytes" );
	usage.occupancy->level_index = 7;
	usage.occupancy->synthetic_level = 1;
	widget.set_usage( usage );
	require( pbf->value() == 0 && pbf->accessibleDescription().contains( QStringLiteral( "Level 7" ) ) &&
		pbf->accessibleDescription().contains( QStringLiteral( "synthetic level" ) ),
		"Synthetic level was shown as an allocated tile cache" );
	usage.occupancy->synthetic_level = 0;
	usage.occupancy->decoded_used_slots = 3;
	usage.occupancy->decoded_allocated_slots = 12;
	widget.set_usage( usage );
	require( pbf->value() * 4 == pbf->maximum() &&
		pbf->accessibleDescription().contains( QStringLiteral( "Level 7" ) ) &&
		tbf->accessibleDescription().contains( QStringLiteral( "all levels" ) ),
		"Selected-level occupancy or the slide-wide TBF scope is incorrect" );
	usage.occupancy->decoded_used_slots = usage.occupancy->decoded_allocated_slots = 0;
	widget.set_usage( usage );
	require( pbf->accessibleDescription().contains( QStringLiteral( "not allocated" ) ),
		"Unallocated PBF pool state is incorrect" );
}


// Settings holds the cache sizes and type (the web viewer's server column);
// OpenSlide keeps its own cache, so only its PBF applies; resets need a slide.
void test_settings_dialog_cache_selection ()
{
	auto options = pyra::test::reader_options();
	options.cache_topology = PYRA_CACHE_PER_LEVEL;
	auto dialog = pyra::test::SettingsDialog( options, false, true );
	auto *type = dialog.findChild<QComboBox *>( QStringLiteral( "settingsCacheType" ) );
	auto *tbf = dialog.findChild<QSpinBox *>( QStringLiteral( "settingsTbf" ) );
	auto *pbf = dialog.findChild<QSpinBox *>( QStringLiteral( "settingsPbf" ) );
	auto *reset_tbf = dialog.findChild<QCheckBox *>( QStringLiteral( "settingsResetTbf" ) );
	auto *reset_pbf = dialog.findChild<QCheckBox *>( QStringLiteral( "settingsResetPbf" ) );
	require( type && tbf && pbf && reset_tbf && reset_pbf && type->count() == 2 &&
		dialog.choice().options.cache_topology == PYRA_CACHE_PER_LEVEL, "Settings did not restore Per level" );
	type->setCurrentIndex( type->findData( uint32_t( PYRA_CACHE_ARENA ) ) );
	tbf->setValue( 64 );
	pbf->setValue( 0 );
	reset_pbf->setChecked( true );
	const auto choice = dialog.choice();
	require( choice.options.cache_topology == PYRA_CACHE_ARENA &&
		choice.options.compressed_cache_bytes == 64 * pyra::test::kBytesPerMiB &&
		choice.options.decoded_cache_bytes == 0 && choice.resets == PYRA_CACHE_DECODED,
		"Settings did not return the chosen sizes, type and reset" );
	auto closed = pyra::test::SettingsDialog( options, false, false );
	closed.findChild<QCheckBox *>( QStringLiteral( "settingsResetTbf" ) )->setChecked( true );
	require( closed.choice().resets == 0, "Settings reset a cache with no slide open" );
	options.backend = PYRA_BACKEND_OPENSLIDE;
	auto openslide = pyra::test::SettingsDialog( options, false, true );
	require( !openslide.findChild<QSpinBox *>( QStringLiteral( "settingsTbf" ) )->isEnabled() &&
		!openslide.findChild<QComboBox *>( QStringLiteral( "settingsCacheType" ) )->isEnabled() &&
		!openslide.findChild<QCheckBox *>( QStringLiteral( "settingsResetTbf" ) )->isEnabled() &&
		openslide.findChild<QSpinBox *>( QStringLiteral( "settingsPbf" ) )->isEnabled(),
		"Settings offered OpenSlide the native TBF, type or reset" );
}


// Applies the Settings dialog the window opens, with `set` filling its fields.
template <typename F>
void apply_settings ( pyra::test::ViewerWindow &window, F &&set )
{
	QTimer::singleShot( 0, [set] {
		auto *dialog = dynamic_cast<pyra::test::SettingsDialog *>( QApplication::activeModalWidget() );
		if (!dialog)
			return;
		set( *dialog );
		dialog->accept();
	} );
	window.findChild<QAction *>( QStringLiteral( "settings" ) )->trigger();
}


// A new PBF size reopens the slide with its plane and view; a reset empties the
// cache in place and the report keeps the hits counted before it.
void test_viewer_settings_reopen_and_reset ( const QDir &directory )
{
	auto temporary = QTemporaryDir( directory.filePath( QStringLiteral( "settings-XXXXXX" ) ) );
	require( temporary.isValid(), "Cannot create the Settings fixture directory" );
	const auto path = pyra::test::write_test_wsi( temporary.path() );
	auto timer = QElapsedTimer{};
	timer.start();
	auto window = pyra::test::ViewerWindow{};
	window.resize( 1280, 900 );
	window.show();
	const auto ui = controls( window );
	auto *viewport = window.findChild<pyra::test::Viewport *>();
	auto *planes = window.findChild<QComboBox *>();
	require( viewport && planes, "Viewer controls are missing" );
	window.open( path );
	wait_for( [&] { return ui.native_->isEnabled() &&
		window.statusBar()->currentMessage().contains( QStringLiteral( " ms |" ) ); }, "Settings fixture did not render" );
	pump( 100 );
	viewport->zoom( 0.5, viewport->rect().center() );
	viewport->pan( { 7, 5 } );
	planes->setCurrentIndex( 1 );
	pump( 300 );
	const auto view = viewport->view_rect();
	const auto mpp = viewport->mpp();
	apply_settings( window, [] ( pyra::test::SettingsDialog &dialog ) {
		dialog.findChild<QSpinBox *>( QStringLiteral( "settingsPbf" ) )->setValue( 48 );
	} );
	wait_for( [&] { return ui.report_->toPlainText().contains( QStringLiteral( "PBF cache: 48 MiB" ) ) &&
		window.statusBar()->currentMessage().contains( QStringLiteral( " ms |" ) ); }, "A new PBF size did not reopen the slide" );
	require( window.reader_options().decoded_cache_bytes == 48 * pyra::test::kBytesPerMiB &&
		planes->currentIndex() == 1 && viewport->mpp() == mpp && viewport->view_rect() == view,
		"Reopening for a new PBF size lost the plane or the view" );
	pump( 200 );
	apply_settings( window, [] ( pyra::test::SettingsDialog &dialog ) {
		dialog.findChild<QCheckBox *>( QStringLiteral( "settingsResetPbf" ) )->setChecked( true );
	} );
	wait_for( [&] { return window.statusBar()->currentMessage().contains( QStringLiteral( "Caches reset" ) ); },
		"Reset PBF did not run" );
	require( ui.pbf_->value() == 0, "Reset PBF left decoded tiles in the cache" );
	std::cout << "test_viewer_settings_reopen_and_reset: PASS (" << timer.nsecsElapsed() / 1000 << " us)\n";
}


// Tile 0 is an untiled TIFF: one plane, LZW or JPEG, a .tif; stepping between
// 0 and the minimum tile skips the edges in between.
void test_generate_dialog_untiled ()
{
	auto dialog = pyra::test::GenerateWsiDialog( QStringLiteral( "out" ) );
	auto *codec = dialog.findChild<QComboBox *>( QStringLiteral( "synthCodec" ) );
	auto *lossless = dialog.findChild<QCheckBox *>( QStringLiteral( "synthLossless" ) );
	auto *quality = dialog.findChild<QSpinBox *>( QStringLiteral( "synthQuality" ) );
	auto *tile = dialog.findChild<QSpinBox *>( QStringLiteral( "synthTile" ) );
	auto *z = dialog.findChild<QSpinBox *>( QStringLiteral( "synthZ" ) );
	auto *width = dialog.findChild<QSpinBox *>( QStringLiteral( "synthWidth" ) );
	require( codec && lossless && quality && tile && z && width, "Generate dialog controls are missing" );
	require( codec->findData( uint32_t( PYRA_CODEC_LZW ) ) < 0, "LZW was offered for a tiled slide" );
	tile->setValue( int( PYRA_SYNTHETIC_TILE_MIN ) );
	tile->stepBy( -1 );
	require( tile->value() == 0 && dialog.untiled(), "Stepping below the minimum tile did not reach untiled" );
	require( z->value() == 1 && !z->isEnabled() && width->maximum() == int( PYRA_SYNTHETIC_UNTILED_EDGE_MAX ) &&
		dialog.path().endsWith( QStringLiteral( "synthetic_cells.tif" ) ), "Untiled layout not applied" );
	for (auto i = 0; i < codec->count(); ++i) {
		require( pyra_synthetic_can_encode( codec->itemData( i ).toUInt(), 0 ),
			"Generate dialog listed a codec unavailable untiled" );
	}
	const auto lzw = codec->findData( uint32_t( PYRA_CODEC_LZW ) );
	require( lzw >= 0 && codec->findData( uint32_t( PYRA_CODEC_JPEG ) ) >= 0, "Untiled codecs are not LZW and JPEG" );
	codec->setCurrentIndex( lzw );
	require( lossless->isChecked() && !lossless->isEnabled() && !quality->isEnabled(),
		"LZW left a quality choice open" );
	const auto options = dialog.options();
	require( options.tile_edge == 0 && options.z_levels == 1 && options.codec == PYRA_CODEC_LZW,
		"Untiled choices did not reach the options" );
	tile->stepBy( 1 );
	require( tile->value() == int( PYRA_SYNTHETIC_TILE_MIN ) && z->isEnabled() &&
		dialog.path().endsWith( QStringLiteral( "synthetic_cells.ptf" ) ) &&
		codec->findData( uint32_t( PYRA_CODEC_LZW ) ) < 0 &&
		codec->currentData().toUInt() == PYRA_CODEC_JPEG, "Returning to tiles did not restore the PTF layout" );
}


void test_generate_dialog_options_and_lossless ()
{
	auto dialog = pyra::test::GenerateWsiDialog( QStringLiteral( "out" ) );
	auto *codec = dialog.findChild<QComboBox *>( QStringLiteral( "synthCodec" ) );
	auto *lossless = dialog.findChild<QCheckBox *>( QStringLiteral( "synthLossless" ) );
	auto *quality = dialog.findChild<QSpinBox *>( QStringLiteral( "synthQuality" ) );
	auto *tile = dialog.findChild<QSpinBox *>( QStringLiteral( "synthTile" ) );
	auto *z = dialog.findChild<QSpinBox *>( QStringLiteral( "synthZ" ) );
	require( codec && lossless && quality && tile && z, "Generate dialog controls are missing" );
	auto defaults = pyra_synthetic_options{};
	pyra_synthetic_options_init( &defaults );
	auto options = dialog.options();
	require( options.width == defaults.width && options.tile_edge == defaults.tile_edge &&
		options.z_levels == defaults.z_levels && options.mpp == defaults.mpp &&
		options.codec == PYRA_CODEC_JPEG && options.quality == defaults.quality &&
		dialog.path().endsWith( QStringLiteral( "synthetic_cells.ptf" ) ),
		"Generate dialog does not start from the library defaults" );
	require( !lossless->isEnabled(), "JPEG offered lossless compression" );
	require( tile->singleStep() == int( PYRA_SYNTHETIC_TILE_STEP ) && tile->minimum() == 0 &&
		tile->maximum() == int( PYRA_SYNTHETIC_TILE_MAX ) && z->maximum() == int( PYRA_SYNTHETIC_Z_MAX ),
		"Generate dialog limits differ from the library" );
	auto *nucleus = dialog.findChild<QDoubleSpinBox *>( QStringLiteral( "synthNucleus" ) );
	auto *spacing = dialog.findChild<QDoubleSpinBox *>( QStringLiteral( "synthSpacing" ) );
	auto *positive = dialog.findChild<QDoubleSpinBox *>( QStringLiteral( "synthPositive" ) );
	auto *z_step = dialog.findChild<QDoubleSpinBox *>( QStringLiteral( "synthZStep" ) );
	auto *focus = dialog.findChild<QDoubleSpinBox *>( QStringLiteral( "synthFocus" ) );
	auto *tumour = dialog.findChild<QDoubleSpinBox *>( QStringLiteral( "synthTumour" ) );
	auto *lymphocytes = dialog.findChild<QDoubleSpinBox *>( QStringLiteral( "synthLymphocytes" ) );
	require( nucleus && spacing && positive && z_step && focus && tumour && lymphocytes,
		"Generate dialog focus or tissue controls are missing" );
	require( nucleus->minimum() == PYRA_SYNTHETIC_NUCLEUS_MIN_UM && nucleus->maximum() == PYRA_SYNTHETIC_NUCLEUS_MAX_UM &&
		spacing->minimum() == PYRA_SYNTHETIC_SPACING_MIN_UM && spacing->maximum() == PYRA_SYNTHETIC_SPACING_MAX_UM &&
		z_step->minimum() == PYRA_SYNTHETIC_Z_STEP_MIN_UM && z_step->maximum() == PYRA_SYNTHETIC_Z_STEP_MAX_UM,
		"Generate dialog tissue limits differ from the library" );
	const auto near = [] ( double a, double b ) { return std::abs( a - b ) < 1e-3; };
	require( near( options.nucleus_diameter_um, defaults.nucleus_diameter_um ) &&
		near( options.nucleus_spacing_um, defaults.nucleus_spacing_um ) &&
		near( options.positive_fraction, defaults.positive_fraction ) &&
		near( options.z_step_um, defaults.z_step_um ) && near( options.focus_fraction, defaults.focus_fraction ) &&
		near( options.tumour_fraction, defaults.tumour_fraction ) &&
		near( options.lymphocyte_fraction, defaults.lymphocyte_fraction ),
		"Generate dialog focus or tissue defaults differ from the library" );
	positive->setValue( 75.0 );
	focus->setValue( 100.0 );
	require( near( dialog.options().positive_fraction, 0.75 ) && near( dialog.options().focus_fraction, 1.0 ),
		"Percent fields did not reach the options as fractions" );
	for (auto i = 0; i < codec->count(); ++i) {
		require( pyra_synthetic_can_encode( codec->itemData( i ).toUInt(), PYRA_SYNTHETIC_TILE_MIN ),
			"Generate dialog listed a codec unavailable for tiles" );
	}
	const auto lossless_codec = codec->findData( uint32_t( PYRA_CODEC_JPEGXL ) ) >= 0
		? codec->findData( uint32_t( PYRA_CODEC_JPEGXL ) ) : codec->findData( uint32_t( PYRA_CODEC_JPEG2000 ) );
	if (lossless_codec >= 0) {
		codec->setCurrentIndex( lossless_codec );
		lossless->setChecked( true );
		require( lossless->isEnabled() && !quality->isEnabled() &&
			dialog.options().quality == PYRA_QUALITY_LOSSLESS, "Lossless choice did not reach the options" );
		codec->setCurrentIndex( codec->findData( uint32_t( PYRA_CODEC_JPEG ) ) );
		require( dialog.options().quality == uint32_t( quality->value() ),
			"JPEG kept the lossless quality of the previous codec" );
	}
}


int record_pan ( pyra::test::ViewerWindow &window, const Controls &ui, double pixels )
{
	auto *viewport = window.findChild<pyra::test::Viewport *>();
	require( viewport != nullptr, "Viewport is missing" );
	ui.record_->trigger();
	wait_for( [&] { return window.statusBar()->currentMessage().contains( QStringLiteral( "recorded: 1" ) ); },
		"Initial recorded render did not finish" );
	for (auto event = 0; event < kPanEvents; ++event) {
		viewport->pan( { pixels, 0 } );
		pump( kPanIntervalMs );
	}
	ui.stop_->trigger();
	wait_for( [&] { return ui.report_->toPlainText().startsWith( QStringLiteral( "Stopped:" ) ); },
		"Stop did not finish" );
	const auto match = QRegularExpression( QStringLiteral( "Stopped: (\\d+)" ) ).match( ui.report_->toPlainText() );
	require( match.hasMatch(), "Recorded call count is missing" );
	return match.captured( 1 ).toInt();
}

void test_viewer_z_slider_selects_available_positions ( const QDir &directory )
{
	auto temporary = QTemporaryDir( directory.filePath( QStringLiteral( "z-slider-XXXXXX" ) ) );
	require( temporary.isValid(), "Cannot create Z navigation fixture directory" );
	const auto path = pyra::test::write_test_wsi( temporary.path() );
	auto timer = QElapsedTimer{};
	timer.start();
	auto window = pyra::test::ViewerWindow{};
	window.resize( 1280, 900 );
	window.show();
	const auto ui = controls( window );
	auto *slider = window.findChild<QSlider *>( QStringLiteral( "zSlider" ) );
	auto *label = window.findChild<QLabel *>( QStringLiteral( "zPosition" ) );
	auto *planes = window.findChild<QComboBox *>();
	auto *viewport = window.findChild<pyra::test::Viewport *>();
	auto *minimap = window.findChild<pyra::test::Minimap *>();
	require( slider && label && planes && viewport && minimap, "Z navigation controls are missing" );
	require( !slider->isVisible(), "Z slider is visible before opening an image" );
	window.open( path );
	wait_for( [&] { return ui.native_->isEnabled() && minimap->has_overview(); }, "Z fixture did not open" );
	require( slider->isVisible() && slider->maximum() == 1 && slider->value() == 0,
		"Z slider did not restrict steps to the two available focal positions" );
	const auto slider_origin = slider->mapTo( &window, QPoint{} );
	const auto minimap_corner = minimap->mapTo( &window, minimap->rect().topRight() );
	require( slider_origin.x() > minimap_corner.x(), "Z slider is not right of the minimap" );
	ui.native_->trigger();
	viewport->zoom( 0.5, viewport->rect().center() );
	viewport->pan( { 12, 8 } );
	pump( 100 );
	const auto bounds = viewport->view_rect();
	const auto mpp = viewport->mpp();
	const auto before = viewport->grab().toImage();
	ui.record_->trigger();
	wait_for( [&] { return window.statusBar()->currentMessage().contains( QStringLiteral( "recorded: 1" ) ); },
		"Z fixture recording did not start" );
	slider->setValue( 1 );
	wait_for( [&] { return minimap->has_overview() &&
		window.statusBar()->currentMessage().contains( QStringLiteral( "recorded: 2" ) ); },
		"Z slider selection did not render" );
	require( planes->currentIndex() == 1 && label->text() == QStringLiteral( "Z 2 µm" ),
		"Z step did not select the sparse position at 2 micrometres" );
	require( viewport->mpp() == mpp && viewport->view_rect() == bounds,
		"Z slider changed the view position or zoom" );
	require( viewport->grab().toImage() != before, "Z slider did not display the selected plane's pixels" );
	planes->setCurrentIndex( 0 );
	require( slider->value() == 0 && viewport->view_rect() == bounds,
		"Combined selector did not synchronize Z while retaining the view" );
	if (planes->count() > 2) {
		planes->setCurrentIndex( 2 );
		require( !slider->isVisible(), "Single-Z channel retained the Z slider" );
		planes->setCurrentIndex( 1 );
		require( slider->isVisible() && slider->value() == 1, "Returning to a stack did not restore Z selection" );
	}
	const auto recording = window.session_for_exit().recording;
	require( recording.requests.size() >= 2 && recording.requests[1].plane.zlevel == 2 &&
		recording.requests[1].plane.channel == QStringLiteral( "G" ), "Z navigation rendered the wrong channel or focal plane" );
	std::cout << "test_viewer_z_slider_selects_available_positions: PASS (" << timer.nsecsElapsed() / 1000 << " us)\n";
}


void test_viewer_zyp_stack_shows_slider ( const QDir &directory )
{
	auto window = pyra::test::ViewerWindow{};
	window.resize( 1280, 900 );
	window.show();
	const auto ui = controls( window );
	auto *slider = window.findChild<QSlider *>( QStringLiteral( "zSlider" ) );
	auto *label = window.findChild<QLabel *>( QStringLiteral( "zPosition" ) );
	auto *viewport = window.findChild<pyra::test::Viewport *>();
	auto *minimap = window.findChild<pyra::test::Minimap *>();
	require( slider && label && viewport && minimap, "ZYP controls are missing" );
	window.open( directory.filePath( QStringLiteral( "zyp/five-plane.zyp" ) ) );
	wait_for( [&] { return ui.native_->isEnabled() && minimap->has_overview(); }, "Five-plane ZYP did not open" );
	require( slider->isVisible() && slider->maximum() == 4 && slider->value() == 2 &&
		label->text() == QStringLiteral( "Z plane 3" ), "ZYP slider is hidden or central plane was not selected" );
	ui.native_->trigger();
	const auto mpp = viewport->mpp();
	const auto center = viewport->view_rect().center();
	slider->setValue( 4 );
	require( label->text() == QStringLiteral( "Z plane 5" ) && viewport->mpp() == mpp &&
		viewport->view_rect().center() == center, "ZYP selection lost the view or claimed calibrated physical Z" );
}


void test_viewer_recording_survives_restart ( const QDir &directory )
{
	auto config = QTemporaryDir{};
	auto settings = pyra::test::ViewerSettings( config.path() );
	require( settings.load().isEmpty(), "Cannot initialize isolated restart settings" );
	auto saved = pyra::test::ViewerRecording{};
	const auto coarse = directory.filePath( QStringLiteral( "coarse.ptf" ) );
	const auto gallery = directory.filePath( QStringLiteral( "images/gui_raw/gui_raw.glr" ) );
	{
		auto first = pyra::test::ViewerWindow{};
		first.show();
		const auto ui = controls( first );
		first.open( directory.filePath( QStringLiteral( "coarse.ptf" ) ) );
		wait_for( [&] { return ui.native_->isEnabled() &&
			first.statusBar()->currentMessage().contains( QStringLiteral( " ms |" ) ); },
			"Restart fixture did not finish opening/rendering" );
		ui.record_->trigger();
// Exercise normal last-window exit with the same aboutToQuit save path as main.
// Do not press Stop: shutdown must drain the queued Record/render.
		auto saved_ok = false;
		const auto connection = QObject::connect( qApp, &QCoreApplication::aboutToQuit, &first, [&] {
			const auto session = first.session_for_exit();
			saved = session.recording;
			settings.session_saved( session );
			saved_ok = settings.save_status();
		} );
		QTimer::singleShot( 0, &first, [&first] { first.close(); } );
		QApplication::exec();
		QObject::disconnect( connection );
		require( !saved.requests.empty(), "Exit snapshot lost queued active recording requests" );
		require( saved_ok, "Normal window exit did not save recorded positions" );
	}
	auto restarted = pyra::test::ViewerSettings( config.path() );
	require( restarted.load().isEmpty(), "Cannot reload recorded positions" );
	{
		auto second = pyra::test::ViewerWindow{};
		second.show();
		const auto ui = controls( second );
		second.open( restarted.startup_image(), pyra::test::reader_options(), restarted.recording() );
		wait_for( [&] { return ui.replay_->isEnabled(); }, "Restored positions did not enable Replay" );
		require( ui.report_->toPlainText().contains( QStringLiteral( "Restored %1 recorded requests" )
			.arg( qulonglong( saved.requests.size() ) ) ), "Recording restoration was not reported" );
		ui.replay_->trigger();
		wait_for( [&] { return ui.report_->toPlainText().contains( QStringLiteral( "Attempted: %1" )
			.arg( qulonglong( saved.requests.size() ) ) ); }, "Restored workload did not replay" );
// A slide of other dimensions ignores the positions but keeps the recording.
		second.open( gallery );
		wait_for( [&] { return ui.native_->isEnabled() && second.windowTitle().contains( QStringLiteral( "gui_raw" ) ); },
			"The gallery did not open after the recorded slide" );
		require( !ui.replay_->isEnabled() &&
			ui.report_->toPlainText().contains( QStringLiteral( "do not fit this slide" ) ),
			"A slide of other dimensions enabled Replay or did not say why not" );
		const auto session = second.session_for_exit();
		require( session.recording.requests == saved.requests && session.image == QFileInfo( gallery ).absoluteFilePath(),
			"Opening a slide of other dimensions dropped the recording" );
		restarted.session_saved( session );
		require( restarted.save_status(), "Exit with a non-fitting slide did not save" );
	}
	auto again = pyra::test::ViewerSettings( config.path() );
	require( again.load().isEmpty() && again.recording().requests == saved.requests,
		"The recording did not survive a restart on a slide it does not fit" );
	{
		auto third = pyra::test::ViewerWindow{};
		third.show();
		const auto ui = controls( third );
		third.open( again.startup_image(), pyra::test::reader_options(), again.recording() );
		wait_for( [&] { return ui.native_->isEnabled() && third.windowTitle().contains( QStringLiteral( "gui_raw" ) ); },
			"The saved non-fitting startup image did not open" );
		require( !ui.replay_->isEnabled() &&
			ui.report_->toPlainText().contains( QStringLiteral( "do not fit this slide" ) ),
			"The recording was replayable on a startup slide it does not fit" );
		third.open( coarse );
		wait_for( [&] { return ui.replay_->isEnabled(); }, "The recorded slide did not re-enable Replay" );
		require( ui.report_->toPlainText().contains( QStringLiteral( "fit this slide; Replay is available" ) ),
			"The fitting slide was not reported" );
		ui.replay_->trigger();
		wait_for( [&] { return ui.report_->toPlainText().contains( QStringLiteral( "Attempted: %1" )
			.arg( qulonglong( saved.requests.size() ) ) ); }, "The kept recording did not replay" );
	}
}


} // namespace


// With the setting on, opening another slide reports the closed one in a dialog,
// and closing the viewer reports the open one before the window goes.
void test_viewer_slide_report_on_reopen ( const QDir &directory )
{
	auto first_directory = QTemporaryDir( directory.filePath( QStringLiteral( "report-a-XXXXXX" ) ) );
	auto second_directory = QTemporaryDir( directory.filePath( QStringLiteral( "report-b-XXXXXX" ) ) );
	require( first_directory.isValid() && second_directory.isValid(), "Cannot create slide report fixture directories" );
	const auto first = pyra::test::write_test_wsi( first_directory.path() );
	const auto second = pyra::test::write_test_wsi( second_directory.path() );
	auto timer = QElapsedTimer{};
	timer.start();
	auto window = pyra::test::ViewerWindow{};
	window.resize( 1280, 900 );
	window.show();
	window.set_slide_report_enabled( true );
	const auto ui = controls( window );
	auto *viewport = window.findChild<pyra::test::Viewport *>();
	require( viewport, "Viewport is missing" );
	window.open( first );
	wait_for( [&] { return ui.native_->isEnabled() &&
		window.statusBar()->currentMessage().contains( QStringLiteral( " ms |" ) ); }, "First report slide did not render" );
// A zoom always leaves the shown image's resolution: one wait, until its render
// is on screen (the status shows each render's own timing). Actions before the
// first frame is painted belong to the open, so the paint comes first.
	pump( 100 );
	const auto rendered = window.statusBar()->currentMessage();
	viewport->zoom( 0.5, viewport->rect().center() );
	wait_for( [&] { return window.statusBar()->currentMessage() != rendered &&
		window.statusBar()->currentMessage().contains( QStringLiteral( " ms |" ) ); }, "Zoomed view did not render" );
	pump( 100 );
	window.open( second );
	wait_for( [&] { return window.findChild<QDialog *>( QStringLiteral( "slideReport" ) ) != nullptr; },
		"Opening another slide did not show the slide report" );
	const auto closed = window.last_slide_report();
	const auto complete = closed.startsWith( QStringLiteral( "Slide report: %1" ).arg( QFileInfo( first ).absoluteFilePath() ) ) &&
		!closed.contains( QStringLiteral( "first display: none" ) ) && closed.contains( QStringLiteral( "waits: mean" ) ) &&
		closed.contains( QStringLiteral( "  TBF (compressed)" ) ) && closed.contains( QStringLiteral( "  PBF (decoded)" ) );
	if (!complete)
		std::cerr << closed.toStdString() << std::endl;
	require( complete, "The report of the closed slide lacks its path, waits or caches" );
	require( ui.report_->toPlainText().contains( closed ), "The report is not in the Inspector" );
	window.findChild<QDialog *>( QStringLiteral( "slideReport" ) )->close();
	wait_for( [&] { return window.windowTitle().contains( QFileInfo( second ).fileName() ) &&
		window.statusBar()->currentMessage().contains( QStringLiteral( " ms |" ) ); }, "Second report slide did not render" );
	QTimer::singleShot( 200, [] {
		if (auto *modal = QApplication::activeModalWidget())
			modal->close();
	} );
	window.close();
	require( window.last_slide_report().startsWith( QStringLiteral( "Slide report: %1" )
		.arg( QFileInfo( second ).absoluteFilePath() ) ), "Closing the viewer did not report the open slide" );
	std::cout << "test_viewer_slide_report_on_reopen: PASS (" << timer.nsecsElapsed() / 1000 << " us)\n";
}


int main ( int argc, char **argv )
{
	auto application = QApplication( argc, argv );
	if (argc != 2)
		return 2;
	try {
		test_cache_usage_known_allocations_and_colors( QDir( QString::fromLocal8Bit( argv[1] ) ) );
		test_cache_usage_empty_disabled_and_unavailable();
		test_settings_dialog_cache_selection();
		test_generate_dialog_options_and_lossless();
		test_generate_dialog_untiled();
		test_viewer_z_slider_selects_available_positions( QDir( QString::fromLocal8Bit( argv[1] ) ) );
		test_viewer_zyp_stack_shows_slider( QDir( QString::fromLocal8Bit( argv[1] ) ) );
		test_viewer_recording_survives_restart( QDir( QString::fromLocal8Bit( argv[1] ) ) );
		test_viewer_slide_report_on_reopen( QDir( QString::fromLocal8Bit( argv[1] ) ) );
		test_viewer_settings_reopen_and_reset( QDir( QString::fromLocal8Bit( argv[1] ) ) );
		auto window = pyra::test::ViewerWindow{};
		window.resize( 1280, 900 );
		window.show();
		const auto ui = controls( window );
		const auto directory = QDir( QString::fromLocal8Bit( argv[1] ) );
		auto initial_options = pyra::test::reader_options();
		initial_options.cache_topology = PYRA_CACHE_PER_LEVEL;
		initial_options.decode_threads = 2;
		window.open( directory.filePath( QStringLiteral( "coarse.ptf" ) ), initial_options );
		wait_for( [&] { return ui.native_->isEnabled(); }, "Synthetic slide did not open" );
		require( !ui.tbf_->accessibleDescription().contains( QStringLiteral( "unavailable" ) ) &&
			!ui.pbf_->accessibleDescription().contains( QStringLiteral( "unavailable" ) ),
			"Open did not deliver cache allocation from the worker" );
		const auto *minimap = window.findChild<pyra::test::Minimap *>();
		const auto *usage_widget = window.findChild<pyra::test::CacheUsageWidget *>();
		require( minimap && usage_widget && minimap->parentWidget() == usage_widget->parentWidget() &&
			usage_widget->geometry().top() > minimap->geometry().bottom(),
			"Cache bars are not directly below the minimap" );
		require( window.findChild<QSplitter *>()->count() == 3, "Cache display changed the inspector splitter layout" );
		require( ui.report_->toPlainText().contains( QStringLiteral( "Cache type: Level" ) ) &&
			ui.report_->toPlainText().contains( QStringLiteral( "decoder threads: 2" ) ),
			"Open report omitted the selected cache type or thread count" );
		ui.native_->trigger();
		wait_for( [&] { return window.statusBar()->currentMessage().contains( QStringLiteral( " ms |" ) ); },
			"Native-resolution view did not render" );
		pump( 50 );
		const auto reused = record_pan( window, ui, 1 );
		require( reused == 1, "Small pans did not reuse the prepared GUI image" );
		const auto refreshed = record_pan( window, ui, 24 );
		require( refreshed > 1, "Continuous motion starved fresh rendering beyond prepared coverage" );
		window.open( directory.filePath( QStringLiteral( "unsupported.ptf" ) ) );
		wait_for( [&] {
			return ui.report_->toPlainText().contains( QStringLiteral( "Unsupported compression" ) ) &&
				ui.report_->toPlainText().contains( QStringLiteral( "JPEG-LS" ) );
		}, "Unsupported compression was not shown to the user" );
		auto backend = pyra_backend_info{ sizeof( pyra_backend_info ) };
		pyra_get_backend_info( PYRA_BACKEND_OPENSLIDE, &backend, nullptr );
		if (backend.available) {
			const auto path = directory.filePath( QStringLiteral( "openslide/compare.ptf" ) );
// The cache sizes come from Settings; Open WSI adds the reader and threads.
			auto settings = pyra::test::reader_options();
			settings.compressed_cache_bytes = 64 * pyra::test::kBytesPerMiB;
			settings.decoded_cache_bytes = 0;
			auto dialog = pyra::test::OpenWsiDialog( directory.absolutePath(), path, settings );
			auto *threads = dialog.findChild<QSpinBox *>( QStringLiteral( "decodeThreads" ) );
			require( threads && !dialog.findChild<QSpinBox *>( QStringLiteral( "tbfCacheMiB" ) ),
				"Open WSI lacks its thread control or still has cache fields" );
			threads->setValue( 3 );
			const auto options = dialog.options();
			require( options.compressed_cache_bytes == 64 * pyra::test::kBytesPerMiB &&
				options.decoded_cache_bytes == 0 && options.decode_threads == 3,
				"Open WSI did not keep the Settings caches or did not apply its thread count" );
			window.open( path, options );
			wait_for( [&] { return ui.native_->isEnabled() && window.windowTitle().contains( QStringLiteral( "compare.ptf" ) ); },
				"Native comparison slide did not open" );
			const auto count = record_pan( window, ui, 1 );
			require( ui.pbf_->accessibleDescription().contains( QStringLiteral( "disabled" ) ),
				"Rendered native PBF=0 did not update the cache display" );
			auto *inspector = window.findChild<QDockWidget *>();
			require( inspector != nullptr, "Inspector missing" );
			inspector->hide();
			ui.replay_->trigger();
			wait_for( [&] { return ui.report_->toPlainText().contains( QStringLiteral( "Backend: PyrA native" ) ); },
				"Native replay report missing" );
			require( inspector->isVisible() && ui.report_->isVisible(),
				"Replay did not reveal the timing report" );
			auto timing_cursor = ui.report_->textCursor();
			timing_cursor.setPosition( int( ui.report_->toPlainText().lastIndexOf( QStringLiteral( "Total:" ) ) ) );
			require( ui.report_->viewport()->rect().contains( ui.report_->cursorRect( timing_cursor ).center() ),
				"Replay timing summary is outside the visible report area" );
			require( ui.report_->toPlainText().contains( QStringLiteral( "TBF cache: 64 MiB; PBF cache: 0 MiB; decoder threads: 3" ) ),
				"Replay report did not use the selected C API resource options" );
			auto alternate_options = options;
			alternate_options.backend = PYRA_BACKEND_OPENSLIDE;
			auto alternate_dialog = pyra::test::OpenWsiDialog( directory.absolutePath(), path, alternate_options );
			require( alternate_dialog.findChild<QSpinBox *>( QStringLiteral( "decodeThreads" ) )->isEnabled(),
				"OpenSlide lost its decoder thread control" );
			window.open( path, PYRA_BACKEND_OPENSLIDE );
			wait_for( [&] { return ui.replay_->isEnabled() && window.windowTitle().contains( QStringLiteral( "OpenSlide" ) ); },
				"Opening with OpenSlide lost the recording" );
			ui.replay_->trigger();
			wait_for( [&] { return ui.report_->toPlainText().contains( QStringLiteral( "Backend: OpenSlide" ) ); },
				"OpenSlide replay report missing" );
			require( ui.tbf_->accessibleDescription().contains( QStringLiteral( "unavailable (OpenSlide)" ) ) &&
				ui.pbf_->accessibleDescription().contains( QStringLiteral( "disabled" ) ),
				"OpenSlide replay did not update the cache display" );
			require( ui.report_->toPlainText().contains( QStringLiteral( "Backend: PyrA native" ) ) &&
				ui.report_->toPlainText().contains( QStringLiteral( "Recorded: %1" ).arg( count ) ),
				"Backend open/replay discarded the previous report or changed the workload" );
			window.open( path + QStringLiteral( ".missing" ), PYRA_BACKEND_OPENSLIDE );
			wait_for( [&] { return ui.replay_->isEnabled(); }, "Failed open lost the active recording" );
			require( window.windowTitle().contains( QStringLiteral( "OpenSlide" ) ), "Failed open replaced the current slide" );
		}
		window.open( directory.filePath( QStringLiteral( "images/gui_raw/gui_raw.glr" ) ), PYRA_BACKEND_NATIVE );
		wait_for( [&] { return ui.native_->isEnabled() && window.windowTitle().contains( QStringLiteral( "gui_raw.glr" ) ); },
			"Regular IPX did not open in the viewer" );
		ui.native_->trigger();
		wait_for( [&] { return window.statusBar()->currentMessage().contains( QStringLiteral( " ms |" ) ); },
			"Regular IPX native viewport did not render" );
		require( window.grab().save( directory.filePath( QStringLiteral( "images/viewer_raw.png" ) ) ),
			"Cannot save regular-image viewer screenshot" );
		std::cout << "Prepared reuse=" << reused << " continuous refresh=" << refreshed
			<< "; unsupported compression visible: PASS\n";
		return 0;
	} catch (const std::exception &error) {
		std::cerr << error.what() << '\n';
		return 1;
	}
}
