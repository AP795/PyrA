// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

#include "reader_options.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QSpinBox;

namespace pyra::test {

// What the Settings dialog decided: the reader's cache options, the caches to
// reset (PYRA_CACHE_COMPRESSED | PYRA_CACHE_DECODED) and the slide report.
struct SettingsChoice {
	pyra_context_options options = reader_options();
	uint32_t resets = 0;
	bool slide_report = false;
};


// The web viewer's Settings, its server column: TBF and PBF sizes, cache type,
// a reset per cache, and the slide report. OpenSlide keeps its own cache, so
// only its PBF size applies; resets need an open native slide.
class SettingsDialog : public QDialog {
public:
	SettingsDialog ( const pyra_context_options &options, bool slide_report, bool slide_open,
		QWidget *parent = nullptr );
	SettingsChoice choice () const;

private:
	pyra_context_options options_;
	QSpinBox *tbf_ = nullptr;
	QSpinBox *pbf_ = nullptr;
	QComboBox *type_ = nullptr;
	QCheckBox *reset_tbf_ = nullptr;
	QCheckBox *reset_pbf_ = nullptr;
	QCheckBox *report_ = nullptr;
};

} // namespace pyra::test
