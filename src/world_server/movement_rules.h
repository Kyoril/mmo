// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/movement_info.h"
#include "game_protocol/game_protocol.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace mmo
{
	/// Movement flags only the server may set. A client that sends one of them on its own gains nothing:
	/// it is replaced by what the server knows.
	constexpr uint32 ServerMovementFlags = movement_flags::PendingRoot | movement_flags::WaterWalking | movement_flags::SlowFall |
		movement_flags::Levitating | movement_flags::CanFly | movement_flags::Flying;

	/// Cleans what a client says about its movement: flags of the server keep the value the server knows,
	/// and numbers that are none (NaN, infinite) are replaced. The position is not checked here.
	/// @param info What the client sent.
	/// @param known The movement the server knows.
	inline void SanitizeClientMovement(MovementInfo& info, const MovementInfo& known)
	{
		info.movementFlags = (info.movementFlags & ~ServerMovementFlags) | (known.movementFlags & ServerMovementFlags);

		if (!std::isfinite(info.facing.GetValueRadians()))
		{
			info.facing = known.facing;
		}

		if (!std::isfinite(info.pitch.GetValueRadians()))
		{
			info.pitch = Radian(0.0f);
		}

		if (!std::isfinite(info.jumpVelocity.x) || !std::isfinite(info.jumpVelocity.y) || !std::isfinite(info.jumpVelocity.z))
		{
			info.jumpVelocity = Vector3::Zero;
		}
	}

	/// The speeds of a character which matter for the way between two of its positions.
	struct MoveSpeeds
	{
		float run = 0.0f;
		float backwards = 0.0f;
		float swim = 0.0f;
		float swimBackwards = 0.0f;
	};

	/// The highest speed a character may have had between two positions. The flags of the later one alone do not
	/// tell: they are already those after a key was pressed, while the way was covered before.
	/// @param previousFlags Movement flags at the first position.
	/// @param flags Movement flags at the second position.
	/// @param speeds The speeds of the character.
	inline float GetFastestMoveSpeed(const uint32 previousFlags, const uint32 flags, const MoveSpeeds& speeds)
	{
		const auto speedFor = [&speeds](const uint32 moveFlags)
			{
				const bool backwards = (moveFlags & movement_flags::Backward) != 0 && (moveFlags & movement_flags::Forward) == 0;
				if ((moveFlags & movement_flags::Swimming) != 0)
				{
					return backwards ? speeds.swimBackwards : speeds.swim;
				}

				return backwards ? speeds.backwards : speeds.run;
			};

		return std::max(speedFor(previousFlags), speedFor(flags));
	}

	/// The movement a character arrives with after a teleport on its map. It falls until its client has found
	/// the ground, and does nothing else.
	///
	/// Above all it does not swim. The client takes the flag away only when it leaves water it swims in, and
	/// after a teleport it falls instead: a flag taken along stays on dry land, where the server refuses the
	/// landing of a swimmer and with it all further movement. A client that arrives in water notices that
	/// itself and sends MoveStartSwim.
	/// @param info The movement before the teleport, already at the new place.
	inline MovementInfo MakeTeleportArrival(MovementInfo info)
	{
		info.movementFlags |= movement_flags::Falling;
		info.movementFlags &= ~(movement_flags::Moving | movement_flags::Turning | movement_flags::Strafing |
			movement_flags::Swimming | movement_flags::Ascending);
		info.pitch = Radian(0.0f);
		return info;
	}

	/// Limits how far a character gets on average, measured with the clock of the server. The check of single
	/// packets relies on the times the client writes into them; this one does not.
	///
	/// It is made so that a bad connection never counts against a player: distance saved up while no packet
	/// came in (up to MaxSavedMs) can be used at once when the held back packets arrive together, and however
	/// many packets arrive together, they count as one violation at most.
	class TravelBudget final
	{
	public:
		/// Tolerance on top of the speed, as in the check of single packets.
		static constexpr float SpeedTolerance = 1.35f;

		/// How much time can be saved up.
		static constexpr GameTime MaxSavedMs = 10'000;

		/// Shortest time between two violations.
		static constexpr GameTime MinViolationIntervalMs = 1'000;

		/// Distance that is always allowed, for corrections by the collision.
		static constexpr float ExtraDistance = 2.0f;

		/// Fills the budget. Called when the server has put the character somewhere.
		/// @param now Time of the server.
		void Refill(const GameTime now)
		{
			m_isFull = true;
			m_lastUpdate = now;
		}

		/// Counts a movement.
		/// @param distance Horizontal distance since the last known position.
		/// @param speed Fastest speed the character may have, in units per second.
		/// @param now Time of the server.
		/// @returns false if the character got further than it can. The caller counts a violation then.
		bool Spend(const float distance, const float speed, const GameTime now)
		{
			const float ratePerMs = speed * SpeedTolerance / 1000.0f;
			const float capacity = ratePerMs * static_cast<float>(MaxSavedMs) + ExtraDistance;

			if (m_isFull)
			{
				m_available = capacity;
				m_isFull = false;
			}
			else if (now > m_lastUpdate)
			{
				// What was saved up at a higher speed stays usable, it just does not grow any further
				const float earned = ratePerMs * static_cast<float>(std::min(now - m_lastUpdate, MaxSavedMs));
				m_available = std::max(m_available, std::min(capacity, m_available + earned));
			}
			m_lastUpdate = std::max(m_lastUpdate, now);

			if (distance <= m_available)
			{
				m_available -= distance;
				return true;
			}

			m_available = 0.0f;
			if (m_lastViolation != 0 && now < m_lastViolation + MinViolationIntervalMs)
			{
				return true;
			}

			m_lastViolation = now;
			return false;
		}

	private:
		bool m_isFull{ true };
		float m_available{ 0.0f };
		GameTime m_lastUpdate{ 0 };
		GameTime m_lastViolation{ 0 };
	};

	/// Remembers in which area triggers a character is, going by what its client reported and the server
	/// accepted, so that a trigger fires once per visit and not once per packet.
	class AreaTriggerPresence final
	{
	public:
		/// How far away from an area trigger a character may be to leave it without having entered it. That
		/// happens when the server refused the entry (it knew an older position) or after a change of the shard.
		static constexpr float MaxLeaveDistance = 30.0f;

		/// The character is in the trigger.
		/// @returns false if it was in there already.
		bool Enter(const uint32 triggerId) { return m_triggers.insert(triggerId).second; }

		/// The character is no longer in the trigger.
		/// @returns false if it was never seen in there.
		bool Leave(const uint32 triggerId) { return m_triggers.erase(triggerId) > 0; }

		/// Forgets everything, as the client does when it loads a map.
		void Clear() { m_triggers.clear(); }

	private:
		std::unordered_set<uint32> m_triggers;
	};
}
