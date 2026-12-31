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
	///
	///          A plant that changes its level is drawn with both for a moment: the new one appears pixel by
	///          pixel while exactly these pixels of the old one disappear (see GetCoverage).
	///
	///          A plant so far away that it would only be a few pixels large is not drawn at all. It disappears
	///          in the same way.
	class FoliageLodGroup final
	{
	public:
		/// @brief Number of levels a mesh can have, the full mesh included. A mesh may have fewer.
		static constexpr uint8 MaxLevels = 4;

		/// @brief The size of a pixel at a distance of one unit, in the game's field of view on a screen of 1440 lines.
		static constexpr float PixelSize = 0.0008f;

		/// @brief How long a plant takes to change from one level to another, in seconds.
		static constexpr float FadeSeconds = 0.6f;

		/// @param spheres The bounding sphere of every instance (centre and radius).
		/// @param levelCount Number of levels of the mesh including the full one, 1 for a mesh without simplified versions.
		FoliageLodGroup(std::vector<Vector4> spheres, uint8 levelCount);

		/// @brief Assigns the levels anew. Cheap while the viewer has not moved noticeably.
		/// @param viewpoints Positions of the viewer. With several of them (the path of a cutscene shot) the
		///        nearest one counts for each plant, so nothing changes during the shot. The first call and a
		///        leap of the viewer (teleport, camera cut) assign the levels at once, without a transition.
		/// @param distanceScale Factor on the distances at which the detail drops, 0 = always full detail.
		/// @param deltaSeconds Time since the last call, moves the transitions on.
		/// @return Whether the lists of the levels were made anew, so that other levels may be needed now.
		bool Update(const std::vector<Vector3>& viewpoints, float distanceScale, float deltaSeconds);

		/// @brief Gets the instances to draw with the given level. During its transition an instance is listed
		///        for the old and the new level.
		[[nodiscard]] const std::vector<uint32>& GetInstances(const uint8 level) const { return m_instances[level]; }

		/// @brief Whether all instances are drawn with the given level and none is in transition.
		[[nodiscard]] bool HoldsAll(const uint8 level) const { return m_fading.empty() && m_instances[level].size() == m_spheres.size(); }

		/// @brief Whether any instance is in transition between two levels.
		[[nodiscard]] bool IsFading() const { return !m_fading.empty(); }

		/// @brief Gets which share of its pixels an instance shows with a level it is listed for.
		/// @return 1 = all of them. A positive share belongs to the level that appears, a negative one to the
		///         level that disappears: the two show different pixels and together all of them.
		[[nodiscard]] float GetCoverage(uint8 level, uint32 instance) const;

		/// @brief Whether the given level is the one with the least detail.
		[[nodiscard]] bool IsCoarsest(const uint8 level) const { return level + 1 == m_instances.size(); }

		/// @brief Whether anything is drawn with the given level.
		/// @details Always true for the coarsest one: a camera that uses only that (Camera::UsesCoarsestDetail)
		///          draws every plant with it, those of the other levels and those too small to see included.
		[[nodiscard]] bool IsNeeded(const uint8 level) const { return IsCoarsest(level) || !m_instances[level].empty(); }

		/// @brief Gets the distance from which on a plant of the given size is drawn with a level.
		/// @param level The level, from 1 on.
		/// @param radius The radius of the plant's bounding sphere.
		[[nodiscard]] static float GetLevelDistance(uint8 level, float radius);

		/// @brief Gets the distance from which on a plant of the given size is not drawn any more.
		/// @param radius The radius of the plant's bounding sphere.
		[[nodiscard]] static float GetVanishDistance(float radius);

	private:
		/// @brief Marks an instance that is not in transition.
		static constexpr uint8 NoLevel = 0xFF;

		struct Plant
		{
			uint8 level = 0; // The number of levels for a plant too small to see
			uint8 previousLevel = NoLevel;
			float progress = 1.0f; // Of the transition, 1 = done
		};

		/// @brief Moves the transitions on. Returns whether one of them ended.
		bool AdvanceFades(float deltaSeconds);

		/// @brief Fills the lists of the levels from the plants.
		void RebuildLists();

		[[nodiscard]] uint8 ChooseLevel(uint32 instance) const;

		/// @brief Gets how far the viewer has to move from the given viewpoints before the levels are worth another look.
		[[nodiscard]] float ChooseUpdateDistance(const std::vector<Vector3>& viewpoints) const;

	private:
		std::vector<Vector4> m_spheres;
		std::vector<Plant> m_plants;
		std::vector<uint32> m_fading;
		std::vector<std::vector<uint32>> m_instances;
		std::vector<Vector3> m_viewpoints; // Of the last decision
		Vector3 m_center; // Of the sphere around all plants
		float m_radius = 0.0f;
		float m_updateDistance = 0.0f;
		float m_distanceScale = 0.0f;
	};
}
