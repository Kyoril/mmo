// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "game_client/quest_marker_visuals.h"

#include "base/typedefs.h"
#include "base/non_copyable.h"
#include "math/vector3.h"
#include "game/traversal.h"

#include <vector>
#include <unordered_set>

#include "client_data/project.h"

namespace mmo
{
	namespace proto_client
	{
		class AreaTriggerEntry;
	}

	/// Manages area triggers for the current map and tracks player overlap state.
	class AreaTriggerManager final : public NonCopyable
	{
	public:
		/// Initializes a new instance of the AreaTriggerManager class.
		explicit AreaTriggerManager() = default;

		/// Default destructor.
		~AreaTriggerManager() = default;

	public:
		/// Loads all area triggers for the specified map.
		/// @param mapId The map ID to load triggers for.
		/// @param allTriggers The complete list of area triggers from the project.
		void LoadTriggersForMap(uint32 mapId, const proto_client::AreaTriggerManager& areaTriggerManager);

		/// Clears all loaded area triggers.
		void ClearTriggers();

		/// Checks for area trigger overlaps at the specified position.
		/// @param position The player position to check.
		/// @param outNewlyEnteredTriggers Output list of newly entered trigger IDs.
		/// @param outNewlyExitedTriggers Output list of newly exited trigger IDs.
		void CheckForTriggerOverlap(const Vector3& position,
			std::vector<uint32>& outNewlyEnteredTriggers,
			std::vector<uint32>& outNewlyExitedTriggers);

		/// Gets the updraft strength at a position: the strongest updraft trigger of the current map
		/// containing it, or 0 if there is none. The volumes match the world server's
		/// (glide_rules BuildUpdraftVolumes), so the glide physics agree with its validation.
		/// @param position The position to test (a unit's feet).
		[[nodiscard]] float GetUpdraftStrength(const Vector3& position) const;

		/// Gets the updraft volumes of the current map (triggers with updraft_strength > 0).
		[[nodiscard]] const std::vector<UpdraftVolume>& GetUpdrafts() const { return m_updrafts; }

		/// Gets the quest marker volumes of the current map (triggers with quest_marker_quest set).
		[[nodiscard]] const std::vector<QuestMarkerVolume>& GetQuestMarkers() const { return m_questMarkers; }

		/// Tests if a point is inside a specific area trigger.
		/// @param trigger The area trigger to test against.
		/// @param position The point to test.
		/// @return True if the point is inside the trigger, false otherwise.
		static bool IsPointInTrigger(const proto_client::AreaTriggerEntry& trigger, const Vector3& position);

	private:
		/// Tests if a point is inside a sphere trigger.
		static bool IsPointInSphere(const Vector3& center, float radius, const Vector3& point);

		/// Tests if a point is inside an oriented box trigger.
		static bool IsPointInBox(const Vector3& center, const Vector3& halfExtents, float orientation, const Vector3& point);

	private:
		/// All area triggers for the current map.
		std::vector<const proto_client::AreaTriggerEntry*> m_triggers;

		/// Updraft volumes of the current map (triggers with updraft_strength > 0).
		std::vector<UpdraftVolume> m_updrafts;

		/// Quest marker volumes of the current map.
		std::vector<QuestMarkerVolume> m_questMarkers;

		/// Set of trigger IDs the player is currently inside.
		std::unordered_set<uint32> m_activeTriggers;
	};
}
