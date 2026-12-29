// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "pvue/settings.h"
#include "pvue/pvue_http.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace pyra::pvue {

namespace {

struct TextEntry {
	const char *key;
	const char *text;
};

// In SettingsText order.
constexpr auto kTexts = std::array<TextEntry, size_t( SettingsText::Count )>{ {
	{ "cache_hint", "TBF holds compressed tiles, PBF decoded ones. A new size or type reopens the open slide, "
		"keeping the view, with every cache empty. A reset empties one cache and restarts its hit count." },
	{ "server_reset_hint", "Resetting the server TBF leaves the browser's HTTP cache as it is: tiles the browser "
		"already holds are not asked for again." },
	{ "remembered_browser", "This browser remembers the settings." },
	{ "remembered_viewer", "The viewer remembers the settings." },
	{ "server", "Server" },
	{ "browser", "Browser" },
	{ "tbf", "TBF · MiB" },
	{ "pbf", "PBF · MiB" },
	{ "pbf_zero", "0 keeps no decoded tiles." },
	{ "cache_type", "Cache type" },
	{ "cache_type_hint", "Arena: one pool per cache for the whole slide. Per level: one pool per level, sized to "
		"its tiles." },
	{ "arena", "Arena" },
	{ "per_level", "Per level" },
	{ "reset_tbf", "Reset TBF" },
	{ "reset_pbf", "Reset PBF" },
	{ "report", "Show a slide report when a slide is closed" },
	{ "report_hint_web", "The report gives the wait for the display after a user action and each cache's hit "
		"ratio and peak. It is shown when another slide is opened or the open one reopens; after the tab is "
		"closed, at the next start." },
	{ "report_hint_desktop", "The report gives the wait for the display after a user action and each cache's hit "
		"ratio and peak. It is shown when another slide is opened, the open one reopens, or the viewer exits." },
	{ "icc", "Apply embedded ICC profile" },
	{ "icc_unusable", "The selected view has no usable ICC profile." },
	{ "openslide_cache", "OpenSlide keeps its own cache" },
	{ "no_slide", "No slide is open: the settings apply to the next one." },
	{ "zoom_step", "Zoom step" },
	{ "zoom_step_hint", "The zoom factor of a +/− key press or a wheel notch." },
	{ "halo", "Halo · %" },
	{ "halo_hint", "Rendered beyond the view on every side, as a share of its width, so that a short pan shows "
		"pixels already rendered; 0 renders the view only. A larger halo makes each frame slower." },
	{ "cancel", "Cancel" },
	{ "apply", "Apply" },
	{ "title", "Settings" },
} };


// A JSON string literal of UTF-8 `text`: quotes and backslashes escaped.
std::string json_string ( const char *text )
{
	auto out = std::string( "\"" );
	for (const auto *c = text; *c; ++c) {
		if (*c == '"' || *c == '\\')
			out += '\\';
		out += *c;
	}
	return out + "\"";
}

} // namespace


const char *settings_text_key ( SettingsText text )
{
	const auto index = size_t( text );
	return index < kTexts.size() ? kTexts[index].key : "";
}


const char *settings_text ( SettingsText text )
{
	const auto index = size_t( text );
	return index < kTexts.size() ? kTexts[index].text : "";
}


int view_halo_setting ( double percent )
{
	if (!std::isfinite( percent ))
		return kViewHaloDefaultPercent;
	return int( std::clamp( std::round( percent ), 0.0, double( kViewHaloMaxPercent ) ) );
}


bool cache_size_valid ( CacheField field, double mib, double max_mib )
{
	const auto minimum = double( field == CacheField::Tbf ? kCacheTbfMinMiB : kCachePbfMinMiB );
	return std::isfinite( mib ) && mib >= minimum && mib <= max_mib;
}


SettingsApply settings_apply ( const CacheChoice &before, const CacheChoice &after, bool reset_compressed,
	bool reset_decoded, bool slide_open )
{
	if (!slide_open)
		return {};
	if (!( before == after ))
		return { true, false, false };
	return { false, reset_compressed, reset_decoded };
}


std::string settings_json ()
{
	auto texts = std::string{};
	for (const auto &entry : kTexts)
		texts += std::format( "{}{}:{}", texts.empty() ? "" : ",", json_string( entry.key ), json_string( entry.text ) );
	return std::format( "{{\"texts\":{{{}}},\"tbf_min\":{},\"pbf_min\":{},\"cache_max_mib\":{},"
		"\"client_cache_max_mib\":{},\"halo_default\":{},\"halo_max\":{}}}",
		texts, kCacheTbfMinMiB, kCachePbfMinMiB, kCacheMaxMiB, kClientCacheMaxMiB, kViewHaloDefaultPercent,
		kViewHaloMaxPercent );
}

} // namespace pyra::pvue
