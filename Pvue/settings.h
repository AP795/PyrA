// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// Pvue's viewer settings: their bounds, clamps and texts, and what applying a
// cache choice does. ViewD's Qt dialog uses them directly; the browser viewers
// (ViewW, WSIA's web viewer) receive the texts and bounds as settings_json() and
// build their dialog with web/pvue_settings.js, whose rules are the JS twins in
// web/pvue_view.js (Pvue.settings). tests/vectors/settings.txt holds the cases
// both test suites check.

#include "pvue_view.h"

#include <cstdint>
#include <string>

namespace pyra::pvue {

// A cache's smallest size a viewer accepts, MiB: a compressed cache holds at
// least one tile; a decoded cache may be off. The largest is the viewer's
// (kCacheMaxMiB for a reader, kClientCacheMaxMiB for the browser client).
inline constexpr auto kCacheTbfMinMiB = 1u;
inline constexpr auto kCachePbfMinMiB = 0u;


// Every text a Settings dialog shows. settings_text_key names it in
// settings_json() and the vectors.
enum class SettingsText {
	CacheHint,
	ServerResetHint,
	RememberedBrowser,
	RememberedViewer,
	Server,
	Browser,
	Tbf,
	Pbf,
	PbfZero,
	CacheType,
	CacheTypeHint,
	Arena,
	PerLevel,
	ResetTbf,
	ResetPbf,
	Report,
	ReportHintWeb,
	ReportHintDesktop,
	Icc,
	IccUnusable,
	OpenSlideCache,
	NoSlide,
	ZoomStep,
	ZoomStepHint,
	Halo,
	HaloHint,
	Cancel,
	Apply,
	Title,
	Count
};

const char *settings_text_key ( SettingsText text );
const char *settings_text ( SettingsText text );


// A halo percent as a setting: rounded and kept within 0..kViewHaloMaxPercent;
// anything not a number is the default.
int view_halo_setting ( double percent );


enum class CacheField { Tbf, Pbf };

// A cache size within its field's minimum and `max_mib`.
bool cache_size_valid ( CacheField field, double mib, double max_mib );


// One reader's caches as a Settings dialog chooses them.
struct CacheChoice {
	double tbf_mib = 0.0;
	double pbf_mib = 0.0;
	int topology = 0;			// PYRA_CACHE_ARENA or PYRA_CACHE_PER_LEVEL

	bool operator== ( const CacheChoice & ) const = default;
};

// What applying one reader's choice does: a new size or type reopens the open
// slide, every cache then empty (so resets are moot); otherwise the caches
// asked for are reset in place. Without an open slide nothing happens now: the
// choice applies to the next open.
struct SettingsApply {
	bool reopen = false;
	bool reset_compressed = false;
	bool reset_decoded = false;
};

SettingsApply settings_apply ( const CacheChoice &before, const CacheChoice &after, bool reset_compressed,
	bool reset_decoded, bool slide_open );


// The texts (by settings_text_key) and bounds a browser page builds its
// Settings dialog from: {"texts":{...},"tbf_min":1,"pbf_min":0,"cache_max_mib":..,
// "client_cache_max_mib":..,"halo_max":..,"halo_default":..}.
std::string settings_json ();

} // namespace pyra::pvue
