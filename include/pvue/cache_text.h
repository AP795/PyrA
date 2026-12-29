// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// The text a viewer's cache panel shows, one row per cache. ViewD shows it
// directly; ViewW's page has the JS twin in web/pvue_view.js (Pvue.cacheText,
// cacheTitle, levelText), and tests/vectors/cache_text.txt holds the cases both
// test suites check. Figures use integer arithmetic so the digits match.

#include "pvue_cache.h"

#include <pyra/pyra.h>

#include <cstdint>
#include <string>

namespace pyra::pvue {

// One cache as its panel row shows it. PYRA_STAT_UNAVAILABLE bytes: the backend
// does not say (OpenSlide's compressed cache); tiles and hits likewise.
struct CacheRow {
	uint64_t bytes = PYRA_STAT_UNAVAILABLE;
	uint64_t cap = 0;
	uint64_t tiles = PYRA_STAT_UNAVAILABLE;
	uint64_t hits = PYRA_STAT_UNAVAILABLE;
	uint64_t misses = PYRA_STAT_UNAVAILABLE;
	uint64_t bypassed = 0;
};

CacheRow compressed_row ( const CacheUse &use );
CacheRow decoded_row ( const CacheUse &use );


// "12.3 / 256 MiB · 448 tiles · 5% full · 99.7% hits" (" · 3 bypassed" when tiles
// were sent past a compressed cache); "off" for a zero budget, "—" where the
// backend does not say. MiB with one decimal below 10 MiB, none above; the hit
// ratio rounded down, so a cache that missed never reads 100%.
std::string cache_text ( const CacheRow &row );


// Its tooltip: the bytes per tile held and the lookups behind the hit ratio.
std::string cache_title ( const CacheRow &row, bool compressed );


// One level's share of a per-level cache (pyra_get_cache_usage): the tiles each
// cache holds there, and the decoded slots allocated. level -1: none yet.
struct LevelUse {
	int32_t level = -1;
	bool synthetic = false;
	uint64_t compressed_tiles = 0;
	uint64_t decoded_tiles = 0;
	uint64_t decoded_slots = 0;
};

// The level `level` (-1: the last render's) of a native slide in per-level
// topology; false in Arena topology or where the backend does not say.
bool level_use ( pyra_wsi *wsi, int32_t level, LevelUse *use );
// The same from a pyra_get_cache_usage answer.
bool level_use_of ( const pyra_cache_usage &usage, LevelUse *use );


// "Level 3: TBF 120 tiles · PBF 90 / 128 slots (70%)"; "Level: awaiting first
// render"; "Level 5: synthetic, no tile cache".
std::string level_text ( const LevelUse &use );

} // namespace pyra::pvue
