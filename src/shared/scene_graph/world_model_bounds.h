// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "math/aabb.h"

#include <functional>

namespace mmo
{
	class WorldModel;

	/// @brief Gets the bounds of a world model in its own space, grown by its visible child models (nested ones included).
	///        WorldModel::GetBoundingBox knows neither after loading.
	/// @param path Path of the world model.
	/// @param findModel Finds a world model by path; nullptr leaves it out.
	/// @return The bounds, null if the model was not found.
	[[nodiscard]] AABB GetWorldModelBounds(const String& path, const std::function<const WorldModel*(const String& path)>& findModel);
}
