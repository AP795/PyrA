// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

#include "pvue/contrast.h"

#include <QWidget>

class QLabel;
class QPushButton;
class QSlider;

namespace pyra::test {

// The Low, High and Gamma controls of the shown view, with Auto and Reset. The
// texts, bounds and moves are Pvue's (contrast.h), as on ViewW's page.
class ContrastWidget : public QWidget {
	Q_OBJECT
public:
	explicit ContrastWidget ( QWidget *parent = nullptr );
// Shows a view's contrast without a signal.
	void set_contrast ( const pyra::pvue::Contrast &contrast, const pyra::pvue::ContrastScale &scale );
	void set_contrast ( const pyra::pvue::Contrast &contrast ) { set_contrast( contrast, scale_ ); }
	const pyra::pvue::Contrast &contrast () const { return contrast_; }
	int steps () const { return scale_.steps; }

signals:
// The user moved a control or pressed Reset.
	void contrast_changed ();
	void auto_requested ();

private:
	struct Row {
		QSlider *slider_ = nullptr;
		QLabel *value_ = nullptr;
	};
	void user_contrast ( const pyra::pvue::Contrast &contrast );

	pyra::pvue::Contrast contrast_;
	pyra::pvue::ContrastScale scale_;
	Row low_;
	Row high_;
	Row gamma_;
	QPushButton *reset_ = nullptr;
};

} // namespace pyra::test
