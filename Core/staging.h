// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

#include <atomic>
#include <chrono>
#include <filesystem>
#include <format>
#include <system_error>

namespace pyr {

// Atomically move a staged file or directory into a vacant name on its volume.
// An existence check followed by a replacing rename would lose a concurrent export.
void publish_new ( const std::filesystem::path &source,
	const std::filesystem::path &target, std::error_code &ec );


// Own only directories successfully reserved by this instance. Stage on the
// destination volume so publication never needs a copy or a delete-first step.
class StagingDirectory {
public:
	StagingDirectory () = default;
	StagingDirectory ( const StagingDirectory & ) = delete;
	StagingDirectory &operator= ( const StagingDirectory & ) = delete;

	~StagingDirectory () {
		if (!path_.empty()) {
			auto ignored = std::error_code{};
			std::filesystem::remove_all( path_, ignored );
		}
	}

	bool create ( const std::filesystem::path &directory, std::error_code &ec ) {
		if (!path_.empty()) {
			ec = std::make_error_code( std::errc::file_exists );
			return false;
		}
		static std::atomic<unsigned long long> sequence{};
		const auto root = std::filesystem::absolute( directory.empty() ? "." : directory, ec );
		if (ec)
			return false;
		for (;;) {
			auto candidate = root / std::format( "_.staging.{}.{}_",
				std::chrono::steady_clock::now().time_since_epoch().count(), sequence.fetch_add( 1 ) );
			if (std::filesystem::create_directory( candidate, ec )) {
				path_.swap( candidate );
				return true;
			}
			if (ec && ec != std::errc::file_exists)
				return false;
		}
	}

	const std::filesystem::path &path () const { return path_; }

private:
	std::filesystem::path path_;
};


enum class PublishPolicy { Create, Replace };


inline void publish_file ( const std::filesystem::path &source,
	const std::filesystem::path &target, PublishPolicy policy, std::error_code &ec )
{
	if (policy == PublishPolicy::Replace)
		std::filesystem::rename( source, target, ec );
	else
		publish_new( source, target, ec );
}

} // namespace pyr
