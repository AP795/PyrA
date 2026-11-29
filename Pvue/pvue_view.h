// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// What every Pvue viewer shows the same way: the limits and defaults of its
// views. ViewD uses them directly; ViewW's server sends them to its page with
// /api/state, so the page holds no copy.

#include <cstdint>

namespace pyra::pvue {

// Both raster axes of a rendered view; the browser client renders within the same bound.
inline constexpr auto kMaxRenderEdge = 4096u;
// The longest edge of an overview (minimap) render.
inline constexpr auto kOverviewEdge = 256u;
//
// Halo band rendered around the visible view on every side, as a percentage of
// the view's raster width, so slow panning moves over pixels already rendered.
// 0 renders the exact view.
inline constexpr auto kViewHaloDefaultPercent = 20;
inline constexpr auto kViewHaloMaxPercent = 50;
//
// The plane-list name of a colour composite (display_composites).
inline constexpr auto kColourChannel = "Colour (R, G, B)";
//
// The largest TBF or PBF a viewer's Settings accept, MiB.
inline constexpr auto kCacheMaxMiB = 1048576u;
//
// The browser page schedules at most one render per this many milliseconds of
// navigation; ViewD renders at once (one render runs, one latest view waits).
inline constexpr auto kRenderDelayMs = 35;

} // namespace pyra::pvue
