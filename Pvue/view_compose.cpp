// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#ifdef PYRA_PVUE_WITH_ICC
#include "display_icc.h"
#endif
#include "display_rgba.h"
#include "pvue/view_compose.h"

#include <array>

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
	bool apply_icc )
{
	auto failure = pyra_error{};
	auto info = pyra_plane_info{};
	info.struct_size = sizeof( info );
	if (const auto status = pyra_get_plane_info( wsi, plane, &info, &failure ); status != PYRA_OK)
		return fail( status, failure, error );
	auto layout = pyra_image_layout{};
	auto color = pyra_image_color_info{};
	color.struct_size = sizeof( color );
	const auto status = render_samples( wsi, plane, view, &frame->samples, &layout, error,
		kIccSupported && apply_icc ? &color : nullptr, &frame->coverage );
	if (status != PYRA_OK && status != PYRA_INCOMPLETE)
		return status;
	frame->width = layout.width;
	frame->height = layout.height;
	frame->rgba.resize( size_t( layout.width ) * layout.height * 4 );
#ifdef PYRA_PVUE_WITH_ICC
	if (color.icc_profile && display_icc_rgba( frame->samples.data(), layout, color, frame->rgba.data() ))
		return status;
#endif
	display_rgba( frame->samples.data(), layout, info.max_sample_value, frame->rgba.data() );
	return status;
}


pyra_status render_display ( pyra_wsi *wsi, const DisplayRecipe &recipe, const ViewRect &view, Frame *frame,
	std::string *error, bool apply_icc )
{
	if (recipe.planes.empty()) {
		if (error) *error = "The display recipe names no plane";
		return PYRA_INVALID_ARGUMENT;
	}
	if (!recipe.composite())
		return render_plane( wsi, recipe.planes.front(), view, frame, error, apply_icc );
	auto rasters = std::array<ChannelRaster, 3>{};
	auto result = PYRA_OK;
	for (auto i = 0; i < 3; ++i) {
		auto failure = pyra_error{};
		auto info = pyra_plane_info{};
		info.struct_size = sizeof( info );
		if (const auto status = pyra_get_plane_info( wsi, recipe.planes[i], &info, &failure ); status != PYRA_OK)
			return fail( status, failure, error );
		auto layout = pyra_image_layout{};
		const auto status = render_samples( wsi, recipe.planes[i], view, &frame->channel_samples[i], &layout, error );
		if (status != PYRA_OK && status != PYRA_INCOMPLETE)
			return status;
		if (status == PYRA_INCOMPLETE)
			result = PYRA_INCOMPLETE;
		rasters[i] = { frame->channel_samples[i].data(), layout.row_stride_bytes, layout.width, layout.height,
			layout.pixel_format, info.max_sample_value };
	}
	if (!compose_display( rasters, &frame->rgba, &frame->width, &frame->height )) {
		if (error) *error = "The R, G and B channels do not render to one raster";
		return PYRA_UNSUPPORTED;
	}
	return result;
}

} // namespace pyra::pvue
