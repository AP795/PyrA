// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "render_evaluator.h"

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


} // namespace


RenderRequest prepare_view_request ( const RenderRequest &view, int halo_percent )
{
	if (!valid_render_request( view ))
		return view;
	const auto width = std::ceil( view.xywh.width() / view.mpp );
	const auto height = std::ceil( view.xywh.height() / view.mpp );
	if (width > kMaxRenderEdge || height > kMaxRenderEdge)
		return view;
	const auto band = std::ceil( width * std::clamp( halo_percent, 0, kViewHaloMaxPercent ) / 100.0 );
	const auto raster_width = width + 2 * std::min( band, std::floor( ( kMaxRenderEdge - width ) / 2 ) );
	const auto raster_height = height + 2 * std::min( band, std::floor( ( kMaxRenderEdge - height ) / 2 ) );
	const auto center = view.xywh.center();
	auto prepared = view;
	const auto size = QSizeF( raster_width * view.mpp, raster_height * view.mpp );
	prepared.xywh = QRectF( center - QPointF( size.width() / 2, size.height() / 2 ), size );
	return prepared;
}


bool view_request_is_covered ( const RenderRequest &prepared, const RenderRequest &view )
{
	return valid_render_request( prepared ) && valid_render_request( view ) &&
		prepared.plane == view.plane && prepared.mpp == view.mpp && prepared.xywh.contains( view.xywh );
}


bool view_request_needs_refresh ( const RenderRequest &prepared, const RenderRequest &view )
{
	if (!view_request_is_covered( prepared, view ))
		return true;
	const auto margin_x = std::max( 0.0, ( prepared.xywh.width() - view.xywh.width() ) / 4 );
	const auto margin_y = std::max( 0.0, ( prepared.xywh.height() - view.xywh.height() ) / 4 );
	return !prepared.xywh.contains( view.xywh.adjusted( -margin_x, -margin_y, margin_x, margin_y ) );
}


TimingStats summarize_timings ( std::vector<double> milliseconds )
{
	auto stats = TimingStats{};
	if (milliseconds.empty())
		return stats;
	std::sort( milliseconds.begin(), milliseconds.end() );
	stats.count = milliseconds.size();
	stats.total_ms = std::accumulate( milliseconds.begin(), milliseconds.end(), 0.0 );
	stats.mean_ms = stats.total_ms / stats.count;
	stats.min_ms = milliseconds.front();
	stats.max_ms = milliseconds.back();
	const auto middle = stats.count / 2;
	stats.median_ms = stats.count % 2 ? milliseconds[middle]
		: ( milliseconds[middle - 1] + milliseconds[middle] ) / 2;
	stats.p95_ms = milliseconds[std::size_t( std::ceil( 0.95 * stats.count ) ) - 1];
	stats.renders_per_second = stats.total_ms > 0 ? 1000.0 * stats.count / stats.total_ms : 0.0;
	return stats;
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
		QStringLiteral( "Cache lookups during this replay:\n" ) + cache_report_text( options, cache ) + QStringLiteral(
		"Replay: existing slide/cache state retained\n"
		"Recorded: %1   Attempted: %2\nFailed: %3   Incomplete: %4\n"
		"Cancelled: %5\n\nRender calls (all attempts):\n"
		"Total: %6 ms\nMean: %7 ms\nMedian: %8 ms\nP95: %9 ms\n"
		"Min / max: %10 / %11 ms\nThroughput: %12 renders/s\n\n"
		"Replay wall time: %13 ms\n"
		"Render timing covers the C API calls (backend decoding, sampling, output copy) and Pvue's display "
		"conversion, with the R, G and B renders and their composition for a colour view; "
		"excludes the Qt image copy and painting.\n"
		"Cache limits apply per context; one C API call at a time.\n"
		"Opening and the GUI overview/view can warm caches. Reopening resets the library context, "
		"not the OS file cache.\n%14" )
		.arg( qulonglong( recorded ) ).arg( qulonglong( timing.count ) )
		.arg( qulonglong( failed ) ).arg( qulonglong( incomplete ) )
		.arg( cancelled ? QStringLiteral( "yes" ) : QStringLiteral( "no" ) )
		.arg( timing.total_ms, 0, 'f', 3 ).arg( timing.mean_ms, 0, 'f', 3 )
		.arg( timing.median_ms, 0, 'f', 3 ).arg( timing.p95_ms, 0, 'f', 3 )
		.arg( timing.min_ms, 0, 'f', 3 ).arg( timing.max_ms, 0, 'f', 3 )
		.arg( timing.renders_per_second, 0, 'f', 2 ).arg( wall_ms, 0, 'f', 3 ).arg( error );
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
		const auto name = QString::fromUtf8( plane.channel );
		const auto z_is_index = !std::isfinite( plane.z_um );
		const auto z = z_is_index ? double( i ) : plane.z_um;
		const auto label = ( z_is_index ? QStringLiteral( "%1 | Z plane %2 | %3 levels" ) :
			QStringLiteral( "%1 | z=%2 µm | %3 levels" ) )
			.arg( name.isEmpty() ? QStringLiteral( "Default" ) : name )
			.arg( z_is_index ? z + 1 : z ).arg( plane.level_count );
		info.planes.push_back( { { name, z },
			QRectF( plane.bounds.x_um, plane.bounds.y_um, plane.bounds.width_um, plane.bounds.height_um ),
			float( plane.native_mpp ), label, i, plane.pixel_format, plane.max_sample_value, z_is_index } );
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
	planes_ = info.planes;
	return info;
}


// The slide's colour composites lead the plane list, one entry per focal plane
// with its R plane's geometry; the one at the default plane's Z (else the first)
// becomes the default, as in ViewW.
void RenderEvaluator::add_colour_planes ( OpenInfo *info ) const
{
	const auto around_default = pyra::pvue::display_recipe( descs_, gallery_,
		info->planes[info->default_plane_index].index );
	auto colour = std::vector<PlaneInfo>{};
	auto preferred = 0;
	for (const auto &composite : pyra::pvue::display_composites( descs_, gallery_ )) {
		const auto reference = std::find_if( info->planes.begin(), info->planes.end(), [&composite] ( const auto &plane ) {
			return plane.index == composite.planes.front();
		} );
		if (reference == info->planes.end())
			continue;
		if (composite.planes == around_default.planes)
			preferred = int( colour.size() );
		auto entry = *reference;
		entry.plane = { QString::fromUtf8( kColourChannel ), reference->plane.zlevel, true };
		entry.label = QStringLiteral( "%1 | %2" ).arg( QString::fromUtf8( kColourChannel ),
			reference->label.section( QStringLiteral( " | " ), 1 ) );
		entry.pixel_format = PYRA_PIXEL_RGB8;
		entry.max_sample_value = 255;
		colour.push_back( std::move( entry ) );
	}
	if (colour.empty())
		return;
	info->planes.insert( info->planes.begin(), colour.begin(), colour.end() );
	info->default_plane_index = preferred;
}


RenderResult RenderEvaluator::render ( const RenderRequest &request, bool display )
{
	return render_frame( request, display, RenderPurpose::Viewport );
}


RenderResult RenderEvaluator::overview ( const PlaneSelection &plane )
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
	const auto mpp = std::max( rect.width(), rect.height() ) / kOverviewEdge;
	return render_frame( { rect, mpp, plane }, true, RenderPurpose::Overview );
}


RenderResult RenderEvaluator::render_frame ( const RenderRequest &request,
	bool display, RenderPurpose purpose )
{
	auto result = RenderResult{};
	result.request = request;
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
		const auto status = pyra::pvue::render_display( wsi_, recipe, view, &frame_, &reason );
		result.render_ms = elapsed_ms( start );
		if (purpose == RenderPurpose::Viewport && options_.backend == PYRA_BACKEND_NATIVE) {
			auto usage = pyra_cache_usage{ sizeof( pyra_cache_usage ) };
			if (pyra_get_cache_usage( wsi_, -1, &usage, nullptr ) == PYRA_OK && usage.level_index >= 0)
				last_view_level_ = usage.level_index;
		}
		result.incomplete = status == PYRA_INCOMPLETE;
		if (status != PYRA_OK && status != PYRA_INCOMPLETE) {
			result.error = QString::fromStdString( reason );
		} else if (display) {
			result.image = display_image( frame_ );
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
	auto stats = pyra_context_stats{ sizeof( pyra_context_stats ) };
	if (pyra_context_get_stats( context_, &stats, nullptr ) == PYRA_OK)
		usage.stats = stats;
	auto occupancy = pyra_cache_usage{ sizeof( pyra_cache_usage ) };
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
	auto before = pyra_context_stats{ sizeof( pyra_context_stats ) };
	const auto have_before = pyra_context_get_stats( context_, &before, nullptr ) == PYRA_OK;
	const auto start = Clock::now();
	for (auto i = std::size_t{ 0 }; i < recorded_.size(); ++i) {
		if (cancel_.load( std::memory_order_relaxed )) {
			report.cancelled = true;
			break;
		}
		auto frame = render( recorded_[i], i + 1 == recorded_.size() );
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
	auto after = pyra_context_stats{ sizeof( pyra_context_stats ) };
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
