// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <vector>

namespace mmo
{
	/// @brief Generates the tiling pattern of gaps through which light falls below a tree canopy.
	/// @details Soft, slightly irregular spots of varied size and brightness on black, gathered in loose groups with
	///          closed canopy between them. Most spots are about 1 / light_beams::PatternTileWidths of the texture wide,
	///          a few up to five times as wide: these become the dominant beams.
	/// @param size Edge length in texels. The pattern repeats seamlessly every size texels on both axes.
	/// @param seed Selects the pattern; the same seed always yields the same texture.
	/// @return size^2 texels, x fastest. 255 = the full light of the sun passes.
	/// @remark Dependency-free so the headless deferred_shading_tests target can compile it.
	[[nodiscard]] std::vector<uint8> GenerateLightBeamPattern(uint32 size, uint32 seed);
}
