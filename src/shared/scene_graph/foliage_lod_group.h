// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "math/vector3.h"
#include "math/vector4.h"

#include <vector>

namespace mmo
{
	/// @brief Decides for each of a set of plants which detail level of its mesh is drawn.
	/// @details The decision follows the viewer, not the camera of a render pass, so a plant has the same shape
	///          in the picture and in the shadow maps. The render chunks of all levels of one mesh in one
	///          foliage cell share a group and draw the instances the group lists for their level.
	class FoliageLodGroup final
	{
	public:
		/// @brief Number of levels a mesh can have, the full mesh included.
		static constexpr uint8 MaxLevels = 3;

		/// @param spheres The bounding sphere of every instance (centre and radius).
		/// @param levelCount Number of levels of the mesh including the full one, at least 2.
		FoliageLodGroup(std::vector<Vector4> spheres, uint8 levelCount);

		/// @brief Assigns the levels anew. Cheap while the viewer has not moved noticeably.
		/// @param viewpoints Positions of the viewer. With several of them (the path of a cutscene shot) the
		///        nearest one counts for each plant, so nothing changes during the shot.
		/// @param distanceScale Factor on the distances at which the detail drops, 0 = always full detail.
		void Update(const std::vector<Vector3>& viewpoints, float distanceScale);

		/// @brief Gets the instances to draw with the given level.
		[[nodiscard]] const std::vector<uint32>& GetInstances(const uint8 level) const { return m_instances[level]; }

		/// @brief Whether all instances are drawn with the given level.
		[[nodiscard]] bool HoldsAll(const uint8 level) const { return m_instances[level].size() == m_spheres.size(); }

		/// @brief Whether the given level is the one with the least detail.
		[[nodiscard]] bool IsCoarsest(const uint8 level) const { return level + 1 == m_instances.size(); }

		/// @brief Gets the distance from which on a plant of the given size is drawn with a level.
		/// @param level The level, from 1 on.
		/// @param radius The radius of the plant's bounding sphere.
		[[nodiscard]] static float GetLevelDistance(uint8 level, float radius);

	private:
		std::vector<Vector4> m_spheres;
		std::vector<uint8> m_levels;
		std::vector<std::vector<uint32>> m_instances;
		std::vector<Vector3> m_viewpoints;
		float m_distanceScale = 0.0f;
	};
}
