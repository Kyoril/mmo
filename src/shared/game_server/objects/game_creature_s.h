// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "game_server/ai/creature_ai.h"
#include "game_server/objects/game_player_s.h"
#include "game_server/objects/game_unit_s.h"
#include "game_server/loot_instance.h"
#include "game_server/world/world_instance.h"
#include "base/linear_set.h"
#include "base/random.h"
#include "game/quest.h"
#include <optional>
#include <vector>

namespace mmo
{
	namespace proto
	{
		class UnitEntry;
		class ItemEntry;
	}

	namespace creature_movement
	{
		enum Type
		{
			None = 0,
			Random = 1,
			Patrol = 2,

			Invalid,
			Count_ = Invalid
		};
	}

	typedef creature_movement::Type CreatureMovement;

	/// Represents an AI controlled creature unit in the game.
	class GameCreatureS final : public GameUnitS
	{
	public:
		struct PatrolWaypoint final
		{
			Vector3 position;
			uint32 waitTime = 0;

			/// @brief Facing in radians while waiting at this waypoint. A creature with a facing is also put
			///        exactly on the waypoint. Without one it stays where its path ended.
			std::optional<float> facing = std::nullopt;

			/// @brief Stand state while waiting at this waypoint, for example sitting on a bench.
			unit_stand_state::Type standState = unit_stand_state::Stand;
		};

		typedef LinearSet<uint64> LootRecipients;
		typedef std::function<const Vector3& ()> RandomPointProc;

	public:

		/// Executed when the unit entry was changed after this creature has spawned. This
		/// can happen if the unit transforms.
		signal<void()> entryChanged;

		/// Share of its max health a pet without a unit class health regeneration rate regenerates
		/// per regeneration tick (two seconds).
		static constexpr float PetHealthRegenShare = 0.03f;

	public:

		/// Creates a new instance of the GameCreature class.
		explicit GameCreatureS(
			const proto::Project& project,
			TimerQueue& timers,
			const proto::UnitEntry& entry);

		/// Destructor - properly cleans up AI and connections
		virtual ~GameCreatureS() override;

		virtual void Initialize() override;

		/// A creature whose combat script forbids dying (a training dummy in combat) can not die.
		[[nodiscard]] bool CanDie() const override;

		ObjectTypeId GetTypeId() const override {
			return ObjectTypeId::Unit;
		}

		/// Gets the original unit entry (the one, this creature was spawned with).
		/// This is useful for restoring the original creature state.
		const proto::UnitEntry& GetOriginalEntry() const {
			return m_originalEntry;
		}

		/// Gets the unit entry on which base this creature has been created.
		const proto::UnitEntry& GetEntry() const {
			return *m_entry;
		}

		void Relocate(const Vector3& position, const Radian& facing) override;

		/// Changes the creatures entry index. Remember, that the creature always has to
		/// have a valid base entry.
		void SetEntry(const proto::UnitEntry& entry);

		/// Picks the display id a new spawn of the given entry uses. Units always use the male
		/// model unless random_gender is set and a female model exists; then it is a 50/50 roll.
		static uint32 RollDisplayId(const proto::UnitEntry& entry, RandomnessGenerator& generator);

		/// Derives the movement abilities of a creature from its unit entry. Every creature can
		/// walk and swim unless its extraflags take an ability away.
		static MovementAbilityFlags MovementAbilitiesOf(const proto::UnitEntry& entry);

		MovementAbilityFlags GetMovementAbilities() const override { return MovementAbilitiesOf(*m_entry); }

		/// Updates the creatures loot recipient. Values of 0 mean no recipient.
		void AddLootRecipient(uint64 guid);

		/// Removes all loot recipients.
		void RemoveLootRecipients();

		/// Determines whether a specific character is allowed to loot this creature.
		bool IsLootRecipient(const GamePlayerS& character) const;

		/// @brief Determines whether there is anything on this corpse for the given character right now.
		///	       Stricter than IsLootRecipient: in a party, a corpse may hold nothing but the items of
		///	       the member whose turn it is, or an item somebody else won the roll for.
		/// @param character The character to check.
		bool HasLootFor(const GamePlayerS& character) const;

		/// Determines whether this creature is tagged by a player or group.
		bool IsTagged() const { return !m_lootRecipients.empty(); }

		/// Whether killing this creature rewards anyone: experience, class experience, quest kill
		/// credit or loot. False for summoned creatures, so a boss's adds cannot be farmed.
		bool GrantsKillRewards() const { return m_grantsKillRewards; }

		/// Turns kill rewards off (or back on). Called for every summoned creature.
		void SetGrantsKillRewards(const bool grants) { m_grantsKillRewards = grants; }

		/// The share of the damage this creature has taken that players dealt themselves, between
		/// 0 and 1. Damage without an instigator (environment, a caster that is already gone) counts
		/// for nobody, and a creature that has taken no attributable damage at all counts as fully
		/// player-killed, so a scripted or GM kill still rewards normally. Units fighting on a
		/// player's behalf - a summon, an escorted NPC following one - count as the player.
		[[nodiscard]] float GetPlayerDamageShare() const;

		/// Remembers the unit that summoned this creature, so damage the summon deals is credited
		/// to whoever brought it into the fight.
		/// @param owner The summoning unit, or nullptr to forget it.
		void SetSummonOwner(const std::shared_ptr<GameUnitS>& owner);

		/// @return The unit that summoned this creature, or nullptr if it was not summoned (or the
		///	        summoner is already gone).
		[[nodiscard]] std::shared_ptr<GameUnitS> GetSummonOwner() const { return m_summonOwner.lock(); }

		/// @return Whether this creature is a pet (temporary or persistent) of some unit.
		[[nodiscard]] bool IsPet() const { return m_isPet; }

		/// @return The pet group of a temporary pet; 0 for persistent pets and non-pets.
		[[nodiscard]] uint32 GetPetGroup() const { return m_petGroup; }

		/// Marks this creature as a pet.
		/// @param group The pet group of a temporary pet, or 0 for a persistent pet.
		void SetPetGroup(const uint32 group)
		{
			m_isPet = true;
			m_petGroup = group;
		}

		/// Gives the creature a name of its own instead of its entry's name (persistent pets).
		/// @param name The name, or an empty string to use the entry's name again.
		void SetCustomName(const String& name) { m_customName = name; }

		/// Scales the stats the creature gets from its entry (persistent pets, PetEntry multipliers).
		/// Applied on every stat refresh; takes effect on the next RefreshStats (SetLevel).
		/// @param health Max health multiplier.
		/// @param mana Max mana multiplier.
		/// @param damage Melee damage multiplier.
		/// @param armor Armor multiplier.
		void SetPetStatMultipliers(float health, float mana, float damage, float armor);

		/// Sets the multipliers the owner's ModPetStatsPct auras give a persistent pet, applied on
		/// top of the PetEntry multipliers on every stat refresh. Takes effect on the next
		/// RefreshStats; see RefreshPersistentPetOwnerStats.
		/// @param health Max health multiplier.
		/// @param damage Melee damage multiplier.
		void SetPetOwnerStatMultipliers(float health, float damage);

		/// Forgets who dealt the damage taken so far. Called when the creature evades, which ends
		/// the fight and heals it back up.
		void ResetDamageContributions();

		void SetHealthPercent(float percent);

		void SetUnitLoot(std::unique_ptr<LootInstance> unitLoot);

		/// @brief Prepares per-player dynamic fields before serialization. The Lootable flag is
		///	       what makes the client show the corpse sparkle and the loot cursor, so it has to
		///	       be hidden from everybody who is not allowed to loot this corpse.
		/// @param player The player who will receive the field data.
		void PrepareDynamicFieldsFor(const GamePlayerS& player);

		/// @brief Restores the authoritative field values changed by PrepareDynamicFieldsFor.
		void ClearDynamicFields();

	private:
		/// Sends the Lootable flag to everybody around again, because what is left on the corpse - and
		/// so who may loot it - changed while the flag itself did not.
		void RefreshLootableFlag();

	public:

		/// Gets the number of loot recipients.
		uint32 GetLootRecipientCount() const { return m_lootRecipients.size(); }

		QuestgiverStatus GetQuestGiverStatus(const GamePlayerS& player) const;

		bool ProvidesQuest(uint32 questId) const override;

		bool EndsQuest(uint32 questId) const override;

		///
		virtual void RaiseTrigger(trigger_event::Type e, GameUnitS* triggeringUnit = nullptr);

		///
		virtual void RaiseTrigger(trigger_event::Type e, const std::vector<uint32>& data, GameUnitS* triggeringUnit = nullptr);

		/// Executes a callback function for every valid loot recipient.
		template<typename OnRecipient>
		void ForEachLootRecipient(OnRecipient callback)
		{
			if (!GetWorldInstance()) 
			{
				return;
			}

			for (auto& guid : m_lootRecipients)
			{
				if (auto object = GetWorldInstance()->FindObjectByGuid(guid))
				{
					if (std::shared_ptr<GamePlayerS> character = std::dynamic_pointer_cast<GamePlayerS>(object->shared_from_this()))
					{
						callback(character);
					}
				}
			}
		}

		void AddCombatParticipant(const GameUnitS& unit);

		void RemoveCombatParticipant(uint64 unitGuid);

		bool HasCombatParticipants() const { return !m_combatParticipantGuids.empty(); }

		/// @brief Returns whether a unit takes part in this creature's current fight.
		/// @param unitGuid Guid of the unit in question.
		/// @return True from the unit's first threat until it leaves the fight or the creature resets.
		[[nodiscard]] bool IsCombatParticipant(const uint64 unitGuid) const { return m_combatParticipantGuids.contains(unitGuid); }

		void RemoveAllCombatParticipants()
		{
			m_combatParticipantGuids.clear();
		}

		CreatureMovement GetMovementType() const { return m_movement; }

		void SetMovementType(CreatureMovement movementType);

		/// @brief Replaces the creature's patrol waypoint list.
		/// @param patrolWaypoints Ordered list of patrol waypoints to follow while idle.
		void SetPatrolWaypoints(std::vector<PatrolWaypoint> patrolWaypoints);

		/// @brief Returns the patrol waypoint list.
		/// @return Ordered list of patrol waypoints configured for this creature.
		[[nodiscard]] const std::vector<PatrolWaypoint>& GetPatrolWaypoints() const { return m_patrolWaypoints; }

		/// @brief Returns whether this creature has patrol waypoints configured.
		/// @return True if at least one patrol waypoint is available.
		[[nodiscard]] bool HasPatrolWaypoints() const { return !m_patrolWaypoints.empty(); }

		/// @brief Returns whether combat movement is enabled.
		/// @return True if combat movement is enabled, false otherwise.
		bool IsCombatMovementEnabled() const { return m_combatMovementEnabled; }

		/// @brief Sets whether combat movement is enabled.
		/// @param enabled True to enable combat movement, false to disable.
		void SetCombatMovement(bool enabled) { m_combatMovementEnabled = enabled; }

		/// @brief Returns the creature's AI controller.
		/// @return Pointer to the AI, or nullptr if not initialized.
		CreatureAI* GetAI() const { return m_ai.get(); }

		/// @brief Sets the creature's AI combat phase via the active combat script.
		/// @param phase The phase number to set.
		/// @return True if the phase was set successfully, false if the creature has no combat script.
		bool SetCombatPhase(uint32 phase);

		/// @brief Gets the creature's current AI combat phase from the active combat script.
		/// @return The current phase number, or 0 if the creature has no active combat script.
		uint32 GetCombatPhase() const;

		/// @brief Modifies the threat a unit has generated on this creature (requires active combat).
		/// @param target The unit whose threat is modified.
		/// @param amount The signed threat amount to add (may be negative).
		/// @return True if applied, false if the creature is not currently in combat.
		bool ModifyThreat(GameUnitS& target, float amount);

		/// @brief Wipes this creature's entire threat table (requires active combat).
		/// @return True if applied, false if the creature is not currently in combat.
		bool ResetThreat();

		/// @brief Forces the given target to the top of this creature's threat table (taunt).
		/// @param target The unit to taunt onto.
		/// @return True if applied, false if the creature is not currently in combat.
		bool Taunt(GameUnitS& target);

		void RefreshStats() override;

		/// Executes a callback function for every valid combat participant.
		template<typename OnParticipant>
		void ForEachCombatParticipant(OnParticipant callback)
		{
			if (!GetWorldInstance()) 
			{
				return;
			}

			for (auto& guid : m_combatParticipantGuids)
			{
				if (auto object = GetWorldInstance()->FindObjectByGuid(guid))
				{
					if (auto character = dynamic_cast<GamePlayerS*>(object))
					{
						callback(*character);
					}
				}
			}
		}

		const String& GetName() const override;

		/// @copydoc GameUnitS::GetLocalizedName
		[[nodiscard]] const String& GetLocalizedName(LocaleIndex locale) const override;

		/// @brief Makes this creature follow the given unit while idle (escort mode). Follow
		/// movement takes priority over patrol and random idle movement; combat interrupts it
		/// and following resumes after the creature resets.
		/// @param target The unit to follow.
		/// @param followDistance Distance in world units to keep to the target.
		void SetFollowedUnit(const std::shared_ptr<GameUnitS>& target, float followDistance);

		/// @brief Stops following a unit and resumes the configured idle movement.
		void ClearFollowedUnit();

		/// @brief Turns the creature on the spot to look at something. Does nothing while the creature
		/// is dead, fighting, moving or unable to act.
		/// @param object What to look at.
		void TurnTowards(const GameObjectS& object);

		/// @brief Turns a stationary creature back to the direction it was spawned with. Does nothing
		/// while the creature is dead, fighting, moving or unable to act.
		void TurnToHomeFacing();

		/// @brief Gets the distinct radii of the OnPlayerApproach events this creature reacts to.
		/// @return The radii in world units, empty for a creature without such a trigger.
		[[nodiscard]] std::vector<uint32> GetPlayerApproachRadii() const;

	private:
		/// @brief The followed unit left the world (a player who logged out or took a portal):
		/// ends the escort. A creature that stands still when idle would stay wherever the escort
		/// ended, so it walks home, where the next player has to find a quest giver who escorts.
		void OnFollowedUnitLost();

		/// @brief Whether the creature stands still, is out of combat and in control of itself.
		[[nodiscard]] bool CanTurnOnTheSpot() const;

	public:

		/// @brief Replaces the faction template of this creature until it resets or respawns,
		/// e.g. to turn a friendly npc hostile in a scripted scene.
		/// @param factionTemplateId Id of the faction template to use.
		/// @returns false if no such faction template exists (nothing changes then).
		bool SetFactionTemplateOverride(uint32 factionTemplateId);

		/// @brief Ends a faction template override, returning to the entry's own faction.
		void ClearFactionTemplateOverride();

		/// @brief Whether the faction template currently differs from the entry's own.
		[[nodiscard]] bool HasFactionTemplateOverride() const;

		/// @brief Returns the currently followed unit, or nullptr if none (or it despawned).
		[[nodiscard]] std::shared_ptr<GameUnitS> GetFollowedUnit() const { return m_followTarget.lock(); }

		/// @brief Returns the distance in world units kept to the followed unit.
		[[nodiscard]] float GetFollowDistance() const { return m_followDistance; }

		/// Sets the list of spawn-specific additional triggers. These are fired in addition
		/// to any triggers defined on the creature template.
		void SetSpawnAdditionalTriggers(std::vector<uint32> triggerIds) { m_spawnAdditionalTriggers = std::move(triggerIds); }

		/// Gets the spawn-specific additional trigger IDs.
		const std::vector<uint32>& GetSpawnAdditionalTriggers() const { return m_spawnAdditionalTriggers; }

		void OnDespawn() override;

		/// Raises OnDespawn right before the creature is removed from its world. Raised once at most,
		/// even if one of the trigger's actions removes the creature as well.
		void RaiseDespawnTrigger();

		void OnCooldownsReset() override;

	protected:
		/// @brief Returns the auto-attack spell configured for this creature, if any.
		/// Creatures use a single auto-attack spell regardless of weapon hand.
		/// @param attackType Which weapon hand the swing originates from (unused for creatures).
		/// @return Pointer to the auto-attack spell entry, or nullptr if not configured.
		const proto::SpellEntry* GetAutoAttackSpell(WeaponAttack attackType) const override;

		void OnDamageTaken(GameUnitS* instigator, uint32 damage) override;

	private:

		/// Calculates and applies stats using the new stat-based system
		void CalculateStatBasedStats();

		/// Gets the unit class of this creature if it uses the stat based system, otherwise nullptr.
		[[nodiscard]] const proto::UnitClassEntry* GetStatUnitClass() const;

		/// Applies a pet's stat multipliers and its out-of-combat health regeneration on top of
		/// the stats just computed from its entry.
		void ApplyPetStats();

		/// Applies the unit's armor modifiers (auras) to an unmodified armor value.
		/// @param baseArmor Template or stat-formula armor.
		/// @returns The armor to replicate; baseArmor itself when no armor modifier is active.
		uint32 ApplyArmorModifiers(uint32 baseArmor) const;

	protected:
		float GetMeleeCritChanceFromAttributes() const override;

		float GetDodgeChanceFromAttributes() const override;

	private:
		/// (Re)builds and starts the repeating OnTimer trigger timers from this creature's triggers
		/// (template triggers plus per-spawn additional triggers). Called when the creature spawns.
		void StartPeriodicTriggers();

		/// Stops and clears all repeating OnTimer trigger timers.
		void StopPeriodicTriggers();

		/// Whether OnDespawn was already raised, see RaiseDespawnTrigger.
		bool m_despawnTriggerRaised = false;

		/// (Re)schedules the next firing of a periodic trigger timer based on its OnTimer interval data.
		/// @param countdown The countdown to schedule.
		/// @param entry The trigger entry whose OnTimer event defines the interval.
		void SchedulePeriodicTrigger(Countdown& countdown, const proto::TriggerEntry& entry);

		std::unique_ptr<CreatureAI> m_ai;
		const proto::UnitEntry& m_originalEntry;
		const proto::UnitEntry* m_entry;
		scoped_connection m_onSpawned;
		std::set<uint64> m_combatParticipantGuids;
		CreatureMovement m_movement = creature_movement::None;
		std::vector<PatrolWaypoint> m_patrolWaypoints;
		/// Unit that summoned this creature. Empty when it was not summoned by anybody.
		std::weak_ptr<GameUnitS> m_summonOwner;
		/// Whether this creature is a pet.
		bool m_isPet = false;
		/// Pet group of a temporary pet.
		uint32 m_petGroup = 0;
		/// Name of a persistent pet; empty for every other creature.
		String m_customName;
		/// Stat multipliers of a persistent pet (health, mana, damage, armor).
		float m_petHealthMultiplier = 1.0f;
		float m_petManaMultiplier = 1.0f;
		float m_petDamageMultiplier = 1.0f;
		float m_petArmorMultiplier = 1.0f;
		/// Stat multipliers of a persistent pet from its owner's ModPetStatsPct auras.
		float m_petOwnerHealthMultiplier = 1.0f;
		float m_petOwnerDamageMultiplier = 1.0f;
		/// Unit this creature follows while idle (escort mode). Empty when not following.
		std::weak_ptr<GameUnitS> m_followTarget;
		/// Whether a follow target is currently assigned (distinguishes "never followed" from
		/// "followed unit despawned", which leaves the weak pointer expired).
		bool m_hasFollowTarget = false;
		/// Distance in world units kept to the followed unit.
		float m_followDistance = 2.5f;
		/// Fires when the followed unit leaves the world (logout, portal, despawn).
		scoped_connection m_followTargetDespawned;
		LootRecipients m_lootRecipients;
		/// Damage dealt to this creature by players themselves since the fight began.
		uint64 m_playerDamageTaken = 0;
		/// Damage dealt to this creature by non-player units (guards, other creatures) since the
		/// fight began.
		uint64 m_npcDamageTaken = 0;
		bool m_grantsKillRewards = true;
		bool m_lootableFlagSuppressed = false;
		/// Connections to the loot of this corpse, see RefreshLootableFlag.
		scoped_connection_container m_lootContentSignals;
		float m_healthPercent = 1.0f;
		bool m_combatMovementEnabled = true;
		/// Per-spawn additional triggers — appended to the template's trigger list at runtime.
		std::vector<uint32> m_spawnAdditionalTriggers;
		/// Active repeating OnTimer trigger timers. Owned by the creature so they are cancelled
		/// automatically when the creature is destroyed.
		std::vector<std::unique_ptr<Countdown>> m_periodicTimers;
	};
}
