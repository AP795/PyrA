// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "view_frame.h"

#include <algorithm>
#include <cmath>

namespace pyra::pvue {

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


ViewRect overview_view ( const ViewRect &bounds, uint32_t overview_edge )
{
	return { bounds.x_um, bounds.y_um, bounds.width_um, bounds.height_um,
		std::max( bounds.width_um, bounds.height_um ) / overview_edge };
}

} // namespace pyra::pvue
