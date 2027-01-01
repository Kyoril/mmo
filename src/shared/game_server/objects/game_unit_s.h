// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <set>
#include <unordered_map>

#include "game_server/spells/aura_container.h"
#include "game_server/objects/aura_pct_bonus.h"
#include "game_server/persistent_aura.h"
#include "game/attribute.h"
#include "game/auto_attack.h"
#include "game_object_s.h"
#include "game_server/i_player_validator_context.h"
#include "game_server/spells/spell_cast.h"
#include "game/spell_target_map.h"
#include "game_server/spells/cast_spell_mods.h"
#include "game_server/unit_mover.h"
#include "base/countdown.h"
#include "base/localization.h"
#include "game/chat_type.h"
#include "game/damage_school.h"
#include "game/movement_ability.h"
#include "game/spell.h"
#include "game/pet_defines.h"
#include "proto_data/trigger_helper.h"
#include "shared/proto_data/triggers.pb.h"

namespace mmo
{
	/// Enumerates crowd control states of a unit, which do affect control over the unit.
	namespace unit_state
	{
		enum Type
		{
			/// Default state - no effect applied.
			Default = 0,

			/// Unit is stunned.
			Stunned = 1 << 0,

			/// Unit is confused.
			Confused = 1 << 1,

			/// Unit is rooted.
			Rooted = 1 << 2,

			/// Unit is charmed by another unit.
			Charmed = 1 << 3,

			/// Unit is feared.
			Feared = 1 << 4,

			/// Unit is sleeping.
			Sleeping = 1 << 5,

			/// Unit is disoriented.
			Disoriented = 1 << 6
		};
	}

	namespace regeneration_flags
	{
		enum Type
		{
			None = 0,

			Health = 1 << 0,
			Power = 1 << 1
		};
	}

	namespace unit_mod_type
	{
		enum Type
		{
			/// Absolute base value of this unit based on it's level.
			BaseValue = 0,
			/// Base value mulitplier (1.0 = 100%)
			BasePct = 1,
			/// Absolute total value. Final value: BaseValue * BasePct + TotalValue * TotalPct;
			TotalValue = 2,
			/// Total value multiplier.
			TotalPct = 3,

			End = 4
		};
	}

	typedef unit_mod_type::Type UnitModType;

	namespace unit_visibility
	{
		enum Type
		{
			/// The unit is absolutely invisible for everyone else except game masters. The unit can see all other non-invisible units.
			Off,

			/// Default state. Unit is simply visible.
			On,

			/// Unit is in stealth mode but can be seen by group members.
			GroupStealth,

			/// Unit is invisible but can be seen by other group members.
			GroupInvisibility
		};
	}

	typedef unit_visibility::Type UnitVisibility;

	/// Tuning constants for stealth detection (unit_visibility::GroupStealth).
	namespace stealth
	{
		/// Detection distance in meters when observer and stealthed unit have equal level.
		static constexpr float BaseDetectionRange = 10.0f;

		/// Added per level the observer is above the stealthed unit.
		static constexpr float RangePerLevelAbove = 1.0f;

		/// Subtracted per level the observer is below the stealthed unit.
		static constexpr float RangePerLevelBelow = 1.5f;

		/// Lower bound of the detection distance in meters.
		static constexpr float MinDetectionRange = 1.5f;

		/// Upper bound of the detection distance in meters.
		static constexpr float MaxDetectionRange = 25.0f;
	}

	namespace unit_mods
	{
		enum Type
		{
			/// First attribute value modifier. Attribute id i uses AttributeStart + i (see GetUnitModByStat).
			AttributeStart,

			/// One past the last attribute value modifier.
			AttributeEnd = AttributeStart + MaxAttributes,

			/// Health value modifier.
			Health = AttributeEnd,

			/// Mana power value modifier.
			Mana,

			/// Rage power value modifier.
			Rage,

			/// Energy power value modifier.
			Energy,

			/// Armor resistance value modifier.
			Armor,

			/// Holy resistance value modifier.
			ResistanceHoly,

			/// Fire resistance value modifier.
			ResistanceFire,

			/// Nature resistance value modifier.
			ResistanceNature,

			/// Frost resistance value modifier.
			ResistanceFrost,

			/// Shadow resistance value modifier.
			ResistanceShadow,

			/// Arcane resistance value modifier.
			ResistanceArcane,

			/// Melee attack power value modifier.
			AttackPower,

			/// Ranged attack power value modifier.
			AttackPowerRanged,

			/// Generic outgoing damage modifier.
			Damage,

			/// Main hand weapon damage modifier.
			DamageMainHand,

			/// Off hand weapon damage modifier.
			DamageOffHand,

			/// Ranged weapon damage modifier.
			DamageRanged,

			/// Main hand weapon attack speed modifier.
			AttackSpeed,

			/// Ranged weapon attack speed modifier.
			AttackSpeedRanged,

			SpellDamage,

			// Healing Done
			HealingDone,

			// Healing Taken
			HealingTaken,

			/// Shield block value contributed by equipped items. Per-class attribute scaling is
			/// added on top in GetBlockValue().
			BlockValue,

			End
		};
	}

	typedef unit_mods::Type UnitMods;

	// Add procex (extra proc flags) namespace for tracking proc details
	namespace proc_ex_flags
	{
		enum Type
		{
			None = 0x0000, // No flags

			// Types of damage
			NormalHit = 0x0001,	  // Normal hit
			CriticalHit = 0x0002, // Critical hit
			MissHit = 0x0004,	  // Miss
			Absorb = 0x0008,	  // Absorbed damage
			Resist = 0x0010,	  // Resisted damage
			Dodge = 0x0020,		  // Dodged attack
			Parry = 0x0040,		  // Parried attack
			Block = 0x0080,		  // Blocked attack
			Evade = 0x0100,		  // Evaded attack
			Immune = 0x0200,	  // Immune to damage
			Reflect = 0x0400,	  // Reflected damage
			Interrupt = 0x0800,	  // Interrupt cast

			// Result masks
			SuccessHit = NormalHit | CriticalHit,
			AvoidAttack = MissHit | Dodge | Parry | Evade,
			ReduceDamage = Absorb | Resist | Block
		};
	}

	typedef proc_ex_flags::Type ProcExFlags;

	/// Contains a list of spell modifiers of a unit.
	typedef std::list<SpellModifier> SpellModList;

	/// Stores spell modifiers by it's operation.
	typedef std::map<SpellModOp, SpellModList> SpellModsByOp;

	namespace proto
	{
		class CombatSettings;
		class EmoteEntry;
		class FactionTemplateEntry;
		class SpellEntry;
	}

	class UnitStats final
	{
	public:
		static uint32 DeriveFromBaseWithFactor(const uint32 statValue, const uint32 baseValue, const uint32 factor);
	};

	class NetUnitWatcherS
	{
	public:
		virtual ~NetUnitWatcherS() = default;

	public:
		virtual void OnTeleport(uint32 mapId, const Vector3 &position, const Radian &facing) = 0;

		virtual void OnAttackSwingEvent(AttackSwingEvent error) = 0;

		virtual void OnXpLog(uint32 amount) = 0;

		virtual void OnSpellDamageLog(uint64 targetGuid, uint32 amount, uint8 school, DamageFlags flags, const proto::SpellEntry &spell, uint32 blocked = 0) = 0;

		/// Spell damage dealt by a unit this one owns (a pet, a summoned swarm). Such units have no
		/// connection of their own, so their owner is told. Does nothing unless overridden.
		/// @param sourceGuid The owned unit that dealt the damage.
		virtual void OnOwnedUnitSpellDamageLog(uint64 sourceGuid, uint64 targetGuid, uint32 amount, uint8 school, DamageFlags flags, const proto::SpellEntry& spell, uint32 blocked) {}

		virtual void OnNonSpellDamageLog(uint64 targetGuid, uint32 amount, DamageFlags flags) = 0;

		/// @brief Called when environmental damage is dealt to a unit.
		/// @param targetGuid The GUID of the target unit.
		/// @param amount The amount of damage dealt.
		/// @param type The type of environmental damage.
		virtual void OnEnvironmentalDamageLog(uint64 targetGuid, uint32 amount, EnvironmentalDamageType type) = 0;

		virtual void OnSpeedChangeApplied(MovementType type, float speed, uint32 ackId) = 0;

		virtual void OnRootChanged(bool applied, uint32 ackId) = 0;

		virtual void OnStunChanged(bool applied, uint32 ackId) = 0;

		virtual void OnSleepChanged(bool applied, uint32 ackId) = 0;

		virtual void OnFearChanged(bool applied, uint32 ackId) = 0;

		virtual void OnDisorientChanged(bool applied, uint32 ackId) = 0;

		/// Called when the server wants to start a charge movement on a player controlled
		/// character. The client has to acknowledge before the movement is started.
		virtual void OnPendingCharge(float speed, uint32 ackId) = 0;

		/// Called when the player gained a level, after level, experience and all values have changed.
		/// @param healthDiff Change of the maximum health, with everything that adds to it.
		/// @param manaDiff Change of the maximum mana, with everything that adds to it.
		/// @param attributeDiffs Base value gained per attribute, indexed by attribute id.
		virtual void OnLevelUp(uint32 newLevel, int32 healthDiff, int32 manaDiff, const std::array<int32, MaxAttributes>& attributeDiffs, int32 talentPoints, int32 attributePoints) = 0;

		virtual void OnSpellModChanged(SpellModType type, uint8 effectIndex, SpellModOp op, int32 value) = 0;

		/// Called when a proficiency is added or removed.
		/// @param proficiencyId The proficiency ID that changed.
		/// @param added True if the proficiency was added, false if removed.
		virtual void OnProficiencyChanged(uint32 proficiencyId, bool added) = 0;

		/// Called when a hostile creature has spotted this (stealthed) unit and entered its
		/// alert state, so the client can play a warning sound.
		/// @param detectorGuid The GUID of the creature that spotted the unit.
		virtual void OnStealthDetected(uint64 detectorGuid) {}

		/// Called when another unit casts a revive spell on this (dead) unit, offering to bring
		/// it back to life. The watcher is expected to prompt the player and, on acceptance,
		/// teleport it to the cast location and restore the given amount of health.
		/// @param casterGuid GUID of the unit that cast the revive spell.
		/// @param spellId The revive spell's id.
		/// @param reviveHealth Absolute amount of health to restore on acceptance.
		/// @param mapId Map the revive was cast on (the teleport destination map).
		/// @param position World position the revive was cast at (the teleport destination).
		/// @param facing Facing to apply on revival.
		virtual void OnReviveOffer(uint64 casterGuid, uint32 spellId, uint32 reviveHealth, uint32 mapId, const Vector3& position, const Radian& facing) = 0;
	};

	/// Enumerates possible movement changes which need to be acknowledged by the client.
	enum class MovementChangeType
	{
		/// Default value. Do not use!
		Invalid,

		/// Character has been rooted or unrooted.
		Root,
		/// Character can or can no longer walk on water.
		WaterWalk,
		/// Character is hovering or no longer hovering.
		Hover,
		/// Character can or can no longer fly.
		CanFly,
		/// Character has or has no longer slow fall
		FeatherFall,

		/// Walk speed changed
		SpeedChangeWalk,
		/// Run speed changed
		SpeedChangeRun,
		/// Run back speed changed
		SpeedChangeRunBack,
		/// Swim speed changed
		SpeedChangeSwim,
		/// Swim back speed changed
		SpeedChangeSwimBack,
		/// Turn rate changed
		SpeedChangeTurnRate,
		/// Flight speed changed
		SpeedChangeFlightSpeed,
		/// Flight back speed changed
		SpeedChangeFlightBackSpeed,

		/// Character teleported
		Teleport,
		/// Character was knocked back
		KnockBack,

		/// Character is stunned or no longer stunned.
		Stun,
		/// Character is sleeping or no longer sleeping.
		Sleep,
		/// Character is feared or no longer feared.
		Fear,
		/// Character is disoriented or no longer disoriented.
		Disorient,

		/// Character is about to be moved by the server due to a charge effect.
		Charge
	};

	/// Bundles informations which are only used for knock back acks.
	struct KnockBackInfo
	{
		float vcos = 0.0f;
		float vsin = 0.0f;
		/// 2d speed value
		float speedXY = 0.0f;
		/// z axis speed value
		float speedZ = 0.0f;
	};

	struct TeleportInfo
	{
		float x = 0.0f;
		float y = 0.0f;
		float z = 0.0f;
		float o = 0.0f;
	};

	/// Bundles information about a pending charge movement which is applied once the
	/// client has acknowledged the charge (see MovementChangeType::Charge).
	struct ChargeInfo
	{
		/// Charge destination.
		float x = 0.0f;
		float y = 0.0f;
		float z = 0.0f;
		/// Movement speed of the charge in units per second.
		float speed = 0.0f;
		/// Acceptance radius around the destination.
		float acceptanceRadius = 0.0f;
	};

	/// Contains infos about a pending movement change which first needs to
	/// be acknowledged by the client before it's effects can be applied.
	struct PendingMovementChange final
	{
		/// A counter which is used to verify that the ackknowledged change
		/// is for the expected pending change.
		uint32 counter;
		/// Defines what kind of change should be applied.
		MovementChangeType changeType;
		/// A timestamp value used for timeouts.
		GameTime timestamp;

		// Additional data to perform checks whether the ack packet data is correct
		// and hasn't been modified at the client side.
		union
		{
			/// The new value which should be applied. Currently only used for speed changes.
			float speed;

			/// Whether the respective movement flags should be applied or misapplied. This is
			/// only used for Hover / FeatherFall etc., and ignored for speed changes.
			bool apply;

			KnockBackInfo knockBackInfo;

			TeleportInfo teleportInfo;

			ChargeInfo chargeInfo;
		};

		PendingMovementChange();
	};

	namespace combat_capabilities
	{
		enum Type
		{
			None = 0,

			/// The unit can block attacks.
			CanBlock = 0x1,

			/// The unit can parry attacks.
			CanParry = 0x2,

			/// The unit can dodge attacks.
			CanDodge = 0x4,

			/// The unit can critically block attacks (block for an increased amount).
			CanCriticalBlock = 0x8
		};
	}

	// Forward declaration for the CC movement controller
	class CCMovementController;
	class PetManager;

	/// Result of rolling a block against an incoming physical attack.
	struct BlockResult
	{
		/// True if the attack was blocked at all.
		bool blocked = false;

		/// True if the block was a critical block (block value increased by the crit multiplier).
		bool critical = false;

		/// Amount of damage absorbed by the block, already capped at the incoming damage.
		uint32 blockedAmount = 0;
	};

	/// Represents a living object (unit) in the game world.
	/// Units can move, cast spells, fight, and interact with other objects.
	class GameUnitS
		: public GameObjectS
		, public IPlayerValidatorContext
	{
	public:
		/// Signal fired when this unit is killed.
		/// @param killer The unit that killed this unit (may be nullptr).
		signal<void(GameUnitS *)> killed;
		/// Signal fired when this unit is threatened by another unit.
		/// @param threatSource The unit that is threatening this unit.
		/// @param threatAmount The amount of threat generated.
		signal<void(GameUnitS &, float)> threatened;
		/// Signal fired when this unit takes damage.
		/// @param attacker The unit that caused the damage (may be nullptr).
		/// @param school The damage school type.
		/// @param damageType The type of damage taken.
		signal<void(GameUnitS *, uint32, DamageType)> takenDamage;
		/// Signal fired after this unit took damage, with the amount actually subtracted.
		/// @param attacker The unit that caused the damage (may be nullptr).
		/// @param amount The damage amount after clamping to the remaining health.
		/// @param school The damage school type.
		signal<void(GameUnitS *, uint32, uint32)> damageTakenAmount;
		/// Signal fired after this unit was healed, with the effective amount (over-heal excluded).
		/// @param healer The healing unit (may be nullptr).
		/// @param amount The health actually restored.
		signal<void(GameUnitS *, uint32)> healedAmount;
		/// Signal fired when an aura on this unit is applied or removed.
		/// @param aura The aura container whose applied state changed.
		/// @param applied True if the aura was applied, false if it was removed.
		signal<void(const AuraContainer &, bool)> auraApplyChanged;
		/// Signal fired when this unit deals damage to another unit.
		/// @param victim The unit that received damage from this unit.
		/// @param school The damage school type.
		/// @param damageType The type of damage dealt.
		signal<void(GameUnitS &, uint32, DamageType)> doneDamage;
		/// Signal fired when this unit begins casting a spell.
		/// @param spell The spell entry being cast.
		signal<void(const proto::SpellEntry &)> startedCasting;
		/// Signal fired when this unit's spell cast ends (success or failure).
		/// @param succeeded True if the cast completed successfully, false if interrupted.
		signal<void(bool)> finishedCasting;
		/// Signal fired when a unit trigger should be executed.
		/// @param trigger The trigger entry to be executed.
		/// @param unit The unit that is affected by the trigger.
		/// @param source The unit that caused the trigger (may be nullptr).
		signal<void(const proto::TriggerEntry &, GameUnitS &, GameUnitS *)> unitTrigger;
		/// Signal fired when this unit completes a melee attack.
		/// @param victim The unit that was attacked.
		signal<void(GameUnitS &)> meleeAttackDone;
		/// Signal fired when a deferred spell cooldown begins for this unit (used by
		/// "Disabled While Active" spells whose cooldown only starts once their aura fades).
		/// The owning client is notified so the action bar can start the cooldown sweep.
		/// @param spellId Id of the spell whose cooldown just started.
		/// @param cooldownMs Cooldown duration in milliseconds.
		signal<void(uint32, GameTime)> spellCooldownStarted;
		/// Signal fired when ResetCooldowns cleared this unit's cooldowns, so the owning client
		/// can clear them on its action bar too.
		/// @param spellIds Ids of the spells whose own cooldown was running.
		signal<void(const std::vector<uint32>&)> spellCooldownsReset;

	public:
		/// Constructs a new unit object.
		/// @param project The project containing game configuration.
		/// @param timers The timer queue for scheduling timed events.
		GameUnitS(const proto::Project &project, TimerQueue &timers);

		/// Destructor. Removes all auras before destroying the unit.
		virtual ~GameUnitS() override;

		/// Initializes the unit's state with default values.
		virtual void Initialize() override;

		/// Sets a timer after which the unit will be despawned.
		/// @param despawnDelay Time in milliseconds after which the unit will be despawned.
		void TriggerDespawnTimer(GameTime despawnDelay);

		/// Gets the time at which the despawn timer set by TriggerDespawnTimer fires.
		/// @returns The despawn time in milliseconds (GetAsyncTimeMs clock), or 0 if no despawn timer runs.
		[[nodiscard]] GameTime GetDespawnTimerEnd() const { return m_despawnCountdown.IsRunning() ? m_despawnCountdown.GetEnd() : 0; }

		/// Writes object update information to the provided writer for network transmission.
		/// @param writer The writer to write the update information to.
		/// @param filter Decides which fields the client is sent.
		/// @param creation Whether this is an update for object creation.
		virtual void WriteObjectUpdateBlock(io::Writer &writer, const FieldFilter& filter, bool creation = true, bool spawned = false) const override;

		/// @copydoc GameObjectS::GetFieldAudience
		[[nodiscard]] uint8 GetFieldAudience(const GameUnitS& viewer) const override;

		/// Determines if this unit has movement information.
		/// @returns Always true for units, as they can move.
		virtual bool HasMovementInfo() const override { return true; }

		/// Refreshes the unit's stats after a change in attributes or equipment.
		virtual void RefreshStats();

		/// Sets the network unit watcher for this unit.
		/// @param watcher Pointer to the network unit watcher.
		void SetNetUnitWatcher(NetUnitWatcherS *watcher) { m_netUnitWatcher = watcher; }

		/// Gets the network watcher of this unit (the owning client connection), or nullptr if none.
		NetUnitWatcherS *GetNetUnitWatcher() const { return m_netUnitWatcher; }

		/// Gets the current position of the unit.
		/// @returns The position vector of the unit.
		const Vector3 &GetPosition() const override;

		/// Gets the specified unit modifier value.
		/// @param mod The unit modifier to retrieve.
		/// @param type The type of the modifier value to retrieve.
		/// @returns The modifier value as a float.
		float GetModifierValue(UnitMods mod, UnitModType type) const;

		/// Gets the calculated unit modifier value after applying all modifications.
		/// @param mod The unit modifier to calculate.
		/// @returns The calculated modifier value as a float.
		float GetCalculatedModifierValue(UnitMods mod) const;

		float CalculateModifiedValue(UnitMods mod, float baseValue) const;

		/// Gets what one attribute ratio source adds to its derived value.
		/// @param value The attribute value.
		/// @param above Neutral value of the source: only the points above it count and fewer points
		///	add nothing. 0 means there is none, so every point counts, negative values included.
		/// @param pointsPer Attribute points per point of the derived value. Must not be 0.
		/// @returns The contribution of the source.
		static float AttributeSourceContribution(const float value, const float above, const float pointsPer)
		{
			return CountedAttributePoints(value, above) / pointsPer;
		}

		/// Sums the contributions of the calculated attribute modifier values over attribute ratio
		///	sources (proto AttributeRatioSource / UnitClassAttributeRatioSource). Sources naming an
		///	attribute slot out of range or a pointsPer of 0 are ignored.
		template<typename TSources>
		float SumAttributeModifierRatios(const TSources& sources) const
		{
			float sum = 0.0f;
			for (const auto& source : sources)
			{
				if (source.attribute() < MaxAttributes && source.pointsper() != 0.0f)
				{
					const float value = GetCalculatedModifierValue(GetUnitModByStat(static_cast<uint8>(source.attribute())));
					sum += AttributeSourceContribution(value, source.above(), source.pointsper());
				}
			}

			return sum;
		}

		/// Sums the contributions of the replicated attribute values over attribute ratio sources. Unlike
		///	SumAttributeModifierRatios this reads the whole-number attribute fields.
		template<typename TSources>
		float SumAttributeFieldRatios(const TSources& sources) const
		{
			float sum = 0.0f;
			for (const auto& source : sources)
			{
				if (source.attribute() < MaxAttributes && source.pointsper() != 0.0f)
				{
					const float value = static_cast<float>(Get<uint32>(object_fields::Stat + source.attribute()));
					sum += AttributeSourceContribution(value, source.above(), source.pointsper());
				}
			}

			return sum;
		}

		/// Sets the unit modifier value to the given value.
		/// @param mod The unit modifier to set.
		/// @param type The type of modifier value to set.
		/// @param value The new value to set.
		void SetModifierValue(UnitMods mod, UnitModType type, float value);

		/// Modifies the given unit modifier value by adding or subtracting it from the current value.
		/// @param mod The unit modifier to update.
		/// @param type The type of modifier value to update.
		/// @param amount The amount to add or subtract.
		/// @param apply If true, adds the amount; if false, subtracts it.
		void UpdateModifierValue(UnitMods mod, UnitModType type, float amount, bool apply);

		/// Adds or removes percentage points on the total percentage of a unit modifier and refreshes the
		///	stats. Unlike UpdateModifierValue, which multiplies, several bonuses add up: 5 and 15 are +20 %.
		///	Do not mix both on one modifier, or removing a bonus no longer restores the value before it.
		/// @param mod The unit modifier to update.
		/// @param points The percentage points (5.0f for +5 %).
		/// @param apply If true, adds the points; if false, removes them again.
		void UpdateTotalPctPoints(UnitMods mod, float points, bool apply);

		/// Gets the next pending movement change and removes it from the queue of pending movement changes.
		/// @returns The pending movement change that was removed from the queue.
		PendingMovementChange PopPendingMovementChange();

		/// Adds a new pending movement change to the queue.
		/// @param change The movement change to add to the queue.
		void PushPendingMovementChange(PendingMovementChange change);

		/// Checks if there are any pending movement changes in the queue.
		/// @returns true if there are pending movement changes, false otherwise.
		bool HasPendingMovementChange() const { return !m_pendingMoveChanges.empty(); }

		/// Determines whether there is a timed out pending movement change.
		/// @returns true if there is a timed out movement change, false otherwise.
		bool HasTimedOutPendingMovementChange() const;

		/// Checks if this unit can be interacted with by the specified unit.
		/// @param interactor The unit attempting to interact with this unit.
		/// @returns true if interaction is possible, false otherwise.
		virtual bool IsInteractable(const GameUnitS &interactor) const override;

		/// Gets the maximum distance at which this unit can be interacted with.
		/// @returns The interaction distance as a float.
		virtual float GetInteractionDistance() const;

		///
		/// Raises a trigger event for this unit.
		/// @param e The type of trigger event.
		/// @param triggeringUnit The unit that triggered the event (may be nullptr).
		virtual void RaiseTrigger(trigger_event::Type e, GameUnitS *triggeringUnit = nullptr);

		///
		/// Raises a trigger event with additional data for this unit.
		/// @param e The type of trigger event.
		/// @param data Additional data for the trigger event.
		/// @param triggeringUnit The unit that triggered the event (may be nullptr).
		virtual void RaiseTrigger(trigger_event::Type e, const std::vector<uint32> &data, GameUnitS *triggeringUnit = nullptr);

		/// Gets the current power type of this unit (mana, rage, energy, etc.).
		/// @returns The power type as a uint32.
		uint32 GetPowerType() const { return Get<uint32>(object_fields::PowerType); }

		/// Gets the current amount of power for the current power type.
		/// @returns The amount of power as a uint32.
		uint32 GetPower() const { return Get<uint32>(object_fields::Mana + GetPowerType()); }

		/// Gets the maximum amount of power for the current power type.
		/// @returns The maximum amount of power as a uint32.
		uint32 GetMaxPower() const { return Get<uint32>(object_fields::MaxMana + GetPowerType()); }

		virtual void OnDespawn() override;

	public:
		/// Sets the level of the unit.
		/// @param newLevel The new level to set.
		virtual void SetLevel(uint32 newLevel);

		/// Relocates the unit to a new position and facing direction.
		/// @param position The new position vector.
		/// @param facing The new facing direction.
		virtual void Relocate(const Vector3 &position, const Radian &facing) override;

		/// Applies movement information to the unit.
		/// @param info The movement information to apply.
		virtual void ApplyMovementInfo(const MovementInfo &info) override;

		/// Determines if this unit is a game master.
		/// @returns true if the unit is a game master, false otherwise.
		virtual bool IsGameMaster() const { return false; }

		bool CanBeSeenBy(const GameUnitS &other) const;

		/// Determines whether this unit is able to detect the given stealthed unit right now,
		/// based on the front cone and the level difference. Does not include group or GM checks.
		/// @param stealthed The stealthed unit to check detection against.
		/// @returns true if this unit currently detects the stealthed unit.
		bool CanDetectStealthedUnit(const GameUnitS &stealthed) const;

	public:
		/// Gets the power type associated with a unit modifier.
		/// @param mod The unit modifier.
		/// @returns The power type as a PowerType enum.
		static PowerType GetPowerTypeByUnitMod(UnitMods mod);

		/// Gets the unit modifier associated with an attribute.
		/// @param stat The attribute id (must be smaller than MaxAttributes).
		/// @returns The unit modifier as a UnitMods enum.
		static UnitMods GetUnitModByStat(uint8 stat);

		/// Gets the unit modifier associated with a power type.
		/// @param power The power type.
		/// @returns The unit modifier as a UnitMods enum.
		static UnitMods GetUnitModByPower(PowerType power);

		/// Checks if a spell has a cooldown.
		/// @param spellId The ID of the spell.
		/// @param spellCategory The category of the spell.
		/// @param cooldownFlags Cooldown behavior flags from the spell definition.
		/// @returns true if the spell has a cooldown, false otherwise.
		bool SpellHasCooldown(uint32 spellId, uint32 spellCategory, uint32 cooldownFlags) const;

		/// Checks if the unit has a specific spell.
		/// @param spellId The ID of the spell.
		/// @returns true if the unit has the spell, false otherwise.
		bool HasSpell(uint32 spellId) const;

		/// Sets the initial spells for the unit.
		/// @param spellIds A vector of spell IDs to set.
		void SetInitialSpells(const std::vector<uint32> &spellIds);

		/// Adds a spell to the unit.
		/// @param spellId The ID of the spell to add.
		/// @param activatePassiveImmediately If true and the spell is passive, it will be cast immediately. If false, passive activation is deferred.
		void AddSpell(uint32 spellId, bool activatePassiveImmediately = true);

		/// Activates all passive spells known by this unit.
		/// This should be called when the unit is fully spawned into the world.
		virtual void ActivatePassiveSpells();

		/// Removes a spell from the unit.
		/// @param spellId The ID of the spell to remove.
		void RemoveSpell(uint32 spellId);

		/// Checks the equipped weapons against a spell's weapon requirement (see HasWeaponRequirement).
		/// @param spell The spell to check.
		/// @return True if the spell has no weapon requirement or the equipment satisfies it. Units without
		///         equipment, such as creatures, meet every requirement.
		virtual bool MeetsWeaponRequirement(const proto::SpellEntry& spell) const { return true; }

		/// Gets the set of spells known by the unit.
		/// @returns A set of pointers to spell entries.
		const std::unordered_set<const proto::SpellEntry *> &GetSpells() const;

		/// Sets the cooldown for a spell.
		/// @param spellId The ID of the spell.
		/// @param cooldownTimeMs The cooldown time in milliseconds.
		void SetCooldown(uint32 spellId, GameTime cooldownTimeMs);

		/// Starts a spell's cooldown *after the fact* (deferred cooldown) and notifies observers via
		/// the spellCooldownStarted signal so the owning client is told about it. This is used by
		/// "Disabled While Active" spells whose cooldown must not begin when the spell is cast, but
		/// only once the aura the spell applied has faded (e.g. Stealth). Does nothing if the spell
		/// has no cooldown.
		/// @param spell The spell whose (mod-adjusted) cooldown should now begin.
		void StartDeferredSpellCooldown(const proto::SpellEntry& spell);

		/// Sets the cooldown for a spell category. Category 0 means "no category" and is ignored,
		/// so spells without a category never share a cooldown.
		/// @param spellCategory The category of the spell.
		/// @param cooldownTimeMs The cooldown time in milliseconds.
		void SetSpellCategoryCooldown(uint32 spellCategory, GameTime cooldownTimeMs);

		/// Prevents casting any spell of the given school, as an interrupt does.
		/// @param spellSchool The school to lock (SpellSchool value, not a mask).
		/// @param durationMs How long the lockout lasts in milliseconds. 0 lifts it.
		void LockSpellSchool(uint32 spellSchool, GameTime durationMs);

		/// Checks whether spells of the given school are currently locked out.
		/// @param spellSchool The school to check (SpellSchool value, not a mask).
		/// @returns true if casting spells of that school is currently prevented.
		[[nodiscard]] bool IsSpellSchoolLocked(uint32 spellSchool) const;

		/// Sets the global spell cooldown shared by global-cooldown spells.
		/// @param cooldownTimeMs The cooldown time in milliseconds.
		void SetGlobalCooldown(GameTime cooldownTimeMs);

		/// Clears every spell, spell category and global cooldown of this unit, and the combat
		/// spell cooldowns of a creature's AI. Fires spellCooldownsReset. Used by the GM command.
		void ResetCooldowns();

		/// Gets the configured global cooldown duration in milliseconds (from combat settings).
		/// @returns The global cooldown duration in milliseconds.
		[[nodiscard]] GameTime GetGlobalCooldownDuration() const;

		/// Casts a spell.
		/// @param target The target map for the spell.
		/// @param spell The spell entry to cast.
		/// @param castTimeMs The cast time in milliseconds.
		/// @param isProc Whether the spell is a proc.
		/// @param itemGuid The GUID of the item used to cast the spell (optional).
		/// @param ignoreKnownSpellCheck If true, skips the check whether the unit actually knows the spell.
		///        This is meant for server-authoritative casts (e.g. triggers) where no client packet is involved.
		///        Such casts (and procs) also go off while the unit glides; all others fail with FailedMoving then.
		/// @param origin For procs: the cast this one is a part of, if any.
		/// @returns The result of the spell cast.
		SpellCastResult CastSpell(const SpellTargetMap &target, const proto::SpellEntry &spell, uint32 castTimeMs, bool isProc = false, uint64 itemGuid = 0, bool ignoreKnownSpellCheck = false, const SubSpellOrigin &origin = {});

		/// Cancels the current spell cast.
		/// @param reason The reason for the interruption.
		/// @param interruptCooldown The cooldown time for the interruption (optional).
		void CancelCast(SpellInterruptFlags reason, GameTime interruptCooldown = 0) const;

		/// Interrupts the current spell cast or channel if the unit is in a crowd control
		/// state (stun, sleep, fear) that prevents the active spell from being used. Spells
		/// flagged usable while in the respective state are not interrupted. Has no effect
		/// when nothing is being cast.
		void InterruptCastDueToControlEffect() const;

		/// Deals damage to the unit.
		/// @param damage The amount of damage to deal.
		/// @param school The damage school type.
		/// @param instigator The unit that caused the damage.
		/// @param damageType The type of damage.
		uint32 Damage(uint32 damage, uint32 school, GameUnitS *instigator, DamageType damageType);

		/// Heals the unit.
		/// @param amount The amount of healing to apply.
		/// @param instigator The unit that caused the healing.
		/// @returns The actual amount of healing applied.
		int32 Heal(uint32 amount, GameUnitS *instigator);

		/// Distributes healing-generated threat to every NPC currently in combat with this unit.
		/// When a healer restores health to a unit that is being attacked, the healer enters combat
		/// and generates threat on each attacking creature (split evenly between them), so that
		/// healing draws aggro just like dealing damage does. Cheap no-op when nobody is attacking
		/// this unit, so it is safe to call after every heal.
		/// @param healer The unit that performed the healing.
		/// @param effectiveHealing The amount of health actually restored (over-heal excluded).
		void GenerateHealingThreat(GameUnitS& healer, uint32 effectiveHealing);

		/// Logs spell damage dealt by the unit.
		/// @param targetGuid The GUID of the target unit.
		/// @param amount The amount of damage dealt.
		/// @param school The damage school type.
		/// @param flags The damage flags.
		/// @param spell The spell entry used to deal the damage.
		/// @param blocked The amount of damage that was blocked (0 if not blocked).
		void SpellDamageLog(uint64 targetGuid, uint32 amount, uint8 school, DamageFlags flags, const proto::SpellEntry &spell, uint32 blocked = 0);

		/// Sends the AttackerStateUpdate packet (melee white damage) to all nearby subscribers.
		/// @param victimGuid The GUID of the victim unit.
		/// @param hitInfo Bitmask of HitInfo flags describing the attack outcome.
		/// @param victimState The VictimState value for the attack.
		/// @param totalDamage The total damage dealt after reductions.
		/// @param school The damage school.
		/// @param absorbedDamage The amount of damage absorbed.
		/// @param resistedDamage The amount of damage resisted.
		/// @param blockedDamage The amount of damage blocked.
		void SendAttackerStateUpdate(uint64 victimGuid, uint32 hitInfo, uint32 victimState, uint32 totalDamage, uint32 school, uint32 absorbedDamage, uint32 resistedDamage, uint32 blockedDamage);

		/// Logs environmental damage dealt to a unit.
		/// @param targetGuid The GUID of the target unit.
		/// @param amount The amount of damage dealt.
		/// @param type The type of environmental damage.
		void EnvironmentalDamageLog(uint64 targetGuid, uint32 amount, EnvironmentalDamageType type);

		/// Kills the unit. A unit that can not die (see CanDie) is refilled to full health instead.
		/// @param killer The unit that killed this unit.
		void Kill(GameUnitS *killer);

		/// Whether this unit may die right now. A unit that can not die (a training dummy in combat)
		/// is refilled to full health by lethal damage instead of being killed, so nothing reacts to
		/// a death: casts aimed at it, death and kill procs, kill credit.
		[[nodiscard]] virtual bool CanDie() const { return true; }

		/// Gets the current health of the unit.
		/// @returns The current health as a uint32.
		uint32 GetHealth() const { return Get<uint32>(object_fields::Health); }

		/// Gets the maximum health of the unit.
		/// @returns The maximum health as a uint32.
		uint32 GetMaxHealth() const { return Get<uint32>(object_fields::MaxHealth); }

		/// Checks if the unit is alive.
		/// @returns true if the unit is alive, false otherwise.
		bool IsAlive() const noexcept { return GetHealth() > 0; } /// Starts the regeneration countdown.
		void StartRegeneration() const;

		/// @brief Enables or disables damage immunity (developer/test cheat).
		/// @param enable True to make this unit immune to all incoming damage.
		virtual void SetGodmode(bool enable) { m_godmode = enable; }

		/// @brief Whether this unit currently ignores all incoming damage.
		bool IsGodmode() const { return m_godmode; }

		/// @brief Enables or disables game master invisibility. While enabled the unit's visibility
		///        is forced to unit_visibility::Off regardless of stealth or invisibility auras, so it
		///        is hidden from players and creatures and only other game masters see it.
		/// @param enable True to hide the unit.
		void SetGmInvisible(bool enable);

		/// @brief Whether game master invisibility is enabled on this unit.
		bool IsGmInvisible() const { return m_gmInvisible; }

		/// Stops the regeneration countdown.
		void StopRegeneration() const;

		/// Applies an aura to the unit.
		/// @param aura The aura container to apply.
		void ApplyAura(std::shared_ptr<AuraContainer> &&aura);

		/// Removes all auras applied by a specific item.
		/// @param itemGuid The GUID of the item.
		void RemoveAllAurasDueToItem(uint64 itemGuid);

		/// Removes all auras applied by a specific caster.
		/// @param casterGuid The GUID of the caster.
		/// @param spellId If set to 0, all auras will be removed, otherwise only auras that match the spell id will be removed.
		/// Suspended (not applied) auras, such as a weapon-bound passive without its weapon, are removed too.
		void RemoveAllAurasFromCaster(uint64 casterGuid, uint32 spellId = 0);

		/// Gets the other units this unit put weapon-bound auras on (see HasWeaponRequirement). Entries
		/// may be expired or no longer carry such an aura: GamePlayerS::RefreshWeaponBoundAuras prunes them.
		const std::vector<std::weak_ptr<GameUnitS>>& GetWeaponBoundAuraTargets() const { return m_weaponBoundAuraTargets; }

		/// Removes all non-passive auras that were applied by other units (e.g. an attacker's
		/// damage over time effects). Auras the unit applied to itself are kept.
		void RemoveAurasFromOtherCasters();

		/// Removes a specific aura from the unit.
		/// @param aura The aura container to remove.
		void RemoveAura(const std::shared_ptr<AuraContainer> &aura);

		/// Removes all auras whose aura interrupt flags match any of the given flags.
		/// Used to implement interrupt behaviors like "removed when attacking" or "removed when casting".
		/// @param interruptFlags One or more SpellAuraInterruptFlags to test against each aura's interrupt flags.
		/// @param excludeSpellId If non-zero, auras applied by this spell are never removed. Used when the
		///	interrupt is caused by a spell that also applies an aura with a matching flag (e.g. casting Stealth),
		///	so the spell does not remove the aura it just granted itself.
		void RemoveAurasByInterrupt(uint32 interruptFlags, uint32 excludeSpellId = 0);

		/// Removes every applied aura that has at least one effect of the given aura type.
		/// @param type The aura type.
		/// @return The number of auras removed.
		uint32 RemoveAurasByType(AuraType type);

		/// Removes the caster's auras that are interrupted by deliberately casting a spell (e.g. Stealth).
		/// This must be invoked at the moment the spell "goes off" (SpellGo) and before its effects are
		/// applied, so that any concealment aura (Stealth) is gone before damage lands and the victim
		/// enters combat - otherwise the victim would briefly still be unable to see the attacker.
		/// Spells flagged NotBreakCastInterruptAuras are exempt, and the aura granted by the very spell
		/// being cast is never removed (an instant self-buff carrying the Cast flag would remove itself).
		/// @param spell The spell that is going off.
		void RemoveCastInterruptAuras(const proto::SpellEntry& spell);

		/// Removes an aura from the unit by spell ID if it was cast by the specified caster.
		/// Only removes positive (non-negative) auras.
		/// @param spellId The ID of the spell.
		/// @param casterId The GUID of the caster (usually the unit itself for self-cancellation).
		/// @returns true if an aura was removed, false otherwise.
		bool RemoveAuraBySpellId(uint32 spellId, uint64 casterId = 0);

		/// Checks if the unit has an aura from a specific caster.
		/// @param spellId The ID of the spell.
		/// @param casterId The GUID of the caster.
		/// @returns true if the unit has the aura, false otherwise.
		bool HasAuraSpellFromCaster(uint32 spellId, uint64 casterId);

		/// Checks if the unit has any aura of the given spell, regardless of caster.
		/// @param spellId The ID of the spell.
		/// @returns true if the unit has an aura of that spell, false otherwise.
		bool HasAuraSpell(uint32 spellId) const;

		/// Builds an aura packet for network transmission.
		/// @param writer The writer to write the packet to.
		void BuildAuraPacket(io::Writer &writer) const;

		/// Remembers that the aura packet differs from the one last sent, so that the next object
		/// update carries the auras to everybody in sight, even if no field they may see has changed.
		/// Does not queue an update by itself.
		void MarkAurasChanged() { m_aurasChanged = true; }

		/// Whether auras changed since the last object update.
		[[nodiscard]] bool HaveAurasChanged() const { return m_aurasChanged; }

		/// Called once an object update has carried the auras to everybody in sight.
		void MarkAurasSent() { m_aurasChanged = false; }

		/// Calls the given callback for every aura container on this unit, including passive and
		/// not yet applied ones. Read-only diagnostics (e.g. bug report snapshots).
		/// @param callback Invoked with a const reference to each aura container.
		template<class Callback>
		void ForEachAura(Callback &&callback) const
		{
			for (const auto &aura : m_auras)
			{
				if (aura)
				{
					callback(static_cast<const AuraContainer &>(*aura));
				}
			}
		}

		/// Calls the given callback for every aura container on this unit, see the const overload. The
		/// callback must not add or remove auras.
		/// @param callback Invoked with a reference to each aura container.
		template<class Callback>
		void ForEachAura(Callback &&callback)
		{
			for (const auto &aura : m_auras)
			{
				if (aura)
				{
					callback(*aura);
				}
			}
		}

		/// Collects all auras that should be persisted across world instances. Only non-passive
		/// auras that were not granted by equipment and have not yet expired are returned.
		/// @returns A snapshot of the persistable auras.
		std::vector<PersistentAuraData> GetPersistentAuras() const;

		/// Collects all active spell cooldowns as remaining-millisecond snapshots. Cooldowns that
		/// have already elapsed are skipped.
		/// @returns A snapshot of the active spell cooldowns.
		std::vector<PersistentCooldownData> GetPersistentCooldowns() const;

		/// Re-applies a set of persisted auras (as produced by GetPersistentAuras). Auras whose
		/// spell can no longer be resolved are skipped, as are auras that require the owner to
		/// remain seated (NotSeated in their interrupt flags) if the owner is not seated right
		/// now - the stand state itself is never persisted, so such an aura would otherwise be
		/// restored with no way to ever lose it.
		///
		/// Restoring is no cast, so charged modifiers ("your next spell ...") neither strengthen a restored
		/// effect nor are used up by it. Of an effect that was strengthened by one before it was saved, periodic
		/// damage keeps the bonus, because it is part of the saved base points. Heals and the critical chance
		/// lose it: they are calculated anew from the caster's modifiers, before the passive spells of an
		/// entering character are active.
		/// @param auras The persisted auras to restore.
		void RestorePersistentAuras(const std::vector<PersistentAuraData>& auras);

		/// @returns True while RestorePersistentAuras is re-applying persisted auras at login.
		/// Movement-affecting aura handlers use this to apply their change immediately (baked into
		/// the spawn packet) instead of going through the client-ack round-trip, which the client
		/// cannot satisfy before it has spawned the unit.
		[[nodiscard]] bool IsRestoringAuras() const { return m_restoringAuras; }

		/// Restores spell cooldowns from remaining-millisecond snapshots.
		/// @param cooldowns The persisted cooldowns to restore.
		void RestorePersistentCooldowns(const std::vector<PersistentCooldownData>& cooldowns);

		/// Notifies that mana has been used.
		void NotifyManaUsed();

		/// @copydoc NotifyManaUsed
		/// @param now The time mana was spent.
		void NotifyManaUsed(GameTime now);

		/// Sets the regeneration flags for the unit.
		/// @param regenerationFlags The regeneration flags to set.
		void SetRegeneration(uint32 regenerationFlags) { m_regeneration = regenerationFlags; }

		/// Gets the regeneration flags for the unit.
		/// @returns The regeneration flags as a uint32.
		uint32 GetRegeneration() const { return m_regeneration; }

		/// Checks if the unit regenerates health.
		/// @returns true if the unit regenerates health, false otherwise.
		bool RegeneratesHealth() const { return (m_regeneration & regeneration_flags::Health) != 0; }

		/// Checks if the unit regenerates power.
		/// @returns true if the unit regenerates power, false otherwise.
		bool RegeneratesPower() const { return (m_regeneration & regeneration_flags::Power) != 0; }

		/// Executed by ResetCooldowns after the unit's own cooldowns were cleared, for cooldowns
		/// a subclass keeps elsewhere (creature AI combat spells).
		virtual void OnCooldownsReset() {}

		/// Executed when an attack was successfully parried.
		virtual void OnParry();

		/// Executed when an attack was successfully dodged.
		virtual void OnDodge();

		/// Executed when an attack was successfully blocked.
		virtual void OnBlock();

		/// Teleports the unit to a new location on the same map.
		/// @param position The new position vector.
		/// @param facing The new facing direction.
		void TeleportOnMap(const Vector3 &position, const Radian &facing);

		/// Teleports the unit to a new location on a different map.
		/// @param mapId The ID of the new map.
		/// @param position The new position vector.
		/// @param facing The new facing direction.
		virtual void Teleport(uint32 mapId, const Vector3 &position, const Radian &facing);

	protected:
		/// Executed right before the unit is teleported (on the same map or to another one).
		virtual void OnTeleporting() {}

	public:

		/// Modifies the character spell modifiers by applying or misapplying a new mod.
		/// @param mod The spell modifier to apply or misapply.
		/// @param apply Whether to apply or misapply the spell mod.
		void ModifySpellMod(const SpellModifier &mod, bool apply);

		void NotifyVisibilityChanged();

		/// Gets the total amount of spell mods for one type and one spell. Within a CastSpellModsScope charged
		/// modifiers count only if that cast noted them.
		/// @param type The spell modifier type.
		/// @param op The spell modifier operation.
		/// @param spellId The ID of the spell.
		/// @returns The total amount of spell mods as an int32.
		int32 GetTotalSpellMods(SpellModType type, SpellModOp op, uint32 spellId) const;

		/// Applies all matching spell mods of this character to a given value.
		/// @param op The spell modifier operation to apply.
		/// @param spellId Id of the spell, to know which modifiers do match.
		/// @param ref_value Reference of the base value, which will be modified by this method.
		/// @returns Delta value or 0 if ref_value didn't change.
		template <class T>
		T ApplySpellMod(SpellModOp op, uint32 spellId, T &ref_value) const
		{
			float totalPct = 1.0f;
			int32 totalFlat = 0;

			totalFlat += GetTotalSpellMods(spell_mod_type::Flat, op, spellId);
			totalPct += static_cast<float>(GetTotalSpellMods(spell_mod_type::Pct, op, spellId)) * 0.01f;

			const float diff = static_cast<float>(ref_value) * (totalPct - 1.0f) + static_cast<float>(totalFlat);
			ref_value = T(static_cast<float>(ref_value) + roundf(diff));

			return T(diff);
		}

		/// Gets the cast time multiplier from ModCastingSpeedPct auras: 1.0 by default, additive
		///	across auras, never below 0. The same spell's slow from several casters counts once.
		[[nodiscard]] float GetCastingSpeedMultiplier() const { return std::max(0.0f, 1.0f + m_castingSpeedPctBonus.GetTotal() * 0.01f); }

		/// Applies the CastTime spell mods and the casting speed multiplier to a base cast time.
		/// @param spellId The spell being cast, to match spell mods.
		/// @param baseCastTime The unmodified cast time in milliseconds.
		/// @returns The cast time in milliseconds, never negative.
		[[nodiscard]] GameTime ModifyCastTime(const uint32 spellId, const GameTime baseCastTime) const
		{
			int32 castTimeMod = static_cast<int32>(baseCastTime);
			ApplySpellMod<int32>(spell_mod_op::CastTime, spellId, castTimeMod);
			const float scaled = static_cast<float>(std::max(0, castTimeMod)) * GetCastingSpeedMultiplier();
			return static_cast<GameTime>(std::max(0.0f, roundf(scaled)));
		}

		/// Gets the bonus healing this unit adds to its heals through their power factor, without the
		///	percentages of GetHealingDoneMultiplier().
		[[nodiscard]] float GetFlatHealingDone() const
		{
			return GetModifierValue(unit_mods::HealingDone, unit_mod_type::BaseValue)
				+ GetModifierValue(unit_mods::HealingDone, unit_mod_type::TotalValue);
		}

		/// Gets the factor on the direct heals and healing ticks this unit casts (ModHealingDonePct),
		///	never below 0. It covers the rolled amount and the bonus healing together.
		[[nodiscard]] float GetHealingDoneMultiplier() const
		{
			return std::max(0.0f, GetModifierValue(unit_mods::HealingDone, unit_mod_type::BasePct)
				* GetModifierValue(unit_mods::HealingDone, unit_mod_type::TotalPct));
		}

		/// Gets the factor on the direct heals and healing ticks of one spell: GetHealingDoneMultiplier()
		///	and the percentages of its Damage spell modifiers.
		///	@param spellId The healing spell.
		[[nodiscard]] float GetSpellHealingMultiplier(const uint32 spellId) const
		{
			const int32 modifiers = GetTotalSpellMods(spell_mod_type::Pct, spell_mod_op::Damage, spellId);
			return GetHealingDoneMultiplier() * std::max(0.0f, 1.0f + static_cast<float>(modifiers) * 0.01f);
		}

		/// Gets the factor on all periodic damage this unit deals (ModPeriodicDamageDonePct): 1.0 by default,
		///	additive across auras, never below 0.
		[[nodiscard]] float GetPeriodicDamageDoneMultiplier() const { return std::max(0.0f, 1.0f + m_periodicDamageDonePctBonus * 0.01f); }

		/// Gets the healing taken multiplier from ModHealingTakenPct auras: 1.0 by default,
		///	additive across auras, never below 0. The same spell's reduction from several casters
		///	counts once.
		[[nodiscard]] float GetHealingTakenMultiplier() const { return std::max(0.0f, 1.0f + m_healingTakenPctBonus.GetTotal() * 0.01f); }

		/// Scales a heal by the healing taken multiplier, rounded exactly as Heal() applies it. Combat
		///	text and heal procs report this amount, so they match what lands (before over-heal).
		///	@param amount The heal before the healing taken percentage.
		///	@returns The heal after the healing taken percentage.
		[[nodiscard]] uint32 ScaleHealingTaken(uint32 amount) const;

		/// Gets the multiplier this unit's ModPetStatsPct auras give one stat of its persistent pet:
		///	1.0 by default, additive across auras, never below 0.
		///	@param kind The pet stat (pet_stat_kind). Unknown kinds return 1.0.
		[[nodiscard]] float GetPetStatMultiplier(const uint8 kind) const
		{
			if (kind >= pet_stat_kind::Count_)
			{
				return 1.0f;
			}

			return std::max(0.0f, 1.0f + m_petStatPctBonus[kind] * 0.01f);
		}

		/// Gets the passive spells PetPassive auras of this unit put on its persistent pet, one
		///	entry per aura (a spell granted by two auras is listed twice).
		[[nodiscard]] const std::vector<uint32>& GetPetPassiveSpells() const { return m_petPassiveSpells; }

		/// How far a "say" chat message carries.
		static constexpr float SayRange = 25.0f;

		/// How far a "yell" chat message carries.
		static constexpr float YellRange = 300.0f;

		/// How far an emote chat message carries.
		static constexpr float EmoteRange = 50.0f;

		/// Gets the name of the unit as a client of the given language shows it.
		/// @param locale The language of the client.
		/// @returns The translated name, or GetName() if the unit has none for that language.
		[[nodiscard]] virtual const String& GetLocalizedName(LocaleIndex locale) const { return GetName(); }

		/// Sends a chat message of type "say" from the unit.
		/// @param message The base (English) message to send.
		/// @param localizedText Optional per-locale overrides for @p message. When provided, each
		///        nearby player receives the message resolved for their own client locale.
		void ChatSay(const String &message, const google::protobuf::RepeatedPtrField<proto::LocalizedString>* localizedText = nullptr);

		/// Sends a chat message of type "yell" from the unit.
		/// @param message The base (English) message to send.
		/// @param localizedText Optional per-locale overrides for @p message (see ChatSay).
		void ChatYell(const String &message, const google::protobuf::RepeatedPtrField<proto::LocalizedString>* localizedText = nullptr);

		/// Sends a chat message of type "emote" from the unit.
		/// @param message The base (English) message to send.
		/// @param localizedText Optional per-locale overrides for @p message (see ChatSay).
		void ChatEmote(const String &message, const google::protobuf::RepeatedPtrField<proto::LocalizedString>* localizedText = nullptr);

		/// Broadcasts the chat line of an animated emote ("Bob waves at you.") to nearby players.
		/// Selects the self/target/no-target template from the emote entry, localizes it per
		/// recipient locale and substitutes %s (source name) and %t (target name). Emotes without
		/// any chat template are silent (animation only).
		/// @param emote The emote entry that was performed.
		/// @param target Optional emote target (may be this unit or nullptr).
		void TextEmote(const proto::EmoteEntry &emote, const GameUnitS *target);

		/// Broadcasts a one-shot animated emote of this unit to all subscribers in sight
		/// (including the performing player itself).
		/// @param emoteId Id of the emote entry to play.
		void NotifyEmote(uint32 emoteId);

		/// Broadcasts a spell visualization played on this unit to all subscribers in sight
		/// (including the unit itself, when it is a player).
		/// @param visualizationId Id of the SpellVisualization entry to play.
		/// @param visualEvent Which event of the visualization to fire (proto SpellVisualEvent;
		///        4 = IMPACT is the usual choice for a one-shot).
		void NotifyPlaySpellVisual(uint32 visualizationId, uint8 visualEvent);

		void NotifyRootChanged();

		void NotifyStunChanged();

		void NotifySleepChanged();

		void NotifyFearChanged();

		void NotifyDisorientChanged();

		/// Determines if a unit is rooted and should be able to move.
		bool IsRooted() const
		{
			return (m_movementInfo.movementFlags & movement_flags::Rooted) != 0;
		}

		bool IsStunned() const { return (m_state & unit_state::Stunned) != 0; }
		bool IsSleeping() const { return (m_state & unit_state::Sleeping) != 0; }
		bool IsFeared() const { return (m_state & unit_state::Feared) != 0; }
		bool IsDisoriented() const { return (m_state & unit_state::Disoriented) != 0; }

		/// Returns true while the CCMovementController is actively driving
		/// forced wander movement (feared or disoriented non-player unit).
		bool IsUnderForcedMovement() const;

		/// Called when a proc event occurs to check if any auras should proc
		void TriggerProcEvent(SpellProcFlags eventFlags, GameUnitS *target = nullptr, uint32 damage = 0, uint32 procEx = 0, uint8 school = 0, bool isProc = false, uint64 familyFlags = 0);

		/// Whether the unit casts or channels a spell right now.
		[[nodiscard]] bool IsCasting() const;

		/// Returns the serial of the spell cast whose effects this unit is executing right now, or 0
		/// outside spell effect execution. Procs flagged ProcOncePerCast use it to roll once per cast.
		uint64 GetCurrentCastSerial() const { return m_currentCastSerial; }

		/// RAII scope that marks the unit as executing the effects of one spell cast: it assigns a
		/// fresh non-zero serial for its lifetime and restores the previous value on destruction.
		class CastSerialScope final
		{
		public:
			/// @param unit The unit executing the cast's effects.
			explicit CastSerialScope(GameUnitS &unit)
				: m_unit(unit)
				, m_previousSerial(unit.m_currentCastSerial)
			{
				unit.m_currentCastSerial = ++unit.m_castSerialCounter;
			}

			CastSerialScope(const CastSerialScope &) = delete;
			CastSerialScope &operator=(const CastSerialScope &) = delete;

			~CastSerialScope()
			{
				m_unit.m_currentCastSerial = m_previousSerial;
			}

		private:
			GameUnitS &m_unit;
			uint64 m_previousSerial;
		};

		/// Gets the charged spell modifiers of the cast being calculated or executed right now, or null
		/// outside of a CastSpellModsScope.
		const std::shared_ptr<const CastSpellMods> &GetCastSpellMods() const { return m_castSpellMods; }

		/// RAII scope in which the unit's spell modifiers are those of one cast: all modifiers without
		/// charges and the charged ones the cast noted. Restores the previous state on destruction.
		class CastSpellModsScope final
		{
		public:
			/// @param unit The casting unit. Has to outlive the scope.
			/// @param mods The modifiers the cast noted.
			explicit CastSpellModsScope(GameUnitS &unit, std::shared_ptr<const CastSpellMods> mods)
				: m_unit(unit)
				, m_previousMods(std::move(unit.m_castSpellMods))
			{
				unit.m_castSpellMods = std::move(mods);
			}

			CastSpellModsScope(const CastSpellModsScope &) = delete;
			CastSpellModsScope &operator=(const CastSpellModsScope &) = delete;

			~CastSpellModsScope()
			{
				m_unit.m_castSpellMods = std::move(m_previousMods);
			}

		private:
			GameUnitS &m_unit;
			std::shared_ptr<const CastSpellMods> m_previousMods;
		};

		/// Checks if the character has a specific proficiency.
		/// @param proficiencyId The ID of the proficiency to check (from proficiencies.proto).
		/// @return true if the character has the proficiency, false otherwise.
		bool HasProficiency(uint32 proficiencyId) const noexcept override
		{
			// Proficiency ID 0 means no proficiency required
			if (proficiencyId == 0)
			{
				return true;
			}

			return m_proficiencies.contains(proficiencyId);
		}

		/// Adds a proficiency by ID.
		/// @param proficiencyId The ID of the proficiency to add.
		void AddProficiency(uint32 proficiencyId)
		{
			if (proficiencyId == 0 || m_proficiencies.contains(proficiencyId))
			{
				return;
			}

			m_proficiencies.insert(proficiencyId);

			if (m_netUnitWatcher)
			{
				m_netUnitWatcher->OnProficiencyChanged(proficiencyId, true);
			}
			else
			{
				WLOG("No unit watcher notified proficiency add");
			}

			OnProficiencyAdded(proficiencyId);
		}

		/// Removes a proficiency by ID.
		/// @param proficiencyId The ID of the proficiency to remove.
		void RemoveProficiency(uint32 proficiencyId)
		{
			if (proficiencyId == 0 || !m_proficiencies.contains(proficiencyId))
			{
				return;
			}

			m_proficiencies.erase(proficiencyId);

			if (m_netUnitWatcher)
			{
				m_netUnitWatcher->OnProficiencyChanged(proficiencyId, false);
			}
			else
			{
				WLOG("No unit watcher notified proficiency remove");
			}
		}

		/// Gets all proficiency IDs the character has.
		/// @return Set of proficiency IDs.
		const std::set<uint32>& GetProficiencies() const noexcept
		{
			return m_proficiencies;
		}

		bool CanUseWeapon(WeaponAttack attackType);

	protected:
		/// Called after a proficiency was newly added to the unit.
		/// @param proficiencyId The ID of the added proficiency.
		virtual void OnProficiencyAdded(uint32 proficiencyId)
		{
		}

		/// Sends a local chat message from the unit to all nearby subscribers.
		/// @param type The type of chat message.
		/// @param message The base (English) message to send.
		/// @param localizedText Optional per-locale overrides for @p message. When non-null and
		///        non-empty, or when the packet names its speaker (unit chat), the packet is built per
		///        recipient locale; otherwise a single shared packet is broadcast to everyone.
		virtual void DoLocalChatMessage(ChatType type, const String &message, const google::protobuf::RepeatedPtrField<proto::LocalizedString>* localizedText = nullptr);

	protected:
		/// Sets the current victim of the unit.
		/// @param victim The new victim.
		void SetVictim(const std::shared_ptr<GameUnitS> &victim);

		/// Triggers the next main-hand auto attack swing.
		void TriggerNextAutoAttack();

	private:
		/// Serial of the cast currently executing its effects (0 = none), see CastSerialScope.
		uint64 m_currentCastSerial = 0;
		/// Last serial handed out by a CastSerialScope.
		uint64 m_castSerialCounter = 0;
		/// Charged spell modifiers of the current cast, see CastSpellModsScope.
		std::shared_ptr<const CastSpellMods> m_castSpellMods;

		/// Called when the current victim is killed.
		/// @param killer The unit that killed the victim.
		void VictimKilled(GameUnitS *killer);

		/// Called when the current victim despawns.
		/// @param victim The victim that despawned.
		void VictimDespawned(GameObjectS &);

	protected:
		/// Gets the miss chance for the unit.
		/// @returns The miss chance as a float.
		virtual float GetUnitMissChance() const;

	public:
		/// Checks if the unit has an off-hand weapon it can hit with: a broken weapon counts as not equipped.
		/// @returns true if the unit has a usable (non-broken) off-hand weapon.
		virtual bool HasUsableOffhandWeapon() const;

		/// Gets the maximum skill value for a given level.
		/// @param level The level to check.
		/// @returns The maximum skill value as an int32.
		int32 GetMaxSkillValueForLevel(uint32 level) const;

		/// Rolls the outcome of a melee attack against a victim.
		/// @param victim The victim of the attack.
		/// @param attackType The type of weapon attack.
		/// @returns The outcome of the melee attack.
		MeleeAttackOutcome RollMeleeOutcomeAgainst(GameUnitS &victim, WeaponAttack attackType) const;

public:
	/// Checks if the unit can dual wield weapons.
	/// @returns true if the unit can dual wield, false otherwise.
	bool CanDualWield() const noexcept;		/// Gets the miss chance for a melee attack against a victim.
		/// @param victim The victim of the attack.
		/// @param attackType The type of weapon attack.
		/// @param skillDiff The skill difference between the attacker and the victim.
		/// @param spellId The ID of the spell used in the attack.
		/// @returns The miss chance as a float.
		float MeleeMissChance(const GameUnitS &victim, weapon_attack::Type attackType, int32 skillDiff, uint32 spellId) const;

		/// Gets the critical hit chance for a melee attack against a victim.
		/// @param victim The victim of the attack.
		/// @param attackType The type of weapon attack.
		/// @returns The critical hit chance as a float.
		float CriticalHitChance(const GameUnitS &victim, weapon_attack::Type attackType) const;

		/// Gets the victim-independent part of the melee critical hit chance: the base chance plus
		///	the attribute contribution. This is what the character sheet shows; CriticalHitChance()
		///	adds the per-attack terms (level difference, talents, the victim's vulnerability) on top.
		/// @returns The critical hit chance in percent, not clamped.
		[[nodiscard]] float GetBaseMeleeCritChance() const;

		/// Gets the victim-independent part of the critical hit chance of a spell or heal: the
		///	configured default spell crit chance plus the attribute contribution. Per-spell talent
		///	modifiers are applied at cast time.
		/// @returns The critical hit chance in percent, not clamped.
		[[nodiscard]] float GetBaseSpellCritChance() const;

		/// Gets the amount of mana this unit regenerates every five seconds while regenerating,
		///	including aura percentage modifiers.
		/// @returns The mana regenerated per five seconds.
		[[nodiscard]] float GetManaRegenPerFiveSeconds() const;

		/// Gets the share of normal mana regeneration that keeps flowing while casting (within
		///	five seconds after mana was spent): combat_settings.casting_mana_regen_percent plus
		///	ModCastingManaRegenPercent auras, clamped to 0..100.
		/// @returns The share in percent.
		[[nodiscard]] float GetCastingManaRegenPercent() const;

		/// Gets the amount of mana this unit regenerates every five seconds while casting,
		///	including aura percentage modifiers.
		/// @returns The mana regenerated per five seconds while casting.
		[[nodiscard]] float GetCastingManaRegenPerFiveSeconds() const;

		/// Writes the derived combat values the client shows on the character sheet into the
		///	replicated object fields. Called from RefreshStats(), which runs on every stat, level,
		///	equipment and aura change.
		void UpdateCombatStatFields();

		/// Returns the dodge chance in percent, ranging from 0 to 100.0f. If the unit can't dodge at all, this will always return 0.
		float DodgeChance() const;

		/// Gets the melee critical hit chance in percent granted by attributes (class data).
		[[nodiscard]] virtual float GetMeleeCritChanceFromAttributes() const { return 0.0f; }

		/// Gets the spell and heal critical hit chance in percent granted by attributes (class data).
		[[nodiscard]] virtual float GetSpellCritChanceFromAttributes() const { return 0.0f; }

		/// Gets the percentage points attributes add to the damage multiplier of critical hits and heals.
		[[nodiscard]] virtual float GetCritDamageBonusFromAttributes() const { return 0.0f; }

		/// Gets the percentage points attributes take off any attacker's chance to critically hit
		///	this unit.
		[[nodiscard]] virtual float GetCritTakenReductionFromAttributes() const { return 0.0f; }

		/// Gets the percentage points attributes and ModCritDamageBonus auras add to the damage
		///	multiplier of critical hits and heals.
		[[nodiscard]] float GetCritDamageBonus() const { return GetCritDamageBonusFromAttributes() + m_critDamageBonus; }

		/// Gets the damage multiplier of critical auto-attacks: the combat setting plus GetCritDamageBonus(),
		///	never below 1.
		[[nodiscard]] float GetAutoAttackCritMultiplier() const;

		/// Gets the additional rage generation in percent from ModRageGenerationPct auras and, for
		///	players, from attributes (class data).
		[[nodiscard]] virtual float GetRageGenerationBonusPct() const { return m_rageGenerationPctBonus; }

		/// Gets the factor on rage gained from auto-attacks and damage taken, never below 0.
		[[nodiscard]] float GetRageGenerationMultiplier() const { return std::max(0.0f, 1.0f + GetRageGenerationBonusPct() / 100.0f); }

		/// Gets the additional energy regeneration in percent granted by attributes (class data).
		[[nodiscard]] virtual float GetEnergyRegenBonusPct() const { return 0.0f; }

	protected:
		/// Applies the health modifiers (ModMaxHealthPct) to a maximum health made of all flat parts.
		/// @param baseMaxHealth The maximum health without modifiers.
		/// @returns The modified maximum health, at least 1.
		[[nodiscard]] uint32 ApplyMaxHealthModifiers(uint32 baseMaxHealth) const;

		/// Lowers the current health to the maximum if it is above.
		void CapHealth();

		/// Gets the dodge chance in percent granted by attributes (class data).
		[[nodiscard]] virtual float GetDodgeChanceFromAttributes() const { return 0.0f; }

	public:

		/// Returns the parry chance in percent, ranging from 0 to 100.0f. If the unit can't parry at all, this will always return 0.
		float ParryChance() const;

		/// Returns the block chance in percent, ranging from 0 to 100.0f. If the unit can't block at all, this will always return 0.
		float BlockChance() const;

		/// Returns the flat amount of damage this unit blocks when it blocks an attack, before any
		/// critical-block multiplier. Base implementation only accounts for equipped item block value;
		/// GamePlayerS adds per-class attribute scaling on top.
		virtual float GetBlockValue() const;

		/// Returns the chance in percent to critically block an attack (block for an increased amount).
		/// Returns 0 if the unit can't critically block.
		virtual float CriticalBlockChance() const;

		/// Rolls whether this unit blocks an incoming physical attack from the given attacker.
		/// Only physical (Normal school) attacks coming from the front can be blocked.
		/// @param attacker The attacking unit (used for facing checks).
		/// @param school The damage school of the incoming attack. Only Normal can be blocked.
		/// @param incomingDamage The damage about to be applied; the blocked amount is capped to it.
		/// @returns A BlockResult describing whether and how much was blocked.
		BlockResult RollMeleeBlock(const GameUnitS& attacker, SpellSchool school, uint32 incomingDamage) const;

		/// Returns true if attacks from the given attacker can be blocked/parried based on facing
		/// (i.e. the attacker is not within the configurable rear cone behind this unit).
		bool CanBlockAttackFrom(const GameObjectS& attacker) const;

		/// Returns true if the unit can block attacks.
		bool CanBlock() const { return (m_combatCapabilities & combat_capabilities::CanBlock) != 0; }

		/// Re-evaluates if the unit can block attacks based on spell effects.
		///	@param gainedEffect Set this to true if you are sure the unit should can block attacks. This is just a performance shortcut,
		///	so we don't iterate through spell effects if we don't need to. If this is set to false, spell effects will be checked.
		void NotifyCanBlock(bool gainedEffect);

		/// Returns true if the unit can parry melee attacks.
		bool CanParry() const { return (m_combatCapabilities & combat_capabilities::CanParry) != 0; }

		/// Re-evaluates if the unit can parry attacks based on spell effects.
		///	@param gainedEffect Set this to true if you are sure the unit should can parry attacks. This is just a performance shortcut,
		///	so we don't iterate through spell effects if we don't need to. If this is set to false, spell effects will be checked.
		void NotifyCanParry(bool gainedEffect);

		/// Returns true if the unit can dodge melee attacks.
		bool CanDodge() const { return (m_combatCapabilities & combat_capabilities::CanDodge) != 0; }

		/// Re-evaluates if the unit can dodge attacks based on spell effects.
		///	@param gainedEffect Set this to true if you are sure the unit should can dodge attacks. This is just a performance shortcut,
		///	so we don't iterate through spell effects if we don't need to. If this is set to false, spell effects will be checked.
		void NotifyCanDodge(bool gainedEffect);

		/// Adds or removes a flat percentage bonus to this unit's dodge chance, typically driven by the ModDodgeChance aura.
		///	@param amount The dodge chance bonus in percent (e.g. 5.0f for +5%).
		///	@param apply true to add the bonus, false to remove it again.
		void ModifyDodgeChanceBonus(float amount, bool apply) { m_dodgeChanceBonus += apply ? amount : -amount; }

		/// Adds or removes a flat bonus to this unit's crit chance with auto-attacks and melee techniques,
		///	driven by the ModMeleeCritChance aura.
		///	@param amount The crit chance bonus in percentage points (e.g. 5.0f for +5%).
		///	@param apply true to add the bonus, false to remove it again.
		void ModifyMeleeCritChanceBonus(float amount, bool apply) { m_meleeCritChanceBonus += apply ? amount : -amount; }

		/// Gets the accumulated melee crit chance bonus from ModMeleeCritChance auras, in percentage points.
		[[nodiscard]] float GetMeleeCritChanceBonus() const { return m_meleeCritChanceBonus; }

		/// Adds or removes percentage points on the damage multiplier of this unit's critical hits and
		///	heals, driven by the ModCritDamageBonus aura.
		///	@param amount The bonus in percentage points (e.g. 10.0f turns x2.0 into x2.1).
		///	@param apply true to add the bonus, false to remove it again.
		void ModifyCritDamageBonus(float amount, bool apply) { m_critDamageBonus += apply ? amount : -amount; }

		/// Adds or removes percentage points of rage generation, driven by the ModRageGenerationPct aura.
		///	@param amount The bonus in percentage points (e.g. 5.0f for +5%).
		///	@param apply true to add the bonus, false to remove it again.
		void ModifyRageGenerationPctBonus(float amount, bool apply) { m_rageGenerationPctBonus += apply ? amount : -amount; }

		/// Adds or removes a percentage bonus to this unit's health regeneration per tick,
		///	driven by the ModHealthRegenPercent aura.
		///	@param amount The bonus in percent (e.g. 50.0f for +50%).
		///	@param apply true to add the bonus, false to remove it again.
		void ModifyHealthRegenPercentBonus(float amount, bool apply) { SettleRegeneration(); m_healthRegenPctBonus += apply ? amount : -amount; }

		/// Adds or removes a percentage bonus to this unit's regeneration of one power type,
		///	driven by the ModPowerRegenPercent aura.
		///	@param powerType The power type the bonus applies to.
		///	@param amount The bonus in percent (e.g. 50.0f for +50%).
		///	@param apply true to add the bonus, false to remove it again.
		void ModifyPowerRegenPercentBonus(const PowerType powerType, const float amount, const bool apply)
		{
			if (static_cast<uint8>(powerType) >= static_cast<uint8>(power_type::Count_))
			{
				return;
			}

			SettleRegeneration();
			m_powerRegenPctBonus[static_cast<uint8>(powerType)] += apply ? amount : -amount;
		}

		/// Adds or removes a flat percentage-point bonus to every attacker's chance to
		///	critically hit this unit, driven by the ModCritChanceTaken aura.
		///	@param amount The bonus in percentage points (e.g. 100.0f to guarantee crits).
		///	@param apply true to add the bonus, false to remove it again.
		void ModifyCritChanceTakenBonus(float amount, bool apply) { m_critChanceTakenBonus += apply ? amount : -amount; }

		/// Adds or removes percentage points to the share of normal mana regeneration that keeps
		///	flowing while casting, driven by the ModCastingManaRegenPercent aura.
		///	@param amount The bonus in percentage points (e.g. 10.0f for +10% of normal regeneration).
		///	@param apply true to add the bonus, false to remove it again.
		void ModifyCastingManaRegenPercentBonus(float amount, bool apply) { SettleRegeneration(); m_castingManaRegenPctBonus += apply ? amount : -amount; }

		/// Adds or removes percentage points to the cast time multiplier, driven by the
		///	ModCastingSpeedPct aura. Slows of the same spell do not stack (see AuraPctBonus).
		///	@param spellId The spell of the aura.
		///	@param amount The bonus in percentage points (30.0f = casts take 30% longer).
		///	@param apply true to add the bonus, false to remove it again.
		void ModifyCastingSpeedPctBonus(uint32 spellId, float amount, bool apply) { m_castingSpeedPctBonus.Modify(spellId, amount, apply); }

		/// Adds or removes percentage points to the periodic damage this unit deals, driven by the
		///	ModPeriodicDamageDonePct aura.
		///	@param amount The bonus in percentage points (10.0f = +10%).
		///	@param apply true to add the bonus, false to remove it again.
		void ModifyPeriodicDamageDonePctBonus(float amount, bool apply) { m_periodicDamageDonePctBonus += apply ? amount : -amount; }

		/// Adds or removes percentage points to the healing taken multiplier, driven by the
		///	ModHealingTakenPct aura. Reductions of the same spell do not stack (see AuraPctBonus).
		///	@param spellId The spell of the aura.
		///	@param amount The bonus in percentage points (-20.0f = heals received are 20% weaker).
		///	@param apply true to add the bonus, false to remove it again.
		void ModifyHealingTakenPctBonus(uint32 spellId, float amount, bool apply) { m_healingTakenPctBonus.Modify(spellId, amount, apply); }

		/// Adds or removes percentage points to one stat multiplier of this unit's persistent pet,
		///	driven by the ModPetStatsPct aura. Does not touch a summoned pet; see
		///	RefreshPersistentPetOwnerStats.
		///	@param kind The pet stat (pet_stat_kind). Unknown kinds are ignored.
		///	@param amount The bonus in percentage points (30.0f = +30%).
		///	@param apply true to add the bonus, false to remove it again.
		void ModifyPetStatPctBonus(const uint8 kind, const float amount, const bool apply)
		{
			if (kind < pet_stat_kind::Count_)
			{
				m_petStatPctBonus[kind] += apply ? amount : -amount;
			}
		}

		/// Registers or unregisters a passive spell a PetPassive aura puts on the persistent pet.
		///	Does not touch a summoned pet.
		///	@param spellId The passive spell.
		///	@param apply true to add one registration, false to remove one.
		void ModifyPetPassiveSpell(uint32 spellId, bool apply);

		/// Gets the bonus in percentage points to any attacker's chance to critically hit this
		///	unit: the accumulated aura bonus less the reduction from attributes. May be negative, so
		///	the final crit chance has to be clamped.
		[[nodiscard]] float GetCritChanceTakenBonus() const { return m_critChanceTakenBonus - GetCritTakenReductionFromAttributes(); }

		/// Gets the health regenerated per tick after aura percentage modifiers.
		///	@remark This exists as a public helper rather than as inline arithmetic in
		///	RegenerateHealth so it can be tested: the regeneration members are protected and
		///	GamePlayerS is final.
		[[nodiscard]] float GetEffectiveHealthRegenPerTick() const
		{
			return m_healthRegenPerTick * (1.0f + m_healthRegenPctBonus / 100.0f);
		}

		/// Gets the raw mana regenerated per tick before aura percentage modifiers (those are
		///	applied per-tick in RegeneratePower() via GetEffectivePowerRegenPerTick() instead of
		///	being baked into this accumulator).
		///	@remark This exists as a public helper rather than as inline arithmetic so it can be
		///	tested: the regeneration members are protected and GamePlayerS is final.
		[[nodiscard]] float GetManaRegenPerTick() const
		{
			return m_manaRegenPerTick;
		}

		/// Gets the raw mana regenerated per tick while casting (within five seconds after mana
		///	was spent), before the ModPowerRegenPercent aura modifier: the casting share of the
		///	normal per-tick regeneration.
		///	@remark Public for the same testability reason as GetManaRegenPerTick().
		[[nodiscard]] float GetCastingManaRegenPerTick() const
		{
			return m_manaRegenPerTick * GetCastingManaRegenPercent() / 100.0f;
		}


		/// Returns true if the unit can critically block attacks (unlocked via a CriticalBlock spell effect).
		bool CanCriticalBlock() const { return (m_combatCapabilities & combat_capabilities::CanCriticalBlock) != 0; }

		/// Re-evaluates if the unit can critically block based on spell effects.
		///	@param gainedEffect Set this to true if you are sure the unit gained the capability (performance shortcut).
		///	If false, spell effects are checked to determine whether the capability should remain.
		void NotifyCanCriticalBlock(bool gainedEffect);

		/// Re-evaluates if the unit can dual wield weapons based on spell effects.
		///	@param gainedEffect Set this to true if you are sure the unit gained the capability (performance shortcut).
		///	If false, spell effects are checked to determine whether the capability should remain.
		void NotifyCanDualWield(bool gainedEffect);

		/// Returns true if the unit has an active aura effect of the given type. Don't use this too often as it's iterating through all active auras,
		///	which is not a constant complexity operation.
		bool HasAuraEffect(AuraType type) const;

		/// Returns true if the unit has a spell with a spell effect of the given type whose weapon requirement is met. Don't use this too often as it's
		///	iterating through all spells the unit knows, which is not a constant complexity operation.
		bool HasSpellEffect(SpellEffect type) const;

		/// Re-evaluates the abilities (block, dodge, parry, critical block, dual wield) a spell grants through its effects,
		///	after the spell was unlearned or the weapons it requires changed.
		/// @param spell The spell whose effects are checked.
		void RefreshAbilityEffects(const proto::SpellEntry& spell);

		/// Checks if the unit is currently attacking a specific victim.
		/// @param victim The victim to check.
		/// @returns true if the unit is attacking the victim, false otherwise.
		bool IsAttacking(const std::shared_ptr<GameUnitS> &victim) const { return m_victim.lock() == victim; }

		/// Checks if the unit is currently attacking any victim.
		/// @returns true if the unit is attacking, false otherwise.
		bool IsAttacking() const { return GetVictim() != nullptr; }

		/// Gets the current victim of the unit.
		/// @returns A pointer to the current victim.
		GameUnitS *GetVictim() const { return m_victim.lock().get(); }

		/// Starts attacking a specific victim.
		/// @param victim The victim to attack.
		void StartAttack(const std::shared_ptr<GameUnitS> &victim);

		/// Stops attacking the current victim.
		void StopAttack();

		/// Timestamp at which the next main-hand auto-attack swing is scheduled.
		/// @returns The scheduled swing time; meaningless unless IsAttackSwingArmed().
		[[nodiscard]] GameTime GetNextAttackSwingTime() const { return m_attackSwingCountdown.GetEnd(); }

		/// Whether a main-hand auto-attack swing is currently scheduled.
		/// @returns True while the swing countdown is running.
		[[nodiscard]] bool IsAttackSwingArmed() const { return m_attackSwingCountdown.IsRunning(); }

		/// Gets the auto-attack spell for the given weapon hand.
		/// Returns nullptr if no auto-attack spell is configured (legacy behavior).
		/// Override in subclasses to provide class-specific auto-attack spells.
		/// @param attackType Which weapon hand the swing originates from.
		virtual const proto::SpellEntry* GetAutoAttackSpell(WeaponAttack attackType) const { return nullptr; }

		/// Returns the weapon hand whose auto-attack swing is currently being resolved.
		/// Spell effects (e.g. weapon damage) use this to source the correct weapon's values.
		WeaponAttack GetCurrentAutoAttackType() const noexcept { return m_currentAutoAttackType; }

		/// Gets the raw (pre-multiplier) weapon damage range used by auto-attacks for the given hand.
		/// Base implementation returns the main-hand MinDamage/MaxDamage object fields for every hand.
		/// @param attackType Which weapon hand to source damage from.
		/// @param outMin Receives the minimum weapon damage.
		/// @param outMax Receives the maximum weapon damage.
		virtual void GetAutoAttackDamageRange(WeaponAttack attackType, float& outMin, float& outMax) const;

		/// Gets the swing time (in milliseconds) for the given weapon hand: the hand's base swing
		///	time divided by the attack speed multiplier (ModAttackSpeed auras).
		/// @param attackType Which weapon hand to source the swing time from.
		uint32 GetAutoAttackTime(WeaponAttack attackType) const;

		/// Gets the swing time (in milliseconds) of the given weapon hand before attack speed
		///	auras. Base implementation returns the main-hand base swing time for every hand.
		/// @param attackType Which weapon hand to source the swing time from.
		virtual uint32 GetBaseAutoAttackTime(WeaponAttack attackType) const;

		/// Sets the unmodified main-hand swing time and refreshes the BaseAttackTime field, which
		///	carries the effective (attack speed modified) main-hand swing time to the client.
		/// @param attackTime The swing time in milliseconds.
		void SetBaseAttackTime(uint32 attackTime);

		/// Gets the attack speed multiplier from ModAttackSpeed auras: 1.0 by default, additive
		///	across auras (+30 and -15 make 1.15), never below 0.1. Swing times are divided by it.
		[[nodiscard]] float GetAttackSpeedMultiplier() const { return std::max(0.1f, 1.0f + m_attackSpeedPctBonus * 0.01f); }

		/// Adds or removes percentage points to the attack speed multiplier, driven by the
		///	ModAttackSpeed aura. The swing already scheduled keeps its time; the next one uses the
		///	new interval.
		///	@param amount The bonus in percentage points (30.0f = swings 30% faster).
		///	@param apply true to add the bonus, false to remove it again.
		void ModifyAttackSpeedPctBonus(float amount, bool apply);

		/// Gets the combat settings containing configurable combat formula parameters.
		/// Uses the project's combat settings if available, otherwise returns defaults.
		const proto::CombatSettings& GetCombatSettings() const;

		/// Sets the target of the unit.
		/// @param targetGuid The GUID of the target.
		void SetTarget(uint64 targetGuid);

		/// Checks if the unit is in combat.
		/// @returns true if the unit is in combat, false otherwise.
		/// Whether the player behind this unit watches a cutscene. Such a unit takes no damage and
		/// creatures neither attack nor keep attacking it.
		bool IsInCutscene() const noexcept { return (Get<uint32>(object_fields::Flags) & unit_flags::InCutscene) != 0; }

		bool IsInCombat() const noexcept { return (Get<uint32>(object_fields::Flags) & unit_flags::InCombat) != 0; } /// Sets the combat state of the unit.
		/// @param inCombat true to set the unit in combat, false to set it out of combat.
		void SetInCombat(bool inCombat, bool pvp);

		/// Gets the melee reach of the unit.
		/// @returns The melee reach as a float.
		float GetMeleeReach() const;

		/// Gets the reach this unit swings its auto-attacks with. Differs from GetMeleeReach, which is
		/// also the reach as a target, for players wielding reach weapons (spears).
		/// @returns The attacker-side melee reach as a float.
		virtual float GetMeleeAttackReach() const;

		/// Checks whether static geometry or a closed door blocks the line of sight to another unit.
		/// @param other The unit to check against.
		/// @returns true if nothing blocks the view, or if there is no world or collision data to ask.
		bool IsInLineOfSightOf(const GameUnitS& other);

		/// Adds an attacking unit to the list of attackers.
		/// @param attacker The unit that is attacking.
		void AddAttackingUnit(const GameUnitS &attacker);

		/// Removes an attacking unit from the list of attackers.
		/// @param attacker The unit to remove.
		void RemoveAttackingUnit(const GameUnitS &attacker);

		/// Removes all attacking units from the list of attackers.
		void RemoveAllAttackingUnits();

		/// Checks whether one of this unit's pets is in combat (and so this unit is, too).
		/// @returns true if a pet of this unit is in combat.
		[[nodiscard]] bool IsAnyPetInCombat() const;

		/// Leaves combat unless something still keeps the unit in it: attacking units, a running
		/// pvp combat timer or a pet in combat. Called when a pet of this unit leaves combat.
		void LeaveCombatIfIdle();

		/// Gets the number of units currently attacking this unit.
		/// @returns The number of attacking units.
		size_t GetAttackerCount() const { return m_attackingUnits.size(); }

		/// Executes a callback for each unit currently attacking this unit.
		/// @param callback The callback to execute for each attacker.
		template<typename Func>
		void ForEachAttacker(Func callback) const
		{
			for (const auto* attacker : m_attackingUnits)
			{
				if (attacker)
				{
					callback(*attacker);
				}
			}
		}

		/// Gets the base speed for a specific movement type.
		/// @param type The movement type.
		/// @returns The base speed as a float.
		float GetBaseSpeed(const MovementType type) const;

		/// Sets the base speed for a specific movement type.
		/// @param type The movement type.
		/// @param speed The new base speed.
		void SetBaseSpeed(const MovementType type, float speed);

		/// Gets the current speed for a specific movement type.
		/// @param type The movement type.
		/// @returns The current speed as a float.
		float GetSpeed(const MovementType type) const;

		/// @brief Returns the current server-controlled movement mode.
		/// @return Walk or run mode.
		[[nodiscard]] UnitMovementMode GetMovementMode() const;

		/// @brief Sets the current server-controlled movement mode.
		/// @param movementMode Walk or run mode.
		void SetMovementMode(UnitMovementMode movementMode);

		/// @brief Gets the kinds of movement this unit is capable of. Water deep enough to swim
		///	in blocks the movement of a unit which is not able to swim.
		/// @return Combination of movement_ability flags.
		[[nodiscard]] virtual MovementAbilityFlags GetMovementAbilities() const { return movement_ability::Default; }

		/// Called by spell auras to notify that a speed aura has been applied or misapplied.
		/// If this unit is player controlled, a client notification is sent and the speed is
		/// only changed after the client has acknowledged this change. Otherwise, the speed
		/// is immediately applied using ApplySpeedChange.
		void NotifySpeedChanged(MovementType type, bool initial = false);

		/// Immediately applies a speed change for this unit. Never call this method directly
		/// unless you know what you're doing.
		/// @param type The movement type.
		/// @param speed The new speed value.
		/// @param initial Whether this is the initial speed change.
		void ApplySpeedChange(MovementType type, float speed, bool initial = false);

		/// Calculates the damage reduced by armor.
		/// @param attackerLevel The level of the attacker.
		/// @param damage The initial damage amount.
		/// @returns The reduced damage amount.
		uint32 CalculateArmorReducedDamage(uint32 attackerLevel, uint32 damage) const;

		/// Checks if another unit is an enemy.
		/// @param other The other unit to check.
		/// @returns true if the other unit is an enemy, false otherwise.
		bool UnitIsEnemy(const GameUnitS &other) const;

		/// Checks if another unit is friendly.
		/// @param other The other unit to check.
		/// @returns true if the other unit is friendly, false otherwise.
		bool UnitIsFriendly(const GameUnitS &other) const;

		/// Checks if this unit may attack another one when told to: anything that is not itself and
		/// not friendly, neutral units included. Not an enemy check: creatures pick fights on their own
		/// only with enemies (UnitIsEnemy), but a player's attack, and a pet acting for its owner,
		/// may hit a neutral rat as well.
		/// @param other The other unit to check.
		/// @returns true if the other unit may be attacked.
		bool UnitCanAttack(const GameUnitS &other) const;

		/// Maximum number of owner links followed when resolving the top owner of a unit.
		static constexpr uint32 MaxOwnerChainDepth = 4;

		/// Gets the guid of the unit which owns this unit (a pet's owner), or 0 if it has none.
		[[nodiscard]] uint64 GetOwnerGuid() const;

		/// Sets the guid of the unit which owns this unit.
		/// @param ownerGuid Guid of the owner, or 0 to clear it.
		void SetOwnerGuid(uint64 ownerGuid);

		/// Follows the owner chain (at most MaxOwnerChainDepth links) to the unit at its top.
		/// @returns The top owner, or this unit if it has no owner or the owner cannot be resolved.
		[[nodiscard]] const GameUnitS& GetTopOwner() const;

		/// Checks whether this unit and another one share the same top owner. Units without an
		/// owner are their own top owner, so a unit also shares it with its own pets.
		/// @param other The other unit to check.
		[[nodiscard]] bool SharesTopOwnerWith(const GameUnitS& other) const;

		/// Gets the pets of this unit, creating the (empty) pet manager on first use.
		/// @returns The pet manager of this unit.
		PetManager& GetPets();

		/// Gets the pets of this unit without creating the pet manager.
		/// @returns The pet manager, or nullptr if this unit never had pets.
		[[nodiscard]] PetManager* FindPets() const { return m_pets.get(); }

		/// Gets the faction template of the unit.
		/// @returns A pointer to the faction template entry.
		const proto::FactionTemplateEntry *GetFactionTemplate() const;

		/// Gets the level of the unit.
		/// @returns The level as uint32.
		uint32 GetLevel() const noexcept override { return Get<uint32>(object_fields::Level); }

		/// Gets the max level of the unit.
		/// @returns The max level as uint32.
		uint32 GetMaxLevel() const { return Get<uint32>(object_fields::MaxLevel); }

		/// Gets the amount of xp required to reach the next level (not the remaining xp, but the total amount).
		/// @returns The next level xp as uint32.
		uint32 GetNextLevelXp() const { return Get<uint32>(object_fields::NextLevelXp); }

		/// Sets the binding location of the unit.
		/// @param mapId The ID of the map.
		/// @param position The position vector.
		/// @param facing The facing direction.
		void SetBinding(uint32 mapId, const Vector3 &position, const Radian &facing);

		/// Gets the map ID of the binding location.
		/// @returns The map ID as a uint32.
		uint32 GetBindMap() const { return m_bindMap; }

		/// Gets the position of the binding location.
		/// @returns The position vector.
		const Vector3 &GetBindPosition() const { return m_bindPosition; }

		/// Gets the facing direction of the binding location.
		/// @returns The facing direction.
		const Radian &GetBindFacing() const { return m_bindFacing; }

	protected:
		/// Called whenever this unit actually lost health to damage, after the new health value was
		/// applied. Lets subclasses keep track of who wore this unit down.
		/// @param instigator The unit that dealt the damage, or nullptr for environmental damage.
		/// @param damage The amount of health that was actually lost.
		virtual void OnDamageTaken(GameUnitS *instigator, uint32 damage) {}

		/// Called when the unit is killed.
		/// @param killer The unit that killed this unit.
		virtual void OnKilled(GameUnitS *killer);

		/// Called on every real change of the combat state, before the combat flag flips: by
		/// SetInCombat (also before the EnterCombat interrupt auras are removed) and by OnKilled,
		/// which clears the flag directly. Every place that changes the InCombat flag must call it.
		/// @param inCombat The new combat state.
		virtual void OnCombatStateChanging(bool inCombat) {}

		/// Called when a spell is learned by the unit.
		/// @param spell The spell entry that was learned.
		virtual void OnSpellLearned(const proto::SpellEntry &spell) {}

		/// Called when a spell is unlearned by the unit.
		/// @param spell The spell entry that was unlearned.
		virtual void OnSpellUnlearned(const proto::SpellEntry &spell) {}

		/// Called when a spell cast ends. Invoked for every cast, from the single lifetime-scoped
		/// subscription to SpellCast::ended taken in the constructor.
		/// @param succeeded Whether the spell cast succeeded.
		virtual void OnSpellCastEnded(bool succeeded);

		/// Pauses auto-attack for the duration of a cast that occupies the attacker. The stopped
		/// swing countdown is also how OnSpellCastEnded recognises such a cast afterwards, which is
		/// why only casts with a cast time go through here.
		void StopSwingForCast();

		/// Called by the regeneration sync timer: settles regeneration, which replicates the values.
		virtual void OnRegeneration();

		/// Arms the regeneration sync timer if regeneration is active and some resource is moving,
		///	or if regenerated values were settled silently and not sent yet.
		void ScheduleRegenSync() const;

		/// Settles regeneration up to now.
		/// @param replicate Queue an object update for changed values (the sync) or not (every other settle).
		void SettleRegeneration(GameTime now, bool replicate);


		/// Replicates the current regeneration rates (HealthRegen, PowerRegen, ManaRegen fields).
		void UpdateRegenRateFields();

		/// Checks whether only the casting share of mana regeneration flows at the given time.
		[[nodiscard]] bool IsInFiveSecondRule(GameTime now) const;

	public:
		/// Adds power to the unit.
		/// @param powerType The type of power to add.
		/// @param amount The amount of power to add.
		virtual void AddPower(PowerType powerType, int32 amount);

		/// Grants the rage of a melee auto-attack hit to this unit if it uses rage. The amount comes
		///	from CalculateAutoAttackRage with the hand's unhasted swing time and the combat setting
		///	rage_per_weapon_second; fractions of a point carry over to the next hit.
		/// @param attackType The hand that swung.
		/// @param damageBeforeArmor The swing's damage after the combat table and block, before armor.
		/// @param averageDamage The damage an average normal hit with that hand deals before armor.
		void GainAutoAttackRage(WeaponAttack attackType, float damageBeforeArmor, float averageDamage);

		/// Sets a field value. Hides GameObjectS::Set so that any change of a health or power field
		///	re-arms the regeneration sync timer, which stops while nothing regenerates.
		template<class T>
		void Set(ObjectFieldMap::FieldIndexType index, T value, bool notify = true)
		{
			GameObjectS::Set<T>(index, value, notify);
			if (index >= object_fields::MaxHealth && index <= object_fields::MaxEnergy)
			{
				ScheduleRegenSync();
			}
		}

		/// Brings health and power up to date with everything regenerated since the last settle.
		///	Regeneration is continuous; this has to run before anything reads health or power to
		///	decide something (spell costs, damage) and before anything changes a regeneration rate.
		///	Settling is silent: it updates the values without queueing an object update for nearby
		///	clients. They receive the regenerated values with the next update that is sent anyway,
		///	at the latest with the regeneration sync (regen_sync_interval_ms).
		void SettleRegeneration();

		/// @copydoc SettleRegeneration
		/// @param now The time to settle up to. Times before the last settle are ignored.
		void SettleRegeneration(GameTime now);

		/// Stops health from regenerating until the given time, e.g. while the unit burns. Power is not
		///	affected, and a later call never shortens a pause that already runs longer.
		/// @param until The time at which health starts to regenerate again.
		void PauseHealthRegeneration(GameTime until);

		/// Checks whether settled health or power values are still waiting to be sent.
		[[nodiscard]] bool HasUnsentRegeneration() const;

		/// Gets the time up to which health and power include their regeneration.
		[[nodiscard]] GameTime GetRegenSettledAt() const { return m_regenSettledAt; }

		/// Checks whether any health or power value would change by regenerating right now.
		[[nodiscard]] bool IsRegenerationMoving() const;

		/// Gets the health regenerated per second right now (after auras and combat state).
		[[nodiscard]] float GetHealthRegenPerSecond() const;

		/// Gets the power regenerated per second right now (after auras and combat state).
		/// @param powerType The power type.
		/// @param casting For mana: the rate within the five second rule window instead of the normal one.
		[[nodiscard]] float GetPowerRegenPerSecond(PowerType powerType, bool casting = false) const;

	protected:
		/// Called with the outcome of every auto attack swing this unit resolves.
		///
		/// The client is told about *transitions* only and repeats the resulting message on its
		/// own until it hears a different outcome -- an out-of-range swing retries several times
		/// a second, and every retry must not become a packet. That makes reporting the return to
		/// a landing swing (attack_swing_event::Success) part of the contract: without it the
		/// client keeps showing the stale error, and playing its voice line, straight through the
		/// attacks that follow.
		///
		/// attack_swing_event::Unknown is the internal "no swing state" value used to forget the
		/// last outcome; it is never handed to the watcher.
		/// @param attackSwingEvent The attack swing event.
		void OnAttackSwingEvent(AttackSwingEvent attackSwingEvent);

	public:
		/// Gets the maximum base points for a specific aura type.
		/// @param type The aura type.
		/// @returns The maximum base points as an int32.
		int32 GetMaximumBasePoints(AuraType type) const;

		/// Gets the minimum base points for a specific aura type.
		/// @param type The aura type.
		/// @returns The minimum base points as an int32.
		int32 GetMinimumBasePoints(AuraType type) const;

		/// Gets the total multiplier for a specific aura type.
		/// @param type The aura type.
		/// @returns The total multiplier as a float.
		float GetTotalMultiplier(AuraType type) const;

		/// Gets the incoming damage multiplier from active target-side auras for a specific attacker and damage class.
		/// @param attacker The attacking unit causing the damage.
		/// @param dmgClass The damage class of the incoming attack.
		/// @returns A multiplicative factor where 1.10 means +10% damage taken.
		float GetIncomingDamageTakenMultiplier(const GameUnitS* attacker, SpellDmgClass dmgClass) const;

		/// Gets the outgoing melee damage multiplier from ModDamageDonePctAbovePower auras, evaluated against
		/// this unit's current power. Every melee damage path (auto-attacks and weapon techniques) applies it.
		/// @returns A multiplicative factor where 1.10 means +10% damage done.
		float GetPowerThresholdDamageMultiplier() const;

		/// Called when the main-hand attack swing timer expires.
		void OnAttackSwing();

		/// Called when the off-hand attack swing timer expires (dual wield only).
		void OnOffhandAttackSwing();

		void OnPvpCombatTimer();

		/// Starts server-driven wander movement (fear / disorient) for non-player units.
		void StartCCMovement();

		/// Stops server-driven wander movement and resets the controller.
		void StopCCMovement();

		/// Sets the stand state of the unit.
		///
		/// Standing up removes auras flagged NotSeated, and a player whose stand state actually
		/// changed raises OnPlayerStandStateChanged.
		/// @param standState The new stand state.
		void SetStandState(unit_stand_state::Type standState);

		/// Gets the stand state of the unit.
		/// @returns The stand state as a unit_stand_state::Type enum.
		unit_stand_state::Type GetStandState() const { return static_cast<unit_stand_state::Type>(Get<uint32>(object_fields::StandState)); }

		/// Checks if the unit is sitting.
		/// @returns true if the unit is sitting, false otherwise.
		bool IsSitting() const { return GetStandState() == unit_stand_state::Sit; }

		// Visibility system
		[[nodiscard]] UnitVisibility GetVisibility() const { return m_visibility; }

		void SetVisibility(UnitVisibility x);

		/// Re-evaluates the per-observer visibility of this unit for every subscriber in
		/// sight and reports the result to each subscriber. The subscriber tracks what its
		/// client actually knows (spawned / hidden) and decides whether to spawn, despawn,
		/// hide or show the unit. Called on visibility state changes and periodically for
		/// stealthed units (whose visibility depends on observer position and facing).
		virtual void UpdateVisibilityAndView();

	protected:
		/// Prepares the field map for the unit.
		virtual void PrepareFieldMap() override
		{
			m_fields.Initialize(object_fields::UnitFieldCount);
		}

		/// @copydoc GameObjectS::GetFieldAudiences
		[[nodiscard]] const uint8* GetFieldAudiences() const override { return UnitAndPlayerFieldAudiences.data(); }

		bool m_aurasChanged = false;

	private:
		/// Faction based hostility check, ignoring ownership.
		static bool FactionIsEnemy(const GameUnitS& unit, const GameUnitS& other);

		/// Faction based friendliness check, ignoring ownership.
		static bool FactionIsFriendly(const GameUnitS& unit, const GameUnitS& other);

		/// Called when the despawn timer expires.
		void OnDespawnTimer();

		/// Triggers the next off-hand auto attack swing (dual wield only).
		void TriggerNextOffhandAttack();

		/// Shared auto-attack swing resolution for a given weapon hand. Performs range/facing
		/// checks, rolls the combat outcome (or casts the configured auto-attack spell) and
		/// reschedules the corresponding swing timer.
		/// @param attackType Which weapon hand performs the swing.
		void ExecuteAutoAttackSwing(WeaponAttack attackType);

		/// Returns true if this unit should currently perform off-hand auto-attack swings
		/// (dual wield unlocked and a usable off-hand weapon equipped).
		bool ShouldDualWield() const;

		/// Starts, stops or (re)seeds the off-hand swing timer based on the current dual-wield
		/// state. When starting, the first off-hand swing is phase-offset by half the off-hand
		/// swing time so main- and off-hand never fire on the exact same tick.
		void RefreshOffhandSwingTimer();

	public:
		/// Gets the timer queue for the unit.
		/// @returns A reference to the timer queue.
		TimerQueue &GetTimers() const { return m_timers; }

		/// Gets the unit mover for the unit.
		/// @returns A reference to the unit mover.
		UnitMover &GetMover() const { return *m_mover; }

		/// Starts a charge movement towards the given target location. For player controlled
		/// units, the client is notified first and the actual movement only starts once the
		/// client has acknowledged the charge (so it stops sending movement packets in time).
		/// For AI controlled units the movement starts immediately.
		/// @param target The charge destination.
		/// @param speed The charge movement speed in units per second.
		/// @param acceptanceRadius Radius around the destination in which movement is considered complete.
		void StartCharge(const Vector3 &target, float speed, float acceptanceRadius);

		/// Returns whether this unit is currently in motion. AI-controlled creatures/pets
		/// report movement through their mover (path-following), while player characters
		/// report movement through raw movement flags instead (they never populate their
		/// own mover for ordinary movement) - so both are checked to cover either case.
		/// @returns True if the unit is moving right now.
		bool IsMoving() const { return GetMover().IsMoving() || GetMovementInfo().IsMoving(); }

		/// Generates the next client ack ID for the unit.
		/// @returns The next client ack ID as a uint32.
		inline uint32 GenerateAckId() { return m_ackGenerator.GenerateId(); }

	protected:
		typedef LinearSet<const GameUnitS *> AttackingUnitSet;

		TimerQueue &m_timers;
		Countdown m_despawnCountdown;
		std::unique_ptr<UnitMover> m_mover;
		std::unique_ptr<CCMovementController> m_ccMovementController;
		/// Pets of this unit, created on first use.
		std::unique_ptr<PetManager> m_pets;
		Countdown m_attackSwingCountdown;
		Countdown m_offhandSwingCountdown;
		GameTime m_lastMainHand = 0, m_lastOffHand = 0;
		/// Weapon hand whose auto-attack swing is currently being resolved (used by spell effects).
		WeaponAttack m_currentAutoAttackType = weapon_attack::BaseAttack;
		/// True while ExecuteAutoAttackSwing is casting a configured auto-attack spell. Such a
		/// spell is instant, so OnSpellCastEnded runs nested inside the swing; that swing already
		/// stamped its own hand and arms the next swing itself, so the nested call must not do
		/// either. Without this the countdown is armed twice for a single swing.
		bool m_resolvingAutoAttackSwing = false;
		/// Outcome of the last resolved auto attack swing, so only changes are reported. Reset
		/// whenever the victim changes -- the remembered outcome describes a swing against the
		/// previous one.
		AttackSwingEvent m_lastAttackSwingEvent = attack_swing_event::Unknown;
		mutable Countdown m_regenCountdown;
		GameTime m_lastManaUse = 0;

		/// Time until which health does not regenerate (see PauseHealthRegeneration).
		GameTime m_healthRegenPausedUntil = 0;

		/// Whether regeneration runs (StartRegeneration / StopRegeneration): always for living
		///	players, only in combat for creatures.
		mutable bool m_regenActive = false;

		/// Time up to which health and power include their regeneration (see SettleRegeneration).
		GameTime m_regenSettledAt = 0;

		/// Fraction of a point regenerated but not yet applied: [0] health, [1 + power type] power.
		std::array<float, 1 + power_type::Count_> m_regenRemainder{};

		/// Fraction of a rage point gained from auto attacks but not yet applied.
		float m_autoAttackRageRemainder = 0.0f;

		std::weak_ptr<GameUnitS> m_victim;

		std::unordered_set<const proto::SpellEntry *> m_spells;
		std::unique_ptr<SpellCast> m_spellCast;
		/// Subscription to m_spellCast's `ended` signal. Taken once in the constructor and held for
		/// the unit's lifetime: `ended` is raised for every cast, so one subscription is all that is
		/// needed and any second delivery route is a duplicate. Declared after m_spellCast so it
		/// disconnects before the signal it points at is destroyed.
		scoped_connection m_castEndedConnection;

		std::map<uint32, GameTime> m_spellCooldowns;
		std::map<uint32, GameTime> m_spellCategoryCooldowns;
		std::map<uint32, GameTime> m_spellSchoolLockouts;
		GameTime m_globalCooldownEnd = 0;

		AttackingUnitSet m_attackingUnits;

		NetUnitWatcherS *m_netUnitWatcher = nullptr;
		mutable Vector3 m_lastPosition;

		stable_list<std::shared_ptr<AuraContainer>> m_auras;

		// Snapshot of persistable auras captured in OnDespawn just before m_auras is cleared, so a
		// save triggered by the despawn (logout/teleport) can still serialize them.
		std::vector<PersistentAuraData> m_despawnAuraSnapshot;
		// True while RestorePersistentAuras is re-applying persisted auras at login. Restore runs
		// before the spawn packet is built, so movement changes must be applied immediately instead
		// of going through the client-ack round-trip — the client can't ack packets for a unit it
		// hasn't spawned yet and would be kicked by the ack-timeout anti-cheat check.
		bool m_restoringAuras = false;
		// Developer/test cheat: when true, Damage() absorbs everything without touching
		// health, threat or procs. Only ever set by the dev-command handler.
		bool m_godmode = false;

		bool m_gmInvisible = false;
		// Maps base spell id → the previous target that had a SingleTargetPerCaster aura from our caster.
		// Key: casterGuid*100000 + baseSpellId would be complex; instead keyed by (casterGuid ^ spellBaseId).
		// Actually keyed by spellId → weak_ptr<GameUnitS> of previous target for SingleTargetPerCaster eviction.
		std::unordered_map<uint32, std::weak_ptr<GameUnitS>> m_singleTargetAuras;
		/// Other units this unit put weapon-bound auras on, so they can be removed when its weapon changes.
		std::vector<std::weak_ptr<GameUnitS>> m_weaponBoundAuraTargets;

		typedef std::array<float, unit_mod_type::End> UnitModTypeArray;
		typedef std::array<UnitModTypeArray, unit_mods::End> UnitModArray;
		UnitModArray m_unitMods;

		std::array<float, movement_type::Count> m_speedBonus;
		IdGenerator<uint32> m_ackGenerator;
		std::list<PendingMovementChange> m_pendingMoveChanges;

		float m_manaRegenPerTick = 0.0f;
		float m_healthRegenPerTick = 0.0f;

		mutable const proto::FactionTemplateEntry *m_cachedFactionTemplate = nullptr;
		scoped_connection_container m_victimSignals;

		uint32 m_bindMap;
		Vector3 m_bindPosition;
		Radian m_bindFacing;

		bool m_canDualWield = false;
		SpellModsByOp m_spellModsByOp;

		uint8 m_combatCapabilities = combat_capabilities::None;

		/// Accumulated flat dodge chance bonus in percent from auras (ModDodgeChance).
		float m_dodgeChanceBonus = 0.0f;

		/// Accumulated flat melee crit chance bonus in percentage points from auras (ModMeleeCritChance).
		float m_meleeCritChanceBonus = 0.0f;

		/// Accumulated percentage points on the crit damage multiplier from auras (ModCritDamageBonus).
		float m_critDamageBonus = 0.0f;

		/// Accumulated rage generation bonus in percent from auras (ModRageGenerationPct).
		float m_rageGenerationPctBonus = 0.0f;

		/// Accumulated periodic damage bonus in percent from auras (ModPeriodicDamageDonePct).
		float m_periodicDamageDonePctBonus = 0.0f;

		/// Accumulated health regeneration bonus in percent from auras (ModHealthRegenPercent).
		float m_healthRegenPctBonus = 0.0f;

		/// Accumulated regeneration bonus in percent per power type (ModPowerRegenPercent).
		std::array<float, power_type::Count_> m_powerRegenPctBonus{};

		/// Accumulated bonus in percentage points to any attacker's chance to crit this unit.
		float m_critChanceTakenBonus = 0.0f;

		/// Accumulated percentage points added to the casting mana regeneration share
		///	(ModCastingManaRegenPercent).
		float m_castingManaRegenPctBonus = 0.0f;

		/// Percentage points added to the cast time multiplier (ModCastingSpeedPct); positive is harmful.
		AuraPctBonus m_castingSpeedPctBonus{ 1.0f };

		/// Accumulated percentage points added to the attack speed multiplier (ModAttackSpeed).
		float m_attackSpeedPctBonus = 0.0f;

		/// Unmodified main-hand swing time in milliseconds. The BaseAttackTime field carries the
		///	attack speed modified value.
		uint32 m_baseAttackTime = 2000;

		/// Percentage points added to the healing taken multiplier (ModHealingTakenPct); negative is harmful.
		AuraPctBonus m_healingTakenPctBonus{ -1.0f };

		/// Accumulated percentage points per pet stat (pet_stat_kind) from ModPetStatsPct auras.
		std::array<float, pet_stat_kind::Count_> m_petStatPctBonus{};

		/// Passive spells PetPassive auras put on the persistent pet, one entry per aura.
		std::vector<uint32> m_petPassiveSpells;


		std::map<uint8, float> m_baseSpeeds;

		uint32 m_regeneration = regeneration_flags::None;

		UnitVisibility m_visibility = UnitVisibility::On;

		Countdown m_pvpCombatCountdown;
		uint32 m_state = 0;

		uint8 m_stunCount{0};
		uint8 m_sleepCount{0};
		uint8 m_fearCount{0};
		uint8 m_disorientCount{0};

		/// Reference counter per damage school. As long as a counter is greater than zero,
		/// the unit is immune to damage of that school. Indexed by spell_school::Type.
		uint8 m_schoolImmunity[spell_school::End]{};

	public:
		/// Adds a stack of damage immunity for the given damage school.
		/// @param school The damage school (see spell_school::Type) to grant immunity to.
		void AddSchoolImmunity(uint32 school)
		{
			if (school < spell_school::End && m_schoolImmunity[school] < 255) { ++m_schoolImmunity[school]; }
		}

		/// Removes a stack of damage immunity for the given damage school.
		/// @param school The damage school (see spell_school::Type) to remove immunity from.
		void RemoveSchoolImmunity(uint32 school)
		{
			if (school < spell_school::End && m_schoolImmunity[school] > 0) { --m_schoolImmunity[school]; }
		}

		/// Determines whether the unit is currently immune to damage of the given school.
		/// @param school The damage school (see spell_school::Type) to test.
		/// @returns true if the unit is immune to damage of that school.
		bool IsImmuneToSchool(uint32 school) const
		{
			return school < spell_school::End && m_schoolImmunity[school] > 0;
		}

		void IncrementStunCount()
		{
			if (m_stunCount < 255) { ++m_stunCount; }
		}
		void DecrementStunCount()
		{
			if (m_stunCount > 0) { --m_stunCount; }
		}
		void IncrementSleepCount()
		{
			if (m_sleepCount < 255) { ++m_sleepCount; }
		}
		void DecrementSleepCount()
		{
			if (m_sleepCount > 0) { --m_sleepCount; }
		}
		void IncrementFearCount()
		{
			if (m_fearCount < 255) { ++m_fearCount; }
		}
		void DecrementFearCount()
		{
			if (m_fearCount > 0) { --m_fearCount; }
		}
		void IncrementDisorientCount()
		{
			if (m_disorientCount < 255) { ++m_disorientCount; }
		}
		void DecrementDisorientCount()
		{
			if (m_disorientCount > 0) { --m_disorientCount; }
		}

	protected:  ///< Set of proficiency IDs the character has
		std::set<uint32> m_proficiencies;

	private:
		/// Serializes a GameUnitS object to a Writer for binary serialization.
		/// Used to convert the object state into a binary format for storage or network transmission.
		/// @param w The Writer to write to.
		/// @param object The GameUnitS object to serialize.
		/// @returns Reference to the Writer for chaining.
		friend io::Writer &operator<<(io::Writer &w, GameUnitS const &object);

		/// Deserializes a GameUnitS object from a Reader during binary deserialization.
		/// Used to reconstruct the object state from a binary format after storage or network transmission.
		/// @param r The Reader to read from.
		/// @param object The GameUnitS object to deserialize into.
		/// @returns Reference to the Reader for chaining.
		friend io::Reader &operator>>(io::Reader &r, GameUnitS &object);

		/// Extra melee range tolerance applied when both the attacker and victim are moving
		/// (equal-speed chase). Prevents the attacker from perpetually trailing just outside
		/// auto-attack range when neither unit is gaining ground on the other.
		static constexpr float MELEE_CHASE_RANGE_BONUS = 1.5f;
	};

	io::Writer &operator<<(io::Writer &w, GameUnitS const &object);
	io::Reader &operator>>(io::Reader &r, GameUnitS &object);
}
