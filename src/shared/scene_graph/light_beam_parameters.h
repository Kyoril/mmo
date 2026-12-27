// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "math/vector3.h"

namespace mmo
{
	/// @brief How sunlight and shade look below tree canopies, sourced from the active zone's environment profile.
	/// @remark Dependency-free so the headless deferred_shading_tests target can compile it.
	struct LightBeamParameters
	{
		/// @brief Upper bound of the beam and patch strength.
		static constexpr float MaxStrength = 8.0f;

		/// @brief Thinnest beam: about the width of a fog cell 40 m away. Thinner ones would not show.
		static constexpr float MinWidth = 0.5f;

		/// @brief Widest beam.
		static constexpr float MaxWidth = 8.0f;

		/// @brief Upper bound of the canopy haze density.
		static constexpr float MaxHazeDensity = 0.1f;

		/// @brief Brightness of the beams in the air. 0 = none.
		float strength = 1.0f;

		/// @brief Diameter of a typical beam in metres.
		float width = 1.5f;

		/// @brief Radiance of the haze in canopy shade.
		Vector3 hazeColor { 0.0f, 0.0f, 0.0f };

		/// @brief Extinction per metre the haze adds in canopy shade. 0 = none.
		float hazeDensity = 0.0f;

		/// @brief Brightness of the light patches the beams leave on the ground. 0 = none.
		float patchStrength = 1.0f;
	};
}
