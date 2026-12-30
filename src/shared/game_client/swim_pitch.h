// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "math/radian.h"
#include "math/degree.h"

#include <algorithm>

namespace mmo
{
	/// Steepest angle at which a character swims up or down, in degrees.
	constexpr float maxSwimPitchDegrees = 80.0f;

	/// How far the camera has to look down before a character at the surface dives, in degrees. The camera
	/// normally looks down on the character a little, which must not turn every stroke into a dive.
	constexpr float surfaceDivePitchDegrees = 25.0f;

	/// The pitch a swimming character takes over from the camera while the right mouse button is held.
	/// @param cameraPitch Pitch of the camera, negative when it looks down.
	/// @param atSurface Whether the character floats at the surface.
	[[nodiscard]] inline Radian GetSwimPitch(const Radian cameraPitch, const bool atSurface)
	{
		const float degrees = cameraPitch.GetValueDegrees();
		if (atSurface && degrees <= 0.0f && degrees > -surfaceDivePitchDegrees)
		{
			return Radian(0.0f);
		}

		return Radian(Degree(std::clamp(degrees, -maxSwimPitchDegrees, maxSwimPitchDegrees)));
	}
}
