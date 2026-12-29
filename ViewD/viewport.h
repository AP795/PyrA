// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

#include "pvue/view_nav.h"

#include <QImage>
#include <QPointF>
#include <QRectF>
#include <QWidget>

namespace pyra::test {

// The slide view. Navigation is Pvue's (view_nav.h), as ViewW's page: the mpp is
// microns per device pixel, so 1:1 shows one source pixel per physical pixel
// whatever the display's scaling; zooming out stops at the fit, and the
// viewport's edges stay on the plane.
class Viewport : public QWidget {
	Q_OBJECT
public:
	explicit Viewport ( QWidget *parent = nullptr );
	void set_plane ( const QRectF &bounds, double native_mpp, bool preserve_view = false );
	void set_frame ( const QImage &image, const QRectF &rect );
// The plane's overview, drawn under the frame where no frame covers the view yet.
	void set_overview ( const QImage &image );
	void fit ();
	void native_size ();
// `factor` multiplies the mpp about `anchor`, a widget position.
	void zoom ( double factor, QPointF anchor );
	void zoom_steps ( double steps, QPointF anchor );
// The image dragged by `pixels`, widget (logical) pixels.
	void pan ( QPointF pixels );
	void center_on ( QPointF metric );
	QRectF view_rect () const;
// Where center_on( metric ) puts the view's centre: Pvue's clamp keeps the
// viewport's edges on the plane.
	QPointF clamped_center ( QPointF metric ) const;
	double mpp () const { return view_.mpp; }
	double zoom_step () const { return zoom_step_; }
	void set_zoom_step ( double step ) { zoom_step_ = pyra::pvue::nav_zoom_step( step ); }

signals:
	void view_changed ();
// After the first paint of a frame given to set_frame: the frame is on screen.
	void frame_shown ();
// The pointer moved over the view, to this plane position (microns).
	void pointer_moved ( QPointF metric );

protected:
	void paintEvent ( QPaintEvent * ) override;
	void resizeEvent ( QResizeEvent * ) override;
	void mousePressEvent ( QMouseEvent *event ) override;
	void mouseMoveEvent ( QMouseEvent *event ) override;
	void mouseReleaseEvent ( QMouseEvent *event ) override;
	void wheelEvent ( QWheelEvent *event ) override;
	void keyPressEvent ( QKeyEvent *event ) override;

private:
	double device_width () const;
	double device_height () const;
	void set_view ( const pyra::pvue::NavView &view );
	void changed ();
	pyra::pvue::NavPlane plane_;
	pyra::pvue::NavView view_;
	QRectF image_rect_;
	QPointF last_mouse_;
	QImage image_;
	QImage overview_;
	double zoom_step_ = pyra::pvue::kZoomStepDefault;
	bool has_plane_ = false;
	bool dragging_ = false;
	bool frame_pending_ = false;
};

} // namespace pyra::test
