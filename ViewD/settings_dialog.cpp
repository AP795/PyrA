// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "settings_dialog.h"
#include "pvue/view_compose.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include <initializer_list>

namespace pyra::test {

using qt_viewer::settings_label;


SettingsDialog::SettingsDialog ( const pyra_context_options &options, bool slide_report, bool slide_open,
	double zoom_step, QWidget *parent, bool apply_icc, bool icc_available )
	: QDialog( parent ), options_( options )
{
	setWindowTitle( settings_label( pyra::pvue::SettingsText::Title ) );
	auto *layout = new QVBoxLayout( this );
	auto *hint = new QLabel( settings_label( pyra::pvue::SettingsText::CacheHint ) + QLatin1Char( ' ' ) +
		settings_label( pyra::pvue::SettingsText::RememberedViewer ), this );
	hint->setWordWrap( true );
	layout->addWidget( hint );
	auto *form = new QFormLayout;
	cache_fields_ = qt_viewer::add_cache_fields( *form, this,
		{ double( options.compressed_cache_bytes / kBytesPerMiB ), double( options.decoded_cache_bytes / kBytesPerMiB ),
			int( options.cache_topology ) }, slide_open );
	layout->addLayout( form );
	report_ = new QCheckBox( settings_label( pyra::pvue::SettingsText::Report ), this );
	report_->setObjectName( QStringLiteral( "slideReportSetting" ) );
	report_->setChecked( slide_report );
	layout->addWidget( report_ );
	auto *report_hint = new QLabel( settings_label( pyra::pvue::SettingsText::ReportHintDesktop ), this );
	report_hint->setWordWrap( true );
	layout->addWidget( report_hint );
	if (pyra::pvue::kIccSupported) {
		icc_ = new QCheckBox( settings_label( pyra::pvue::SettingsText::Icc ), this );
		icc_->setObjectName( QStringLiteral( "settingsApplyIcc" ) );
		icc_->setChecked( icc_available && apply_icc );
		icc_->setEnabled( icc_available );
		if (!icc_available)
			icc_->setToolTip( settings_label( pyra::pvue::SettingsText::IccUnusable ) );
		layout->addWidget( icc_ );
	}
	auto *navigation = new QFormLayout;
	zoom_step_ = qt_viewer::add_zoom_step_field( *navigation, this, zoom_step );
	layout->addLayout( navigation );
	const auto openslide = options.backend == PYRA_BACKEND_OPENSLIDE;
	if (openslide)
		for (auto *field : std::initializer_list<QWidget *>{ cache_fields_.tbf, cache_fields_.topology,
			cache_fields_.reset_tbf, cache_fields_.reset_pbf }) {
			field->setEnabled( false );
			field->setToolTip( settings_label( pyra::pvue::SettingsText::OpenSlideCache ) );
		}
	if (!slide_open) {
		auto *note = new QLabel( settings_label( pyra::pvue::SettingsText::NoSlide ), this );
		note->setWordWrap( true );
		layout->addWidget( note );
	}
	auto *buttons = new QDialogButtonBox( QDialogButtonBox::Cancel, this );
	auto *apply = buttons->addButton( settings_label( pyra::pvue::SettingsText::Apply ), QDialogButtonBox::AcceptRole );
	apply->setDefault( true );
	connect( buttons, &QDialogButtonBox::accepted, this, &QDialog::accept );
	connect( buttons, &QDialogButtonBox::rejected, this, &QDialog::reject );
	layout->addWidget( buttons );
}


SettingsChoice SettingsDialog::choice () const
{
	auto choice = SettingsChoice{};
	choice.options = options_;
	const auto caches = cache_fields_.choice();
	choice.options.compressed_cache_bytes = uint64_t( caches.tbf_mib ) * kBytesPerMiB;
	choice.options.decoded_cache_bytes = uint64_t( caches.pbf_mib ) * kBytesPerMiB;
	choice.options.cache_topology = uint32_t( caches.topology );
	if (cache_fields_.reset_compressed())
		choice.resets |= PYRA_CACHE_COMPRESSED;
	if (cache_fields_.reset_decoded())
		choice.resets |= PYRA_CACHE_DECODED;
	choice.slide_report = report_->isChecked();
	if (icc_ && icc_->isEnabled())
		choice.apply_icc = icc_->isChecked();
	choice.zoom_step = zoom_step_->value();
	return choice;
}

} // namespace pyra::test
