// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "pvue/slide_report.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <numeric>

// Every figure is formed with integer arithmetic (or a round half up of a
// non-negative double), so web/pvue_view.js writes the same digits.

namespace pyra::pvue {

namespace {

constexpr auto kBytesPerMiB = uint64_t{ 1024 } * 1024;
// The nearest-rank percentile of the waits line.
constexpr auto kWaitPercentile = uint64_t{ 95 };
constexpr auto kColumnGap = std::string_view( "   " );


uint64_t round_ms ( double ms )
{
	return uint64_t( std::floor( ms + 0.5 ) );
}


// 4210 -> "4,210".
std::string grouped ( uint64_t value )
{
	auto digits = std::to_string( value );
	for (auto at = int( digits.size() ) - 3; at > 0; at -= 3)
		digits.insert( std::size_t( at ), 1, ',' );
	return digits;
}


std::string tenths ( uint64_t value )
{
	return std::format( "{}.{}", value / 10, value % 10 );
}


std::string duration ( double ms )
{
	const auto seconds = uint64_t( std::floor( std::max( ms, 0.0 ) / 1000 ) );
	if (seconds < 60)
		return std::format( "{} s", seconds );
	if (seconds < 3600)
		return std::format( "{} min {} s", seconds / 60, seconds % 60 );
	return std::format( "{} h {} min", seconds / 3600, seconds % 3600 / 60 );
}


// The ratio is rounded down, so a cache that missed never shows 100%.
std::string hits_cell ( const std::optional<CacheSample> &last, uint64_t hits, uint64_t misses )
{
	if (!last)
		return "-";
	if (!last->cap_bytes)
		return "off";
	if (!last->hits_known)
		return "n/a";
	const auto lookups = hits + misses;
	if (!lookups)
		return "no lookups";
	return std::format( "{}% ({} / {})", tenths( 1000 * hits / lookups ), grouped( hits ), grouped( misses ) );
}


std::string peak_cell ( const std::optional<CacheSample> &last, uint64_t peak )
{
	if (!last)
		return "-";
	if (!last->cap_bytes)
		return "off";
	const auto cap = last->cap_bytes;
	const auto mib = [] ( uint64_t bytes ) { return tenths( ( bytes * 10 + kBytesPerMiB / 2 ) / kBytesPerMiB ); };
	return std::format( "{} / {} MiB ({}%)", mib( peak ), mib( cap ), tenths( ( peak * 1000 + cap / 2 ) / cap ) );
}


std::string padded ( const std::string &text, std::size_t width )
{
	return text + std::string( width - std::min( width, text.size() ), ' ' );
}

} // namespace


void SlideReport::opened ( std::string path, double t_ms, std::vector<std::string> caches )
{
	*this = SlideReport{};
	path_ = std::move( path );
	opened_at_ = t_ms;
	open_ = true;
	for (auto &name : caches)
		add_cache( std::move( name ) );
}


std::size_t SlideReport::add_cache ( std::string name )
{
	auto cache = Cache{};
	cache.name = std::move( name );
	caches_.push_back( std::move( cache ) );
	return caches_.size() - 1;
}


void SlideReport::action ( bool covered, double t_ms )
{
	if (!open_ || !first_display_)
		return;
	++actions_;
	if (covered) {
		++served_;
		if (waiting_) {
			waits_.push_back( t_ms - wait_start_ );
			waiting_ = false;
		}
	} else if (!waiting_) {
		waiting_ = true;
		wait_start_ = t_ms;
	}
}


void SlideReport::shown ( bool covers_current, double t_ms )
{
	if (!open_ || !covers_current)
		return;
	if (!first_display_) {
		first_display_ = t_ms - opened_at_;
		return;
	}
	if (waiting_) {
		waits_.push_back( t_ms - wait_start_ );
		waiting_ = false;
	}
}


void SlideReport::cache ( std::size_t index, const CacheSample &sample )
{
	if (!open_ || index >= caches_.size())
		return;
	auto &cache = caches_[index];
	cache.last = sample;
	cache.peak_bytes = std::max( cache.peak_bytes, sample.used_bytes );
}


void SlideReport::cache_reset ( std::size_t index )
{
	if (!open_ || index >= caches_.size() || !caches_[index].last)
		return;
	auto &cache = caches_[index];
	cache.carried_hits += cache.last->hits;
	cache.carried_misses += cache.last->misses;
	cache.last->hits = 0;
	cache.last->misses = 0;
}


std::string SlideReport::text ( double t_ms ) const
{
	auto lines = std::vector<std::string>{};
	lines.push_back( std::format( "Slide report: {} (open {})", path_, duration( t_ms - opened_at_ ) ) );
	lines.push_back( first_display_ ? std::format( "Open → first display: {} ms", round_ms( *first_display_ ) )
		: std::string( "Open → first display: none" ) );
	lines.push_back( std::format( "Display after a user action: {} actions, {} served from the shown image",
		grouped( actions_ ), grouped( served_ ) ) );
	const auto unfinished = waiting_ ? std::string( ", 1 unfinished" ) : std::string{};
	if (waits_.empty()) {
		lines.push_back( "  no waits" + unfinished );
	} else {
		auto sorted = waits_;
		std::sort( sorted.begin(), sorted.end() );
		const auto n = sorted.size();
		const auto mean = std::accumulate( waits_.begin(), waits_.end(), 0.0 ) / double( n );
		const auto median = n % 2 ? sorted[n / 2] : ( sorted[n / 2 - 1] + sorted[n / 2] ) / 2;
		const auto rank = ( kWaitPercentile * n + 99 ) / 100;
		lines.push_back( std::format( "  {} waits: mean {} ms, median {} ms, p{} {} ms, max {} ms{}", grouped( n ),
			round_ms( mean ), round_ms( median ), kWaitPercentile, round_ms( sorted[rank - 1] ),
			round_ms( sorted.back() ), unfinished ) );
	}
	if (!caches_.empty()) {
		auto rows = std::vector<std::array<std::string, 3>>{ { "Cache", "Hits", "Peak" } };
		for (const auto &cache : caches_) {
			const auto hits = cache.carried_hits + ( cache.last ? cache.last->hits : 0 );
			const auto misses = cache.carried_misses + ( cache.last ? cache.last->misses : 0 );
			rows.push_back( { cache.name, hits_cell( cache.last, hits, misses ), peak_cell( cache.last, cache.peak_bytes ) } );
		}
		auto widths = std::array<std::size_t, 2>{};
		for (const auto &row : rows)
			for (auto column = 0u; column < widths.size(); ++column)
				widths[column] = std::max( widths[column], row[column].size() );
		for (const auto &row : rows)
			lines.push_back( std::format( "  {}{}{}{}{}", padded( row[0], widths[0] ), kColumnGap,
				padded( row[1], widths[1] ), kColumnGap, row[2] ) );
	}
	auto text = std::string{};
	for (const auto &line : lines)
		text += ( text.empty() ? "" : "\n" ) + line;
	return text;
}

} // namespace pyra::pvue
