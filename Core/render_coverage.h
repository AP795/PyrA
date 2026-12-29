// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

#include "pyr/pyr.h"

#include <algorithm>
#include <numeric>

namespace priml {

// Marks sampled pixels with real image data. The destination is a packed
// mask at the requested raster size, independent of source tile dimensions.
class RenderCoverage {
public:
	RenderCoverage ( uint8_t *data, const Rtlbr<float> &request, const Dim2D<int> &dimensions )
		: data_( data ), mapping_( request, dimensions ), dimensions_( dimensions ) {}

	void begin ( const Level &level )
	{
		level_ = &level;
		if (level.icc_profile_id)
			std::fill_n( data_, size_t( dimensions_.w ) * dimensions_.h, uint8_t{} );
	}

	void mark ( const Rtlbr<int> &rect )
	{
		if (!level_->icc_profile_id)
			return;
		const auto covered = IntersectRect( rect, level_->bounds );
		if (covered.is_empty())
			return;
		if (!level_->synthetic) {
			mark_samples( covered );
			return;
		}
		for (const auto &acquired : level_->icc_coverage) {
			const auto intersection = IntersectRect( covered, acquired );
			if (!intersection.is_empty())
				mark_samples( intersection );
		}
	}

private:
	int first_sample ( const RasterAxis &axis, int count, int source ) const
	{
		const auto scale = level_->metric > 0 ? level_->metric : 1.0f;
		auto first = 0;
		while (first < count) {
			const auto mid = std::midpoint( first, count );
			if (axis.source_pixel( mid, scale ) < source)
				first = mid + 1;
			else
				count = mid;
		}
		return first;
	}

	void mark_samples ( const Rtlbr<int> &area )
	{
		const auto left = first_sample( mapping_.x, dimensions_.w, area.tl.x );
		const auto right = first_sample( mapping_.x, dimensions_.w, area.br.x );
		if (left >= right)
			return;
		const auto top = first_sample( mapping_.y, dimensions_.h, area.tl.y );
		const auto bottom = first_sample( mapping_.y, dimensions_.h, area.br.y );
		for (auto y = top; y < bottom; ++y)
			std::fill_n( data_ + size_t( y ) * dimensions_.w + left, right - left, uint8_t{ 255 } );
	}

	uint8_t *data_;
	RasterMapping mapping_;
	Dim2D<int> dimensions_;
	const Level *level_ = nullptr;
};

} // namespace priml
