// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

#include <functional>
#include <string>

namespace httplib { class Client; }

// Runs one named test of pyra_web_server_test's main.
using WebTestRun = std::function<void ( const char *name, const std::function<void ()> &test )>;

// The label, pixel, contrast and recolour routes, hosted by pyra_web_server_test:
// `cookie` and `token` are its browser's, on the server at `port` whose root is
// the test output directory.
void run_view_tools_tests ( const WebTestRun &run, int port, const std::string &cookie, const std::string &token );
