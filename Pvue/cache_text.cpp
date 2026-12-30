// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "pvue/cache_text.h"

#include <format>

namespace pyra::pvue {
namespace {

constexpr auto kBytesPerMiB = uint64_t{ 1024 } * 1024;
// A cache this small shows its MiB with one decimal.
constexpr auto kDecimalMiBBelow = 10 * kBytesPerMiB;
constexpr auto kSeparator = " · ";

bool known ( uint64_t value )
{
	return value != PYRA_STAT_UNAVAILABLE;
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


// Rounded half up: with one decimal below kDecimalMiBBelow, none above.
std::string mebibytes ( uint64_t bytes )
{
	if (bytes < kDecimalMiBBelow)
		return tenths( ( bytes * 10 + kBytesPerMiB / 2 ) / kBytesPerMiB );
	return std::to_string( ( bytes + kBytesPerMiB / 2 ) / kBytesPerMiB );
}


// Rounded half up, as a percentage of `whole` (not zero).
uint64_t percent ( uint64_t part, uint64_t whole )
{
	return ( 200 * part + whole ) / ( 2 * whole );
}

} // namespace


CacheRow compressed_row ( const CacheUse &use )
{
	return { use.compressed_bytes, use.compressed_cap, use.compressed_tiles, use.compressed_hits, use.compressed_misses,
		known( use.compressed_bypasses ) ? use.compressed_bypasses : 0 };
}


CacheRow decoded_row ( const CacheUse &use )
{
	return { use.decoded_bytes, use.decoded_cap, use.decoded_tiles, use.decoded_hits, use.decoded_misses, 0 };
}


std::string cache_text ( const CacheRow &row )
{
	if (!known( row.bytes ))
		return "—";
	if (row.cap == 0)
		return "off";
	auto text = std::format( "{} / {} MiB", mebibytes( row.bytes ), mebibytes( row.cap ) );
	if (known( row.tiles ))
		text += kSeparator + grouped( row.tiles ) + " tiles";
	text += std::format( "{}{}% full", kSeparator, percent( row.bytes, row.cap ) );
	if (known( row.hits ) && known( row.misses ) && row.hits + row.misses > 0)
		text += kSeparator + tenths( 1000 * row.hits / ( row.hits + row.misses ) ) + "% hits";
	if (row.bypassed > 0)
		text += kSeparator + grouped( row.bypassed ) + " bypassed";
	return text;
}


std::string cache_title ( const CacheRow &row, bool compressed )
{
	if (!known( row.bytes ) || row.cap == 0)
		return {};
	auto parts = std::string{};
	if (known( row.tiles ) && row.tiles > 0) {
		const auto kib = tenths( ( row.bytes * 10 / row.tiles + 512 ) / 1024 );
		parts = compressed ? std::format( "{} tiles of {} KiB on average, each stored at its own size.", grouped( row.tiles ), kib )
			: std::format( "{} tiles in slots of {} KiB on average, a slot per decoded tile.", grouped( row.tiles ), kib );
	}
	if (known( row.hits ) && known( row.misses )) {
		if (!parts.empty())
			parts += ' ';
		parts += std::format( "{} hits, {} misses since the image was opened.", grouped( row.hits ), grouped( row.misses ) );
	}
	if (row.bypassed > 0) {
		if (!parts.empty())
			parts += ' ';
		parts += std::format( "{} tiles were sent past this cache: no slot was free to hold them. "
			"Open the slide with a larger TBF.", grouped( row.bypassed ) );
	}
	return parts;
}


bool level_use ( pyra_wsi *wsi, int32_t level, LevelUse *use )
{
	auto usage = pyra_cache_usage{};
	usage.struct_size = sizeof( usage );
	return wsi && pyra_get_cache_usage( wsi, level, &usage, nullptr ) == PYRA_OK && level_use_of( usage, use );
}


bool level_use_of ( const pyra_cache_usage &usage, LevelUse *use )
{
	if (usage.topology != PYRA_CACHE_PER_LEVEL)
		return false;
	*use = { usage.level_index, usage.synthetic_level != 0, usage.compressed_used_slots, usage.decoded_used_slots,
		usage.decoded_allocated_slots };
	return true;
}


std::string level_text ( const LevelUse &use )
{
	if (use.level < 0)
		return "Level: awaiting first render";
	if (use.synthetic)
		return std::format( "Level {}: synthetic, no tile cache", use.level );
	auto text = std::format( "Level {}: TBF {} tiles{}PBF {} / {} slots", use.level, grouped( use.compressed_tiles ),
		kSeparator, grouped( use.decoded_tiles ), grouped( use.decoded_slots ) );
	if (use.decoded_slots > 0)
		text += std::format( " ({}%)", percent( use.decoded_tiles, use.decoded_slots ) );
	return text;
}

} // namespace pyra::pvue
