// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game_server/objects/game_creature_s.h"

#include "base/utilities.h"
#include "proto_data/project.h"
#include "shared/proto_data/stat_constants.pb.h"
#include "game_server/world/world_instance.h"
#include "game_server/ai/creature_ai.h"
#include "game_server/ai/creature_facing.h"
#include "game_server/ai/player_approach_tracker.h"
#include "ai/creature_ai_combat_state.h"
#include "math/math_utils.h"
#include "binary_io/vector_sink.h"

#include <algorithm>
#include <cmath>

namespace mmo
{
	namespace
	{
		/// How many owner links are followed before giving up. A summon of a summon still belongs
		/// to the player who started the chain, but the walk must not be able to loop forever.
		constexpr int MaxOwnerChainDepth = 4;

		/// Whether the given unit fights on a player's behalf: the player itself, a creature a
		/// player summoned, or a creature escorting / following a player.
		bool fightsForPlayer(const GameUnitS& unit, const int depth)
		{
			if (unit.IsPlayer())
			{
				return true;
			}

			if (depth >= MaxOwnerChainDepth)
			{
				return false;
			}

			const auto* creature = dynamic_cast<const GameCreatureS*>(&unit);
			if (!creature)
			{
				return false;
			}

			if (const auto owner = creature->GetSummonOwner())
			{
				return fightsForPlayer(*owner, depth + 1);
			}

			if (const auto followed = creature->GetFollowedUnit())
			{
				return fightsForPlayer(*followed, depth + 1);
			}

			// Pets (and anything else with an Owner) fight for whoever owns them, however they got linked.
			const GameUnitS& topOwner = creature->GetTopOwner();
			if (&topOwner != &unit)
			{
				return fightsForPlayer(topOwner, depth + 1);
			}

			return false;
		}
	}

	GameCreatureS::GameCreatureS(
		const proto::Project& project,
		TimerQueue& timers,
		const proto::UnitEntry& entry)
		: GameUnitS(project, timers)
		, m_originalEntry(entry)
		, m_entry(nullptr)
	{
	}

	GameCreatureS::~GameCreatureS()
	{
		// Clear AI before destruction to prevent callbacks during destruction
		if (m_ai)
		{
			m_ai.reset();
		}

		// Clear connections and combat participants
		m_onSpawned.disconnect();
		m_combatParticipantGuids.clear();
		m_lootRecipients.clear();

		// Clear the loot to ensure proper cleanup
		if (m_loot)
		{
			m_loot.reset();
		}
	}

	bool GameCreatureS::CanDie() const
	{
		return !m_ai || m_ai->CanControlledDie();
	}

	void GameCreatureS::Initialize()
	{
		GameUnitS::Initialize();

		SetRegeneration(m_originalEntry.regeneration());

		// Choose random level between min and maxlevel
		std::uniform_int_distribution levelDist(m_originalEntry.minlevel(), m_originalEntry.maxlevel());
		const uint32 level = levelDist(randomGenerator);

		// Initialize creature based on unit entry values
		Set<uint32>(object_fields::Level, level);
		ClearFieldChanges();

		// Setup AI
		m_ai = make_unique<CreatureAI>(*this, CreatureAI::Home(m_movementInfo.position, m_movementInfo.facing.GetValueRadians()));

		// Start repeating OnTimer triggers once this creature is actually spawned into a world instance.
		m_onSpawned = spawned.connect([this](WorldInstance&) { StartPeriodicTriggers(); });
	}

	void GameCreatureS::Relocate(const Vector3& position, const Radian& facing)
	{
		GameUnitS::Relocate(position, facing);

		if (m_ai)
		{
			m_ai->OnControlledMoved();
		}
	}

	void GameCreatureS::SetEntry(const proto::UnitEntry& entry)
	{
		const bool firstInitialization = (m_entry == nullptr);

		// Same entry? Nothing to change
		if (m_entry == &entry)
		{
			return;
		}
		
		if (m_entry)
		{
			// Remove all spells from previous entry
			for (const auto& spell : m_entry->creaturespells())
			{
				RemoveSpell(spell.spellid());
			}
		}

		// Setup new entry
		m_entry = &entry;

		// Add all creature spells (defer passive activation until spawned)
		for (const auto& spell : m_entry->creaturespells())
		{
			AddSpell(spell.spellid(), false);
		}

		// Existing stat-based creatures use the editor's elite preset (1.5x) without a rank.
		const auto rank = entry.rank();
		const bool elite = rank == proto::StatConstants::ELITE || rank == proto::StatConstants::RARE_ELITE ||
			rank == proto::StatConstants::BOSS || (rank == proto::StatConstants::NORMAL &&
				entry.usestatbasedsystem() && entry.elitestatmultiplier() >= 1.5f);
		if (elite)
		{
			AddFlag<uint32>(object_fields::Flags, unit_flags::Elite);
		}
		else
		{
			RemoveFlag<uint32>(object_fields::Flags, unit_flags::Elite);
		}

		// Use base npc flags from entry
		uint32 npcFlags = m_entry->npcflags();
		if (m_entry->trainerentry())
		{
			npcFlags |= npc_flags::Trainer;
		}
		if (m_entry->vendorentry())
		{
			npcFlags |= npc_flags::Vendor;
		}

		if (m_entry->gossip_menus_size() > 0)
		{
			npcFlags |= npc_flags::Gossip;
		}

		// Creature offers or accepts quests (potentially)
		if (m_entry->quests_size() > 0 || m_entry->end_quests_size() > 0)
		{
			npcFlags |= npc_flags::QuestGiver;
		}
		Set<uint32>(object_fields::NpcFlags, npcFlags);
		
		// For legacy system, set max health/mana from entry
		if (!m_entry->usestatbasedsystem())
		{
			Set<uint32>(object_fields::MaxHealth, m_entry->minlevelhealth());
			Set<uint32>(object_fields::MaxMana, m_entry->minlevelmana());
		}
		
		Set<uint32>(object_fields::Entry, m_entry->id());
		Set<float>(object_fields::Scale, m_entry->scale());
		Set<uint32>(object_fields::DisplayId, RollDisplayId(*m_entry, randomGenerator));
		Set<uint32>(object_fields::FactionTemplate, m_entry->factiontemplate());

		// Creatures get their own base run speed (independent of the player default) so
		// they can reliably catch up to a fleeing player.
		SetBaseSpeed(movement_type::Run, m_entry->runspeed());
		
		// For legacy system, set power type to mana
		if (!m_entry->usestatbasedsystem())
		{
			Set<uint32>(object_fields::PowerType, power_type::Mana);
		}
		
		RefreshStats();

		SetRegeneration(m_entry->regeneration());

		if (firstInitialization)
		{
			// Initialize current health and mana using the calculated max values			Set<uint32>(object_fields::Health, static_cast<uint32>(static_cast<float>(GetMaxHealth()) * m_healthPercent));
			Set<uint32>(object_fields::Mana, Get<uint32>(object_fields::MaxMana));
			ClearFieldChanges();
		}

		// Add all required variables
		for (const auto& variable : m_entry->variables())
		{
			AddVariable(variable);
		}
	}

	uint32 GameCreatureS::RollDisplayId(const proto::UnitEntry& entry, RandomnessGenerator& generator)
	{
		if (!entry.random_gender() || entry.femalemodel() == 0)
		{
			return entry.malemodel();
		}

		std::uniform_int_distribution genderDist(0, 1);
		return genderDist(generator) == 0 ? entry.malemodel() : entry.femalemodel();
	}

	MovementAbilityFlags GameCreatureS::MovementAbilitiesOf(const proto::UnitEntry& entry)
	{
		MovementAbilityFlags abilities = movement_ability::Default;

		if ((entry.extraflags() & unit_extra_flags::CannotSwim) != 0)
		{
			abilities &= ~movement_ability::CanSwim;
		}

		return abilities;
	}

	void GameCreatureS::AddLootRecipient(uint64 guid)
	{
		m_lootRecipients.add(guid);
	}

	void GameCreatureS::RemoveLootRecipients()
	{
		m_lootRecipients.clear();
	}

	void GameCreatureS::OnDamageTaken(GameUnitS* instigator, const uint32 damage)
	{
		GameUnitS::OnDamageTaken(instigator, damage);

		// Damage nobody is responsible for - falling, a lava pool, a caster that already left the
		// world - belongs to neither side and must not tip the kill reward balance either way.
		if (damage == 0 || !instigator)
		{
			return;
		}

		// A player's own units fight for the player: what a summon or an escorted quest NPC takes
		// off is work the player brought into the fight and is paid for like the player's own.
		if (fightsForPlayer(*instigator, 0))
		{
			m_playerDamageTaken += damage;
		}
		else
		{
			m_npcDamageTaken += damage;
		}
	}

	void GameCreatureS::SetSummonOwner(const std::shared_ptr<GameUnitS>& owner)
	{
		m_summonOwner = owner;
	}

	float GameCreatureS::GetPlayerDamageShare() const
	{
		const uint64 attributedDamage = m_playerDamageTaken + m_npcDamageTaken;
		if (attributedDamage == 0)
		{
			return 1.0f;
		}

		return static_cast<float>(m_playerDamageTaken) / static_cast<float>(attributedDamage);
	}

	void GameCreatureS::ResetDamageContributions()
	{
		m_playerDamageTaken = 0;
		m_npcDamageTaken = 0;
	}

	bool GameCreatureS::IsLootRecipient(const GamePlayerS& character) const
	{
		if (m_lootRecipients.contains(character.GetGuid()))
		{
			return true;
		}

		// The tag list only ever holds the single player who first engaged this creature. Everybody
		// who was rewarded for the kill - the tagger's nearby group members - is recorded on the
		// loot instance when it is generated, and the corpse belongs to them just as much. Without
		// this, a grouped player cannot loot anything a party mate happened to tag first.
		if (m_loot)
		{
			const auto& recipients = m_loot->GetRecipients();
			return std::find(recipients.begin(), recipients.end(), character.GetGuid()) != recipients.end();
		}

		return false;
	}

	bool GameCreatureS::HasLootFor(const GamePlayerS& character) const
	{
		return m_loot && IsLootRecipient(character) && m_loot->ContainsLootFor(character.GetGuid());
	}

	void GameCreatureS::SetHealthPercent(const float percent)
	{
		ASSERT(percent >= 0.0f && percent <= 1.0f);

		m_healthPercent = percent;
		Set<uint32>(object_fields::Health, static_cast<uint32>(static_cast<float>(GetMaxHealth()) * percent));
	}

	void GameCreatureS::SetUnitLoot(std::unique_ptr<LootInstance> unitLoot)
	{
		m_lootContentSignals.disconnect();
		m_loot = std::move(unitLoot);

		// This unit is lootable if the unit loot is set
		if (m_loot)
		{
			// Each of these can leave a player with nothing to loot while there is still something
			// on the corpse for others.
			m_lootContentSignals += m_loot->goldRemoved.connect([this]() { RefreshLootableFlag(); });
			m_lootContentSignals += m_loot->itemRemoved.connect([this](uint8) { RefreshLootableFlag(); });
			m_lootContentSignals += m_loot->rollWon.connect([this](uint64, uint8, uint32, uint64, uint8, RollVote, const String&) { RefreshLootableFlag(); });

			AddFlag<uint32>(object_fields::Flags, unit_flags::Lootable);
		}
		else
		{
			RemoveFlag<uint32>(object_fields::Flags, unit_flags::Lootable);
		}
	}

	void GameCreatureS::PrepareDynamicFieldsFor(const GamePlayerS& player)
	{
		// A corpse belongs to its loot recipients only, and in a party not even each of them finds
		// something on it - everybody else is refused by the loot handler. Serializing the Lootable
		// flag to them anyway would promise loot the client advertises with the corpse sparkle and
		// the loot cursor but can never deliver.
		const uint32 flags = Get<uint32>(object_fields::Flags);
		if ((flags & unit_flags::Lootable) == 0 || HasLootFor(player))
		{
			return;
		}

		m_lootableFlagSuppressed = true;

		// Do not notify the world instance: this is a temporary per-player value, not an actual
		// change of the creature that other subscribers need to hear about.
		Set<uint32>(object_fields::Flags, flags & ~unit_flags::Lootable, false);
	}

	void GameCreatureS::ClearDynamicFields()
	{
		if (!m_lootableFlagSuppressed)
		{
			return;
		}

		m_lootableFlagSuppressed = false;
		Set<uint32>(object_fields::Flags, Get<uint32>(object_fields::Flags) | unit_flags::Lootable, false);
	}

	void GameCreatureS::RefreshLootableFlag()
	{
		Invalidate(object_fields::Flags);

		if (WorldInstance* worldInstance = GetWorldInstance())
		{
			worldInstance->AddObjectUpdate(*this);
		}
	}

	QuestgiverStatus GameCreatureS::GetQuestGiverStatus(const GamePlayerS& player) const
	{
		QuestgiverStatus result = questgiver_status::None;

		// No quests available for enemy players
		if (UnitIsEnemy(player))
		{
			return result;
		}

		for (const auto& quest : GetEntry().end_quests())
		{
			// Class-gated quests are frozen while a non-matching class is active: don't show a
			// turn-in/progress icon for them.
			if (const proto::QuestEntry* entry = GetProject().quests.getById(quest); entry && !player.IsQuestClassAllowed(*entry))
			{
				continue;
			}

			if (const QuestStatus questStatus = player.GetQuestStatus(quest); questStatus == quest_status::Complete)
			{
				return questgiver_status::Reward;
			}
			else if (questStatus == quest_status::Incomplete)
			{
				result = questgiver_status::Incomplete;
			}
		}

		bool hasQuestAvailableNextLevel = false;

		for (const auto& quest : GetEntry().quests())
		{
			const QuestStatus questStatus = player.GetQuestStatus(quest);
			if (questStatus == quest_status::Available)
			{
				if (const proto::QuestEntry* entry = GetProject().quests.getById(quest))
				{
					return questgiver_status::Available;
				}
			}
			else if (questStatus == quest_status::AvailableNextLevel)
			{
				hasQuestAvailableNextLevel = true;
			}
		}

		// Check if there will be quests available next level
		if (result == questgiver_status::None && hasQuestAvailableNextLevel)
		{
			result = questgiver_status::Unavailable;
		}

		return result;
	}

	bool GameCreatureS::ProvidesQuest(uint32 questId) const
	{
		return std::find_if(GetEntry().quests().begin(), GetEntry().quests().end(), [questId](uint32 id) { return id == questId; }) != GetEntry().quests().end();
	}

	bool GameCreatureS::EndsQuest(uint32 questId) const
	{
		return std::find_if(GetEntry().end_quests().begin(), GetEntry().end_quests().end(), [questId](uint32 id) { return id == questId; }) != GetEntry().end_quests().end();
	}

	void GameCreatureS::RaiseTrigger(trigger_event::Type e, GameUnitS* triggeringUnit)
	{
		auto getTriggerIds = [this]() -> std::vector<uint32>
		{
			std::vector<uint32> ids;
			for (const auto& id : GetEntry().triggers())
			{
				ids.push_back(id);
			}
			for (const auto& id : m_spawnAdditionalTriggers)
			{
				ids.push_back(id);
			}
			return ids;
		};

		for (const auto& triggerId : getTriggerIds())
		{
			if (const auto* triggerEntry = GetProject().triggers.getById(triggerId))
			{
				for (const auto& triggerEvent : triggerEntry->newevents())
				{
					if (triggerEvent.type() == e)
					{
						unitTrigger(std::cref(*triggerEntry), std::ref(*this), triggeringUnit);
					}
				}
			}
		}
	}

	void GameCreatureS::RaiseTrigger(trigger_event::Type e, const std::vector<uint32>& data, GameUnitS* triggeringUnit)
	{
		auto getTriggerIds = [this]() -> std::vector<uint32>
		{
			std::vector<uint32> ids;
			for (const auto& id : GetEntry().triggers())
			{
				ids.push_back(id);
			}
			for (const auto& id : m_spawnAdditionalTriggers)
			{
				ids.push_back(id);
			}
			return ids;
		};

		for (const auto& triggerId : getTriggerIds())
		{
			const auto* triggerEntry = GetProject().triggers.getById(triggerId);
			if (!triggerEntry)
			{
				continue;
			}

			for (const auto& triggerEvent : triggerEntry->newevents())
			{
				if (triggerEvent.type() != e)
				{
					continue;
				}

				if (e == trigger_event::OnPlayerApproach)
				{
					// Every radius is watched on its own, so an event only reacts to its own one
					if (data.empty() || data[0] != GetPlayerApproachRadius(triggerEvent))
					{
						continue;
					}
				}
				else if (e == trigger_event::OnGossipAction)
				{
					const uint32 menuId = triggerEvent.data_size() > 0 ? triggerEvent.data(0) : 0;
					const uint32 actionId = triggerEvent.data_size() > 1 ? triggerEvent.data(1) : 0;

					if (data.size() < 2 || data[0] != menuId || data[1] != actionId)
					{
						continue;
					}
				}
				else if (triggerEvent.data_size() > 0)
				{
					switch (e)
					{
					case trigger_event::OnSpellHit:
					case trigger_event::OnSpellAuraRemoved:
					case trigger_event::OnEmote:
					case trigger_event::OnSpellCast:
					case trigger_event::OnQuestAccept:
					case trigger_event::OnQuestReward:
						if (triggerEvent.data(0) != 0)
						{
							if (data.empty() || data[0] != triggerEvent.data(0))
								continue;
						}
						break;
					case trigger_event::OnHealthDroppedBelow:
						{
							if (data.size() < 2)
							{
								// Not enough data provided to evaluate health percentage triggers
								ELOG("Not enough data provided for OnHealthDroppedBelow trigger evaluation. Expected current and previous health percentages.");
								continue;
							}

							const uint32 healthPercent = data[0];
							const uint32 prevHealthPercent = data[1];

							// Don't fire when the creature dies — OnKilled covers that case.
							if (healthPercent == 0)
							{
								continue;
							}

							if (prevHealthPercent <= triggerEvent.data(0))
							{
								// Skip trigger if previous health percentage was already below the trigger threshold
								continue;
							}

							if (healthPercent > triggerEvent.data(0))
							{
								// Skip trigger if current health percentage is above the trigger threshold
								continue;
							}
						}
						break;
					default:
						break;
					}
				}

				unitTrigger(std::cref(*triggerEntry), std::ref(*this), triggeringUnit);
			}
		}
	}

	std::vector<uint32> GameCreatureS::GetPlayerApproachRadii() const
	{
		std::vector<uint32> radii;
		const auto collect = [this, &radii](const uint32 triggerId)
		{
			const auto* entry = GetProject().triggers.getById(triggerId);
			if (entry == nullptr)
			{
				return;
			}

			for (const auto& triggerEvent : entry->newevents())
			{
				if (triggerEvent.type() != trigger_event::OnPlayerApproach)
				{
					continue;
				}

				const uint32 radius = GetPlayerApproachRadius(triggerEvent);
				if (std::find(radii.begin(), radii.end(), radius) == radii.end())
				{
					radii.push_back(radius);
				}
			}
		};

		std::for_each(GetEntry().triggers().begin(), GetEntry().triggers().end(), collect);
		std::for_each(m_spawnAdditionalTriggers.begin(), m_spawnAdditionalTriggers.end(), collect);
		return radii;
	}

	bool GameCreatureS::CanTurnOnTheSpot() const
	{
		return CanTurnToFaceTarget(*this) && !IsInCombat() && !IsMoving();
	}

	void GameCreatureS::TurnTowards(const GameObjectS& object)
	{
		// Nothing to look at when both stand on the same spot
		constexpr float minDistance = 0.1f;
		if (!CanTurnOnTheSpot() || GetSquaredDistanceTo(object.GetPosition(), false) < minDistance * minDistance)
		{
			return;
		}

		GetMover().Teleport(GetPosition(), GetAngle(object));
	}

	void GameCreatureS::TurnToHomeFacing()
	{
		// A creature that wanders or escorts somebody looks where it goes
		if (!m_ai || GetMovementType() != creature_movement::None || m_hasFollowTarget || !CanTurnOnTheSpot())
		{
			return;
		}

		const Radian homeFacing(m_ai->GetHome().orientation);
		constexpr float tolerance = 0.01f;
		if (std::fabs(NormalizeFacingSigned(homeFacing - GetFacing()).GetValueRadians()) > tolerance)
		{
			GetMover().Teleport(GetPosition(), homeFacing);
		}
	}

	void GameCreatureS::OnCooldownsReset()
	{
		// Creatures pick their combat spells by the AI's own cooldowns, not the unit's.
		if (m_ai)
		{
			if (auto* combatState = dynamic_cast<CreatureAICombatState*>(m_ai->GetCurrentState()))
			{
				combatState->ResetSpellCooldowns();
			}
		}
	}

	void GameCreatureS::OnDespawn()
	{
		// Stop all repeating timers before the base despawn logic runs.
		StopPeriodicTriggers();

		GameUnitS::OnDespawn();
	}

	void GameCreatureS::RaiseDespawnTrigger()
	{
		if (m_despawnTriggerRaised)
		{
			return;
		}

		m_despawnTriggerRaised = true;
		RaiseTrigger(trigger_event::OnDespawn);
	}

	void GameCreatureS::StartPeriodicTriggers()
	{
		StopPeriodicTriggers();

		// Collect the same set of trigger ids that RaiseTrigger considers (template + per-spawn).
		std::vector<uint32> triggerIds;
		for (const auto& id : GetEntry().triggers())
		{
			triggerIds.push_back(id);
		}
		for (const auto& id : m_spawnAdditionalTriggers)
		{
			triggerIds.push_back(id);
		}

		for (const uint32 triggerId : triggerIds)
		{
			const auto* entry = GetProject().triggers.getById(triggerId);
			if (!entry)
			{
				continue;
			}

			// Only triggers that listen to OnTimer get a repeating timer.
			bool hasTimerEvent = false;
			for (const auto& triggerEvent : entry->newevents())
			{
				if (triggerEvent.type() == trigger_event::OnTimer)
				{
					hasTimerEvent = true;
					break;
				}
			}

			if (!hasTimerEvent)
			{
				continue;
			}

			auto countdown = std::make_unique<Countdown>(GetTimers());
			Countdown* countdownPtr = countdown.get();
			const proto::TriggerEntry* entryPtr = entry;

			countdown->ended.connect([this, countdownPtr, entryPtr]()
				{
					// Combat-only timers do nothing while out of combat, but keep ticking so they
					// resume immediately once combat starts again.
					const bool combatOnly = (entryPtr->flags() & trigger_flags::OnlyInCombat) != 0;
					if (!combatOnly || IsInCombat())
					{
						unitTrigger(std::cref(*entryPtr), std::ref(*this), this);
					}

					// Reschedule the next firing.
					SchedulePeriodicTrigger(*countdownPtr, *entryPtr);
				});

			SchedulePeriodicTrigger(*countdownPtr, *entry);
			m_periodicTimers.push_back(std::move(countdown));
		}
	}

	void GameCreatureS::StopPeriodicTriggers()
	{
		m_periodicTimers.clear();
	}

	void GameCreatureS::SchedulePeriodicTrigger(Countdown& countdown, const proto::TriggerEntry& entry)
	{
		// Read the interval (and optional randomized maximum) from the OnTimer event.
		uint32 minInterval = 0;
		uint32 maxInterval = 0;
		for (const auto& triggerEvent : entry.newevents())
		{
			if (triggerEvent.type() == trigger_event::OnTimer)
			{
				minInterval = triggerEvent.data_size() > 0 ? triggerEvent.data(0) : 0;
				maxInterval = triggerEvent.data_size() > 1 ? triggerEvent.data(1) : 0;
				break;
			}
		}

		if (minInterval == 0)
		{
			// Invalid interval — don't reschedule to avoid a busy loop.
			WLOG("OnTimer trigger " << entry.id() << " has no/zero interval and will not fire");
			return;
		}

		uint32 interval = minInterval;
		if (maxInterval > minInterval)
		{
			std::uniform_int_distribution<uint32> dist(minInterval, maxInterval);
			interval = dist(randomGenerator);
		}

		countdown.SetEnd(GetAsyncTimeMs() + interval);
	}

	void GameCreatureS::AddCombatParticipant(const GameUnitS& unit)
	{
		m_combatParticipantGuids.insert(unit.GetGuid());
	}

	void GameCreatureS::RemoveCombatParticipant(const uint64 unitGuid)
	{
		m_combatParticipantGuids.erase(unitGuid);
	}

	void GameCreatureS::SetMovementType(CreatureMovement movementType)
	{
		if (m_movement != movementType)
		{
			m_movement = movementType;
			if (m_ai)
			{
				m_ai->OnCreatureMovementChanged();
			}
		}
	}

	void GameCreatureS::SetPatrolWaypoints(std::vector<PatrolWaypoint> patrolWaypoints)
	{
		m_patrolWaypoints = std::move(patrolWaypoints);
	}

	void GameCreatureS::SetFollowedUnit(const std::shared_ptr<GameUnitS>& target, const float followDistance)
	{
		if (!target || target.get() == this)
		{
			return;
		}

		m_followTarget = target;
		m_hasFollowTarget = true;
		m_followDistance = std::max(0.5f, followDistance);
		m_followTargetDespawned = target->despawned.connect([this](GameObjectS&) { OnFollowedUnitLost(); });

		if (m_ai)
		{
			// Reuses the movement-changed notification so the active AI state re-evaluates
			// its idle movement immediately.
			m_ai->OnCreatureMovementChanged();
		}
	}

	bool GameCreatureS::SetFactionTemplateOverride(const uint32 factionTemplateId)
	{
		if (GetProject().factionTemplates.getById(factionTemplateId) == nullptr)
		{
			return false;
		}

		// GetFactionTemplate() notices the changed field by itself and re-resolves its cache.
		Set<uint32>(object_fields::FactionTemplate, factionTemplateId);
		return true;
	}

	void GameCreatureS::ClearFactionTemplateOverride()
	{
		if (m_entry != nullptr && HasFactionTemplateOverride())
		{
			Set<uint32>(object_fields::FactionTemplate, m_entry->factiontemplate());
		}
	}

	bool GameCreatureS::HasFactionTemplateOverride() const
	{
		return m_entry != nullptr && Get<uint32>(object_fields::FactionTemplate) != m_entry->factiontemplate();
	}

	void GameCreatureS::ClearFollowedUnit()
	{
		if (!m_hasFollowTarget)
		{
			return;
		}

		m_followTarget.reset();
		m_hasFollowTarget = false;
		m_followTargetDespawned.disconnect();

		if (m_ai)
		{
			m_ai->OnCreatureMovementChanged();
		}
	}

	void GameCreatureS::OnFollowedUnitLost()
	{
		ClearFollowedUnit();

		// In combat the creature resets to its spawn point by itself once the fight is over.
		if (m_ai && GetMovementType() == creature_movement::None && !IsInCombat() && IsAlive())
		{
			GetMover().MoveTo(m_ai->GetHome().position, 0.0f);
		}
	}

	void GameCreatureS::RefreshStats()
	{
		GameUnitS::RefreshStats();

		// Check if this creature uses the new stat-based system
		if (m_entry->usestatbasedsystem())
		{
			CalculateStatBasedStats();
		}
		else
		{
			// Legacy stat calculation
			Set<uint32>(object_fields::Armor, ApplyArmorModifiers(m_entry->armor()));
			Set<float>(object_fields::MinDamage, m_entry->minmeleedmg());
			Set<float>(object_fields::MaxDamage, m_entry->maxmeleedmg());

			// Auras and pets scale the max health, so every refresh starts from the entry again instead
			// of compounding their multipliers.
			Set<uint32>(object_fields::MaxHealth, ApplyMaxHealthModifiers(m_entry->minlevelhealth()));

			// SetEntry sets a legacy creature's max mana once; only a pet scales it.
			if (m_isPet)
			{
				Set<uint32>(object_fields::MaxMana, m_entry->minlevelmana());
			}
		}

		if (m_isPet)
		{
			ApplyPetStats();
		}

		CapHealth();
	}

	uint32 GameCreatureS::ApplyArmorModifiers(const uint32 baseArmor) const
	{
		// Same unit modifier order as GamePlayerS::UpdateArmor, so armor auras (flat and percentage)
		// behave identically on creatures. Without modifiers this is exactly baseArmor.
		const float modified = CalculateModifiedValue(unit_mods::Armor, static_cast<float>(baseArmor));
		return static_cast<uint32>(std::max(0.0f, std::round(modified)));
	}

	void GameCreatureS::SetPetStatMultipliers(const float health, const float mana, const float damage, const float armor)
	{
		m_petHealthMultiplier = health;
		m_petManaMultiplier = mana;
		m_petDamageMultiplier = damage;
		m_petArmorMultiplier = armor;
	}

	void GameCreatureS::SetPetOwnerStatMultipliers(const float health, const float damage)
	{
		m_petOwnerHealthMultiplier = health;
		m_petOwnerDamageMultiplier = damage;
	}

	void GameCreatureS::ApplyPetStats()
	{
		const auto scale = [](const uint32 value, const float multiplier)
		{
			return static_cast<uint32>(std::max(0.0f, std::round(static_cast<float>(value) * multiplier)));
		};

		const float healthMultiplier = m_petHealthMultiplier * m_petOwnerHealthMultiplier;
		const float damageMultiplier = m_petDamageMultiplier * m_petOwnerDamageMultiplier;

		Set<uint32>(object_fields::MaxHealth, std::max<uint32>(1, scale(Get<uint32>(object_fields::MaxHealth), healthMultiplier)));
		Set<uint32>(object_fields::MaxMana, scale(Get<uint32>(object_fields::MaxMana), m_petManaMultiplier));
		Set<uint32>(object_fields::Armor, scale(Get<uint32>(object_fields::Armor), m_petArmorMultiplier));
		Set<float>(object_fields::MinDamage, Get<float>(object_fields::MinDamage) * damageMultiplier);
		Set<float>(object_fields::MaxDamage, Get<float>(object_fields::MaxDamage) * damageMultiplier);

		// Creatures have no health regeneration of their own: they heal by evading. A pet never
		// evades, so it regenerates like a player out of combat - at its unit class rate, or a share
		// of its max health per tick if the class has none.
		const proto::UnitClassEntry* unitClass = GetStatUnitClass();
		m_healthRegenPerTick = unitClass ? unitClass->healthregenpertick() : 0.0f;
		if (m_healthRegenPerTick <= 0.0f)
		{
			m_healthRegenPerTick = static_cast<float>(GetMaxHealth()) * PetHealthRegenShare;
		}
	}

	void GameCreatureS::CalculateStatBasedStats()
	{
		// Get the unit class entry if specified
		const proto::UnitClassEntry* unitClass = nullptr;
		if (m_entry->unitclassid() != 0)
		{
			unitClass = GetProject().unitClasses.getById(m_entry->unitclassid());
		}

		ASSERT(unitClass);
		ASSERT(unitClass->levelbasevalues_size() > 0);

		const int32 level = std::min(static_cast<int32>(GetLevel()), unitClass->levelbasevalues_size());
		ASSERT(level > 0);

		const float eliteMultiplier = m_entry->elitestatmultiplier();

		// Calculate base attributes with level scaling
		const auto& base = unitClass->levelbasevalues(level - 1);
		std::array<float, MaxAttributes> attributeTotals{};
		for (uint8 attribute = 0; attribute < MaxAttributes; ++attribute)
		{
			const uint32 baseValue = attribute < base.attributes_size() ? static_cast<uint32>(base.attributes(attribute) * eliteMultiplier) : 0;
			SetModifierValue(GetUnitModByStat(attribute), unit_mod_type::BaseValue, baseValue);

			attributeTotals[attribute] = GetCalculatedModifierValue(GetUnitModByStat(attribute));
			Set<uint32>(object_fields::Stat + attribute, static_cast<uint32>(attributeTotals[attribute]));
		}

		// Every point of an attribute above 20 contributes factor to the derived value
		auto fromAttribute = [&attributeTotals](const uint32 attribute, const float factor) -> uint32
		{
			if (attribute >= MaxAttributes)
			{
				return 0;
			}

			return static_cast<uint32>((std::max<int32>(attributeTotals[attribute], 20) - 20) * factor);
		};

		// Calculate health (base + attribute sources of the unit class, e.g. Fortitude)
		uint32 baseHealth = static_cast<uint32>(base.health() * eliteMultiplier);
		uint32 healthFromStats = 0;

		// Add health from unit class stat sources
		if (unitClass != nullptr)
		{
			for (const auto& healthSource : unitClass->healthstatsources())
			{
				healthFromStats += fromAttribute(healthSource.statid(), healthSource.factor());
			}
		}

		const uint32 finalHealth = baseHealth + healthFromStats;
		Set<uint32>(object_fields::MaxHealth, ApplyMaxHealthModifiers(finalHealth));

		// Calculate mana (base + attribute sources of the unit class, e.g. Fervor)
		uint32 baseMana = static_cast<uint32>(base.mana() * eliteMultiplier);
		uint32 manaFromStats = 0;

		// Add mana from unit class stat sources
		if (unitClass != nullptr)
		{
			for (const auto& manaSource : unitClass->manastatsources())
			{
				manaFromStats += fromAttribute(manaSource.statid(), manaSource.factor());
			}
		}

		const uint32 finalMana = baseMana + manaFromStats;
		Set<uint32>(object_fields::MaxMana, finalMana);

		// Calculate armor (base + per level + attribute sources of the unit class, e.g. Finesse)
		uint32 baseArmor = static_cast<uint32>((m_entry->basearmor() + m_entry->armorperlevel() * (level - 1)) * eliteMultiplier);
		uint32 armorFromStats = 0;

		// Add armor from unit class stat sources
		if (unitClass != nullptr)
		{
			for (const auto& armorSource : unitClass->armorstatsources())
			{
				armorFromStats += fromAttribute(armorSource.statid(), armorSource.factor());
			}
		}

		const uint32 finalArmor = baseArmor + armorFromStats;
		Set<uint32>(object_fields::Armor, ApplyArmorModifiers(finalArmor));

		// Calculate attack power
		uint32 attackPower = 0;
		if (unitClass != nullptr)
		{
			attackPower = static_cast<uint32>((unitClass->attackpoweroffset() + unitClass->attackpowerperlevel() * (level - 1)) * eliteMultiplier);

			// Add attack power from unit class stat sources
			for (const auto& attackPowerSource : unitClass->attackpowerstatsources())
			{
				attackPower += fromAttribute(attackPowerSource.statid(), attackPowerSource.factor());
			}
		}

		Set<uint32>(object_fields::AttackPower, attackPower);

		// Calculate damage (base damage from legacy system + scaling + variance)
		float baseDamage = static_cast<float>((m_entry->minmeleedmg() + m_entry->damageperlevel() * (level - 1)) * eliteMultiplier);
		const float damageVariance = m_entry->basedamagevariance();
		
		// Calculate damage based on attack power and weapon speed if unit class defines it
		if (unitClass != nullptr && attackPower > 0)
		{
			const uint32 attackTime = unitClass->basemeleeattacktime();
			const float weaponSpeed = static_cast<float>(attackTime) / 1000.0f;
			baseDamage = std::max(baseDamage, static_cast<float>(attackPower) * weaponSpeed / 14.0f);
		}

		const float minDamage = baseDamage * (1.0f - damageVariance);
		const float maxDamage = baseDamage * (1.0f + damageVariance);

		Set<float>(object_fields::MinDamage, minDamage);
		Set<float>(object_fields::MaxDamage, maxDamage);		// Set power type from unit class
		if (unitClass != nullptr)
		{
			// Convert protobuf power type to game power type (they match for the basic types)
			uint32 gamePowerType = power_type::Mana; // Default
			switch (unitClass->powertype())
			{
				case 0: // MANA
					gamePowerType = power_type::Mana;
					break;
				case 1: // RAGE
					gamePowerType = power_type::Rage;
					break;
				case 2: // ENERGY
					gamePowerType = power_type::Energy;
					break;
				default:
					gamePowerType = power_type::Mana;
					break;
			}

			Set<uint32>(object_fields::PowerType, gamePowerType);
		}

		// Rebuilt from scratch on every refresh, so the flat term below is not added again on every call.
		m_manaRegenPerTick = SumAttributeFieldRatios(unitClass->manaregensources());
		m_manaRegenPerTick += unitClass->basemanaregenpertick();
		m_manaRegenPerTick = std::max(m_manaRegenPerTick, 0.0f);
	}

	const proto::UnitClassEntry* GameCreatureS::GetStatUnitClass() const
	{
		if (!m_entry || !m_entry->usestatbasedsystem() || m_entry->unitclassid() == 0)
		{
			return nullptr;
		}

		return GetProject().unitClasses.getById(m_entry->unitclassid());
	}

	float GameCreatureS::GetMeleeCritChanceFromAttributes() const
	{
		const proto::UnitClassEntry* unitClass = GetStatUnitClass();
		return unitClass ? SumAttributeModifierRatios(unitClass->meleecritsources()) : 0.0f;
	}

	float GameCreatureS::GetDodgeChanceFromAttributes() const
	{
		const proto::UnitClassEntry* unitClass = GetStatUnitClass();
		return unitClass ? SumAttributeModifierRatios(unitClass->dodgesources()) : 0.0f;
	}

	const String& GameCreatureS::GetName() const
	{
		if (!m_customName.empty())
		{
			return m_customName;
		}

		return m_entry ? m_entry->name() : m_originalEntry.name();
	}

	const String& GameCreatureS::GetLocalizedName(const LocaleIndex locale) const
	{
		// A name of its own is the same in every language.
		if (!m_customName.empty())
		{
			return m_customName;
		}

		const proto::UnitEntry& entry = m_entry ? *m_entry : m_originalEntry;
		return GetLocalizedString(entry.name(), entry.name_loc(), locale);
	}

	const proto::SpellEntry* GameCreatureS::GetAutoAttackSpell(WeaponAttack /*attackType*/) const
	{
		if (m_entry && m_entry->has_auto_attack_spell())
		{
			return m_project.spells.getById(m_entry->auto_attack_spell());
		}

		return nullptr;
	}

	bool GameCreatureS::SetCombatPhase(uint32 phase)
	{
		if (!m_ai)
		{
			return false;
		}

		auto* combatState = dynamic_cast<CreatureAICombatState*>(m_ai->GetCurrentState());
		if (!combatState)
		{
			return false;
		}

		auto* script = combatState->GetScript();
		if (!script)
		{
			return false;
		}

		script->SetPhase(phase);
		return true;
	}

	uint32 GameCreatureS::GetCombatPhase() const
	{
		if (!m_ai)
		{
			return 0;
		}

		auto* combatState = dynamic_cast<CreatureAICombatState*>(m_ai->GetCurrentState());
		if (!combatState)
		{
			return 0;
		}

		auto* script = combatState->GetScript();
		return script ? script->GetPhase() : 0;
	}

	bool GameCreatureS::ModifyThreat(GameUnitS& target, float amount)
	{
		if (!m_ai)
		{
			return false;
		}

		auto* combatState = dynamic_cast<CreatureAICombatState*>(m_ai->GetCurrentState());
		if (!combatState)
		{
			return false;
		}

		combatState->AddThreatFromScript(target, amount);
		return true;
	}

	bool GameCreatureS::ResetThreat()
	{
		if (!m_ai)
		{
			return false;
		}

		auto* combatState = dynamic_cast<CreatureAICombatState*>(m_ai->GetCurrentState());
		if (!combatState)
		{
			return false;
		}

		combatState->ResetAllThreatFromScript();
		return true;
	}

	bool GameCreatureS::Taunt(GameUnitS& target)
	{
		if (!m_ai)
		{
			return false;
		}

		auto* combatState = dynamic_cast<CreatureAICombatState*>(m_ai->GetCurrentState());
		if (!combatState)
		{
			return false;
		}

		combatState->TauntFromScript(target);
		return true;
	}
}
