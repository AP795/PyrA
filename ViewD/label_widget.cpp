// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "label_widget.h"

#include "pvue/contrast.h"

#include <QLabel>
#include <QPainter>
#include <QVBoxLayout>

namespace pyra::test {

namespace {

constexpr auto kPreferredLines = 9;
constexpr auto kMinimumLines = 5;

} // namespace


LabelWidget::LabelWidget ( QWidget *parent ) : QWidget( parent )
{
	auto *layout = new QVBoxLayout( this );
	const auto inset = fontMetrics().horizontalAdvance( QLatin1Char( 'M' ) );
	layout->setContentsMargins( inset, 0, inset, 0 );
	title_ = new QLabel( this );
	title_->setObjectName( QStringLiteral( "labelTitle" ) );
	layout->addWidget( title_ );
	layout->addStretch( 1 );
	setMinimumHeight( fontMetrics().lineSpacing() * kMinimumLines );
	hide();
}


void LabelWidget::set_label ( const SlideLabel &label )
{
	image_ = label.image;
	const auto title = QString::fromUtf8( pyra::pvue::view_text( label.macro ? pyra::pvue::ViewText::Macro
		: pyra::pvue::ViewText::Label ) );
	title_->setText( title );
	setAccessibleName( title );
	setVisible( !image_.isNull() );
	update();
}


QSize LabelWidget::sizeHint () const
{
	return { fontMetrics().averageCharWidth() * 20, fontMetrics().lineSpacing() * kPreferredLines };
}


QRect LabelWidget::image_area () const
{
	auto area = contentsRect();
	area.setTop( title_->geometry().bottom() + 1 );
	const auto inset = title_->geometry().left();
	area.adjust( inset, fontMetrics().leading() + 2, -inset, -2 );
	return area;
}


void LabelWidget::paintEvent ( QPaintEvent * )
{
	if (image_.isNull())
		return;
	const auto area = image_area();
	if (area.isEmpty())
		return;
	auto painter = QPainter( this );
	painter.setRenderHint( QPainter::SmoothPixmapTransform );
	const auto size = image_.size().scaled( area.size(), Qt::KeepAspectRatio );
	painter.drawImage( QRect( area.topLeft() + QPoint( ( area.width() - size.width() ) / 2, 0 ), size ), image_ );
}

} // namespace pyra::test
