// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "math/quaternion.h"
#include "math/vector3.h"

namespace mmo
{
	/// @brief Light of scenes which are rendered forward without any light of their own: the model
	///        frames of the client's UI and the editor's preview viewports.
	/// @remark Colour, intensity and ambient are those of Falwyn Forest at noon (environment profile 1),
	///         so a model looks like it does in the game. Only the direction differs: it is fixed relative
	///         to the camera, so the visible side of the model is always lit.
	namespace preview_lighting
	{
		/// @brief Colour of the key light.
		inline const Vector3 KeyColor(1.0f, 0.96f, 0.88f);

		/// @brief Intensity of the key light.
		constexpr float KeyIntensity = 1.15f;

		/// @brief Ambient light.
		inline const Vector3 AmbientColor(0.069f, 0.0795f, 0.093f);

		/// @brief Gets the direction toward the key light: above and slightly right of the camera.
		/// @param cameraOrientation World space orientation of the camera, which looks along -Z.
		/// @return Normalised world space direction toward the light.
		inline Vector3 GetDirectionToKeyLight(const Quaternion& cameraOrientation)
		{
			return (cameraOrientation * Vector3(0.45f, 0.6f, 1.0f)).NormalizedCopy();
		}
	}
}
