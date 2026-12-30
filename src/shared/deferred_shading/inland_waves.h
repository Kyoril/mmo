// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "ocean_settings.h"

#include "graphics/water_waves.h"

namespace mmo
{
	/// @brief The waves of lakes and rivers: a light wind over a short stretch of water, so the waves
	///        are some metres long, with shorter ones on top, and come from many directions. How large and how strong a
	///        particular water shows them is up to its material.
	inline OceanSettings MakeInlandWaveSettings()
	{
		static_assert(water_waves::CascadeCount == 2 && water_waves::CascadeCount < OceanCascadeCount);

		OceanSettings settings;
		settings.windSpeed = 5.0f;
		settings.windDirection = 35.0f;
		settings.fetch = 4.0f;
		settings.spread = 2.5f;
		settings.waveScale = 1.0f;
		settings.choppiness = 1.0f;

		// The unused last cascade starts beyond any wave the second one can hold.
		settings.cascadeSizes = { water_waves::PatchSizes[0], water_waves::PatchSizes[1], 0.01f };
		settings.cascadeWeights = { 1.0f, 0.8f, 0.0f };

		// The small patch repeats every few metres, so it only gets what is much smaller than that.
		settings.cascadeHandoverCycles = 12.0f;
		settings.shortWaveLength = 0.06f;
		return settings;
	}
}
