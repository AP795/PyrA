// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

#include "render_evaluator.h"

#include <QWidget>

class QLabel;

namespace pyra::test {

// The slide's label, or its macro, as the file stores it, scaled down to the
// width the pane has. Hidden for a slide with neither. The titles are Pvue's.
class LabelWidget : public QWidget {
	Q_OBJECT
public:
	explicit LabelWidget ( QWidget *parent = nullptr );
	void set_label ( const SlideLabel &label );
	QSize sizeHint () const override;

protected:
	void paintEvent ( QPaintEvent * ) override;

private:
	QRect image_area () const;

	QLabel *title_ = nullptr;
	QImage image_;
};

} // namespace pyra::test
