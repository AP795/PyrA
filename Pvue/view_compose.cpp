// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#ifdef PYRA_PVUE_WITH_ICC
#include "display_icc.h"
#endif
#include "display_rgba.h"
#include "pvue/view_compose.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>

namespace pyra::pvue {

namespace {

pyra_status fail ( pyra_status status, const pyra_error &failure, std::string *error )
{
	if (error)
		*error = failure.message;
	return status;
}


bool failed ( const pyra_error &failure, std::string *error )
{
	if (error)
		*error = failure.message;
	return false;
}


bool plane_has_icc ( pyra_wsi *wsi, uint32_t plane, uint32_t levels )
{
#ifdef PYRA_PVUE_WITH_ICC
	const uint8_t *previous = nullptr;
	for (auto level = 0u; level < levels; ++level) {
		const uint8_t *profile = nullptr;
		auto size = size_t{};
		if (pyra_get_level_icc_profile( wsi, plane, level, &profile, &size, nullptr ) != PYRA_OK)
			return false;
		if (profile && profile != previous && usable_icc_profile( profile, size ))
			return true;
		previous = profile;
	}
#else
	(void)wsi;
	(void)plane;
	(void)levels;
#endif
	return false;
}


// Renders `plane` into `samples`, laid out as `layout`.
pyra_status render_samples ( pyra_wsi *wsi, uint32_t plane, const ViewRect &view, std::vector<unsigned char> *samples,
	pyra_image_layout *layout, std::string *error, pyra_image_color_info *color = nullptr,
	std::vector<uint8_t> *coverage = nullptr )
{
	auto failure = pyra_error{};
	const auto request = pyra_image_request{ sizeof( pyra_image_request ), plane,
		{ view.x_um, view.y_um, view.width_um, view.height_um }, view.mpp };
	*layout = pyra_image_layout{};
	layout->struct_size = sizeof( *layout );
	auto status = pyra_get_image_layout( wsi, &request, layout, &failure );
	if (status != PYRA_OK)
		return fail( status, failure, error );
//	Reused, not cleared: pyra_get_image writes every pixel, missing areas included.
	if (samples->size() < layout->capacity_bytes)
		samples->resize( layout->capacity_bytes );
	const auto buffer = pyra_image_buffer{ sizeof( pyra_image_buffer ), layout->pixel_format,
		samples->data(), samples->size(), layout->row_stride_bytes };
	if (color && ( layout->pixel_format == PYRA_PIXEL_RGB8 || layout->pixel_format == PYRA_PIXEL_RGB16 )) {
		coverage->resize( size_t( layout->width ) * layout->height );
		color->coverage = coverage->data();
		color->coverage_capacity_bytes = coverage->size();
		status = pyra_get_image_with_color_info( wsi, &request, &buffer, color, &failure );
	} else
		status = pyra_get_image( wsi, &request, &buffer, &failure );
	if (status != PYRA_OK && status != PYRA_INCOMPLETE)
		return fail( status, failure, error );
	return status;
}


// A view coarser than the native resolution by more than rounding.
constexpr auto kNativeMppTolerance = 1e-6;
constexpr auto kSeparator = " · ";


// The raster's samples as they are shown: the profile's sRGB output in `rgba`
// (true), or left to the ordinary conversion (false).
bool colour_by_profile ( const Frame &frame, unsigned char *rgba )
{
#ifdef PYRA_PVUE_WITH_ICC
	auto color = frame.content.color;
	if (!color.icc_profile)
		return false;
	color.coverage = const_cast<uint8_t *>( frame.coverage.data() );
	color.coverage_capacity_bytes = frame.coverage.size();
	return display_icc_rgba( frame.samples.data(), frame.content.layouts[0], color, rgba );
#else
	(void)frame;
	(void)rgba;
	return false;
#endif
}


// The window over the three colour components of finished RGBA8 pixels.
void window_rgba ( std::vector<unsigned char> *rgba, const Contrast &contrast )
{
	const auto table = window_table( contrast_window( contrast, 255 ), 255 );
	for (size_t i = 0; i + 3 < rgba->size(); i += 4)
		for (auto c = 0u; c < 3; ++c)
			( *rgba )[i + c] = table[( *rgba )[i + c]];
}


bool colour_plane ( Frame *frame, const Contrast &contrast )
{
	const auto &content = frame->content;
	const auto &layout = content.layouts[0];
	frame->width = layout.width;
	frame->height = layout.height;
	frame->rgba.resize( size_t( layout.width ) * layout.height * 4 );
	if (colour_by_profile( *frame, frame->rgba.data() )) {
		if (!contrast.neutral())
			window_rgba( &frame->rgba, contrast );
		return true;
	}
	if (contrast.neutral()) {
		display_rgba( frame->samples.data(), layout, content.ranges[0], frame->rgba.data() );
		return true;
	}
	auto display = PlaneDisplay{};
	display.window = contrast_window( contrast, content.ranges[0] );
	return plane_display_rgba( frame->samples.data(), layout, display, frame->rgba.data() );
}


bool colour_composite ( Frame *frame, const Contrast &contrast )
{
	const auto &content = frame->content;
	if (contrast.neutral()) {
		auto rasters = std::array<ChannelRaster, 3>{};
		for (auto c = 0u; c < rasters.size(); ++c) {
			const auto &layout = content.layouts[c];
			rasters[c] = { frame->channel_samples[c].data(), layout.row_stride_bytes, layout.width, layout.height,
				layout.pixel_format, content.ranges[c] };
		}
		return compose_display( rasters, &frame->rgba, &frame->width, &frame->height );
	}
	static constexpr auto kColours = std::array<DisplayColour, 3>{ { { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 } } };
	auto layers = std::vector<ChannelLayer>( kColours.size() );
	for (auto c = 0u; c < layers.size(); ++c) {
		layers[c].source = frame->channel_samples[c].data();
		layers[c].layout = content.layouts[c];
		layers[c].display.window = contrast_window( contrast, content.ranges[c] );
		layers[c].colour = kColours[c];
	}
	frame->width = content.layouts[0].width;
	frame->height = content.layouts[0].height;
	frame->rgba.resize( size_t( frame->width ) * frame->height * 4 );
	return superpose_rgba( layers, frame->rgba.data() );
}


// Raster pixels [first, end) of an axis whose centres lie inside [low, high).
struct Span {
	uint32_t first = 0;
	uint32_t end = 0;
};

Span centres_inside ( double origin, double extent, uint32_t size, double low, double high )
{
	const auto pixel = extent / size;
	const auto at = [&] ( double edge ) {
		return uint32_t( std::clamp( std::ceil( ( edge - origin ) / pixel - 0.5 ), 0.0, double( size ) ) );
	};
	return { at( low ), at( high ) };
}


std::string sample_text ( const std::vector<unsigned char> &samples, const pyra_image_layout &layout, size_t index,
	uint32_t row )
{
	const auto *line = samples.data() + size_t( row ) * layout.row_stride_bytes;
	const auto read = [&] ( auto sample ) {
		std::memcpy( &sample, line + index * sizeof( sample ), sizeof( sample ) );
		return sample;
	};
	switch (layout.pixel_format) {
		case PYRA_PIXEL_RGB16:
		case PYRA_PIXEL_GRAY16: return std::to_string( read( uint16_t{} ) );
		case PYRA_PIXEL_FLOAT32: return std::format( "{}", read( float{} ) );
		default: return std::to_string( read( uint8_t{} ) );
	}
}

} // namespace


bool slide_planes ( pyra_wsi *wsi, std::vector<PlaneDesc> *planes, bool *gallery, std::string *error )
{
	planes->clear();
	*gallery = false;
	auto failure = pyra_error{};
	auto count = uint32_t{};
	if (pyra_get_plane_count( wsi, &count, &failure ) != PYRA_OK)
		return failed( failure, error );
	for (auto i = 0u; i < count; ++i) {
		auto info = pyra_plane_info{};
		info.struct_size = sizeof( info );
		if (pyra_get_plane_info( wsi, i, &info, &failure ) != PYRA_OK)
			return failed( failure, error );
		const auto rgb = info.pixel_format == PYRA_PIXEL_RGB8 || info.pixel_format == PYRA_PIXEL_RGB16;
		planes->push_back( { info.channel ? info.channel : "", info.pixel_format, info.max_sample_value, info.z_um,
			rgb && plane_has_icc( wsi, i, info.level_count ) } );
	}
	if (pyra_get_property_count( wsi, &count, &failure ) != PYRA_OK)
		return failed( failure, error );
	for (auto i = 0u; i < count && !*gallery; ++i) {
		auto property = pyra_property{};
		if (pyra_get_property( wsi, i, &property, &failure ) != PYRA_OK)
			return failed( failure, error );
		*gallery = property.key && kGalleryProperty == property.key;
	}
	return true;
}


pyra_status render_plane ( pyra_wsi *wsi, uint32_t plane, const ViewRect &view, Frame *frame, std::string *error,
	bool apply_icc, const Contrast &contrast )
{
	frame->content = {};
	auto failure = pyra_error{};
	auto info = pyra_plane_info{};
	info.struct_size = sizeof( info );
	if (const auto status = pyra_get_plane_info( wsi, plane, &info, &failure ); status != PYRA_OK)
		return fail( status, failure, error );
	auto content = FrameContent{};
	content.color.struct_size = sizeof( content.color );
	const auto status = render_samples( wsi, plane, view, &frame->samples, &content.layouts[0], error,
		kIccSupported && apply_icc ? &content.color : nullptr, &frame->coverage );
	if (status != PYRA_OK && status != PYRA_INCOMPLETE)
		return status;
	content.layers = 1;
	content.ranges[0] = info.max_sample_value;
	content.view = view;
	content.bounds = info.bounds;
	content.native_mpp = info.native_mpp;
	content.complete = status == PYRA_OK;
	content.color.coverage = nullptr;		// Frame::coverage holds it
	frame->content = content;
	colour_plane( frame, contrast );
	return status;
}


pyra_status render_display ( pyra_wsi *wsi, const DisplayRecipe &recipe, const ViewRect &view, Frame *frame,
	std::string *error, bool apply_icc, const Contrast &contrast )
{
	frame->content = {};
	if (recipe.planes.empty()) {
		if (error) *error = "The display recipe names no plane";
		return PYRA_INVALID_ARGUMENT;
	}
	if (!recipe.composite())
		return render_plane( wsi, recipe.planes.front(), view, frame, error, apply_icc, contrast );
	auto content = FrameContent{};
	content.view = view;
	content.complete = true;
	for (auto i = 0u; i < 3; ++i) {
		auto failure = pyra_error{};
		auto info = pyra_plane_info{};
		info.struct_size = sizeof( info );
		if (const auto status = pyra_get_plane_info( wsi, recipe.planes[i], &info, &failure ); status != PYRA_OK)
			return fail( status, failure, error );
		const auto status = render_samples( wsi, recipe.planes[i], view, &frame->channel_samples[i],
			&content.layouts[i], error );
		if (status != PYRA_OK && status != PYRA_INCOMPLETE)
			return status;
		content.complete = content.complete && status == PYRA_OK;
		content.ranges[i] = info.max_sample_value;
		if (i == 0) {
			content.bounds = info.bounds;
			content.native_mpp = info.native_mpp;
		}
	}
	content.layers = 3;
	frame->content = content;
	if (!colour_composite( frame, contrast )) {
		frame->content = {};
		if (error) *error = "The R, G and B channels do not render to one raster";
		return PYRA_UNSUPPORTED;
	}
	return content.complete ? PYRA_OK : PYRA_INCOMPLETE;
}


bool recolour_frame ( Frame *frame, const Contrast &contrast )
{
	switch (frame->content.layers) {
		case 1: return colour_plane( frame, contrast );
		case 3: return colour_composite( frame, contrast );
		default: return false;
	}
}


bool frame_auto_contrast ( const Frame &frame, const ViewRect &visible, Contrast *contrast )
{
	const auto &content = frame.content;
	if (content.layers == 0 || !content.complete)
		return false;
	const auto &view = content.view;
	const auto &bounds = content.bounds;
	const auto &layout = content.layouts[0];
	const auto xs = centres_inside( view.x_um, view.width_um, layout.width, std::max( visible.x_um, bounds.x_um ),
		std::min( visible.x_um + visible.width_um, bounds.x_um + bounds.width_um ) );
	const auto ys = centres_inside( view.y_um, view.height_um, layout.height, std::max( visible.y_um, bounds.y_um ),
		std::min( visible.y_um + visible.height_um, bounds.y_um + bounds.height_um ) );
	auto gathered = AutoContrast{};
//
// With a profile the window maps its sRGB output, so Auto reads that output.
	auto managed = std::vector<unsigned char>{};
	if (content.color.icc_profile)
		managed.resize( size_t( layout.width ) * layout.height * 4 );
	if (!managed.empty() && colour_by_profile( frame, managed.data() )) {
		auto rgb = pyra_image_layout{};
		rgb.pixel_format = PYRA_PIXEL_RGB8;
		rgb.width = layout.width;
		rgb.height = layout.height;
		rgb.row_stride_bytes = size_t( layout.width ) * 3;
		for (size_t i = 0; i < size_t( layout.width ) * layout.height; ++i)
			std::copy_n( managed.data() + i * 4, 3, managed.data() + i * 3 );
		gathered.add( managed.data(), rgb, 255, xs.first, ys.first, xs.end, ys.end );
	} else
		for (auto c = 0u; c < content.layers; ++c)
			gathered.add( content.layers == 1 ? frame.samples.data() : frame.channel_samples[c].data(),
				content.layouts[c], content.ranges[c], xs.first, ys.first, xs.end, ys.end );
	const auto scale = contrast_scale( layout.pixel_format, content.ranges[0], content.layers == 3 );
	return gathered.result( scale.steps, contrast );
}


std::string frame_pixel_text ( const Frame &frame, double x_um, double y_um )
{
	const auto &content = frame.content;
	if (content.layers == 0 || !content.complete || !std::isfinite( x_um ) || !std::isfinite( y_um ))
		return {};
	const auto &view = content.view;
	const auto &layout = content.layouts[0];
	const auto column = std::floor( ( x_um - view.x_um ) / view.width_um * layout.width );
	const auto row = std::floor( ( y_um - view.y_um ) / view.height_um * layout.height );
	if (!( column >= 0 && column < layout.width && row >= 0 && row < layout.height ))
		return {};
//
// The reader samples at a raster pixel's centre: the native pixel there is the
// one the value belongs to.
	const auto &bounds = content.bounds;
	const auto centre_x = view.x_um + ( column + 0.5 ) * view.width_um / layout.width - bounds.x_um;
	const auto centre_y = view.y_um + ( row + 0.5 ) * view.height_um / layout.height - bounds.y_um;
	if (!( centre_x >= 0 && centre_x < bounds.width_um && centre_y >= 0 && centre_y < bounds.height_um ))
		return {};
	const auto rgb = layout.pixel_format == PYRA_PIXEL_RGB8 || layout.pixel_format == PYRA_PIXEL_RGB16;
	auto value = std::string{};
	if (content.layers == 1 && !rgb)
		value = sample_text( frame.samples, layout, size_t( column ), uint32_t( row ) );
	else
		for (auto c = 0u; c < 3; ++c)
			value += std::format( "{}{} {}", c == 0 ? "" : " ", "RGB"[c], content.layers == 1
				? sample_text( frame.samples, layout, size_t( column ) * 3 + c, uint32_t( row ) )
				: sample_text( frame.channel_samples[c], content.layouts[c], size_t( column ), uint32_t( row ) ) );
	const auto coarse = view.mpp > content.native_mpp * ( 1 + kNativeMppTolerance );
	return std::format( "x {}, y {}{}{}{}", int64_t( centre_x / content.native_mpp ),
		int64_t( centre_y / content.native_mpp ), kSeparator, coarse ? "≈ " : "", value );
}

} // namespace pyra::pvue
