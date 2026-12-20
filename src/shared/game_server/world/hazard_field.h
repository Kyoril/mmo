// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/traversal.h"
#include "math/vector3.h"

#include <unordered_map>
#include <vector>

namespace mmo
{
	namespace proto
	{
		class AreaTriggers;
	}

	/// A spot that hurts whoever stands in it, such as a campfire: an area trigger with a hazard spell.
	struct Hazard
	{
		/// Area of the hazard.
		UpdraftVolume volume;

		/// Spell cast on a player standing inside.
		uint32 spellId = 0;

		/// Time between two casts on the same player, in milliseconds.
		GameTime interval = 1000;
	};

	/// The hazards of one map, indexed by a coarse grid, and the beat on which they hurt players.
	/// @details The cost of a check depends on the number of players asked about, not on the number
	/// of hazards: a position is only tested against the hazards that touch its grid cell. Hazards
	/// themselves have no object, no aura and no timer.
	class HazardField final
	{
	public:
		/// Time between two checks of the players of a world instance, in milliseconds.
		static constexpr GameTime CheckInterval = 500;

		/// Interval used by a hazard that does not set one, in milliseconds.
		static constexpr GameTime DefaultInterval = 1000;

		/// Replaces the hazards with those of a map.
		/// @param triggers All area triggers.
		/// @param mapId The map.
		void Build(const proto::AreaTriggers& triggers, uint32 mapId);

		/// Whether the map has no hazards at all, so nobody needs to be checked.
		[[nodiscard]] bool IsEmpty() const { return m_hazards.empty(); }

		/// Number of hazards.
		[[nodiscard]] size_t GetCount() const { return m_hazards.size(); }

		/// Finds the hazard containing a position.
		/// @return The hazard, or nullptr if the position is safe.
		[[nodiscard]] const Hazard* Find(const Vector3& position) const;

		/// Checks one player. A player is hurt at the first check inside a hazard and then once per
		/// interval; stepping out and back in does not make it hurt more often.
		/// @param playerGuid The player.
		/// @param position Where the player stands.
		/// @param now Current time.
		/// @return Id of the spell to cast on the player now, or 0.
		uint32 Check(uint64 playerGuid, const Vector3& position, GameTime now);

		/// Forgets a player who left the world instance.
		void Forget(uint64 playerGuid) { m_nextHurtAt.erase(playerGuid); }

		/// Number of players whose beat is being remembered.
		[[nodiscard]] size_t GetTrackedPlayerCount() const { return m_nextHurtAt.size(); }

	private:
		std::vector<Hazard> m_hazards;

		/// Indices into m_hazards of the hazards touching each grid cell.
		std::unordered_map<uint64, std::vector<uint32>> m_cells;

		/// Earliest time each player who recently stood in a hazard can be hurt again.
		std::unordered_map<uint64, GameTime> m_nextHurtAt;
	};
}
