// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// A table of keyed UI texts (settings.cpp, contrast.cpp) and its JSON object,
// which the browser pages take their texts from.

#include <format>
#include <string>

namespace pyra::pvue {

struct TextEntry {
	const char *key;
	const char *text;
};


// A JSON string literal of UTF-8 `text`: quotes and backslashes escaped.
inline std::string text_json_string ( const char *text )
{
	auto out = std::string( "\"" );
	for (const auto *c = text; *c; ++c) {
		if (*c == '"' || *c == '\\')
			out += '\\';
		out += *c;
	}
	return out + "\"";
}


// {"<key>":"<text>",...}
template <typename Table>
std::string text_table_json ( const Table &table )
{
	auto texts = std::string{};
	for (const auto &entry : table)
		texts += std::format( "{}{}:{}", texts.empty() ? "" : ",", text_json_string( entry.key ),
			text_json_string( entry.text ) );
	return "{" + texts + "}";
}

} // namespace pyra::pvue
