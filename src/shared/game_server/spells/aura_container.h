// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <optional>
#include <vector>

#include "spell_cast.h"
#include "base/countdown.h"
#include "base/typedefs.h"
#include "binary_io/writer.h"
#include "game/aura.h"
#include "game/damage_school.h"
#include "aura_effect.h"

namespace mmo
{
	class Vector3;

	namespace proto
	{
		class SpellEntry;
		class SpellEffect;
	}

	class CastSpellMods;
	class GameUnitS;

	/// Defines how multiple instances of a spell's aura interact when applied to the same target.
	enum class SpellStackingRule : uint32_t
	{
		Default              = 0,  ///< Fallback: same-caster/same-spell overwrites, different-caster stacks unless OnlyOneStackTotal.
		UniquePerTarget      = 1,  ///< Only one instance may exist on the target regardless of caster; a weaker cast of the same spell does not replace a stronger one.
		UniquePerCaster      = 2,  ///< One instance per caster; a new cast from the same caster replaces the old one.
		StackablePerCaster   = 3,  ///< Multiple instances from the same caster are allowed (fully stacking).
		SingleTargetPerCaster = 4, ///< Caster may only have this aura on one target at a time; old target is evicted.
		CategoryExclusive    = 5,  ///< Only one aura in the same stacking_category_id may be active (handled in S03).
	};

	/// Result returned by ShouldOverwriteAura to indicate what the caller should do with the existing aura.
	enum class AuraApplicationResult
	{
		Replace, ///< Remove the existing aura and apply the new one.
		Extend,  ///< Refresh/extend the existing aura (reserved for S04).
		Reject,  ///< Keep the existing aura and discard the incoming one.
	};

	/// Holds and manages instances of auras for one unit.
	class AuraContainer final : public NonCopyable, public std::enable_shared_from_this<AuraContainer>
	{
	public:

		/// Initializes a new AuraContainer for a specific owner unit.
		explicit AuraContainer(GameUnitS &owner, uint64 casterId, const proto::SpellEntry& spell, GameTime duration, uint64 itemGuid);

		~AuraContainer() override;

	public:
		/// Adds a new aura effect to the container (an Aura can have multiple different effects like a movement speed slow and a damage over time effect - these would be two aura effects).
		///	Effects are grouped by the spell which applied the aura (a spell can have multiple ApplyAura effects). ApplyAura effects with the same target are grouped together in one such aura container.
		void AddAuraEffect(const proto::SpellEffect& effect, int32 basePoints);

		/// Marks the aura as applied or misapplied. If set to true, this will also make the aura effective!
		void SetApplied(bool apply, bool notify = true);

		/// Returns true if the aura can ever expire and is currently expired.
		bool IsExpired() const;

		/// Writes aura update data to a given writer (usually an outgoing network packet for clients).
		void WriteAuraUpdate(io::Writer& writer) const;

		bool HasEffect(AuraType type) const;

		void NotifyOwnerMoved();

		// Called when a proc event occurs to check if this aura should proc
		bool HandleProc(uint32 procFlags, uint32 procEx, GameUnitS* target, uint32 damage, uint8 school = 0, bool triggerByAura = false, uint64 familyFlags = 0);

	private:
		void HandleAreaAuraTick();

		void RemoveSelf();

		/// Raises OnSpellAuraRemoved on the owner on the next tick, unless the spell's aura is back by then.
		void RaiseRemovedTrigger() const;

		bool ShouldRemoveAreaAuraDueToCasterConditions(const std::shared_ptr<GameUnitS>& caster, uint64 ownerGroupId, const Vector3& position, float range) const;

		void OnOwnerDamaged(GameUnitS* instigator, uint32 school, DamageType type);

		// Executes the proc effects if available
		void ExecuteProcEffects(GameUnitS* target);
		
		// Checks if the spell procFlags match the triggered event
		bool CheckProcFlags(uint32 eventFlags) const;
		
		// Checks if the proc family flags match (if applicable)
		bool CheckProcFamilyFlags(uint64 familyFlags) const;

	public:
		/// Gets the owning unit of this aura (the target of the aura).
		GameUnitS& GetOwner() const
		{
			return m_owner;
		}

		/// Determines whether the aura container is currently applied (which means it is active). Only active auras can have an effect and be visible on the client.
		bool IsApplied() const
		{
			return m_applied;
		}

		/// Gets the guid of the caster who caused this aura.
		uint64 GetCasterId() const
		{
			return m_casterId;
		}

		/// Gets the spell id of the spell which caused this aura.
		uint32 GetSpellId() const;

		/// Gets the total aura duration (not the remaining time!) in milliseconds.
		GameTime GetDuration() const
		{
			return m_duration;
		}

		/// Determines whether the aura can ever expire.
		bool DoesExpire() const
		{
			return m_duration > 0;
		}

		/// Determines whether the aura is visible on client side.
		bool IsVisible() const
		{
			return
				IsApplied() && 
				!IsExpired() &&
				(m_spell.attributes(0) & spell_attributes::HiddenClientSide) == 0 &&
				(m_spell.attributes(1) & spell_attributes_b::HiddenAura) == 0;
		}
		bool IsAreaAura() const { return m_areaAura; }

		/// Determines if this aura container should react to proc events
		bool CanProc() const { return m_procChance > 0; }

		/// Gets the proc flags of the aura container's spell
		uint32 GetProcFlags() const { return m_spell.procflags(); }

		/// Gets the extended proc flags of the aura container's spell
		uint32 GetProcFlagsEx() const { return m_spell.procexflags(); }

		/// Gets the proc chance of the aura container's spell
		uint32 GetProcChance() const { return m_procChance; }

		/// Gets the proc cooldown of the aura container's spell
		uint32 GetProcCooldown() const { return m_spell.proccooldown(); }

		/// Gets the proc family of the aura container's spell (0 means no family restrictions)
		uint64 GetProcFamily() const { return m_spell.procfamily(); }

		/// Gets the school that can trigger this proc (or 0 for any school)
		uint32 GetProcSchool() const { return m_spell.procschool(); }

		/// Gets the stacking category id cached from the spell entry at construction time.
		uint32 GetStackingCategoryId() const { return m_stackingCategoryId; }

		/// Gets the current stack count of the aura (always >= 1).
		uint32 GetStackCount() const { return m_stackCount; }

		/// Overrides the current stack count (used when restoring a persisted aura). Clamped to >= 1.
		/// An applied ScaleWithStacks aura re-applies its effects with the new magnitude.
		void SetStackCount(uint32 stackCount);

		/// Whether the aura's spell carries spell_attributes_b::ScaleWithStacks, so its effects apply
		/// base points multiplied by the stack count.
		bool ScalesWithStacks() const;

		/// Makes the first application expire after the given remaining time instead of the full
		/// base duration (used when restoring a persisted aura). The base duration is untouched,
		/// so a later re-cast still refreshes the aura to its full duration.
		void SetInitialRemainingTime(GameTime remaining) { m_initialRemainingTime = remaining; }

		/// Gets the remaining duration of the aura in milliseconds. Returns 0 for auras that do
		/// not expire as well as for auras whose duration has already elapsed.
		GameTime GetRemainingTime() const;

		/// Refreshes the aura's duration and stack count when re-applied (extend_duration=true).
		/// Uses min(remaining + base_duration, effective_max_duration) for the new expiration.
		/// Updates m_stackCount per the spell's stack_reset_policy.
		void RefreshAura(const proto::SpellEntry& incomingSpell);

		/// Makes the periodic damage and healing of this aura as strong as that of a new cast of the same
		/// spell which refreshes it. Ticks and duration are not touched.
		/// @param incoming The aura of the new cast, which is not going to be applied.
		void TakeOverPeriodicStrength(const AuraContainer& incoming);

		/// Whether the aura carries spell modifiers with charges ("your next N casts ..."). Casts use these
		/// charges (UseSpellModCharge), proc events do not.
		bool HasChargedSpellMods() const;

		/// How often the aura was gained: 1 plus the number of refreshes.
		uint32 GetGrantCount() const { return m_grantCount; }

		/// Uses one charge of the aura's spell modifiers for a cast and removes the aura with its last one.
		/// If the aura was gained again during the cast, only what the cast noted is taken: the new
		/// application stays, with the stacks gained since then.
		/// @param notedGrantCount The grant count when the cast started.
		void UseSpellModCharge(uint32 notedGrantCount);

		/// Remembers the charged spell modifiers of the cast that applied this aura, for the spells its
		/// ticks trigger.
		void SetCastSpellMods(std::shared_ptr<const CastSpellMods> mods) { m_castSpellMods = std::move(mods); }

		/// Gets the charged spell modifiers of the cast that applied this aura. Null if there was no cast.
		const std::shared_ptr<const CastSpellMods>& GetCastSpellMods() const { return m_castSpellMods; }

		/// Gets the maximum number of base points for a specific aura type.
		int32 GetMaximumBasePoints(AuraType type) const;

		/// Gets the minimum number of base points for a specified aura type.
		int32 GetMinimumBasePoints(AuraType type) const;

		/// Gets the total multiplier value for a specific aura type.
		float GetTotalMultiplier(AuraType type) const;

		/// Determines how the existing aura (other) should be handled when this aura is applied.
		AuraApplicationResult ShouldOverwriteAura(const AuraContainer& other) const;

		/// Whether another caster's aura of the same spell is stronger and has to stay in place of this one.
		/// Only for spells that are unique per target (SpellStackingRule::UniquePerTarget).
		/// @param other The aura which is already on the target.
		/// @return true if an effect of the other aura is stronger than the same effect of this aura, and none is weaker.
		bool YieldsToStrongerAura(const AuraContainer& other) const;

		const proto::SpellEntry& GetSpell() const { return m_spell; }

		uint32 GetBaseSpellId() const { return GetSpell().baseid(); }

		uint32 GetSpellRank() const { return GetSpell().rank(); }

		bool HasSameBaseSpellId(const proto::SpellEntry& spell) const;

		GameUnitS* GetCaster() const;

		const std::vector<std::shared_ptr<AuraEffect>>& GetAuraEffects() const { return m_auras; }

		bool IsHostileTargetAura() const;

		uint64 GetItemGuid() const { return m_itemGuid; }

		/// Gets the guid of the unit the spell which caused this aura was cast at, or 0 if it had none.
		uint64 GetSpellTargetGuid() const { return m_spellTargetGuid; }

		/// Remembers the unit the spell which caused this aura was cast at.
		void SetSpellTargetGuid(const uint64 guid) { m_spellTargetGuid = guid; }

	private:
		/// Sets the stack count. When it changes on an applied ScaleWithStacks aura, the effects that
		/// cache their magnitude are un-applied at the old count and re-applied at the new one.
		void ChangeStackCount(uint32 stackCount);

	private:

		GameUnitS &m_owner;

		uint64 m_casterId;

		const proto::SpellEntry& m_spell;

		std::vector<std::shared_ptr<AuraEffect>> m_auras;

		bool m_applied = false;

		GameTime m_duration = 0;

		GameTime m_expiration = 0;

		// One-shot override for the first application's remaining time (persisted aura restore).
		GameTime m_initialRemainingTime = 0;

		Countdown m_expirationCountdown;

		mutable std::weak_ptr<GameUnitS> m_caster;

		uint64 m_itemGuid = 0;

		uint64 m_spellTargetGuid = 0;

		scoped_connection m_expiredConnection;

		bool m_areaAura = false;
		Countdown m_areaAuraTick;

		scoped_connection m_areaAuraTickConnection;

		scoped_connection_container m_ownerEventConnections;

		// Proc-related variables
		uint32 m_procCharges = 0;                   // Current remaining proc charges
		uint32 m_baseProcCharges = 0;               // Initial proc charges from the spell
		uint64 m_lastProcCastSerial = 0;            // Cast serial of the last proc attempt (ProcOncePerCast)
		uint32 m_lastProcTime = 0;                 // Last time the aura proc'ed (for cooldown)
		bool m_procRegistered = false;              // Whether this aura has been registered for proc events
		uint32 m_procChance = 0;

		uint32 m_stackingCategoryId { 0 };          // Cached from m_spell.stacking_category_id() at construction
		uint32 m_grantCount { 1 };                  // Applications so far, see GetGrantCount
		std::shared_ptr<const CastSpellMods> m_castSpellMods; // Of the cast that applied this aura
		uint32 m_stackCount { 1 };                  // Current stack count; incremented or reset by RefreshAura
	};

	/// Computes how long a party member's copy of an area aura lasts.
	///
	/// Copies must expire together with the caster's aura. Otherwise leaving and re-entering
	/// range would hand out a fresh full duration.
	///
	/// @param duration The aura spell's full duration in milliseconds; 0 means permanent.
	/// @param remaining The caster aura's remaining time in milliseconds.
	/// @return std::nullopt if the aura must not be propagated (a timed aura with no time left),
	///	0 for a permanent copy, otherwise the copy's initial remaining time.
	std::optional<GameTime> GetAreaAuraPropagationTime(GameTime duration, GameTime remaining);

	/// Decides whether a party member receives a copy of an area aura on this tick.
	/// @param onlyOneStackTotal The aura spell carries spell_attributes::OnlyOneStackTotal.
	/// @param targetHasSpell The target already has an aura of this spell from any caster.
	/// @param targetHasSpellFromCaster The target already has an aura of this spell from this caster.
	/// @return true if a copy should be applied.
	bool ShouldPropagateAreaAura(bool onlyOneStackTotal, bool targetHasSpell, bool targetHasSpellFromCaster);
}
