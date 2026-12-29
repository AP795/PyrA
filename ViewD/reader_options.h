// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

#include "pvue/pvue_view.h"

#include <pyra/pyra.h>

namespace pyra::test {

inline constexpr auto kBytesPerMiB = uint64_t{ 1024 } * 1024;
// The largest TBF or PBF the Settings dialog and the status file accept
// (Pvue's, as in the web viewer's Settings).
inline constexpr auto kCacheMaxMiB = int( pyra::pvue::kCacheMaxMiB );

inline pyra_context_options reader_options ( pyra_backend backend = PYRA_BACKEND_NATIVE )
{
	auto options = pyra_context_options{};
	pyra_context_options_init( &options );
	options.backend = backend;
	return options;
}

} // namespace pyra::test
