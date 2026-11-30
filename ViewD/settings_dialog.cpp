// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "settings_dialog.h"
#include "settings.h"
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

namespace {

// Pvue's text (settings.h): the one ViewW's and WSIA's web dialogs show too.
QString text ( pyra::pvue::SettingsText key )
{
	return QString::fromUtf8( pyra::pvue::settings_text( key ) );
}

} // namespace


SettingsDialog::SettingsDialog ( const pyra_context_options &options, bool slide_report, bool slide_open,
	double zoom_step, QWidget *parent, bool apply_icc, bool icc_available )
	: QDialog( parent ), options_( options )
{
	setWindowTitle( text( pyra::pvue::SettingsText::Title ) );
	auto *layout = new QVBoxLayout( this );
	auto *hint = new QLabel( text( pyra::pvue::SettingsText::CacheHint ) + QLatin1Char( ' ' ) +
		text( pyra::pvue::SettingsText::RememberedViewer ), this );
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
	tbf_ = make_size( "settingsTbf", options.compressed_cache_bytes, int( pyra::pvue::kCacheTbfMinMiB ) );
	pbf_ = make_size( "settingsPbf", options.decoded_cache_bytes, int( pyra::pvue::kCachePbfMinMiB ) );
	pbf_->setToolTip( text( pyra::pvue::SettingsText::PbfZero ) );
	type_ = new QComboBox( this );
	type_->setObjectName( QStringLiteral( "settingsCacheType" ) );
	type_->addItem( text( pyra::pvue::SettingsText::Arena ), uint32_t( PYRA_CACHE_ARENA ) );
	type_->addItem( text( pyra::pvue::SettingsText::PerLevel ), uint32_t( PYRA_CACHE_PER_LEVEL ) );
	type_->setCurrentIndex( std::max( 0, type_->findData( options.cache_topology ) ) );
	type_->setToolTip( text( pyra::pvue::SettingsText::CacheTypeHint ) );
	reset_tbf_ = new QCheckBox( this );
	reset_tbf_->setObjectName( QStringLiteral( "settingsResetTbf" ) );
	reset_pbf_ = new QCheckBox( this );
	reset_pbf_->setObjectName( QStringLiteral( "settingsResetPbf" ) );
	form->addRow( text( pyra::pvue::SettingsText::Tbf ), tbf_ );
	form->addRow( text( pyra::pvue::SettingsText::Pbf ), pbf_ );
	form->addRow( text( pyra::pvue::SettingsText::CacheType ), type_ );
	form->addRow( text( pyra::pvue::SettingsText::ResetTbf ), reset_tbf_ );
	form->addRow( text( pyra::pvue::SettingsText::ResetPbf ), reset_pbf_ );
	layout->addLayout( form );
	report_ = new QCheckBox( text( pyra::pvue::SettingsText::Report ), this );
	report_->setObjectName( QStringLiteral( "slideReportSetting" ) );
	report_->setChecked( slide_report );
	layout->addWidget( report_ );
	auto *report_hint = new QLabel( text( pyra::pvue::SettingsText::ReportHintDesktop ), this );
	report_hint->setWordWrap( true );
	layout->addWidget( report_hint );
	if (pyra::pvue::kIccSupported) {
		icc_ = new QCheckBox( text( pyra::pvue::SettingsText::Icc ), this );
		icc_->setObjectName( QStringLiteral( "settingsApplyIcc" ) );
		icc_->setChecked( icc_available && apply_icc );
		icc_->setEnabled( icc_available );
		if (!icc_available)
			icc_->setToolTip( text( pyra::pvue::SettingsText::IccUnusable ) );
		layout->addWidget( icc_ );
	}
	auto *navigation = new QFormLayout;
	zoom_step_ = new QDoubleSpinBox( this );
	zoom_step_->setObjectName( QStringLiteral( "settingsZoomStep" ) );
	zoom_step_->setDecimals( 2 );
	zoom_step_->setSingleStep( 0.05 );
	zoom_step_->setRange( pyra::pvue::kZoomStepMin, pyra::pvue::kZoomStepMax );
	zoom_step_->setValue( pyra::pvue::nav_zoom_step( zoom_step ) );
	zoom_step_->setToolTip( text( pyra::pvue::SettingsText::ZoomStepHint ) );
	navigation->addRow( text( pyra::pvue::SettingsText::ZoomStep ), zoom_step_ );
	layout->addLayout( navigation );
	const auto openslide = options.backend == PYRA_BACKEND_OPENSLIDE;
	if (openslide)
		for (auto *field : std::initializer_list<QWidget *>{ tbf_, type_, reset_tbf_, reset_pbf_ }) {
			field->setEnabled( false );
			field->setToolTip( text( pyra::pvue::SettingsText::OpenSlideCache ) );
		}
	if (!slide_open) {
		reset_tbf_->setEnabled( false );
		reset_pbf_->setEnabled( false );
		auto *note = new QLabel( text( pyra::pvue::SettingsText::NoSlide ), this );
		note->setWordWrap( true );
		layout->addWidget( note );
	}
	auto *buttons = new QDialogButtonBox( QDialogButtonBox::Cancel, this );
	auto *apply = buttons->addButton( text( pyra::pvue::SettingsText::Apply ), QDialogButtonBox::AcceptRole );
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
