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

		/// How far the volume reaches from its center on the ground, whatever way a box is turned.
		float reach = 0.0f;

		/// Spell cast on a player standing inside.
		uint32 spellId = 0;

		/// Time between two casts on the same player, in milliseconds.
		GameTime interval = 1000;
	};

	/// The hazards of one map and the beat on which they hurt players.
	/// @details The world instance asks its unit finder who stands near each hazard, so players far
	/// from any hazard cost nothing. Hazards themselves have no object, no aura and no timer.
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

		/// The hazards of the map.
		[[nodiscard]] const std::vector<Hazard>& GetHazards() const { return m_hazards; }

		/// Notes that a player stands in a hazard. A player is hurt at the first check inside a hazard
		/// and then once per interval; stepping out and back in, or standing in several hazards at
		/// once, does not make it hurt more often.
		/// @param playerGuid The player.
		/// @param hazard The hazard the player stands in.
		/// @param now Current time.
		/// @return Whether the hazard hurts the player now.
		bool Touch(uint64 playerGuid, const Hazard& hazard, GameTime now);

		/// Forgets the players whose beat ran out without another touch. Call it after all hazards were
		/// checked: whoever still stands in one has a beat that ends later than now.
		/// @param now Time of the check.
		void ForgetExpired(GameTime now);

		/// Forgets a player who left the world instance.
		void Forget(uint64 playerGuid) { m_nextHurtAt.erase(playerGuid); }

		/// Number of players whose beat is being remembered.
		[[nodiscard]] size_t GetTrackedPlayerCount() const { return m_nextHurtAt.size(); }

	private:
		std::vector<Hazard> m_hazards;

		/// Earliest time each player who recently stood in a hazard can be hurt again.
		std::unordered_map<uint64, GameTime> m_nextHurtAt;
	};
}
