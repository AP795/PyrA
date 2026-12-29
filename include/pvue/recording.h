// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// A viewer's recording of the views it rendered, and the report of its replay:
// ViewD records and replays natively; ViewW's page records the requests it
// sends, and its server checks the fit and writes the report with these
// functions, so both viewers apply one rule and print one text.
//
// A recording belongs to no file: it replays on any slide it fits. It names its
// planes by channel, focal position and kind (a colour composite or a plane),
// as the plane list does (view_entries).

#include <cstddef>
#include <string>
#include <vector>

namespace pyra::pvue {

// A plane-list entry as a recording names it, with the plane's bounds.
struct RecordedPlane {
	std::string channel;
	double z = 0;
	bool display = false;
	bool z_is_index = false;
	double x = 0;
	double y = 0;
	double width = 0;
	double height = 0;
};

// One rendered view: its rectangle and mpp, and the entry it showed.
struct RecordedRequest {
	double x = 0;
	double y = 0;
	double width = 0;
	double height = 0;
	double mpp = 0;
	std::string channel;
	double z = 0;
	bool display = false;
};

struct Recording {
	std::string source;						// the slide recorded on
	std::vector<RecordedPlane> planes;		// its plane list at Record time
	std::vector<RecordedRequest> requests;
};


// Empty when the recording fits a slide with these planes: every recorded
// request's entry (channel, Z, kind) exists there with Z in the same units, and
// the part of the request's rectangle on the recorded plane lies inside the new
// plane, give or take one output pixel. Otherwise the first mismatch.
std::string recording_fits ( const Recording &recording, const std::vector<RecordedPlane> &planes );


// The recording as text, the form ViewW's page sends and stores:
//   pvue-recording 1
//   source <path>
//   plane <display 0|1> <z_is_index 0|1> <z> <x> <y> <width> <height> <channel>
//   request <display 0|1> <z> <x> <y> <width> <height> <mpp> <channel>
// a channel being the rest of its line (empty for an unnamed plane).
std::string recording_text ( const Recording &recording );
bool parse_recording ( const std::string &text, Recording *recording, std::string *error );


struct TimingStats {
	std::size_t count = 0;
	double total_ms = 0.0;
	double mean_ms = 0.0;
	double min_ms = 0.0;
	double max_ms = 0.0;
	double median_ms = 0.0;
	double p95_ms = 0.0;			// nearest rank
	double renders_per_second = 0.0;
};

TimingStats summarize_timings ( std::vector<double> milliseconds );


// One replay: the requests recorded, the timing of every attempt
// (summarize_timings), and how many failed or came back incomplete.
struct ReplayRun {
	std::size_t recorded = 0;
	TimingStats timing;
	std::size_t failed = 0;
	std::size_t incomplete = 0;
	bool cancelled = false;
	double wall_ms = 0.0;
};

// "Recorded: 12   Attempted: 12\nFailed: 0   Incomplete: 0\nCancelled: no\n\n
// Render calls (all attempts):\nTotal: … ms\nMean: …\nMedian: …\nP95: …\n
// Min / max: … / … ms\nThroughput: … renders/s\n\nReplay wall time: … ms\n"
std::string replay_run_text ( const ReplayRun &run );

} // namespace pyra::pvue
