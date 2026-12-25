// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <array>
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

		/// @brief Largest distance the whole trail swings to either side of the centre line.
		float wander = 0.8f;

		/// @brief Wavelength of that swinging.
		float wanderLength = 26.0f;

		/// @brief Strip beside the farthest edge that is repainted with the ground texture (covers older paint).
		/// 0 paints no ground at all: what lies beside the trail and under its islands stays as it is.
		float verge = 2.0f;

		/// @brief Distance over which the repainted strip fades out at its outer border.
		float falloff = 1.0f;

		/// @brief Mean distance of the two trodden tracks from the middle of the trail.
		float trackOffset = 1.3f;

		/// @brief Width of one track.
		float trackWidth = 1.2f;

		/// @brief Strength (0..1) of the tracks; 0 = none.
		float tracks = 0.7f;

		/// @brief How unevenly (0..1) the tracks run: each swings, narrows, closes up to the other one and fades out on
		///        its own, and a footpath crosses between them. 0 = two even tracks.
		float variation = 0.6f;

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

		/// @brief Largest share (0..1) by which the vertex colours darken or lighten the ground; 0 leaves them alone.
		float shade = 0.08f;

		/// @brief Depth to which the trail is trodden into the ground.
		float sink = 0.1f;

		/// @brief Largest height of the gentle bumps and dips along the trail.
		float bumps = 0.08f;

		/// @brief Wavelength of those bumps.
		float bumpLength = 10.0f;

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

	/// @brief A position beside a trail.
	struct TrailPlace
	{
		/// @brief The position.
		float x = 0.0f;
		float z = 0.0f;

		/// @brief Distance to the centre line, positive on its +z side where the line runs along +x.
		float side = 0.0f;

		/// @brief The nearest point of the centre line.
		float footX = 0.0f;
		float footZ = 0.0f;

		/// @brief Distance along the centre line from there to its nearer end.
		float toEnd = 0.0f;
	};

	/// @brief What feet and wheels did to one position.
	struct TrailTracks
	{
		/// @brief How much (0..1) is walked here; nothing grows on it.
		float walked = 0.0f;

		/// @brief How bare (0..1) it is trodden.
		float worn = 0.0f;
	};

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

	/// @brief Distance from the centre line up to which the trail changes anything.
	float TrailReach(const TrailShape& shape);

	/// @brief Metres the position lies inside the wandering edge, negative outside.
	float TrailInside(const TrailShape& shape, const TrailPlace& place);

	/// @brief How strongly (0..1) the trail replaces what is painted at a position.
	float TrailCoverage(const TrailShape& shape, const TrailPlace& place);

	/// @brief The tracks at a position.
	TrailTracks EvaluateTracks(const TrailShape& shape, const TrailPlace& place);

	/// @brief The texture shares at (x, z).
	/// @param tracks EvaluateTracks there; where several trails meet, the largest of theirs.
	/// @param inside TrailInside there; where several trails meet, the largest of theirs.
	TrailWeights EvaluateTrail(const TrailShape& shape, float x, float z, const TrailTracks& tracks, float inside);

	/// @brief Factors for the red, green and blue vertex colour at (x, z): trodden earth a little darker and warmer, dry
	///        ground a little lighter. They stay within 1 -+ 1.25 * shade.
	/// @param inside TrailInside there; where several trails meet, the largest of theirs.
	std::array<float, 3> TrailShade(const TrailShape& shape, float x, float z, float inside);

	/// @brief Metres the trail moves the ground up or down at (x, z). 0 outside its edge.
	/// @param inside TrailInside there; where several trails meet, the largest of theirs.
	float TrailRelief(const TrailShape& shape, float x, float z, float inside);
}
