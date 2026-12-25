// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <vector>

namespace mmo::pcg::graph
{
	/// @brief How a trail looks across its width (all lengths in metres).
	/// @details The noise is anchored in the world and depends on the seed only, so trails that share a seed fit
	///          together where they meet.
	struct TrailShape
	{
		/// @brief Mean distance from the centre line to the edge of the trodden ground, per side.
		float width = 3.5f;

		/// @brief Distance over which the ground blends into the trail.
		float edge = 1.2f;

		/// @brief Largest distance the edge wanders in or out.
		float wobble = 1.0f;

		/// @brief Wavelength of that wandering.
		float wobbleLength = 9.0f;

		/// @brief Strip beside the farthest edge that is repainted with the ground texture (covers older paint).
		float verge = 2.0f;

		/// @brief Distance over which the repainted strip fades out at its outer border.
		float falloff = 1.0f;

		/// @brief Distance of the two trodden tracks from the centre line.
		float trackOffset = 1.3f;

		/// @brief Width of one track.
		float trackWidth = 1.2f;

		/// @brief Strength (0..1) of the tracks; 0 = none.
		float tracks = 0.7f;

		/// @brief Share (0..1, roughly) of the trail covered by dry spots.
		float spots = 0.25f;

		/// @brief Size of a dry spot.
		float spotSize = 7.0f;

		/// @brief Share (0..1, roughly) of the trail beside the tracks where the ground texture shows through.
		float islands = 0.2f;

		/// @brief Size of such an island.
		float islandSize = 4.0f;

		/// @brief Strength (0..1) of the thin cover of the ground texture everywhere beside the tracks.
		float growth = 0.25f;

		/// @brief Distance over which both ends of the trail fade out; 0 = round ends.
		float endFade = 6.0f;

		/// @brief Seed of the noise.
		uint64 seed = 0;
	};

	/// @brief A number of TrailShape as graphs name it.
	struct TrailNumber
	{
		/// @brief Setting name (the field's name).
		const char* name;

		/// @brief The field.
		float TrailShape::* field;

		/// @brief What it does, for the node's settings.
		const char* description;

		/// @brief Largest value the editor offers.
		float max;
	};

	/// @brief Every number of TrailShape.
	const std::vector<TrailNumber>& TrailNumbers();

	/// @brief Shares of the three textures of a trail at one position; they add up to 1.
	struct TrailWeights
	{
		/// @brief The ground beside the trail, the islands and the thin cover on it.
		float ground = 1.0f;

		/// @brief The trail itself.
		float trail = 0.0f;

		/// @brief Trodden tracks and dry spots.
		float worn = 0.0f;
	};

	/// @brief Brings every field into the range the functions below expect (finite, lengths not negative, shares 0..1).
	/// @return False if the trail has no width and paints nothing.
	bool SanitizeTrailShape(TrailShape& shape);

	/// @brief Distance from the centre line up to which the trail paints anything.
	float TrailReach(const TrailShape& shape);

	/// @brief Metres (x, z) lies inside the wandering edge, negative outside.
	/// @param distance Distance of (x, z) to the centre line.
	float TrailInside(const TrailShape& shape, float x, float z, float distance);

	/// @brief How strongly (0..1) the trail replaces what is painted at a position.
	/// @param distance Distance to the centre line.
	/// @param toEnd Distance along the centre line to its nearer end.
	float TrailCoverage(const TrailShape& shape, float distance, float toEnd);

	/// @brief How much (0..1) of a trodden track lies at (x, z).
	/// @param distance Distance of (x, z) to the centre line.
	float TrailTrack(const TrailShape& shape, float x, float z, float distance);

	/// @brief The texture shares at (x, z).
	/// @param track TrailTrack there; where several trails meet, the largest of theirs.
	/// @param inside TrailInside there; where several trails meet, the largest of theirs.
	TrailWeights EvaluateTrail(const TrailShape& shape, float x, float z, float track, float inside);
}
