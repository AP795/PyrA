// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

#include "../Pvue/settings.h"
#include "../Pvue/view_nav.h"

#include <pyra/pyra.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QSpinBox>

#include <algorithm>
#include <cmath>

namespace pyra::qt_viewer {

inline QString settings_label ( pvue::SettingsText key )
{
	return QString::fromUtf8( pvue::settings_text( key ) );
}


struct CacheFields {
	QSpinBox *tbf = nullptr;
	QSpinBox *pbf = nullptr;
	QComboBox *topology = nullptr;
	QCheckBox *reset_tbf = nullptr;
	QCheckBox *reset_pbf = nullptr;

	pvue::CacheChoice choice () const
	{
		return { double( tbf->value() ), double( pbf->value() ), topology->currentData().toInt() };
	}

	bool reset_compressed () const { return reset_tbf->isEnabled() && reset_tbf->isChecked(); }
	bool reset_decoded () const { return reset_pbf->isEnabled() && reset_pbf->isChecked(); }
};


inline CacheFields add_cache_fields ( QFormLayout &form, QWidget *parent, const pvue::CacheChoice &choice,
	bool can_reset )
{
	using pvue::SettingsText;
	const auto size = [parent] ( const char *name, int minimum, double mib ) {
		auto *spin = new QSpinBox( parent );
		spin->setObjectName( QLatin1String( name ) );
		spin->setRange( minimum, int( pvue::kCacheMaxMiB ) );
		spin->setKeyboardTracking( false );
		const auto rounded = std::isfinite( mib ) ? std::round( mib ) : double( minimum );
		spin->setValue( int( std::clamp( rounded, double( minimum ), double( pvue::kCacheMaxMiB ) ) ) );
		return spin;
	};
	auto fields = CacheFields{};
	fields.tbf = size( "settingsTbf", int( pvue::kCacheTbfMinMiB ), choice.tbf_mib );
	fields.pbf = size( "settingsPbf", int( pvue::kCachePbfMinMiB ), choice.pbf_mib );
	fields.pbf->setToolTip( settings_label( SettingsText::PbfZero ) );
	fields.topology = new QComboBox( parent );
	fields.topology->setObjectName( QStringLiteral( "settingsCacheType" ) );
	fields.topology->addItem( settings_label( SettingsText::Arena ), int( PYRA_CACHE_ARENA ) );
	fields.topology->addItem( settings_label( SettingsText::PerLevel ), int( PYRA_CACHE_PER_LEVEL ) );
	fields.topology->setCurrentIndex( std::max( 0, fields.topology->findData( choice.topology ) ) );
	fields.topology->setToolTip( settings_label( SettingsText::CacheTypeHint ) );
	fields.reset_tbf = new QCheckBox( parent );
	fields.reset_pbf = new QCheckBox( parent );
	fields.reset_tbf->setObjectName( QStringLiteral( "settingsResetTbf" ) );
	fields.reset_pbf->setObjectName( QStringLiteral( "settingsResetPbf" ) );
	for (auto *reset : { fields.reset_tbf, fields.reset_pbf }) {
		reset->setEnabled( can_reset );
		if (!can_reset)
			reset->setToolTip( settings_label( SettingsText::NoSlide ) );
	}
	form.addRow( settings_label( SettingsText::Tbf ), fields.tbf );
	form.addRow( settings_label( SettingsText::Pbf ), fields.pbf );
	form.addRow( settings_label( SettingsText::CacheType ), fields.topology );
	form.addRow( settings_label( SettingsText::ResetTbf ), fields.reset_tbf );
	form.addRow( settings_label( SettingsText::ResetPbf ), fields.reset_pbf );
	return fields;
}


inline QDoubleSpinBox *add_zoom_step_field ( QFormLayout &form, QWidget *parent, double value )
{
	auto *spin = new QDoubleSpinBox( parent );
	spin->setObjectName( QStringLiteral( "settingsZoomStep" ) );
	spin->setDecimals( 2 );
	spin->setSingleStep( 0.05 );
	spin->setKeyboardTracking( false );
	spin->setRange( pvue::kZoomStepMin, pvue::kZoomStepMax );
	spin->setValue( pvue::nav_zoom_step( value ) );
	spin->setToolTip( settings_label( pvue::SettingsText::ZoomStepHint ) );
	form.addRow( settings_label( pvue::SettingsText::ZoomStep ), spin );
	return spin;
}

} // namespace pyra::qt_viewer
