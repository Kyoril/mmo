// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game_server/ai/creature_ai_idle_state.h"
#include "game_server/ai/creature_ai.h"
#include "objects/game_creature_s.h"
#include "objects/game_player_s.h"
#include "game_server/world/universe.h"
#include "game_server/world/world_instance.h"
#include <limits>

namespace mmo
{
	CreatureAIIdleState::CreatureAIIdleState(CreatureAI& ai)
		: CreatureAIState(ai)
		, m_waitCountdown(ai.GetControlled().GetTimers())
		, m_stealthScanCountdown(ai.GetControlled().GetTimers())
	{
	}

	CreatureAIIdleState::~CreatureAIIdleState() = default;

	void CreatureAIIdleState::OnEnter()
	{
		CreatureAIState::OnEnter();
		GetControlled().SetMovementMode(unit_movement_mode::Walk);

		m_connections += m_waitCountdown.ended.connect(*this, &CreatureAIIdleState::OnWaitCountdownExpired);
		m_connections += GetAI().GetControlled().GetMover().targetReached.connect(*this, &CreatureAIIdleState::OnTargetReached);
		m_connections += GetAI().GetControlled().threatened.connect([ai = &GetAI()]<typename T0, typename T1>(T0&& instigator, T1&& threat)
		{
			ai->OnThreatened(std::forward<T0>(instigator), std::forward<T1>(threat));
		});

		m_approachTrackers.clear();
		for (const uint32 radius : GetControlled().GetPlayerApproachRadii())
		{
			m_approachTrackers.emplace_back(radius);
		}

		const auto& location = GetControlled().GetPosition();

		m_unitWatcher = GetControlled().GetWorldInstance()->GetUnitFinder().WatchUnits(Circle(location.x, location.z, 40.0f), [this](GameUnitS& unit, bool isVisible) -> bool
			{
				const auto& controlled = GetControlled();
				if (&unit == &controlled)
				{
					return true;
				}

				if (!controlled.IsAlive())
				{
					return true;
				}

				if (!unit.IsAlive())
				{
					return true;
				}
			
				// Should we even be allowed to see this unit based on its current visibility state?
				if (!unit.CanBeSeenBy(controlled))
				{
					return true;
				}

				// A player watching a cutscene cannot defend the character: leave it alone
				if (unit.IsInCutscene())
				{
					return true;
				}

				const float dist = sqrtf(controlled.GetSquaredDistanceTo(unit.GetPosition(), true));

				if (!m_approachTrackers.empty() && unit.IsPlayer())
				{
					UpdatePlayerApproach(unit.AsPlayer(), dist);
				}

				// TODO: Check if we are hostile against target unit. For now we will only attack player characters
				if (controlled.UnitIsEnemy(unit))
				{
					// Stealthed enemies use the stealth detection rules (already applied by the
					// CanBeSeenBy check above) and route into the alert state instead of
					// engaging combat instantly.
					if (unit.GetVisibility() == unit_visibility::GroupStealth)
					{
						if (MapData* mapData = GetAI().GetControlled().GetWorldInstance()->GetMapData())
						{
							if (!mapData->IsInLineOfSight(controlled.GetPosition(), unit.GetPosition()))
							{
								return true;
							}
						}

						PostEnterAlert(unit);
						return true;
					}

					const int32 ourLevel = controlled.Get<int32>(object_fields::Level);
					const int32 otherLevel = unit.Get<int32>(object_fields::Level);
					const int32 diff = ::abs(ourLevel - otherLevel);

					// Check distance
					float reqDist = 20.0f;
					if (ourLevel < otherLevel)
					{
						reqDist = Clamp<float>(reqDist - diff * 2, 1.0f, 40.0f);
					}
					else if (otherLevel < ourLevel)
					{
						reqDist = Clamp<float>(reqDist + diff, 1.0f, 40.0f);
					}

					if (dist > reqDist)
					{
						return true;
					}

					// Skip engagement when the creature cannot see the potential target.
					if (MapData* mapData = GetAI().GetControlled().GetWorldInstance()->GetMapData())
					{
						if (!mapData->IsInLineOfSight(controlled.GetPosition(), unit.GetPosition()))
						{
							return true;
						}
					}

					PostEnterCombat(unit);
				}
				else if (controlled.UnitIsFriendly(unit))
				{
					// It's our ally - check if we should assist in combat
					if (isVisible)
					{
						if (dist <= 8.0f && unit.IsInCombat())
						{
							// Prefer the ally's current victim. When the victim field is
							// cleared (e.g. because the ally is feared / stunned / sleeping)
							// fall back to the ally's combat participant list. Combat participants
							// are the players/units that have generated threat on this creature
							// (populated in AddThreat regardless of CC state), so they remain
							// valid even when SetTarget(0) has cleared the visual victim field.
							GameUnitS* victim = unit.GetVictim();

							if (victim == nullptr)
							{
								if (auto* allyCreature = dynamic_cast<GameCreatureS*>(&unit))
								{
									allyCreature->ForEachCombatParticipant([&](GameUnitS& participant)
									{
										if (victim == nullptr && controlled.UnitIsEnemy(participant))
										{
											victim = &participant;
										}
									});
								}
							}

							if (victim != nullptr)
							{
								// Is the enemy of our friend our enemy?
								if (!controlled.UnitIsEnemy(*victim))
								{
									return false;
								}

								// Only assist if we can actually see the ally being attacked.
								if (MapData* mapData = GetAI().GetControlled().GetWorldInstance()->GetMapData())
								{
									if (!mapData->IsInLineOfSight(controlled.GetPosition(), unit.GetPosition()))
									{
										return true;
									}
								}

								PostEnterCombat(*victim);
								return true;
							}
						}
					}
				}

				return true;
			});
		ASSERT(m_unitWatcher);

		OnCreatureMovementChanged();

		m_reportApproaches = false;
		m_unitWatcher->Start();
		m_reportApproaches = true;

		// Periodic stealth scan: catches stationary stealthed units the unit watcher
		// (which only fires on unit movement) would miss, e.g. when the creature patrols
		// past a stealthed player standing still.
		m_connections += m_stealthScanCountdown.ended.connect(*this, &CreatureAIIdleState::OnStealthScan);
		m_stealthScanCountdown.SetEnd(GetAsyncTimeMs() + StealthScanInterval);
	}

	void CreatureAIIdleState::OnLeave()
	{
		ASSERT(m_unitWatcher);
		m_unitWatcher.reset();

		m_stealthScanCountdown.Cancel();
		m_waitCountdown.Cancel();
		m_connections.disconnect();
		LeavePatrolPose();

		// Save the world position so the reset state can return here instead of spawn. Stationary
		// creatures have nowhere to resume: they go back to their spawn point and spawn facing.
		if (GetControlled().GetMovementType() != creature_movement::None || GetControlled().GetFollowedUnit())
		{
			GetAI().SavePatrolReturnPosition(GetControlled().GetMover().GetCurrentLocation());
		}

		// Determine which waypoint the creature should resume from.
		// m_chainProgressIndex tracks which waypoint in the chain the creature is heading
		// toward (or has just reached). Save that patrol index as the resume point.
		if (!m_currentChainWaypointIndices.empty())
		{
			if (m_chainProgressIndex < m_currentChainWaypointIndices.size())
			{
				GetAI().SavePatrolWaypointIndex(m_currentChainWaypointIndices[m_chainProgressIndex]);
			}
			else
			{
				// All waypoints in the chain were reached; save the post-chain index.
				GetAI().SavePatrolWaypointIndex(m_nextPatrolWaypointIndex);
			}
		}
		else
		{
			GetAI().SavePatrolWaypointIndex(m_nextPatrolWaypointIndex);
		}

		CreatureAIState::OnLeave();
	}

	void CreatureAIIdleState::OnCreatureMovementChanged()
	{
		m_waitCountdown.Cancel();

		// Escort mode: following a unit takes priority over any configured idle movement.
		if (GetControlled().GetFollowedUnit())
		{
			FollowStep();
			return;
		}

		if (GetControlled().GetMovementType() == creature_movement::None)
		{
			GetControlled().GetMover().StopMovement();
			return;
		}

		if (GetControlled().GetMovementType() == creature_movement::Patrol)
		{
			if (GetControlled().HasPatrolWaypoints())
			{
				if (GetAI().HasSavedPatrolWaypointIndex())
				{
					// Restore the chain start recorded when we left idle so the creature
					// resumes in the same direction it was travelling.
					m_nextPatrolWaypointIndex = GetAI().GetSavedPatrolWaypointIndex();
					GetAI().ClearSavedPatrolWaypointIndex();
				}
				else
				{
					m_nextPatrolWaypointIndex = FindClosestPatrolWaypointIndex();
				}
				AdvanceIdleMovement();
			}
			else
			{
				GetControlled().GetMover().StopMovement();
			}

			return;
		}

		if (GetControlled().GetMovementType() == creature_movement::Random)
		{
			OnTargetReached();
		}
	}

	void CreatureAIIdleState::OnControlledMoved()
	{
		if (m_unitWatcher)
		{
			const auto& loc = GetControlled().GetPosition();
			m_unitWatcher->SetShape(Circle(loc.x, loc.z, 40.0f));
		}

		// Track progress through the current waypoint chain so we know where to resume.
		if (!m_currentChainWaypointIndices.empty() &&
			m_chainProgressIndex < m_currentChainWaypointIndices.size())
		{
			const auto& patrolWaypoints = GetControlled().GetPatrolWaypoints();
			const size_t wpIdx = m_currentChainWaypointIndices[m_chainProgressIndex];
			const float distSq = GetControlled().GetSquaredDistanceTo(patrolWaypoints[wpIdx].position, true);

			// If the creature is close to the current target waypoint, it has reached it.
			// Advance progress to the next waypoint in the chain.
			if (distSq <= 4.0f)
			{
				++m_chainProgressIndex;
			}
		}
	}

	void CreatureAIIdleState::OnDamage(GameUnitS& attacker)
	{
		CreatureAIState::OnDamage(attacker);

		// Damage reaches the AI before the threat it causes, and entering combat here ends this state
		// before OnThreatened could alert the neighbours. A stationary creature would fight alone.
		GetAI().CallForHelp(attacker);
		GetAI().EnterCombat(attacker);
	}

	void CreatureAIIdleState::PostEnterCombat(GameUnitS& victim)
	{
		std::weak_ptr weakVictim = std::static_pointer_cast<GameUnitS>(victim.shared_from_this());
		PostTransition([weakVictim](CreatureAI& ai)
			{
				if (const auto strongVictim = weakVictim.lock(); strongVictim && ai.IsPresent(*strongVictim))
				{
					ai.EnterCombat(*strongVictim);
				}
			});
	}

	void CreatureAIIdleState::PostEnterAlert(GameUnitS& target)
	{
		std::weak_ptr weakTarget = std::static_pointer_cast<GameUnitS>(target.shared_from_this());
		PostTransition([weakTarget](CreatureAI& ai)
			{
				if (const auto strongTarget = weakTarget.lock(); strongTarget && ai.IsPresent(*strongTarget))
				{
					ai.EnterAlert(*strongTarget);
				}
			});
	}

	void CreatureAIIdleState::OnWaitCountdownExpired()
	{
		AdvanceIdleMovement();
	}

	void CreatureAIIdleState::OnStealthScan()
	{
		auto& controlled = GetControlled();

		if (controlled.IsAlive() && controlled.GetWorldInstance())
		{
			const auto& location = controlled.GetPosition();

			controlled.GetWorldInstance()->GetUnitFinder().FindUnits(
				Circle(location.x, location.z, stealth::MaxDetectionRange),
				[this, &controlled](GameUnitS& unit) -> bool
				{
					if (&unit == &controlled || !unit.IsAlive())
					{
						return true;
					}

					// Only interested in stealthed hostile units the creature currently detects
					if (unit.GetVisibility() != unit_visibility::GroupStealth)
					{
						return true;
					}

					if (!controlled.UnitIsEnemy(unit) || !unit.CanBeSeenBy(controlled) || unit.IsInCutscene())
					{
						return true;
					}

					if (MapData* mapData = controlled.GetWorldInstance()->GetMapData())
					{
						if (!mapData->IsInLineOfSight(controlled.GetPosition(), unit.GetPosition()))
						{
							return true;
						}
					}

					PostEnterAlert(unit);

					// Stop scanning - one alert target is enough
					return false;
				});
		}

		m_stealthScanCountdown.SetEnd(GetAsyncTimeMs() + StealthScanInterval);
	}

	void CreatureAIIdleState::UpdatePlayerApproach(GamePlayerS& player, const float distance)
	{
		auto& controlled = GetControlled();
		auto* world = controlled.GetWorldInstance();
		if (!world)
		{
			return;
		}

		for (auto& tracker : m_approachTrackers)
		{
			if (!tracker.Update(player.GetGuid(), distance, [&controlled, &player]() { return controlled.IsInLineOfSightOf(player); }))
			{
				continue;
			}

			tracker.Prune([world](const uint64 guid) { return world->FindObjectByGuid(guid) != nullptr; });

			if (!m_reportApproaches)
			{
				continue;
			}

			// Posted, because a trigger may turn or move the creature and this runs while the unit
			// finder iterates its units
			const std::weak_ptr<GameObjectS> weakCreature = controlled.weak_from_this();
			const std::weak_ptr<GameObjectS> weakPlayer = player.weak_from_this();
			world->GetUniverse().Post([weakCreature, weakPlayer, radius = tracker.GetRadius()]()
				{
					const auto creature = std::dynamic_pointer_cast<GameCreatureS>(weakCreature.lock());
					const auto approaching = std::dynamic_pointer_cast<GameUnitS>(weakPlayer.lock());
					if (!creature || !approaching || !creature->GetWorldInstance() || !creature->IsAlive() || creature->IsInCombat())
					{
						return;
					}

					creature->RaiseTrigger(trigger_event::OnPlayerApproach, { radius }, approaching.get());
				});
		}
	}

	void CreatureAIIdleState::OnTargetReached()
	{
		if (GetControlled().GetFollowedUnit())
		{
			StartWait(FollowUpdateInterval);
			return;
		}

		if (GetControlled().GetMovementType() == creature_movement::Patrol)
		{
			const auto& patrolWaypoints = GetControlled().GetPatrolWaypoints();
			if (patrolWaypoints.empty())
			{
				return;
			}

			const size_t waypointCount = patrolWaypoints.size();
			ArriveAtPatrolWaypoint((m_nextPatrolWaypointIndex + waypointCount - 1) % waypointCount);
			return;
		}

		StartWait(2000);
	}

	void CreatureAIIdleState::AdvanceIdleMovement()
	{
		// Don't issue idle wander/patrol moves while fear or disorient controller is driving movement
		if (GetControlled().IsUnderForcedMovement())
		{
			return;
		}

		if (GetControlled().GetFollowedUnit())
		{
			FollowStep();
			return;
		}

		if (GetControlled().GetMovementType() == creature_movement::Patrol)
		{
			// Getting up takes a moment, a creature that walked off at once would slide out of its chair
			if (LeavePatrolPose())
			{
				StepOffSeat();
				StartWait(GetUpTime);
				return;
			}

			MoveToNextPatrolWaypoint();
			return;
		}

		if (GetControlled().GetMovementType() == creature_movement::Random)
		{
			MoveToRandomPointInRange();
		}
	}

	void CreatureAIIdleState::FollowStep()
	{
		auto& controlled = GetControlled();

		const auto target = controlled.GetFollowedUnit();
		if (!target || target->GetWorldInstance() != controlled.GetWorldInstance())
		{
			// The followed unit despawned or left this world instance — the escort cannot
			// continue. Clearing notifies the AI, which resumes the configured idle movement.
			controlled.ClearFollowedUnit();
			return;
		}

		// A fear/disorient controller owns the creature's movement right now; keep the follow
		// polling alive but don't fight the forced movement.
		if (controlled.IsUnderForcedMovement())
		{
			StartWait(FollowUpdateInterval);
			return;
		}

		if (!target->IsAlive())
		{
			// Wait next to the corpse; the escort may be resumed by a revive or a script.
			controlled.GetMover().StopMovement();
			m_hasFollowDestination = false;
			StartWait(FollowUpdateInterval);
			return;
		}

		const float followDistance = controlled.GetFollowDistance();
		const Vector3 targetPosition = target->GetPosition();
		const float distanceSq = controlled.GetSquaredDistanceTo(targetPosition, true);

		// Small slack over the follow distance so the creature doesn't jitter while the
		// target stands still.
		const float startMoveDistance = followDistance + 1.0f;
		if (distanceSq > startMoveDistance * startMoveDistance)
		{
			// Only replan when the target actually moved since the last issued destination —
			// MoveTo recalculates the nav path and broadcasts a movement packet every time.
			constexpr float replanDistanceSq = 1.5f * 1.5f;
			if (!m_hasFollowDestination ||
				(targetPosition - m_followDestination).GetSquaredLength() > replanDistanceSq)
			{
				// Run to catch up when the target got far ahead, walk when merely adjusting.
				constexpr float catchUpDistance = 15.0f;
				controlled.SetMovementMode(distanceSq > catchUpDistance * catchUpDistance
					? unit_movement_mode::Run
					: unit_movement_mode::Walk);

				if (controlled.GetMover().MoveTo(targetPosition, followDistance))
				{
					m_followDestination = targetPosition;
					m_hasFollowDestination = true;
				}
			}
		}
		else
		{
			m_hasFollowDestination = false;
		}

		StartWait(FollowUpdateInterval);
	}

	void CreatureAIIdleState::MoveToNextPatrolWaypoint()
	{
		const auto& patrolWaypoints = GetControlled().GetPatrolWaypoints();
		if (patrolWaypoints.empty())
		{
			return;
		}

		const size_t waypointCount = patrolWaypoints.size();

		// Collect consecutive waypoints into a single movement chain.
		// We keep adding waypoints as long as the one we are leaving has no wait time.
		// The chain always ends at (and includes) the first waypoint that has a wait time,
		// or after a full loop if all waypoints have waitTime == 0.
		std::vector<Vector3> chain;
		size_t chainIndex = m_nextPatrolWaypointIndex % waypointCount;
		// Record all waypoint indices in this chain for progress tracking.
		m_currentChainWaypointIndices.clear();
		m_chainProgressIndex = 0;
		size_t stepsCollected = 0;
		Vector3 previous = GetControlled().GetPosition();

		while (stepsCollected < waypointCount)
		{
			// The last step onto a seat is not walked: paths would lead over the bench or end in front of the chair.
			const auto& waypoint = patrolWaypoints[chainIndex];
			const bool isSeat = waypoint.waitTime > 0 && waypoint.facing && waypoint.standState != unit_stand_state::Stand;
			if (!isSeat || (waypoint.position - previous).GetSquaredLength() > MaxSeatDistance * MaxSeatDistance)
			{
				chain.push_back(waypoint.position);
			}

			previous = waypoint.position;
			m_currentChainWaypointIndices.push_back(chainIndex);
			++stepsCollected;

			// Stop collecting after the first waypoint that has a non-zero wait,
			// because the creature should pause there.
			if (patrolWaypoints[chainIndex].waitTime > 0)
			{
				chainIndex = (chainIndex + 1) % waypointCount;
				break;
			}

			chainIndex = (chainIndex + 1) % waypointCount;
		}

		// Advance the index to point to the waypoint AFTER the last one in the chain.
		m_nextPatrolWaypointIndex = chainIndex;

		// If the creature is already standing on the first waypoint of the chain, skip it.
		if (!chain.empty() && GetControlled().GetSquaredDistanceTo(chain.front(), true) <= 0.25f)
		{
			chain.erase(chain.begin());
		}

		if (chain.empty())
		{
			// Already at destination — treat as immediately arrived.
			ArriveAtPatrolWaypoint((m_nextPatrolWaypointIndex + waypointCount - 1) % waypointCount);
			return;
		}

		if (!GetControlled().GetMover().MoveAlongWaypoints(chain, 0.0f))
		{
			StartWait(250);
		}
	}

	void CreatureAIIdleState::ArriveAtPatrolWaypoint(const size_t waypointIndex)
	{
		auto& controlled = GetControlled();
		const GameCreatureS::PatrolWaypoint waypoint = controlled.GetPatrolWaypoints()[waypointIndex];

		// Only somebody who stays for a moment turns round or sits down
		if (waypoint.waitTime > 0)
		{
			if (waypoint.facing)
			{
				controlled.GetMover().Teleport(waypoint.position, Radian(*waypoint.facing));
			}

			if (waypoint.standState != unit_stand_state::Stand)
			{
				controlled.SetStandState(waypoint.standState);
				m_inPatrolPose = true;
			}
		}

		StartWait(waypoint.waitTime);
	}

	bool CreatureAIIdleState::LeavePatrolPose()
	{
		if (!m_inPatrolPose)
		{
			return false;
		}

		m_inPatrolPose = false;
		GetControlled().SetStandState(unit_stand_state::Stand);
		return true;
	}

	void CreatureAIIdleState::StepOffSeat()
	{
		const auto& waypoints = GetControlled().GetPatrolWaypoints();
		if (m_nextPatrolWaypointIndex >= waypoints.size())
		{
			return;
		}

		const Vector3 floor = waypoints[m_nextPatrolWaypointIndex].position;
		if (GetControlled().GetSquaredDistanceTo(floor, true) <= MaxSeatDistance * MaxSeatDistance)
		{
			GetControlled().GetMover().Teleport(floor, GetControlled().GetFacing());
		}
	}

	size_t CreatureAIIdleState::FindClosestPatrolWaypointIndex() const
	{
		const auto& patrolWaypoints = GetControlled().GetPatrolWaypoints();
		if (patrolWaypoints.empty())
		{
			return 0;
		}

		size_t closestWaypointIndex = 0;
		float closestDistanceSq = std::numeric_limits<float>::max();

		for (size_t waypointIndex = 0; waypointIndex < patrolWaypoints.size(); ++waypointIndex)
		{
			const float distanceSq = GetControlled().GetSquaredDistanceTo(patrolWaypoints[waypointIndex].position, true);
			if (distanceSq < closestDistanceSq)
			{
				closestDistanceSq = distanceSq;
				closestWaypointIndex = waypointIndex;
			}
		}

		return closestWaypointIndex;
	}

	void CreatureAIIdleState::StartWait(const uint32 waitTimeMs)
	{
		m_waitCountdown.SetEnd(GetAsyncTimeMs() + waitTimeMs);
	}

	void CreatureAIIdleState::MoveToRandomPointInRange()
	{
		// Make random movement
		UnitMover& mover = GetAI().GetControlled().GetMover();

		const auto* map = GetAI().GetControlled().GetWorldInstance()->GetMapData();
		ASSERT(map);

		// A refused move (no path, or deep water for a creature which can not swim) has to wait
		// and pick another point, or the creature would never wander again.
		const MovementAbilityFlags abilities = GetAI().GetControlled().GetMovementAbilities();
		if (Vector3 position; !map->FindRandomPointAroundCircle(GetAI().GetHome().position, 7.5f, position, abilities) ||
			!mover.MoveTo(position, 0.0f))
		{
			OnTargetReached();
		}
	}
}
