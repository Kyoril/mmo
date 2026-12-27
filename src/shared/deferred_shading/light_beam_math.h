// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "math/vector3.h"
#include "math/vector4.h"

#include <algorithm>
#include <cmath>

/// @brief Where light falls through a tree canopy: the projection of the tiling gap pattern along the sun.
/// @remark Dependency-free so the headless deferred_shading_tests target can compile it.
namespace mmo::light_beams
{
	/// @brief How many beam widths one repeat of the gap pattern covers. GenerateLightBeamPattern draws its
	///        typical gap 1 / PatternTileWidths of the texture wide.
	constexpr float PatternTileWidths = 64.0f;

	/// @brief World height of the horizontal plane the gap pattern lies in: gaps are fixed there, and beams tilt
	///        around them as the sun moves.
	/// @remark Constant for the whole world. A plane that followed the camera or the terrain would slide the
	///         pattern along whenever the player walks uphill.
	///         About where most treetops of the world are: the further a beam's gap is from the plane, the faster
	///         the beam drifts with a low sun.
	constexpr double PatternPlaneHeight = 30.0;

	/// @brief Height of the sun (y of the unit vector toward it) below which there are no beams.
	constexpr float SunFadeStart = 0.05f;

	/// @brief Height of the sun (y of the unit vector toward it) from which beams have their full strength.
	constexpr float SunFadeEnd = 0.12f;

	/// @brief Maps camera-relative world positions onto the gap pattern.
	/// @details uv = (dot(rowU.xyz, p - camera) + rowU.w, dot(rowV.xyz, p - camera) + rowV.w).
	///          A low sun flattens the pattern into thin sheets, so it is stretched along the sun's horizontal
	///          direction. The stretch only takes powers of two and crossfades from one to the next: a stretch that
	///          followed the sun continuously would sweep the pattern across the world, far from the origin at a
	///          multiple of the sun's own speed.
	struct Projection
	{
		/// @brief Row producing the u coordinate, for both stretch levels.
		Vector4 rowU[2];

		/// @brief Row producing the v coordinate, for both stretch levels.
		Vector4 rowV[2];

		/// @brief Weight of level 1; level 0 gets 1 - levelBlend. Exactly 0 or 1 outside the crossfades.
		float levelBlend = 0.0f;

		/// @brief Strength factor for the sun's height: 0 at the horizon and below, 1 for a high sun.
		float sunFade = 0.0f;
	};

	/// @brief Smooth 0..1 ramp between two edges.
	[[nodiscard]] inline float SmoothRamp(const float from, const float to, const float value)
	{
		const float t = std::clamp((value - from) / (to - from), 0.0f, 1.0f);
		return t * t * (3.0f - 2.0f * t);
	}

	/// @brief Computes the projection of the gap pattern along the sun.
	/// @param towardSun Unit vector toward the sun. Any other vector is accepted and yields finite rows.
	/// @param cameraPosition World position the rows are relative to.
	/// @param beamWidth Diameter of a typical beam in metres.
	[[nodiscard]] inline Projection ComputeProjection(const Vector3& towardSun, const Vector3& cameraPosition, const float beamWidth)
	{
		Projection result;
		result.sunFade = SmoothRamp(SunFadeStart, SunFadeEnd, towardSun.y);

		// Below the fade the beams are invisible, the rows only have to stay finite.
		const double height = std::max(static_cast<double>(towardSun.y), static_cast<double>(SunFadeStart) * 0.5);
		const double slideX = -static_cast<double>(towardSun.x) / height;
		const double slideZ = -static_cast<double>(towardSun.z) / height;

		// A gap one unit long along the sun's main horizontal axis is only sqrt(1 - s^2) wide across the beam.
		const bool alongX = std::abs(towardSun.x) >= std::abs(towardSun.z);
		const float along = alongX ? towardSun.x : towardSun.z;
		const float level = std::max(-0.5f * std::log2(std::max(1.0f - along * along, 1e-3f)), 0.0f);
		const float lowerLevel = std::floor(level);
		result.levelBlend = SmoothRamp(0.35f, 0.65f, level - lowerLevel);

		const double tile = static_cast<double>(PatternTileWidths) * std::max(static_cast<double>(beamWidth), 0.01);
		for (int i = 0; i < 2; ++i)
		{
			const double stretch = std::exp2(static_cast<double>(lowerLevel) + i);
			const double scaleU = 1.0 / (alongX ? tile * stretch : tile);
			const double scaleV = 1.0 / (alongX ? tile : tile * stretch);

			// The camera's own coordinate is wrapped here, in double precision, so the shaders only ever handle
			// small numbers however far from the origin the camera is.
			const double cameraHeight = static_cast<double>(cameraPosition.y) - PatternPlaneHeight;
			const double offsetU = (static_cast<double>(cameraPosition.x) + slideX * cameraHeight) * scaleU;
			const double offsetV = (static_cast<double>(cameraPosition.z) + slideZ * cameraHeight) * scaleV;
			result.rowU[i] = Vector4(static_cast<float>(scaleU), static_cast<float>(slideX * scaleU), 0.0f, static_cast<float>(offsetU - std::floor(offsetU)));
			result.rowV[i] = Vector4(0.0f, static_cast<float>(slideZ * scaleV), static_cast<float>(scaleV), static_cast<float>(offsetV - std::floor(offsetV)));
		}

		return result;
	}
}
