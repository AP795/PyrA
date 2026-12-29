// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "pvue/view_frame.h"

#include <algorithm>
#include <cmath>

namespace pyra::pvue {

double raster_scale ( double width, double height, uint32_t max_edge )
{
	return std::max( { 1.0, width / max_edge, height / max_edge } );
}


std::optional<RasterClip> raster_clip ( const ViewRect &frame, int width, int height, const ViewRect &bounds )
{
	if (!( frame.mpp > 0 ) || !std::isfinite( frame.mpp ) || width <= 0 || height <= 0 ||
		!( bounds.width_um > 0 && bounds.height_um > 0 ))
	{
		return std::nullopt;
	}
	const auto x0 = std::clamp( std::floor( ( bounds.x_um - frame.x_um ) / frame.mpp ), 0.0, double( width ) );
	const auto y0 = std::clamp( std::floor( ( bounds.y_um - frame.y_um ) / frame.mpp ), 0.0, double( height ) );
	const auto x1 = std::clamp( std::ceil( ( bounds.x_um + bounds.width_um - frame.x_um ) / frame.mpp ),
		0.0, double( width ) );
	const auto y1 = std::clamp( std::ceil( ( bounds.y_um + bounds.height_um - frame.y_um ) / frame.mpp ),
		0.0, double( height ) );
	if (!( x1 > x0 && y1 > y0 ))
		return std::nullopt;
	return RasterClip{ int( x0 ), int( y0 ), int( x1 ), int( y1 ) };
}


ViewRect halo_view ( const ViewRect &view, int halo_percent, uint32_t max_edge )
{
	const auto width = std::ceil( view.width_um / view.mpp );
	const auto height = std::ceil( view.height_um / view.mpp );
	const auto band = std::ceil( width * halo_percent / 100.0 );
	const auto edge = double( max_edge );
	const auto band_x = std::max( 0.0, std::min( band, std::floor( ( edge - width ) / 2 ) ) ) * view.mpp;
	const auto band_y = std::max( 0.0, std::min( band, std::floor( ( edge - height ) / 2 ) ) ) * view.mpp;
	return { view.x_um - band_x, view.y_um - band_y, view.width_um + 2 * band_x, view.height_um + 2 * band_y,
		view.mpp };
}


bool view_covered ( const ViewRect &frame, const ViewRect &view )
{
	return frame.mpp == view.mpp && frame.x_um <= view.x_um && frame.y_um <= view.y_um &&
		frame.x_um + frame.width_um >= view.x_um + view.width_um &&
		frame.y_um + frame.height_um >= view.y_um + view.height_um;
}


bool view_served ( const ViewRect &frame, const ViewRect &view )
{
	const auto margin_x = std::max( 0.0, ( frame.width_um - view.width_um ) / 4 );
	const auto margin_y = std::max( 0.0, ( frame.height_um - view.height_um ) / 4 );
	return view_covered( frame, { view.x_um - margin_x, view.y_um - margin_y, view.width_um + 2 * margin_x,
		view.height_um + 2 * margin_y, view.mpp } );
}


bool halo_retry ( const ViewRect &incomplete, const ViewRect &view )
{
	return incomplete.mpp == view.mpp &&
		( incomplete.width_um > view.width_um || incomplete.height_um > view.height_um );
}


ViewRect view_request ( const ViewRect &view, int halo_percent, const std::optional<HaloFailure> &failure,
	uint32_t max_edge )
{
	if (failure && failure->mpp == view.mpp && failure->halo_percent == halo_percent)
		return view;
	return halo_view( view, halo_percent, max_edge );
}


ViewRect overview_view ( const ViewRect &bounds, uint32_t overview_edge )
{
	return { bounds.x_um, bounds.y_um, bounds.width_um, bounds.height_um,
		std::max( bounds.width_um, bounds.height_um ) / overview_edge };
}


BackdropRects backdrop_rects ( const ViewRect &bounds, double image_width, double image_height,
	const ViewRect &view )
{
	const auto x0 = std::max( view.x_um, bounds.x_um );
	const auto y0 = std::max( view.y_um, bounds.y_um );
	const auto x1 = std::min( view.x_um + view.width_um, bounds.x_um + bounds.width_um );
	const auto y1 = std::min( view.y_um + view.height_um, bounds.y_um + bounds.height_um );
	if (x1 <= x0 || y1 <= y0 || bounds.width_um <= 0 || bounds.height_um <= 0 || view.mpp <= 0)
		return {};
	const auto sx = image_width / bounds.width_um;
	const auto sy = image_height / bounds.height_um;
	return { true,
		{ ( x0 - bounds.x_um ) * sx, ( y0 - bounds.y_um ) * sy, ( x1 - x0 ) * sx, ( y1 - y0 ) * sy },
		{ ( x0 - view.x_um ) / view.mpp, ( y0 - view.y_um ) / view.mpp, ( x1 - x0 ) / view.mpp,
			( y1 - y0 ) / view.mpp } };
}


PixelRect placed_rect ( const ViewRect &frame, const ViewRect &view )
{
	return { ( frame.x_um - view.x_um ) / view.mpp, ( frame.y_um - view.y_um ) / view.mpp,
		frame.width_um / view.mpp, frame.height_um / view.mpp };
}

} // namespace pyra::pvue
