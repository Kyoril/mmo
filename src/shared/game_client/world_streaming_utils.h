// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "math/vector3.h"
#include "terrain/constants.h"

#include <cmath>
#include <cstdlib>
#include <limits>
#include <algorithm>
#include <vector>

namespace mmo
{
	/// Number of terrain pages which are kept loaded around the player in each direction.
	/// Mirrors the radius the world state hands to its LoadedPageSection: only the page the
	/// player stands on and its direct neighbors have terrain tiles and world geometry.
	constexpr int32 LoadedPageRadius = 1;

	/// Index of the terrain page a world coordinate falls into. The page grid is centered on
	/// page 32, which is where the world origin sits.
	/// @param worldCoordinate A world space x or z coordinate.
	/// @return The page index along that axis.
	inline int32 GetTerrainPageIndex(const float worldCoordinate)
	{
		return static_cast<int32>(
			std::floor(worldCoordinate / static_cast<float>(terrain::constants::PageSize))) + 32;
	}

	/// Decides whether a teleport on the same map has to load the world around its destination
	/// before the character may resume playing there.
	///
	/// Only the pages around the player are streamed in, and the server flags the character as
	/// falling after a teleport. A destination outside that square therefore has no terrain and
	/// no world geometry on the client yet: dropped there right away, the character falls
	/// through the world while the pages stream in asynchronously.
	///
	/// Inside the square a page can still be streaming in, for example right after the character came into reach of it.
	///
	/// @param from Position the character is teleported away from.
	/// @param to Position the character is teleported to.
	/// @param isTerrainLoaded Whether the terrain at the destination is complete.
	/// @param isPlacingObjects Whether buildings or other objects are still to be placed somewhere. Nobody knows where,
	///        so this only counts for more than a short jump like a blink, which would flash the loading screen.
	/// @return true if the world around the destination has to be loaded first.
	inline bool TeleportNeedsWorldLoad(const Vector3& from, const Vector3& to, const bool isTerrainLoaded = true, const bool isPlacingObjects = false)
	{
		constexpr float shortJumpDistance = 60.0f;
		if (!isTerrainLoaded || (isPlacingObjects && (to - from).GetLength() > shortJumpDistance))
		{
			return true;
		}

		const int32 pageDistanceX = std::abs(GetTerrainPageIndex(to.x) - GetTerrainPageIndex(from.x));
		const int32 pageDistanceZ = std::abs(GetTerrainPageIndex(to.z) - GetTerrainPageIndex(from.z));

		return pageDistanceX > LoadedPageRadius || pageDistanceZ > LoadedPageRadius;
	}

	/// Finds the page the loaded square can stay centered on while the camera travels along a path, so
	/// that no page has to stream in or out on the way.
	///
	/// @param path Places the camera passes through.
	/// @param pageX In: the page the loaded square is centered on now. It is kept if it will do, which
	///        saves loading another one. Out: index of the page to use along x, if there is one.
	/// @param pageZ Same along z.
	/// @return false if the path is too long for that: somewhere it would come closer than half a page
	///         to the edge of the loaded square.
	inline bool FindFixedStreamingPage(const std::vector<Vector3>& path, int32& pageX, int32& pageZ)
	{
		constexpr float pageSize = static_cast<float>(terrain::constants::PageSize);
		constexpr float minimumMargin = pageSize * 0.5f;

		// How far a page has to be left before the edge of the square around it is reached
		const auto getMargin = [&path](const int32 centerX, const int32 centerZ)
		{
			const float minX = static_cast<float>(centerX - 32 - LoadedPageRadius) * pageSize;
			const float minZ = static_cast<float>(centerZ - 32 - LoadedPageRadius) * pageSize;
			constexpr float size = pageSize * static_cast<float>(LoadedPageRadius * 2 + 1);

			float margin = std::numeric_limits<float>::max();
			for (const Vector3& position : path)
			{
				margin = std::min({ margin, position.x - minX, minX + size - position.x, position.z - minZ, minZ + size - position.z });
			}

			return margin;
		};

		if (path.empty())
		{
			return false;
		}

		if (getMargin(pageX, pageZ) >= minimumMargin)
		{
			return true;
		}

		float bestMargin = minimumMargin;
		bool found = false;
		for (const Vector3& position : path)
		{
			const int32 candidateX = GetTerrainPageIndex(position.x);
			const int32 candidateZ = GetTerrainPageIndex(position.z);
			const float margin = getMargin(candidateX, candidateZ);
			if (margin >= bestMargin && (!found || margin > bestMargin))
			{
				bestMargin = margin;
				pageX = candidateX;
				pageZ = candidateZ;
				found = true;
			}
		}

		return found;
	}
}
