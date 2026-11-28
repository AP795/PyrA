// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// What a viewer reports when a slide closes: how long the user waited for the
// display after an action, and each cache's hit ratio and peak occupation.
// The same report is kept in JS for the browser page (web/pvue_view.js,
// Pvue.SlideReport); both produce the same text from the same events.
//
// Times are milliseconds on the caller's monotonic clock. The caches are the
// caller's: it names them at open, and every row of the report is one of them.
//
// A user action whose view the displayed complete frame covers is served from
// the shown image. Any other starts a wait, unless one runs; the wait ends when
// a complete frame covering the current view is displayed, or when an action
// brings the view back into the shown image. Actions before the slide's first
// display belong to the open and are not counted.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace pyra::pvue {

// One reading of a cache. cap_bytes 0: the cache is off. hits_known false:
// the backend does not count lookups (OpenSlide).
struct CacheSample {
	uint64_t used_bytes = 0;
	uint64_t cap_bytes = 0;
	uint64_t hits = 0;
	uint64_t misses = 0;
	bool hits_known = true;
};


class SlideReport {
public:
	void opened ( std::string path, double t_ms, std::vector<std::string> caches );
	bool is_open () const { return open_; }
	void close () { open_ = false; }
// A cache that appears after the open (a browser client starting late); its
// index follows the declared ones.
	std::size_t add_cache ( std::string name );
	std::size_t cache_count () const { return caches_.size(); }
	void action ( bool covered, double t_ms );
	void shown ( bool covers_current, double t_ms );
// The cache's counts restart: those so far are carried into the report.
	void cache ( std::size_t index, const CacheSample &sample );
	void cache_reset ( std::size_t index );
	std::string text ( double t_ms ) const;

private:
	struct Cache {
		std::string name;
		std::optional<CacheSample> last;
		uint64_t peak_bytes = 0;
		uint64_t carried_hits = 0;
		uint64_t carried_misses = 0;
	};
	std::string path_;
	std::vector<Cache> caches_;
	std::vector<double> waits_;
	std::optional<double> first_display_;
	double opened_at_ = 0;
	double wait_start_ = 0;
	uint64_t actions_ = 0;
	uint64_t served_ = 0;
	bool open_ = false;
	bool waiting_ = false;
};

} // namespace pyra::pvue
