// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "settings_dialog.h"
#include "view_compose.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <initializer_list>

namespace pyra::test {

SettingsDialog::SettingsDialog ( const pyra_context_options &options, bool slide_report, bool slide_open,
	double zoom_step, QWidget *parent, bool apply_icc, bool icc_available )
	: QDialog( parent ), options_( options )
{
	setWindowTitle( tr( "Settings" ) );
	auto *layout = new QVBoxLayout( this );
	auto *hint = new QLabel( tr( "TBF holds compressed tiles, PBF decoded ones. A new size or type reopens the open "
		"slide, keeping the view, with every cache empty. A reset empties one cache and restarts its hit count. "
		"The viewer remembers the settings." ), this );
	hint->setWordWrap( true );
	layout->addWidget( hint );
	auto *form = new QFormLayout;
	const auto make_size = [this] ( const char *name, uint64_t bytes, int minimum ) {
		auto *spin = new QSpinBox( this );
		spin->setObjectName( QLatin1String( name ) );
		spin->setRange( minimum, kCacheMaxMiB );
		spin->setValue( int( std::min<uint64_t>( bytes / kBytesPerMiB, uint64_t( kCacheMaxMiB ) ) ) );
		return spin;
	};
	tbf_ = make_size( "settingsTbf", options.compressed_cache_bytes, 1 );
	pbf_ = make_size( "settingsPbf", options.decoded_cache_bytes, 0 );
	pbf_->setToolTip( tr( "0 keeps no decoded tiles." ) );
	type_ = new QComboBox( this );
	type_->setObjectName( QStringLiteral( "settingsCacheType" ) );
	type_->addItem( tr( "Arena" ), uint32_t( PYRA_CACHE_ARENA ) );
	type_->addItem( tr( "Per level" ), uint32_t( PYRA_CACHE_PER_LEVEL ) );
	type_->setCurrentIndex( std::max( 0, type_->findData( options.cache_topology ) ) );
	type_->setToolTip( tr( "Arena: one pool per cache for the whole slide. Per level: one pool per level, sized to "
		"its tiles." ) );
	reset_tbf_ = new QCheckBox( this );
	reset_tbf_->setObjectName( QStringLiteral( "settingsResetTbf" ) );
	reset_pbf_ = new QCheckBox( this );
	reset_pbf_->setObjectName( QStringLiteral( "settingsResetPbf" ) );
	form->addRow( tr( "TBF · MiB" ), tbf_ );
	form->addRow( tr( "PBF · MiB" ), pbf_ );
	form->addRow( tr( "Cache type" ), type_ );
	form->addRow( tr( "Reset TBF" ), reset_tbf_ );
	form->addRow( tr( "Reset PBF" ), reset_pbf_ );
	layout->addLayout( form );
	report_ = new QCheckBox( tr( "Show a slide report when a slide is closed" ), this );
	report_->setObjectName( QStringLiteral( "slideReportSetting" ) );
	report_->setChecked( slide_report );
	layout->addWidget( report_ );
	auto *report_hint = new QLabel( tr( "The report gives the wait for the display after a user action and each "
		"cache's hit ratio and peak. It is shown when another slide is opened, the open one reopens, or the viewer "
		"exits." ), this );
	report_hint->setWordWrap( true );
	layout->addWidget( report_hint );
	if (pyra::pvue::kIccSupported) {
		icc_ = new QCheckBox( tr( "Apply embedded ICC profile" ), this );
		icc_->setObjectName( QStringLiteral( "settingsApplyIcc" ) );
		icc_->setChecked( icc_available && apply_icc );
		icc_->setEnabled( icc_available );
		if (!icc_available)
			icc_->setToolTip( tr( "The selected view has no usable ICC profile." ) );
		layout->addWidget( icc_ );
	}
	auto *navigation = new QFormLayout;
	zoom_step_ = new QDoubleSpinBox( this );
	zoom_step_->setObjectName( QStringLiteral( "settingsZoomStep" ) );
	zoom_step_->setDecimals( 2 );
	zoom_step_->setSingleStep( 0.05 );
	zoom_step_->setRange( pyra::pvue::kZoomStepMin, pyra::pvue::kZoomStepMax );
	zoom_step_->setValue( pyra::pvue::nav_zoom_step( zoom_step ) );
	zoom_step_->setToolTip( tr( "The zoom factor of a +/- key press or a wheel notch, as in the web viewer." ) );
	navigation->addRow( tr( "Zoom step" ), zoom_step_ );
	layout->addLayout( navigation );
	const auto openslide = options.backend == PYRA_BACKEND_OPENSLIDE;
	if (openslide)
		for (auto *field : std::initializer_list<QWidget *>{ tbf_, type_, reset_tbf_, reset_pbf_ }) {
			field->setEnabled( false );
			field->setToolTip( tr( "OpenSlide keeps its own cache" ) );
		}
	if (!slide_open) {
		reset_tbf_->setEnabled( false );
		reset_pbf_->setEnabled( false );
		auto *note = new QLabel( tr( "No slide is open: the settings apply to the next one." ), this );
		note->setWordWrap( true );
		layout->addWidget( note );
	}
	auto *buttons = new QDialogButtonBox( QDialogButtonBox::Cancel, this );
	auto *apply = buttons->addButton( tr( "Apply" ), QDialogButtonBox::AcceptRole );
	apply->setDefault( true );
	connect( buttons, &QDialogButtonBox::accepted, this, &QDialog::accept );
	connect( buttons, &QDialogButtonBox::rejected, this, &QDialog::reject );
	layout->addWidget( buttons );
}


SettingsChoice SettingsDialog::choice () const
{
	auto choice = SettingsChoice{ options_ };
	choice.options.compressed_cache_bytes = uint64_t( tbf_->value() ) * kBytesPerMiB;
	choice.options.decoded_cache_bytes = uint64_t( pbf_->value() ) * kBytesPerMiB;
	choice.options.cache_topology = type_->currentData().toUInt();
	if (reset_tbf_->isEnabled() && reset_tbf_->isChecked())
		choice.resets |= PYRA_CACHE_COMPRESSED;
	if (reset_pbf_->isEnabled() && reset_pbf_->isChecked())
		choice.resets |= PYRA_CACHE_DECODED;
	choice.slide_report = report_->isChecked();
	if (icc_ && icc_->isEnabled())
		choice.apply_icc = icc_->isChecked();
	choice.zoom_step = zoom_step_->value();
	return choice;
}

} // namespace pyra::test
