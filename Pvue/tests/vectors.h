// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// The case files of tests/vectors/, which the C++ tests and their JS twins
// (web/pvue_view_test.cjs) both read: one case per line, "kind word... -> result",
// '#' lines and blank lines skipped.

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace pyra::pvue::test {

struct Vector {
	std::string line;
	std::string kind;
	std::vector<std::string> words;		// between the kind and "->"
	std::string result;					// after "->", trimmed

	// Word `at` as a number; "-" is unknown (PYRA_STAT_UNAVAILABLE as an integer).
	double number ( std::size_t at ) const { return std::stod( words.at( at ) ); }
	uint64_t stat ( std::size_t at ) const {
		return words.at( at ) == "-" ? std::numeric_limits<uint64_t>::max() : std::stoull( words.at( at ) );
	}
	std::vector<double> results () const {
		auto values = std::vector<double>{};
		auto stream = std::istringstream( result );
		for (auto word = std::string{}; stream >> word;)
			values.push_back( std::stod( word ) );
		return values;
	}
};


inline std::vector<Vector> read_vectors ( const char *file, const char *kind )
{
	const auto path = std::filesystem::path( PYRA_PVUE_VECTORS_DIR ) / file;
	auto stream = std::ifstream( path, std::ios::binary );
	if (!stream)
		throw std::runtime_error( std::format( "cannot read {}", path.string() ) );
	auto vectors = std::vector<Vector>{};
	for (auto line = std::string{}; std::getline( stream, line );) {
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		if (line.empty() || line.front() == '#')
			continue;
		const auto arrow = line.find( "->" );
		if (arrow == std::string::npos)
			throw std::runtime_error( "no \"->\" in: " + line );
		auto vector = Vector{ line };
		auto head = std::istringstream( line.substr( 0, arrow ) );
		head >> vector.kind;
		if (vector.kind != kind)
			continue;
		for (auto word = std::string{}; head >> word;)
			vector.words.push_back( word );
		vector.result = line.substr( arrow + 2 );
		const auto first = vector.result.find_first_not_of( ' ' );
		vector.result = first == std::string::npos ? std::string{} : vector.result.substr( first );
		vectors.push_back( std::move( vector ) );
	}
	if (vectors.empty())
		throw std::runtime_error( std::format( "no {} cases in {}", kind, file ) );
	return vectors;
}


inline bool near ( double a, double b )
{
	return std::abs( a - b ) <= 1e-9 * std::max( 1.0, std::abs( b ) );
}

} // namespace pyra::pvue::test
