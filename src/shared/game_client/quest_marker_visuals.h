// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "base/typedefs.h"
#include "game/quest.h"
#include "game/traversal.h"

#include <vector>

namespace mmo
{
	class Scene;
	class SceneNode;
	class ParticleSystem;

	/// @brief An area trigger drawn for players on a quest (a ribbon to fly through, for example).
	struct QuestMarkerVolume
	{
		/// The volume (sphere or yaw-rotated box; strength is unused).
		UpdraftVolume volume;

		/// Quest the marker belongs to.
		uint32 questId = 0;

		/// Requirement index of the objective the marker credits.
		uint32 objectiveIndex = 0;
	};

	/// @brief Whether a quest marker is drawn: its quest is incomplete and its objective has no credit yet.
	[[nodiscard]] constexpr bool IsQuestMarkerVisible(const uint32 questStatus, const uint8 objectiveCounter)
	{
		return questStatus == quest_status::Incomplete && objectiveCounter == 0;
	}

	/// @brief Looks the marker's quest up in the player's quest log (IsQuestMarkerVisible).
	/// @param log The quest log slots.
	/// @param count Number of slots.
	/// @param questId The marker's quest.
	/// @param objectiveIndex The marker's objective (counters index, below 4).
	[[nodiscard]] inline bool IsQuestMarkerVisibleInLog(const QuestField* log, const uint32 count, const uint32 questId, const uint32 objectiveIndex)
	{
		if (objectiveIndex >= 4)
		{
			return false;
		}

		for (uint32 i = 0; i < count; ++i)
		{
			if (log[i].questId == questId)
			{
				return IsQuestMarkerVisible(log[i].status, log[i].counters[objectiveIndex]);
			}
		}

		return false;
	}

	/// @brief Draws quest marker volumes as shimmering curtains while the local player needs them.
	class QuestMarkerVisuals final : public NonCopyable
	{
	public:
		explicit QuestMarkerVisuals(Scene& scene);

		~QuestMarkerVisuals();

	public:
		/// @brief Replaces the markers (all start hidden until UpdateVisibility).
		void Show(const std::vector<QuestMarkerVolume>& markers);

		/// @brief Destroys all markers.
		void Clear();

		/// @brief Shows the markers the player still needs.
		/// @param log The player's quest log slots.
		/// @param count Number of slots.
		void UpdateVisibility(const QuestField* log, uint32 count);

	private:
		struct Marker
		{
			SceneNode* node{nullptr};
			ParticleSystem* emitter{nullptr};
			uint32 questId{0};
			uint32 objectiveIndex{0};
			bool visible{false};
		};

		Scene& m_scene;
		std::vector<Marker> m_markers;
	};
}
