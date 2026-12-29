// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "viewport.h"
#include "pvue/view_frame.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace pyra::test {


Viewport::Viewport ( QWidget *parent ) : QWidget( parent )
{
	setFocusPolicy( Qt::StrongFocus );
	setMinimumSize( fontMetrics().horizontalAdvance( QLatin1Char( 'M' ) ) * 24,
		fontMetrics().lineSpacing() * 12 );
	setAccessibleName( tr( "Slide viewport" ) );
	setMouseTracking( true );
	setToolTip( tr( "Drag to pan; wheel or +/- to zoom; F to fit; 1 for native size." ) );
}


double Viewport::device_width () const
{
	return std::max( 1.0, width() * devicePixelRatioF() );
}


double Viewport::device_height () const
{
	return std::max( 1.0, height() * devicePixelRatioF() );
}


void Viewport::set_plane ( const QRectF &bounds, double native_mpp, bool preserve_view )
{
	plane_ = { bounds.x(), bounds.y(), bounds.width(), bounds.height(), native_mpp };
	has_plane_ = !bounds.isEmpty();
	image_ = {};
	overview_ = {};
	if (preserve_view)
		changed();
	else
		fit();
	update();
}


void Viewport::set_frame ( const QImage &image, const QRectF &rect )
{
	image_ = image;
	image_rect_ = rect;
	frame_pending_ = true;
	update();
}


void Viewport::set_overview ( const QImage &image )
{
	overview_ = image;
	update();
}


QRectF Viewport::view_rect () const
{
	const auto extent = QSizeF( device_width() * view_.mpp, device_height() * view_.mpp );
	return QRectF( QPointF( view_.cx, view_.cy ) - QPointF( extent.width() / 2, extent.height() / 2 ), extent );
}


QPointF Viewport::clamped_center ( QPointF metric ) const
{
	const auto view = pyra::pvue::nav_clamp( { metric.x(), metric.y(), view_.mpp }, plane_, device_width(),
		device_height() );
	return { view.cx, view.cy };
}


void Viewport::set_view ( const pyra::pvue::NavView &view )
{
	view_ = view;
	changed();
}


void Viewport::changed ()
{
	if (!has_plane_)
		return;
	view_ = pyra::pvue::nav_constrain( view_, plane_, device_width(), device_height() );
	update();
	emit view_changed();
}


void Viewport::fit ()
{
	if (has_plane_)
		set_view( pyra::pvue::nav_fit( plane_, device_width(), device_height() ) );
}


void Viewport::native_size ()
{
	if (has_plane_)
		set_view( pyra::pvue::nav_native( view_, plane_, device_width(), device_height() ) );
}


void Viewport::zoom ( double factor, QPointF anchor )
{
	if (!has_plane_)
		return;
	const auto offset = ( anchor - QPointF( width() / 2.0, height() / 2.0 ) ) * devicePixelRatioF();
	set_view( pyra::pvue::nav_zoom( view_, plane_, device_width(), device_height(), factor, offset.x(), offset.y() ) );
}


void Viewport::zoom_steps ( double steps, QPointF anchor )
{
	zoom( pyra::pvue::nav_wheel_factor( zoom_step_, steps ), anchor );
}


void Viewport::pan ( QPointF pixels )
{
	if (!has_plane_)
		return;
	const auto device = pixels * devicePixelRatioF();
	set_view( pyra::pvue::nav_pan( view_, plane_, device_width(), device_height(), device.x(), device.y() ) );
}


void Viewport::center_on ( QPointF metric )
{
	set_view( { metric.x(), metric.y(), view_.mpp } );
}


// The overview under the frame: the view area no frame covers yet - after a
// jump, a pan's new edge, a zoom out - shows the coarse image, as ViewW's page
// does. Only the overview's part inside the view is drawn.
void Viewport::paintEvent ( QPaintEvent * )
{
	auto painter = QPainter( this );
	painter.fillRect( rect(), palette().dark() );
	if (image_.isNull() && overview_.isNull()) {
		painter.setPen( palette().brightText().color() );
		painter.drawText( rect(), Qt::AlignCenter, tr( "Open a slide to begin" ) );
		return;
	}
//
// Pvue's backdrop and placement rules (view_frame.h), which ViewW's page draws
// by too; they give device pixels, the painter takes logical ones.
	const auto world = view_rect();
	const auto view = pyra::pvue::ViewRect{ world.x(), world.y(), world.width(), world.height(), view_.mpp };
	const auto dpr = devicePixelRatioF();
	const auto logical = [dpr] ( const pyra::pvue::PixelRect &device ) {
		return QRectF( device.x / dpr, device.y / dpr, device.width / dpr, device.height / dpr );
	};
	if (!overview_.isNull()) {
		const auto backdrop = pyra::pvue::backdrop_rects( { plane_.x, plane_.y, plane_.width, plane_.height, 0 },
			overview_.width(), overview_.height(), view );
		if (backdrop.shown) {
			const auto &source = backdrop.source;
			painter.setRenderHint( QPainter::SmoothPixmapTransform, true );
			painter.drawImage( logical( backdrop.target ), overview_,
				QRectF( source.x, source.y, source.width, source.height ) );
		}
	}
	if (!image_.isNull()) {
// Smooth when zoomed out; past 1:1 the source pixels show as they are, as on the page.
		painter.setRenderHint( QPainter::SmoothPixmapTransform, view_.mpp > plane_.native_mpp );
		const auto frame = pyra::pvue::ViewRect{ image_rect_.x(), image_rect_.y(), image_rect_.width(),
			image_rect_.height(), view_.mpp };
		painter.drawImage( logical( pyra::pvue::placed_rect( frame, view ) ), image_ );
	}
	painter.end();
	if (frame_pending_ && !image_.isNull()) {
		frame_pending_ = false;
		emit frame_shown();
	}
}


void Viewport::resizeEvent ( QResizeEvent * )
{
	changed();
}


void Viewport::mousePressEvent ( QMouseEvent *event )
{
	if (event->button() == Qt::LeftButton) {
		dragging_ = true;
		last_mouse_ = event->position();
		setCursor( Qt::ClosedHandCursor );
		setFocus();
	}
}


void Viewport::mouseMoveEvent ( QMouseEvent *event )
{
	if (has_plane_)
		emit pointer_moved( view_rect().topLeft() + event->position() * devicePixelRatioF() * view_.mpp );
	if (dragging_) {
		pan( event->position() - last_mouse_ );
		last_mouse_ = event->position();
	}
}


void Viewport::mouseReleaseEvent ( QMouseEvent *event )
{
	if (event->button() == Qt::LeftButton) {
		dragging_ = false;
		unsetCursor();
		changed();
	}
}


void Viewport::wheelEvent ( QWheelEvent *event )
{
	zoom_steps( -event->angleDelta().y() / pyra::pvue::kWheelDeltaPerNotch, event->position() );
	event->accept();
}


void Viewport::keyPressEvent ( QKeyEvent *event )
{
	const auto step_x = width() * pyra::pvue::kKeyPanFraction;
	const auto step_y = height() * pyra::pvue::kKeyPanFraction;
	switch (event->key()) {
	case Qt::Key_F: fit(); break;
	case Qt::Key_1: native_size(); break;
	case Qt::Key_Plus: case Qt::Key_Equal: zoom_steps( -1, rect().center() ); break;
	case Qt::Key_Minus: zoom_steps( 1, rect().center() ); break;
	case Qt::Key_Left: pan( { step_x, 0 } ); break;
	case Qt::Key_Right: pan( { -step_x, 0 } ); break;
	case Qt::Key_Up: pan( { 0, step_y } ); break;
	case Qt::Key_Down: pan( { 0, -step_y } ); break;
	default: QWidget::keyPressEvent( event ); return;
	}
	event->accept();
}

} // namespace pyra::test
