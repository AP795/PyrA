// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

// The window's image tools: contrast, the pixel under the pointer, the slide
// label, and a slide dropped on the window. All work on what the evaluator holds
// of the shown view, on the worker thread, one request of a kind at a time: while
// one runs, only the latest wish is kept.

#include "viewer_window.h"

#include "contrast_widget.h"
#include "label_widget.h"
#include "minimap.h"
#include "viewport.h"

#include <QComboBox>
#include <QDebug>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QLabel>
#include <QMimeData>
#include <QStatusBar>
#include <QUrl>

namespace pyra::test {

namespace {

// The one local file a drop carries, or nothing.
QString dropped_file ( const QMimeData *data )
{
	const auto urls = data->urls();
	if (urls.size() != 1 || !urls.front().isLocalFile())
		return {};
	const auto path = urls.front().toLocalFile();
	return QFileInfo( path ).isFile() ? path : QString{};
}

} // namespace


bool ViewerWindow::can_open () const
{
	return !closing_ && !opening_ && !recording_ && !replaying_ && !stopping_;
}


void ViewerWindow::dragEnterEvent ( QDragEnterEvent *event )
{
	if (!can_open() || dropped_file( event->mimeData() ).isEmpty()) {
		event->ignore();
		return;
	}
// A copy whatever the source proposes: a move would let it delete the slide.
	event->setDropAction( Qt::CopyAction );
	event->accept();
}


void ViewerWindow::dropEvent ( QDropEvent *event )
{
	const auto path = dropped_file( event->mimeData() );
	if (!can_open() || path.isEmpty()) {
		event->ignore();
		return;
	}
	event->setDropAction( Qt::CopyAction );
	event->accept();
	open( path, reader_options_ );
}


pyra::pvue::Contrast ViewerWindow::view_contrast () const
{
	const auto index = view_;
	if (index < 0 || std::size_t( index ) >= plane_info_.size())
		return {};
	const auto found = contrasts_.find( plane_info_[index].plane.channel );
	return found == contrasts_.end() ? pyra::pvue::Contrast{} : found->second;
}


// The controls of the selected plane; its focal positions share one contrast.
void ViewerWindow::show_contrast_controls ()
{
	const auto index = view_;
	if (index >= 0 && std::size_t( index ) < plane_info_.size())
		contrast_->set_contrast( view_contrast(), plane_info_[index].contrast );
}


void ViewerWindow::contrast_changed ()
{
	const auto index = view_;
	if (index < 0 || std::size_t( index ) >= plane_info_.size())
		return;
	contrasts_[plane_info_[index].plane.channel] = contrast_->contrast();
	recolour_view();
	overview_delay_.start();
}


// Brings the shown image to the wished contrast from the samples the evaluator
// holds; when it holds others, the view is rendered again.
void ViewerWindow::recolour_view ()
{
	if (recolouring_ || !shown_request_ || closing_ || opening_ || replaying_)
		return;
	const auto contrast = view_contrast();
	if (shown_contrast_ == contrast)
		return;
	recolouring_ = true;
	QMetaObject::invokeMethod( worker_, [this, shown = *shown_request_, contrast, generation = generation_] {
		auto frame = evaluator_->recolour( shown, contrast );
		QMetaObject::invokeMethod( this, [this, frame = std::move( frame ), shown, generation] {
			recolouring_ = false;
			if (generation == generation_ && shown_request_ == shown) {
				if (frame.image.isNull()) {
					shown_request_.reset();
					displayed_request_.reset();
					if (!debounce_.isActive())
						debounce_.start();
				} else {
					viewport_->set_frame( frame.image, frame.request.xywh );
					shown_contrast_ = frame.contrast;
				}
			}
			recolour_view();
		} );
	} );
}


// The overview follows once the contrast has rested (kContrastOverviewDelayMs).
void ViewerWindow::recolour_overview ()
{
	const auto index = view_;
	if (closing_ || opening_ || replaying_ || overview_loading_ || index < 0 ||
		std::size_t( index ) >= plane_info_.size() || overview_contrast_ == view_contrast())
	{
		return;
	}
	QMetaObject::invokeMethod( worker_, [this, plane = plane_info_[index].plane, contrast = view_contrast(),
		generation = generation_] {
		auto overview = evaluator_->recolour_overview( plane, contrast );
		QMetaObject::invokeMethod( this, [this, overview = std::move( overview ), generation] {
			if (generation != generation_ || overview.image.isNull())
				return;
			minimap_->set_overview( overview.image );
			viewport_->set_overview( overview.image );
			overview_contrast_ = overview.contrast;
		} );
	} );
}


void ViewerWindow::auto_contrast ()
{
	const auto view = current_view();
	if (!view || closing_ || opening_ || replaying_)
		return;
	QMetaObject::invokeMethod( worker_, [this, view = *view, contrast = view_contrast(), generation = generation_] () mutable {
		const auto found = evaluator_->auto_contrast( view, &contrast );
		QMetaObject::invokeMethod( this, [this, found, contrast, generation] {
			if (generation != generation_)
				return;
			if (!found) {
				statusBar()->showMessage( QString::fromUtf8(
					pyra::pvue::view_text( pyra::pvue::ViewText::AutoUnavailable ) ) );
				return;
			}
			contrast_->set_contrast( contrast );
			contrast_changed();
		} );
	} );
}


// The sample under the pointer. The evaluator looks it up in the shown view, so
// the caches and their figures are left alone.
void ViewerWindow::read_pixel ()
{
	const auto index = view_;
	if (!pointer_ || closing_ || opening_ || replaying_ || index < 0 || std::size_t( index ) >= plane_info_.size()) {
		pixel_readout_->clear();
		return;
	}
	if (reading_pixel_) {
		pixel_wanted_ = true;
		return;
	}
	reading_pixel_ = true;
	pixel_wanted_ = false;
	QMetaObject::invokeMethod( worker_, [this, plane = plane_info_[index].plane, metric = *pointer_,
		generation = generation_] {
		const auto text = evaluator_->pixel_text( plane, metric );
		QMetaObject::invokeMethod( this, [this, text, generation] {
			reading_pixel_ = false;
			if (generation == generation_)
				pixel_readout_->setText( text );
			if (pixel_wanted_)
				read_pixel();
		} );
	} );
}


// Read once the slide's first view is on its way to the screen.
void ViewerWindow::load_label ()
{
	label_wanted_ = false;
	QMetaObject::invokeMethod( worker_, [this, path = last_loaded_image_] {
		auto label = evaluator_->label();
		QMetaObject::invokeMethod( this, [this, label = std::move( label ), path] {
			if (opening_ || label_wanted_ || path != last_loaded_image_)
				return;
			if (!label.error.isEmpty())
				qWarning().noquote() << "Label:" << label.error;
			label_->set_label( label );
		} );
	} );
}

} // namespace pyra::test
