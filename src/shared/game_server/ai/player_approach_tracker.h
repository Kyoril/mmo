// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <unordered_set>

namespace mmo
{
	namespace proto
	{
		class TriggerEvent;
	}

	/// Gets the radius of an OnPlayerApproach trigger event in world units.
	/// @param event The trigger event. Its first data field is the radius, 0 or unset is the default.
	/// @returns The radius, never larger than the range in which an idle creature watches units.
	uint32 GetPlayerApproachRadius(const proto::TriggerEvent& event);

	/// Remembers which players stand within a radius around a creature and tells when somebody new
	/// comes in. A player has to step out of the radius by a margin before they can come in again,
	/// so walking along the edge does not count as approaching over and over.
	class PlayerApproachTracker final
	{
	public:
		/// Radius of an event that does not name one.
		static constexpr uint32 DefaultRadius = 10;

		/// Idle creatures watch units up to this distance, so a larger radius would never be noticed.
		static constexpr uint32 MaxRadius = 40;

		/// How far beyond the radius a player has to go before they can approach again.
		static constexpr float LeaveMargin = 3.0f;

	public:
		/// @param radius The radius to watch in world units.
		explicit PlayerApproachTracker(uint32 radius);

	public:
		/// Gets the watched radius in world units.
		[[nodiscard]] uint32 GetRadius() const { return m_radius; }

		/// Whether the player is currently counted as being close.
		/// @param playerGuid The player.
		[[nodiscard]] bool IsInside(uint64 playerGuid) const { return m_inside.contains(playerGuid); }

		/// Takes note of a player's distance.
		/// @param playerGuid The player that moved.
		/// @param distance Distance of the player to the creature.
		/// @param canNotice Callable returning whether the creature sees the player. Only asked when
		///        the player is about to come in, because the answer usually costs a line of sight
		///        check. A player who is not noticed comes in later, once they are.
		/// @returns True if the player just came in.
		template <class CanNotice>
		bool Update(const uint64 playerGuid, const float distance, CanNotice&& canNotice)
		{
			if (IsInside(playerGuid))
			{
				if (distance > static_cast<float>(m_radius) + LeaveMargin)
				{
					m_inside.erase(playerGuid);
				}

				return false;
			}

			if (distance > static_cast<float>(m_radius) || !canNotice())
			{
				return false;
			}

			m_inside.insert(playerGuid);
			return true;
		}

		/// Forgets players who vanished without walking away, e.g. because they logged out.
		/// @param isPresent Callable taking a player guid, returns whether that player is still there.
		template <class IsPresent>
		void Prune(IsPresent&& isPresent)
		{
			std::erase_if(m_inside, [&isPresent](const uint64 guid) { return !isPresent(guid); });
		}

	private:
		uint32 m_radius;
		std::unordered_set<uint64> m_inside;
	};
}
