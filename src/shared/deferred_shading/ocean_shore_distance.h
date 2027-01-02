// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace mmo
{
	/// @brief Turns the terrain's two-channel ocean mask into the four-channel texture the ocean
	///        shaders sample, adding the horizontal distance to the shore.
	///
	/// Shore foam driven by water depth alone collapses into a thin line on any steep beach (the
	/// water is metres deep a few metres out), so the foam bands follow the distance from the shore
	/// instead, as WoW's water does. Header-only and dependency-free for deferred_shading_tests.
	namespace ocean_shore
	{
		/// @brief Distance (m) that encodes as 255 in the blue channel. OceanRenderCommon.hlsli
		///        decodes with the same value.
		constexpr float DistanceRange = 32.0f;

		/// @brief Builds the shader mask: R = ocean present, G = depth (as the terrain encoded it),
		///        B = distance to the nearest shore texel / DistanceRange, A = 255.
		/// @param rg The terrain mask, texelsPerSide^2 texels of R and G (terrain::ocean_mask layout).
		/// @param texelsPerSide Texels per side.
		/// @param texelSize World size of one texel (m).
		/// @param outRgba Receives texelsPerSide^2 * 4 bytes.
		/// @remark A shore texel is one where the ground reaches the sea level (G = 0, also on all land).
		///         Other water next to the ocean (R = 0 with a depth) is no shore. Distances use a two-pass 3-4 chamfer transform, within a few
		///         percent of Euclidean - plenty for foam bands.
		inline void BuildShaderMask(const std::vector<uint8>& rg, const uint32 texelsPerSide, const float texelSize, std::vector<uint8>& outRgba)
		{
			const size_t count = static_cast<size_t>(texelsPerSide) * texelsPerSide;
			outRgba.assign(count * 4, 255);
			if (rg.size() < count * 2 || texelsPerSide == 0)
			{
				return;
			}

			constexpr float straight = 1.0f;
			constexpr float diagonal = 1.41421356f;
			const float infinity = std::numeric_limits<float>::max() * 0.5f;

			std::vector<float> distance(count);
			for (size_t i = 0; i < count; ++i)
			{
				const bool shore = rg[i * 2 + 1] == 0;
				distance[i] = shore ? 0.0f : infinity;
			}

			// The mask is rebuilt whenever terrain streams in around the player, half a million texels at a time.
			// So the rows go through without a check per texel: what comes from the row next to it can be
			// done for many texels at once, and only what comes from the texel beside it goes step by step.
			const size_t side = texelsPerSide;
			const auto relaxFromRow = [&](float* row, const float* next)
			{
				if (side == 1)
				{
					row[0] = std::min(row[0], next[0] + straight);
					return;
				}

				row[0] = std::min(row[0], std::min(next[0] + straight, next[1] + diagonal));
				for (size_t x = 1; x + 1 < side; ++x)
				{
					row[x] = std::min(row[x], std::min(next[x] + straight, std::min(next[x - 1], next[x + 1]) + diagonal));
				}
				row[side - 1] = std::min(row[side - 1], std::min(next[side - 1] + straight, next[side - 2] + diagonal));
			};

			for (size_t z = 0; z < side; ++z)
			{
				float* row = &distance[z * side];
				if (z > 0)
				{
					relaxFromRow(row, row - side);
				}
				for (size_t x = 1; x < side; ++x)
				{
					row[x] = std::min(row[x], row[x - 1] + straight);
				}
			}

			for (size_t z = side; z-- > 0;)
			{
				float* row = &distance[z * side];
				if (z + 1 < side)
				{
					relaxFromRow(row, row + side);
				}
				for (size_t x = side - 1; x-- > 0;)
				{
					row[x] = std::min(row[x], row[x + 1] + straight);
				}
			}

			const float scale = texelSize / DistanceRange * 255.0f;
			for (size_t i = 0; i < count; ++i)
			{
				outRgba[i * 4] = rg[i * 2];
				outRgba[i * 4 + 1] = rg[i * 2 + 1];
				outRgba[i * 4 + 2] = static_cast<uint8>(static_cast<int32>(std::min(distance[i] * scale, 255.0f) + 0.5f));
				outRgba[i * 4 + 3] = 255;
			}
		}
	}
}
