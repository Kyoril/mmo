// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <array>

namespace mmo
{
	/// @brief What materials and the renderer agree on about the simulated waves of lakes and rivers.
	///
	/// The deferred renderer simulates them (WaveSimulation) and binds their slopes for the forward
	/// pass; the Water Waves material node reads them. The simulation only runs while a material that
	/// uses the node is drawn.
	namespace water_waves
	{
		/// @brief Number of wave cascades: the waves themselves and the fine ripples on them.
		constexpr uint32 CascadeCount = 2;

		/// @brief Size in metres of the patch each cascade repeats after.
		constexpr std::array<float, CascadeCount> PatchSizes { 127.0f, 13.7f };

		/// @brief Records that a surface with these waves was drawn just now.
		void NotifyDrawn();

		/// @brief Whether a surface with these waves was drawn within the last moments.
		[[nodiscard]] bool WereDrawnRecently();
	}
}
