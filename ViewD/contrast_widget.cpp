// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "contrast_widget.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>

#include <algorithm>

namespace pyra::test {

namespace {

// A page step (a click beside the handle) as a share of the control.
constexpr auto kPageSteps = 20;


QString text ( pyra::pvue::ViewText id )
{
	return QString::fromUtf8( pyra::pvue::view_text( id ) );
}

} // namespace


ContrastWidget::ContrastWidget ( QWidget *parent ) : QWidget( parent )
{
	using pyra::pvue::ViewText;
	setAccessibleName( text( ViewText::Contrast ) );
	setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Fixed );
	auto *layout = new QVBoxLayout( this );
	const auto inset = fontMetrics().horizontalAdvance( QLatin1Char( 'M' ) );
	layout->setContentsMargins( inset, 0, inset, 0 );
	auto *header = new QHBoxLayout;
	header->addWidget( new QLabel( text( ViewText::Contrast ), this ), 1 );
	const auto button = [this, header] ( const char *name, ViewText label, ViewText hint ) {
		auto *result = new QPushButton( text( label ), this );
		result->setObjectName( QString::fromLatin1( name ) );
		result->setToolTip( text( hint ) );
		header->addWidget( result );
		return result;
	};
	auto *automatic = button( "contrastAuto", ViewText::Auto, ViewText::AutoHint );
	reset_ = button( "contrastReset", ViewText::Reset, ViewText::ResetHint );
	layout->addLayout( header );
	auto *grid = new QGridLayout;
	const auto row = [this, grid] ( int line, const char *name, ViewText label, ViewText hint ) {
		auto result = Row{ new QSlider( Qt::Horizontal, this ), new QLabel( this ) };
		result.slider_->setObjectName( QString::fromLatin1( name ) );
		result.slider_->setAccessibleName( text( label ) );
		result.slider_->setToolTip( text( hint ) );
		result.value_->setObjectName( QString::fromLatin1( name ) + QStringLiteral( "Value" ) );
		result.value_->setAlignment( Qt::AlignRight | Qt::AlignVCenter );
		result.value_->setMinimumWidth( fontMetrics().horizontalAdvance( QStringLiteral( "100.0 %" ) ) );
		auto *title = new QLabel( text( label ), this );
		title->setBuddy( result.slider_ );
		grid->addWidget( title, line, 0 );
		grid->addWidget( result.slider_, line, 1 );
		grid->addWidget( result.value_, line, 2 );
		return result;
	};
	low_ = row( 0, "contrastLow", ViewText::Low, ViewText::LowHint );
	high_ = row( 1, "contrastHigh", ViewText::High, ViewText::HighHint );
	gamma_ = row( 2, "contrastGamma", ViewText::Gamma, ViewText::GammaHint );
	gamma_.slider_->setRange( -pyra::pvue::kContrastGammaSteps, pyra::pvue::kContrastGammaSteps );
	gamma_.slider_->setPageStep( std::max( 1, 2 * pyra::pvue::kContrastGammaSteps / kPageSteps ) );
	grid->setColumnStretch( 1, 1 );
	layout->addLayout( grid );
	connect( low_.slider_, &QSlider::valueChanged, this, [this] ( int step ) {
		user_contrast( pyra::pvue::contrast_with_low( contrast_, step, scale_.steps ) );
	} );
	connect( high_.slider_, &QSlider::valueChanged, this, [this] ( int step ) {
		user_contrast( pyra::pvue::contrast_with_high( contrast_, step, scale_.steps ) );
	} );
	connect( gamma_.slider_, &QSlider::valueChanged, this, [this] ( int step ) {
		user_contrast( pyra::pvue::contrast_with_gamma( contrast_, step, gamma_.slider_->isSliderDown() ) );
	} );
	connect( reset_, &QPushButton::clicked, this, [this] { user_contrast( {} ); } );
	connect( automatic, &QPushButton::clicked, this, &ContrastWidget::auto_requested );
	set_contrast( {}, {} );
}


void ContrastWidget::user_contrast ( const pyra::pvue::Contrast &contrast )
{
	const auto changed = contrast != contrast_;
// Also puts a handle back that went past its neighbour, or that sticks.
	set_contrast( contrast );
	if (changed)
		emit contrast_changed();
}


void ContrastWidget::set_contrast ( const pyra::pvue::Contrast &contrast, const pyra::pvue::ContrastScale &scale )
{
	contrast_ = contrast;
	scale_ = scale;
	const auto show = [] ( const Row &row, int step, const std::string &value ) {
		const auto blocker = QSignalBlocker( row.slider_ );
		row.slider_->setValue( step );
		row.value_->setText( QString::fromStdString( value ) );
		row.slider_->setAccessibleDescription( row.value_->text() );
	};
	for (const auto *row : { &low_, &high_ }) {
		const auto blocker = QSignalBlocker( row->slider_ );
		row->slider_->setRange( 0, scale.steps );
		row->slider_->setPageStep( std::max( 1, scale.steps / kPageSteps ) );
	}
	const auto low = pyra::pvue::contrast_step( contrast.low, scale.steps );
	const auto high = pyra::pvue::contrast_step( contrast.high, scale.steps );
	show( low_, low, pyra::pvue::contrast_text( low, scale ) );
	show( high_, high, pyra::pvue::contrast_text( high, scale ) );
	show( gamma_, pyra::pvue::gamma_step( contrast.gamma ), pyra::pvue::gamma_text( contrast.gamma ) );
	reset_->setEnabled( !contrast.neutral() );
}

} // namespace pyra::test
