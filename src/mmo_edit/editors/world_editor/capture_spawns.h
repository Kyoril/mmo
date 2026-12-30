// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "figure_builder.h"

#include <vector>

namespace mmo
{
	/// @brief Puts the creatures and objects of a map into a world scene for a picture, looking like in the client:
	///        creatures dressed, in their size and pose, objects with their light and effect. Spawns that are switched
	///        off are left out unless the picture is about them, and one that can appear at several places stands at the first.
	/// @param center Only spawns around this point are created.
	/// @param radius How far around it, in metres.
	/// @param target What the picture is about, or nullptr.
	/// @return The running animations, to be advanced once per frame.
	[[nodiscard]] std::vector<AnimationState*> AddCaptureSpawns(Scene& scene, const proto::Project& project, const ClientLooks& looks, const proto::MapEntry& map, const Vector3& center, float radius, const Vector3* target);
}
