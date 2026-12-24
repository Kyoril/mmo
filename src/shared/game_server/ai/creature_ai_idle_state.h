// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "creature_ai_state.h"
#include "player_approach_tracker.h"
#include "game_server/world/unit_watcher.h"
#include "base/countdown.h"
#include <cstddef>
#include <vector>

namespace mmo
{
	class GameObjectS;
	class GamePlayerS;

	/// Handle the idle state of a creature AI. In this state, most units
	/// watch for hostile units which come close enough, and start attacking these
	/// units.
	class CreatureAIIdleState : public CreatureAIState
	{
	public:
		/// Interval between periodic scans for stealthed hostile units (milliseconds).
		static constexpr GameTime StealthScanInterval = 500;

		/// Interval between follow-target distance checks while escorting (milliseconds).
		static constexpr GameTime FollowUpdateInterval = 500;

	public:
		/// Initializes a new instance of the CreatureAIIdleState class.
		/// @param ai The ai class instance this state belongs to.
		explicit CreatureAIIdleState(CreatureAI& ai);
		/// Default destructor.
		virtual ~CreatureAIIdleState();

	public:
		/// @copydoc CreatureAIState::OnEnter
		virtual void OnEnter() override;

		/// @copydoc CreatureAIState::OnLeave
		virtual void OnLeave() override;

		/// @copydoc CreatureAIState::OnCreatureMovementChanged
		virtual void OnCreatureMovementChanged() override;

		/// @copydoc CreatureAIState::OnControlledMoved
		virtual void OnControlledMoved() override;

		virtual void OnDamage(GameUnitS& attacker) override;

	protected:
		/// @brief Advances the creature's current idle movement mode.
		void AdvanceIdleMovement();

		/// @brief Performs one follow-movement step towards the followed unit and schedules the
		/// next distance check. Falls back to normal idle movement when the target despawned.
		void FollowStep();

		/// @brief Starts moving towards the next patrol waypoint.
		void MoveToNextPatrolWaypoint();

		/// @brief Chooses the best patrol waypoint to resume from.
		/// @return Zero-based patrol waypoint index.
		[[nodiscard]] size_t FindClosestPatrolWaypointIndex() const;

		/// @brief Starts a wait countdown in milliseconds.
		/// @param waitTimeMs Delay before the next idle movement step.
		void StartWait(uint32 waitTimeMs);

		void OnWaitCountdownExpired();

		/// Posts a combat state transition against the given unit to the universe.
		/// @param victim The unit to attack.
		void PostEnterCombat(GameUnitS& victim);

		/// Posts an alert state transition for the given stealthed unit to the universe.
		/// @param target The unit that was noticed.
		void PostEnterAlert(GameUnitS& target);

		void OnTargetReached();

		void MoveToRandomPointInRange();

		/// @brief Periodically scans for stealthed hostile units in detection range. The unit
		/// watcher only fires on unit movement, so a creature walking past a stationary
		/// stealthed unit would never trigger it without this scan.
		void OnStealthScan();

		/// @brief Raises the creature's OnPlayerApproach triggers when a player comes close.
		/// @param player The player that moved or is standing around.
		/// @param distance Distance of the player to the creature.
		void UpdatePlayerApproach(GamePlayerS& player, float distance);

	private:

		Countdown m_waitCountdown;

		Countdown m_stealthScanCountdown;

		scoped_connection_container m_connections;

		std::unique_ptr<UnitWatcher> m_unitWatcher;

		/// One tracker per radius the creature's OnPlayerApproach triggers ask for, usually none.
		std::vector<PlayerApproachTracker> m_approachTrackers;
		/// False while the watcher reports the units which are already there as this state begins:
		/// somebody who stood next to a fight does not approach when it ends.
		bool m_reportApproaches = false;

		/// Last destination issued to the mover while following (avoids replanning the nav path
		/// every poll while the followed unit stands still).
		Vector3 m_followDestination;
		bool m_hasFollowDestination = false;

		size_t m_nextPatrolWaypointIndex = 0;
		/// Ordered patrol waypoint indices of the chain currently being traversed.
		std::vector<size_t> m_currentChainWaypointIndices;
		/// Current progress through the chain — the index into m_currentChainWaypointIndices
		/// representing the waypoint the creature is currently heading toward.
		size_t m_chainProgressIndex = 0;
	};
}
