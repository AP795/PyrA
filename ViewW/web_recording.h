// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// Record / Replay for the page: it records the view requests it sends and
// replays them; the server applies Pvue's rules (recording.h) to them, so the
// page and ViewD fit and report a recording alike.

#include <pyra/pyra.h>

#include <string>

namespace httplib { struct Request; }

namespace pyra::web {

// POST /api/recording/check: the recording (Pvue's recording text, the request
// body) against the open slide's plane list. {"fits":true} or
// {"fits":false,"mismatch":"..."}. Throws std::invalid_argument for a malformed
// recording.
std::string recording_check_json ( pyra_wsi *wsi, const std::string &body );

// POST /api/recording/report: a replay's figures as the page measured them
// (recorded, failed, incomplete, cancelled, wall_ms, times: comma-separated ms,
// source: the slide recorded on, path: the slide replayed on, renderer) as
// {"text":"..."}: Pvue's replay report.
std::string replay_report_json ( const httplib::Request &request );

} // namespace pyra::web
