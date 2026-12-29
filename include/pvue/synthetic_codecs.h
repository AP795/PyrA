// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// The compressions a viewer's Generate dialog offers for a synthetic slide
// (pyra_make_synthetic, pyra_make_synthetic_dicom), with their quality modes:
// one table for ViewD's dialog and ViewW's server (/api/state "synthetic").

#include <pyra/pyra.h>

#include <cstdint>
#include <string_view>
#include <vector>

namespace pyra::pvue {

struct SyntheticCodec {
	pyra_codec codec = PYRA_CODEC_JPEG;
	const char *name = "";
	bool lossless = false;			// has a lossless mode
	bool lossy = false;				// has a quality
};

inline constexpr SyntheticCodec kSyntheticCodecs[] = {
	{ PYRA_CODEC_JPEG, "JPEG", false, true },
	{ PYRA_CODEC_JPEG2000, "JPEG 2000", true, true },
	{ PYRA_CODEC_HTJ2K, "HTJ2K", true, true },
	{ PYRA_CODEC_JPEGXL, "JPEG XL", true, true },
	{ PYRA_CODEC_JPEGXR, "JPEG XR", true, true },
	{ PYRA_CODEC_LZW, "LZW", true, false },
};

// Tile edge selecting an untiled TIFF.
inline constexpr auto kSyntheticUntiledTile = 0u;
inline constexpr std::string_view kSyntheticPtfExtension = ".ptf";
inline constexpr std::string_view kSyntheticTiffExtension = ".tif";
inline constexpr std::string_view kSyntheticTiffAlternateExtension = ".tiff";
inline constexpr std::string_view kSyntheticDicomExtension = ".dcm";


inline constexpr std::string_view synthetic_extension ( bool untiled, bool dicom )
{
	return dicom ? kSyntheticDicomExtension : untiled ? kSyntheticTiffExtension : kSyntheticPtfExtension;
}


inline constexpr bool synthetic_known_extension ( std::string_view extension )
{
	return extension == kSyntheticPtfExtension || extension == kSyntheticTiffExtension ||
		extension == kSyntheticTiffAlternateExtension || extension == kSyntheticDicomExtension;
}


// Keep .tiff as another spelling of the untiled TIFF extension.
inline constexpr bool synthetic_extension_matches ( std::string_view extension, bool untiled, bool dicom )
{
	return extension == synthetic_extension( untiled, dicom ) ||
		( untiled && !dicom && extension == kSyntheticTiffAlternateExtension );
}


// The table entry of `codec`; JPEG's for an unknown one.
inline const SyntheticCodec &synthetic_codec ( pyra_codec codec )
{
	for (const auto &entry : kSyntheticCodecs)
		if (entry.codec == codec)
			return entry;
	return kSyntheticCodecs[0];
}


// The codecs this build writes for a slide of `tile_edge` (kSyntheticUntiledTile:
// an untiled TIFF) as PTF, or as DICOM, which has no untiled form.
inline std::vector<SyntheticCodec> synthetic_codecs ( uint32_t tile_edge, bool dicom )
{
	auto codecs = std::vector<SyntheticCodec>{};
	for (const auto &entry : kSyntheticCodecs) {
		const auto writes = dicom ? tile_edge != kSyntheticUntiledTile && pyra_synthetic_dicom_can_encode( entry.codec ) != 0
			: pyra_synthetic_can_encode( entry.codec, tile_edge ) != 0;
		if (writes)
			codecs.push_back( entry );
	}
	return codecs;
}


// This build writes synthetic DICOM with at least one codec.
inline bool synthetic_dicom_available ()
{
	return !synthetic_codecs( PYRA_SYNTHETIC_TILE_MIN, true ).empty();
}

} // namespace pyra::pvue
