// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

namespace mmo
{
	class AABB;
	class PlacementReachIndex;
	class Quaternion;
	class Vector3;

	/// @brief Gets the world-space bounds of a placed world model, child models included.
	/// @return A null box if the model could not be loaded.
	AABB GetWorldModelPlacementBounds(const String& worldModel, const Vector3& position, const Quaternion& rotation, const Vector3& scale);

	/// @brief Writes a world's index of far-reaching placements, or removes the file if there are none.
	/// @param worldDirectory The directory of the world's pages, e.g. "Worlds/Development/Development".
	/// @return False if the file could not be written or removed.
	bool SavePlacementReachIndex(const String& worldDirectory, const PlacementReachIndex& index);

	/// @brief Builds a world's index of far-reaching placements from its entity files (see PlacementReachIndex).
	/// @details The world editor keeps the index up to date when it saves a world. This is for changes made without it:
	///          placements written by a tool, or a world model that has grown.
	/// @param worldDirectory The directory of the world's pages, e.g. "Worlds/Development/Development".
	/// @return False if there are no placements, or one of them or its world model could not be read. The index stays as it
	///         is then.
	bool BakePlacementReach(const String& worldDirectory);
}
