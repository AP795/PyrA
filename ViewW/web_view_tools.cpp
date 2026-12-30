// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "web_view_tools.h"

#include "web_server.h"

#include <httplib.h>

#include <charconv>
#include <cmath>
#include <format>
#include <stdexcept>
#include <vector>

namespace pyra::web {

namespace {

constexpr auto kLabelQuality = 90u;
constexpr auto kNoContent = 204;


void append_bytes ( void *user, const void *data, size_t size )
{
	static_cast<std::string *>( user )->append( static_cast<const char *>( data ), size );
}

} // namespace


double parameter ( const httplib::Request &request, const char *name )
{
	const auto value = request.get_param_value( name );
	auto number = 0.0;
	const auto parsed = std::from_chars( value.data(), value.data() + value.size(), number );
	if (value.empty() || parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || !std::isfinite( number ))
		throw std::invalid_argument( std::format( "Invalid parameter: {}", name ) );
	return number;
}


pvue::ViewRect view_parameters ( const httplib::Request &request )
{
	const auto view = pvue::ViewRect{ parameter( request, "x" ), parameter( request, "y" ), parameter( request, "width" ),
		parameter( request, "height" ), parameter( request, "mpp" ) };
	if (view.mpp <= 0 || view.width_um <= 0 || view.height_um <= 0 || !std::isfinite( view.x_um + view.width_um ) ||
		!std::isfinite( view.y_um + view.height_um ))
	{
		throw std::invalid_argument( "Invalid view or raster exceeds the viewer limit" );
	}
	return view;
}


pvue::Contrast contrast_parameters ( const httplib::Request &request )
{
	auto contrast = pvue::Contrast{};
	if (!request.has_param( "low" ) && !request.has_param( "high" ) && !request.has_param( "gamma" ))
		return contrast;
	contrast = { parameter( request, "low" ), parameter( request, "high" ), parameter( request, "gamma" ) };
	if (!pvue::contrast_valid( contrast ))
		throw std::invalid_argument( "Invalid contrast" );
	return contrast;
}


bool HeldView::same ( uint32_t shown_plane, bool shown_composite, bool shown_icc,
	const pvue::ViewRect &shown_view ) const
{
	return shows( shown_plane, shown_composite ) && icc == shown_icc && view.x_um == shown_view.x_um &&
		view.y_um == shown_view.y_um && view.width_um == shown_view.width_um &&
		view.height_um == shown_view.height_um && view.mpp == shown_view.mpp;
}


void label_response ( pyra_wsi *wsi, httplib::Response &response )
{
	auto width = uint32_t{};
	auto height = uint32_t{};
	auto kind = pyra_label_kind( PYRA_LABEL_NONE );
	auto error = pyra_error{};
	const auto check = [&error] ( pyra_status status ) {
		if (status != PYRA_OK)
			throw std::runtime_error( error.message );
	};
	check( pyra_get_label_image( wsi, nullptr, &width, &height, &kind, &error ) );
	if (kind == PYRA_LABEL_NONE) {
		response.status = kNoContent;
		return;
	}
	const auto stride = size_t( width ) * 3;
	auto pixels = std::vector<unsigned char>( stride * height );
	const auto image = pyra_image_buffer{ sizeof( pyra_image_buffer ), PYRA_PIXEL_RGB8, pixels.data(), pixels.size(),
		stride };
	check( pyra_get_label_image( wsi, &image, &width, &height, &kind, &error ) );
	auto encoded = std::string{};
	check( pyra_encode_image( &image, width, height, PYRA_CODEC_JPEG, kLabelQuality, append_bytes, &encoded, &error ) );
	response.set_header( "X-Pyra-Label", kind == PYRA_LABEL_MACRO ? "macro" : "label" );
	response.set_content( std::move( encoded ), "image/jpeg" );
}


std::string pixel_json ( const HeldView &view, uint32_t plane, bool composite, const httplib::Request &request )
{
	const auto x = parameter( request, "x" );
	const auto y = parameter( request, "y" );
	return "{\"text\":" + json_string( view.shows( plane, composite ) ? pvue::frame_pixel_text( view.frame, x, y )
		: std::string{} ) + "}";
}


std::string auto_contrast_json ( const HeldView &view, uint32_t plane, bool composite,
	const httplib::Request &request )
{
	const auto visible = view_parameters( request );
	auto contrast = contrast_parameters( request );
	if (!view.shows( plane, composite ) || !pvue::frame_auto_contrast( view.frame, visible, &contrast ))
		return "{\"contrast\":null}";
	return std::format( "{{\"contrast\":{{\"low\":{},\"high\":{},\"gamma\":{}}}}}", contrast.low, contrast.high,
		contrast.gamma );
}

} // namespace pyra::web
