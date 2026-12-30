// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "render_evaluator.h"

#include "pvue/view_entries.h"
#include "pvue/view_frame.h"

#include <QDateTime>
#include <QFileInfo>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <exception>
#include <numeric>
#include <stdexcept>
#include <string>
#include <utility>

namespace pyra::test {
namespace {

using Clock = std::chrono::steady_clock;

double elapsed_ms ( Clock::time_point start )
{
	return std::chrono::duration<double, std::milli>( Clock::now() - start ).count();
}


// The frame's RGBA8 pixels in an image that owns them: the frame is reused.
QImage display_image ( const pyra::pvue::Frame &frame )
{
	auto image = QImage( int( frame.width ), int( frame.height ), QImage::Format_RGBX8888 );
	if (image.isNull())
		return {};
	const auto row_bytes = size_t( frame.width ) * 4;
	for (auto y = 0u; y < frame.height; ++y)
		std::memcpy( image.scanLine( int( y ) ), frame.rgba.data() + y * row_bytes, row_bytes );
	return image;
}


pyra::pvue::ViewRect view_rect ( const RenderRequest &request )
{
	return { request.xywh.x(), request.xywh.y(), request.xywh.width(), request.xywh.height(), request.mpp };
}

} // namespace


RenderRequest prepare_view_request ( const RenderRequest &view, int halo_percent,
	const std::optional<pyra::pvue::HaloFailure> &failure )
{
	if (!valid_render_request( view ))
		return view;
	const auto rect = pyra::pvue::view_request( view_rect( view ), std::clamp( halo_percent, 0, kViewHaloMaxPercent ),
		failure );
	auto prepared = view;
	prepared.xywh = QRectF( rect.x_um, rect.y_um, rect.width_um, rect.height_um );
	return prepared;
}


bool view_request_halo_retry ( const RenderRequest &incomplete, const RenderRequest &view )
{
	return valid_render_request( incomplete ) && valid_render_request( view ) &&
		incomplete.plane == view.plane && pyra::pvue::halo_retry( view_rect( incomplete ), view_rect( view ) );
}


bool view_request_is_covered ( const RenderRequest &prepared, const RenderRequest &view )
{
	return valid_render_request( prepared ) && valid_render_request( view ) &&
		prepared.plane == view.plane && pyra::pvue::view_covered( view_rect( prepared ), view_rect( view ) );
}


bool view_request_needs_refresh ( const RenderRequest &prepared, const RenderRequest &view )
{
	return !( valid_render_request( prepared ) && valid_render_request( view ) &&
		prepared.plane == view.plane && pyra::pvue::view_served( view_rect( prepared ), view_rect( view ) ) );
}


QString reader_settings_text ( const pyra_context_options &options )
{
	const auto limits = options.backend == PYRA_BACKEND_NATIVE
		? QStringLiteral( "TBF cache: %1 MiB; PBF cache: %2 MiB; decoder threads: %3\n" )
			.arg( double( options.compressed_cache_bytes ) / kBytesPerMiB )
			.arg( double( options.decoded_cache_bytes ) / kBytesPerMiB ).arg( options.decode_threads )
		: QStringLiteral( "PBF cache: %1 MiB; row-band threads: %2; TBF control unavailable in OpenSlide.\n" )
			.arg( double( options.decoded_cache_bytes ) / kBytesPerMiB ).arg( options.decode_threads );
	const auto topology = options.backend == PYRA_BACKEND_NATIVE
		? ( options.cache_topology == PYRA_CACHE_PER_LEVEL ? QStringLiteral( "Level" ) : QStringLiteral( "Arena" ) )
		: QStringLiteral( "OpenSlide (Arena/Level unavailable)" );
	return limits + QStringLiteral( "Cache type: %1\n" ).arg( topology );
}


pyra_context_stats unknown_lookups ()
{
	auto stats = pyra_context_stats{};
	stats.struct_size = sizeof( stats );
	stats.compressed_cache_hits = stats.compressed_cache_misses = PYRA_STAT_UNAVAILABLE;
	stats.decoded_cache_hits = stats.decoded_cache_misses = PYRA_STAT_UNAVAILABLE;
	return stats;
}


QString cache_report_text ( const pyra_context_options &options, const pyra_context_stats &stats )
{
	const auto ratio = [] ( uint64_t hits, uint64_t misses ) {
		if (hits == PYRA_STAT_UNAVAILABLE || misses == PYRA_STAT_UNAVAILABLE)
			return QStringLiteral( "N/A (unavailable)" );
		if (hits == 0 && misses == 0)
			return QStringLiteral( "N/A (no lookups)" );
		const auto lookups = double( hits ) + double( misses );
		return QStringLiteral( "%1% (%2 hits, %3 misses)" )
			.arg( 100.0 * double( hits ) / lookups, 0, 'f', 1 )
			.arg( qulonglong( hits ) ).arg( qulonglong( misses ) );
	};
	return QStringLiteral( "TBF cache hit ratio: %1\nPBF cache hit ratio: %2\n" )
		.arg( ratio( stats.compressed_cache_hits, stats.compressed_cache_misses ) )
		.arg( options.backend == PYRA_BACKEND_NATIVE && options.decoded_cache_bytes == 0
			? QStringLiteral( "N/A (disabled)" ) : ratio( stats.decoded_cache_hits, stats.decoded_cache_misses ) );
}


QString ReplayReport::text () const
{
	const auto output_text = minimum_output.isEmpty() ? QStringLiteral( "Rendered size: N/A\n" ) :
		minimum_output == maximum_output
		? QStringLiteral( "Rendered size: %1 × %2 px\n" ).arg( minimum_output.width() ).arg( minimum_output.height() )
		: QStringLiteral( "Rendered size: width %1–%2 px; height %3–%4 px\n" )
			.arg( minimum_output.width() ).arg( maximum_output.width() )
			.arg( minimum_output.height() ).arg( maximum_output.height() );
	return QStringLiteral( "Recorded on: %1\nBackend: %2\nOpen: %3 ms\n" )
		.arg( recorded_on.isEmpty() ? QStringLiteral( "N/A" ) : recorded_on, backend ).arg( open_ms, 0, 'f', 3 ) +
		reader_settings_text( options ) + output_text +
		QStringLiteral( "Cache lookups during this replay:\n" ) + cache_report_text( options, cache ) +
		QStringLiteral( "Replay: existing slide/cache state retained\n" ) +
		QString::fromStdString( pyra::pvue::replay_run_text( { recorded, timing, failed, incomplete, cancelled, wall_ms } ) ) +
		QStringLiteral(
		"Render timing covers the C API calls (backend decoding, sampling, output copy)\n"
		"and Pvue's display conversion, with the R, G and B renders and their composition for a colour view;\n"
		"excludes the Qt image copy and painting.\n"
		"Cache limits apply per context; one C API call at a time.\n"
		"Opening and the GUI overview/view can warm caches.\n"
		"Reopening resets the library context, not the OS file cache.\n%1" ).arg( error );
}


RenderEvaluator::RenderEvaluator ( pyra_backend backend )
	: RenderEvaluator( reader_options( backend ) )
{
}


RenderEvaluator::RenderEvaluator ( const pyra_context_options &options )
	: options_( options )
{
	auto error = pyra_error{};
	if (pyra_context_create( &options, &context_, &error ) != PYRA_OK)
		throw std::runtime_error( error.message );
	auto info = pyra_backend_info{ sizeof( pyra_backend_info ), 0, nullptr, nullptr };
	if (pyra_get_backend_info( options.backend, &info, &error ) == PYRA_OK)
		backend_description_ = QStringLiteral( "%1 %2" ).arg( QString::fromUtf8( info.name ),
			QString::fromUtf8( info.version ) );
}


RenderEvaluator::~RenderEvaluator ()
{
	if (wsi_)
		pyra_close( wsi_, nullptr );
	pyra_context_destroy( context_, nullptr );
}


OpenInfo RenderEvaluator::open ( const QString &path, pyra_backend backend )
{
	auto options = options_;
	options.backend = backend;
	return open( path, options );
}


OpenInfo RenderEvaluator::open ( const QString &path, const pyra_context_options &options )
{
	auto info = OpenInfo{};
	try {
		auto candidate = RenderEvaluator( options );
		const auto start = Clock::now();
		info = candidate.load( path );
		info.open_ms = elapsed_ms( start );
		info.backend = candidate.backend_description_;
		if (!info.error.isEmpty())
			return info;
		const auto canonical = QFileInfo( path ).canonicalFilePath();
// The held frames borrow the closing slide's colour profile.
		view_ = {};
		overview_ = {};
		std::swap( context_, candidate.context_ );
		std::swap( wsi_, candidate.wsi_ );
		options_ = options;
		last_view_level_ = -1;
		planes_ = std::move( candidate.planes_ );
		descs_ = std::move( candidate.descs_ );
		gallery_ = candidate.gallery_;
		path_ = canonical;
		backend_description_ = info.backend;
		open_ms_ = info.open_ms;
		recording_ = false;
// The recording is kept whatever the slide; it replays only where it fits.
		mismatch_ = recording_fits( recording(), planes_ );
		info.recorded = recorded_.size();
		info.recording_mismatch = mismatch_;
	} catch (const std::exception &error) {
		info.error = QString::fromUtf8( error.what() );
	}
	return info;
}


OpenInfo RenderEvaluator::load ( const QString &path )
{
	recording_ = false;
	recorded_.clear();
	planes_.clear();
	view_ = {};
	overview_ = {};
	if (wsi_)
		pyra_close( std::exchange( wsi_, nullptr ), nullptr );
	auto info = OpenInfo{};
	auto error = pyra_error{};
	const auto utf8 = path.toUtf8();
	if (pyra_open( context_, utf8.constData(), &wsi_, &error ) != PYRA_OK) {
		info.error = QString::fromUtf8( error.message );
		return info;
	}
	auto count = uint32_t{};
	if (pyra_get_plane_count( wsi_, &count, &error ) != PYRA_OK) {
		info.error = QString::fromUtf8( error.message );
		return info;
	}
	for (uint32_t i = 0; i < count; ++i) {
		auto plane = pyra_plane_info{};
		plane.struct_size = sizeof( plane );
		if (pyra_get_plane_info( wsi_, i, &plane, &error ) != PYRA_OK)
			continue;
		const auto z_is_index = !std::isfinite( plane.z_um );
		info.planes.push_back( { { QString::fromUtf8( plane.channel ), z_is_index ? double( i ) : plane.z_um },
			QRectF( plane.bounds.x_um, plane.bounds.y_um, plane.bounds.width_um, plane.bounds.height_um ),
			float( plane.native_mpp ), i, plane.pixel_format, plane.max_sample_value, z_is_index, false, {} } );
	}
	info.metadata = QStringLiteral( "%1\n\n" ).arg( path );
	if (pyra_get_property_count( wsi_, &count, &error ) != PYRA_OK) {
		info.error = QString::fromUtf8( error.message );
		return info;
	}
	for (uint32_t i = 0; i < count; ++i) {
		auto property = pyra_property{};
		if (pyra_get_property( wsi_, i, &property, &error ) == PYRA_OK) {
			info.metadata += QString::fromUtf8( property.key ) + QStringLiteral( " = " ) +
				QString::fromUtf8( property.value ) + QLatin1Char( '\n' );
			if (std::strcmp( property.key, "pyra.default-plane-index" ) == 0) {
				auto valid = false;
				const auto index = QString::fromUtf8( property.value ).toInt( &valid );
				if (valid && index >= 0 && std::size_t( index ) < info.planes.size())
					info.default_plane_index = index;
			}
		}
	}
	if (info.planes.empty()) {
		info.error = QStringLiteral( "No renderable image planes were found." );
		return info;
	}
	auto reason = std::string{};
	if (!pyra::pvue::slide_planes( wsi_, &descs_, &gallery_, &reason )) {
		info.error = QString::fromStdString( reason );
		return info;
	}
	add_colour_planes( &info );
	if (!info.error.isEmpty())
		return info;
	planes_ = info.planes;
	return info;
}


// The plane list is Pvue's (view_entries), as ViewW's: the slide's colour
// composites first, one per focal plane with its R plane's geometry, then every
// plane, with their channels and the entry a first open selects.
void RenderEvaluator::add_colour_planes ( OpenInfo *info ) const
{
	const auto planes = std::move( info->planes );
	info->views = pyra::pvue::view_entries( descs_, gallery_, planes[info->default_plane_index].index );
	info->planes.clear();
	for (const auto &view : info->views.entries) {
		const auto reference = std::find_if( planes.begin(), planes.end(), [&view] ( const auto &plane ) {
			return plane.index == view.reference;
		} );
		if (reference == planes.end()) {
			info->error = QStringLiteral( "The slide's plane list is inconsistent." );
			return;
		}
		auto entry = *reference;
		entry.icc_available = view.icc_available;
		entry.contrast = view.contrast;
		if (view.display) {
			entry.plane = { QString::fromUtf8( kColourChannel ), reference->plane.zlevel, true };
			entry.pixel_format = PYRA_PIXEL_RGB8;
			entry.max_sample_value = 255;
		}
		info->planes.push_back( std::move( entry ) );
	}
	info->default_plane_index = int( info->views.preferred );
}


RenderResult RenderEvaluator::render ( const RenderRequest &request, bool display,
	const pyra::pvue::Contrast &contrast )
{
	return render_frame( request, display, RenderPurpose::Viewport, contrast, &view_ );
}


RenderResult RenderEvaluator::overview ( const PlaneSelection &plane, const pyra::pvue::Contrast &contrast )
{
	const auto found = std::find_if( planes_.begin(), planes_.end(), [&] ( const auto &info ) {
		return info.plane == plane;
	} );
	if (!wsi_ || found == planes_.end()) {
		auto result = RenderResult{};
		result.error = QStringLiteral( "No overview geometry is available for this plane." );
		return result;
	}
	const auto &rect = found->bounds;
	const auto overview = pyra::pvue::overview_view( { rect.x(), rect.y(), rect.width(), rect.height(), 0 } );
	return render_frame( { rect, overview.mpp, plane }, true, RenderPurpose::Overview, contrast, &overview_ );
}


RenderResult RenderEvaluator::recolour_held ( HeldFrame *held, const pyra::pvue::Contrast &contrast )
{
	auto result = RenderResult{};
	result.request = *held->request;
	result.contrast = contrast;
	result.incomplete = !held->frame.content.complete;
	result.output = QSize( int( held->frame.width ), int( held->frame.height ) );
	const auto start = Clock::now();
	if (!pyra::pvue::recolour_frame( &held->frame, contrast ))
		return result;
	result.render_ms = elapsed_ms( start );
	result.image = display_image( held->frame );
	return result;
}


RenderResult RenderEvaluator::recolour ( const RenderRequest &shown, const pyra::pvue::Contrast &contrast )
{
	return view_.request == shown ? recolour_held( &view_, contrast ) : RenderResult{};
}


RenderResult RenderEvaluator::recolour_overview ( const PlaneSelection &plane, const pyra::pvue::Contrast &contrast )
{
	return overview_.request && overview_.request->plane == plane ? recolour_held( &overview_, contrast )
		: RenderResult{};
}


bool RenderEvaluator::auto_contrast ( const RenderRequest &visible, pyra::pvue::Contrast *contrast ) const
{
	return view_.request && view_.request->plane == visible.plane &&
		pyra::pvue::frame_auto_contrast( view_.frame, view_rect( visible ), contrast );
}


QString RenderEvaluator::pixel_text ( const PlaneSelection &plane, QPointF metric ) const
{
	return view_.request && view_.request->plane == plane
		? QString::fromStdString( pyra::pvue::frame_pixel_text( view_.frame, metric.x(), metric.y() ) ) : QString{};
}


SlideLabel RenderEvaluator::label () const
{
	auto result = SlideLabel{};
	auto width = uint32_t{};
	auto height = uint32_t{};
	auto kind = pyra_label_kind( PYRA_LABEL_NONE );
	auto error = pyra_error{};
	const auto failed = [&] {
		result.error = QString::fromUtf8( error.message );
		return result;
	};
	if (!wsi_)
		return result;
	if (pyra_get_label_image( wsi_, nullptr, &width, &height, &kind, &error ) != PYRA_OK)
		return failed();
	if (kind == PYRA_LABEL_NONE)
		return result;
	auto image = QImage( int( width ), int( height ), QImage::Format_RGB888 );
	if (image.isNull()) {
		result.error = QStringLiteral( "Unable to allocate the label image." );
		return result;
	}
	const auto stride = size_t( image.bytesPerLine() );
	const auto target = pyra_image_buffer{ sizeof( pyra_image_buffer ), PYRA_PIXEL_RGB8, image.bits(),
		stride * height, stride };
	if (pyra_get_label_image( wsi_, &target, &width, &height, &kind, &error ) != PYRA_OK)
		return failed();
	result.image = std::move( image );
	result.macro = kind == PYRA_LABEL_MACRO;
	return result;
}


RenderResult RenderEvaluator::render_frame ( const RenderRequest &request, bool display, RenderPurpose purpose,
	const pyra::pvue::Contrast &contrast, HeldFrame *held )
{
	auto result = RenderResult{};
	result.request = request;
	result.contrast = contrast;
	held->request.reset();
	if (!wsi_ || !valid_render_request( request )) {
		result.error = QStringLiteral( "No open slide or invalid render rectangle/mpp." );
		return result;
	}
	const auto plane = std::find_if( planes_.begin(), planes_.end(), [&] ( const auto &info ) {
		return info.plane == request.plane;
	} );
	if (plane == planes_.end()) {
		result.error = QStringLiteral( "The requested channel/Z plane does not exist." );
		return result;
	}
	auto native = pyra_image_request{ sizeof( pyra_image_request ), plane->index,
		{ request.xywh.x(), request.xywh.y(), request.xywh.width(), request.xywh.height() }, request.mpp };
	auto layout = pyra_image_layout{};
	layout.struct_size = sizeof( layout );
	auto error = pyra_error{};
	if (pyra_get_image_layout( wsi_, &native, &layout, &error ) != PYRA_OK) {
		result.error = QString::fromUtf8( error.message );
		return result;
	}
	if (layout.width > kMaxRenderEdge || layout.height > kMaxRenderEdge) {
		result.error = QStringLiteral( "Requested raster exceeds the viewer limit." );
		return result;
	}
	result.output = QSize( int( layout.width ), int( layout.height ) );
	if (recording_ && purpose == RenderPurpose::Viewport)
		recorded_.push_back( request );
	try {
		const auto recipe = plane->plane.display ? pyra::pvue::display_recipe( descs_, gallery_, plane->index )
			: pyra::pvue::DisplayRecipe{ pyra::pvue::DisplayKind::None, { plane->index } };
		const auto view = pyra::pvue::ViewRect{ request.xywh.x(), request.xywh.y(), request.xywh.width(),
			request.xywh.height(), request.mpp };
		auto reason = std::string{};
		const auto start = Clock::now();
		const auto status = pyra::pvue::render_display( wsi_, recipe, view, &held->frame, &reason,
			apply_icc_ && plane->icc_available, contrast );
		result.render_ms = elapsed_ms( start );
		if (purpose != RenderPurpose::Overview && options_.backend == PYRA_BACKEND_NATIVE) {
			auto usage = pyra_cache_usage{};
			usage.struct_size = sizeof( usage );
			if (pyra_get_cache_usage( wsi_, -1, &usage, nullptr ) == PYRA_OK && usage.level_index >= 0)
				last_view_level_ = usage.level_index;
		}
		result.incomplete = status == PYRA_INCOMPLETE;
		if (status != PYRA_OK && status != PYRA_INCOMPLETE) {
			result.error = QString::fromStdString( reason );
			return result;
		}
		held->request = request;
		if (display) {
			result.image = display_image( held->frame );
			if (result.image.isNull())
				result.error = QStringLiteral( "Unable to allocate the display image." );
		}
	} catch (const std::exception &exception) {
		result.error = QString::fromUtf8( exception.what() );
	}
	return result;
}


void RenderEvaluator::record ()
{
	recorded_.clear();
	recorded_planes_ = planes_;
	recorded_source_ = path_;
	mismatch_.clear();
	recording_ = wsi_ != nullptr;
}


ViewerRecording RenderEvaluator::recording () const
{
	return { recorded_source_, recorded_planes_, recorded_ };
}


CacheUsage RenderEvaluator::cache_usage () const
{
	auto usage = CacheUsage{};
	usage.options = options_;
	usage.image_open = wsi_ != nullptr;
	auto stats = pyra_context_stats{};
	stats.struct_size = sizeof( stats );
	if (pyra_context_get_stats( context_, &stats, nullptr ) == PYRA_OK)
		usage.stats = stats;
	auto occupancy = pyra_cache_usage{};
	occupancy.struct_size = sizeof( occupancy );
	if (wsi_ && options_.backend == PYRA_BACKEND_NATIVE &&
		pyra_get_cache_usage( wsi_, last_view_level_, &occupancy, nullptr ) == PYRA_OK)
		usage.occupancy = occupancy;
	return usage;
}


bool RenderEvaluator::clear_cache ( uint32_t caches )
{
	return wsi_ && pyra_clear_cache( wsi_, caches, nullptr, nullptr ) == PYRA_OK;
}


QString RenderEvaluator::restore_recording ( const ViewerRecording &saved )
{
	if (!wsi_)
		return QStringLiteral( "Open an image before restoring recorded positions." );
	const auto error = validate_recording( saved );
	if (!error.isEmpty())
		return error;
	recorded_ = saved.requests;
	recorded_planes_ = saved.planes;
	recorded_source_ = saved.source;
	recording_ = false;
	mismatch_ = recording_fits( saved, planes_ );
	return {};
}


std::size_t RenderEvaluator::stop ()
{
	recording_ = false;
	return recorded_.size();
}


ReplayReport RenderEvaluator::replay ()
{
	recording_ = false;
	auto report = ReplayReport{};
	report.options = options_;
	report.backend = backend_description_;
	report.open_ms = open_ms_;
	report.recorded = recorded_.size();
	report.recorded_on = recorded_source_;
	if (!wsi_ || recorded_.empty()) {
		report.error = QStringLiteral( "Record at least one render on the currently open slide first." );
		return report;
	}
	if (!mismatch_.isEmpty()) {
		report.error = QStringLiteral( "The recording does not fit this slide: %1." ).arg( mismatch_ );
		return report;
	}
	auto times = std::vector<double>{};
	times.reserve( recorded_.size() );
	auto before = pyra_context_stats{};
	before.struct_size = sizeof( before );
	const auto have_before = pyra_context_get_stats( context_, &before, nullptr ) == PYRA_OK;
// The view on screen keeps its samples. A replay runs at the default contrast,
// whatever the viewer shows, so its timings compare with any other run's.
	auto scratch = HeldFrame{};
	const auto start = Clock::now();
	for (auto i = std::size_t{ 0 }; i < recorded_.size(); ++i) {
		if (cancel_.load( std::memory_order_relaxed )) {
			report.cancelled = true;
			break;
		}
		auto frame = render_frame( recorded_[i], i + 1 == recorded_.size(), RenderPurpose::Replay, {}, &scratch );
		if (!frame.output.isEmpty()) {
			report.minimum_output = report.minimum_output.isEmpty() ? frame.output : report.minimum_output.boundedTo( frame.output );
			report.maximum_output = report.maximum_output.expandedTo( frame.output );
		}
		times.push_back( frame.render_ms );
		report.failed += !frame.error.isEmpty();
		report.incomplete += frame.incomplete;
		if (!frame.error.isEmpty() && report.error.isEmpty())
			report.error = frame.error;
		if (!frame.image.isNull()) {
			report.last_image = std::move( frame.image );
			report.last_request = frame.request;
		}
	}
	report.wall_ms = elapsed_ms( start );
	auto after = pyra_context_stats{};
	after.struct_size = sizeof( after );
	if (have_before && pyra_context_get_stats( context_, &after, nullptr ) == PYRA_OK) {
		const auto delta = [] ( uint64_t previous, uint64_t current ) {
			return previous == PYRA_STAT_UNAVAILABLE || current == PYRA_STAT_UNAVAILABLE || current < previous
				? PYRA_STAT_UNAVAILABLE : current - previous;
		};
		report.cache.compressed_cache_hits = delta( before.compressed_cache_hits, after.compressed_cache_hits );
		report.cache.compressed_cache_misses = delta( before.compressed_cache_misses, after.compressed_cache_misses );
		report.cache.decoded_cache_hits = delta( before.decoded_cache_hits, after.decoded_cache_hits );
		report.cache.decoded_cache_misses = delta( before.decoded_cache_misses, after.decoded_cache_misses );
	}
	report.timing = summarize_timings( std::move( times ) );
	return report;
}


void RenderEvaluator::cancel_replay () noexcept
{
	cancel_.store( true, std::memory_order_relaxed );
}


void RenderEvaluator::prepare_replay () noexcept
{
	cancel_.store( false, std::memory_order_relaxed );
}

} // namespace pyra::test
