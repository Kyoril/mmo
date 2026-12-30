// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <functional>
#include <memory>
#include <optional>

#include "base/countdown.h"
#include "base/typedefs.h"
#include "game/aura.h"
#include "spell_crit_profile.h"

namespace mmo
{
	class TimerQueue;
	class SpellTargetMap;

	namespace proto
	{
		class SpellEntry;
		class SpellEffect;
	}

	class GameUnitS;
	class AuraContainer;
	struct SpellModifier;

	class AuraEffect final : public std::enable_shared_from_this<AuraEffect>
	{
	public:
		explicit AuraEffect(AuraContainer& container, const proto::SpellEffect& effect, TimerQueue& timers, ::int32 basePoints);

	public:
		AuraType GetType() const;

		/// Gets the magnitude the effect applies: its base points, multiplied by the container's
		/// stack count when the spell carries spell_attributes_b::ScaleWithStacks.
		/// @return The effective base points.
		int32 GetBasePoints() const;

		/// Gets the base points of a single stack, as the effect was created with. Use this when
		/// copying the effect into a new container (area aura propagation, persistence), which
		/// applies its own stack count.
		/// @return The per-stack base points.
		int32 GetUnscaledBasePoints() const
		{
			return m_basePoints;
		}

		/// Whether the effect's handler caches its magnitude on the owner when applied (unit mods,
		/// spell mods, attack speed and similar), so a stack change on a ScaleWithStacks aura has
		/// to un-apply and re-apply it. Periodic and state effects (stun, root, stealth) are not
		/// re-applied: periodic ticks read the magnitude when they fire.
		/// @return true if the effect is re-applied on a stack change.
		bool CachesMagnitude() const;

		/// Whether the effect is a spell modifier (AddFlatModifier, AddPctModifier).
		bool IsSpellModifier() const;

		/// Gets the spell modifier the effect applies at its current magnitude. Only for spell modifiers.
		SpellModifier GetSpellModifier() const;

		/// Takes over the strength of the same effect of a new cast. Only affects periodic damage and healing.
		/// @param incoming The effect of the new cast.
		void TakeOverPeriodicStrength(const AuraEffect& incoming);

		GameTime GetTickInterval() const
		{
			return m_tickInterval;
		}

		const proto::SpellEffect& GetEffect() const
		{
			return m_effect;
		}

		uint32 GetTickCount()
		{
			return m_tickCount;
		}

		uint32 GetMaxTickCount()
		{
			return m_maxTicks;
		}

		bool IsPeriodic() const
		{
			return m_isPeriodic;
		}

		void HandleProcEffect(GameUnitS* instigator);

		/// Builds the target map for the spell a PeriodicTriggerSpell aura casts on each tick.
		/// @param caster The unit casting the triggered spell.
		/// @param targetMap Receives the target map.
		/// @return false if the effect needs a unit target and none is available.
		bool BuildTriggerSpellTargetMap(const GameUnitS& caster, SpellTargetMap& targetMap) const;

	public:
		void HandleEffect(bool apply);

		/// Re-budgets the periodic ticks after the owning container's duration was refreshed, so
		/// the aura keeps ticking until the new expiration instead of running out of ticks early.
		/// @param expiration The container's new absolute expiration time.
		void OnDurationRefreshed(GameTime expiration);

	private:
		/// Starts periodic ticks.
		void HandlePeriodicBase();

		void HandleModStat(bool apply) const;

		void HandleModStatPct(bool apply) const;

		void HandleModDamageDone(bool apply) const;

		void HandleModSpellDamageDone(bool apply) const;

		void HandleModDamageTaken(bool apply) const;

		void HandleModHealingDone(bool apply) const;

		void HandleModHealingTaken(bool apply) const;

		void HandleModAttackPower(bool apply) const;

		void HandleModAttackSpeed(bool apply) const;

		void HandleModResistance(bool apply) const;

		void HandleModResistancePct(bool apply) const;

		void HandleRunSpeedModifier(bool apply) const;

		void HandleSwimSpeedModifier(bool apply) const;

		void HandleFlySpeedModifier(bool apply) const;

		void HandleAddModifier(bool apply) const;

		void HandleModRoot(bool apply) const;

		void HandleModStun(bool apply) const;

		void HandleModFear(bool apply) const;

		void HandleModSleep(bool apply) const;

		void HandleModDisorient(bool apply) const;

		void HandleModVisibility(bool apply) const;

		void HandleModStealth(bool apply) const;

		void HandleDamageImmunity(bool apply) const;

		void HandleModDodgeChance(bool apply) const;

		void HandleModHealthRegenPercent(bool apply) const;

		void HandleModPowerRegenPercent(bool apply) const;

		void HandleModCritChanceTaken(bool apply) const;

		void HandleModMeleeCritChance(bool apply) const;

		/// Does nothing: ModDamageDonePctAbovePower is evaluated when damage is dealt
		/// (GameUnitS::GetPowerThresholdDamageMultiplier).
		void HandleModDamageDonePctAbovePower(bool apply) const;

		/// Adds the base points as percentage points to the owner's casting mana regeneration share.
		void HandleModCastingManaRegenPercent(bool apply) const;
		void HandleModCastingSpeedPct(bool apply) const;
		void HandleModHealingTakenPct(bool apply) const;
		/// Adds the base points as percentage points to the healing the owner does.
		void HandleModHealingDonePct(bool apply) const;
		/// Adds the base points as percentage points to the owner's crit damage multiplier.
		void HandleModCritDamageBonus(bool apply) const;
		/// Adds the base points as percentage points to the owner's maximum health.
		void HandleModMaxHealthPct(bool apply) const;
		/// Adds the base points as percentage points to the periodic damage the owner deals.
		void HandleModPeriodicDamageDonePct(bool apply) const;
		/// Adds the base points as percentage points to the owner's rage generation.
		void HandleModRageGenerationPct(bool apply) const;
		/// Adds the base points as percentage points to the owner's persistent pet stat in
		/// miscvaluea (pet_stat_kind) and refreshes a summoned pet's stats.
		void HandleModPetStatsPct(bool apply) const;
		/// Puts the passive spell in triggerspell on the owner's persistent pet, or takes it away.
		void HandlePetPassive(bool apply) const;
		/// Ends the claim when the mark goes: a creature that followed the unit which claimed it
		/// stops following and runs back to its spawn point. Applying the mark does nothing here -
		/// the cast validation reads it.
		void HandlePreventAuraApplication(bool apply) const;
		/// Adds the basepoints (Vigor per second) to the owner's Vigor drain, or takes them away.
		/// Only players have Vigor; on other units the aura does nothing.
		void HandleDrainVigor(bool apply) const;
		/// Changes how long the owner can hold its breath. Only players have breath.
		void HandleModMaxBreathPct(bool apply) const;
		/// Switches the breath of the owner off and on. Only players have breath.
		void HandleWaterBreathing(bool apply) const;
		/// Stops a creature that follows the unit which claimed it and sends it back to its spawn
		/// point. Does nothing when the follow belongs to somebody else.
		void EndClaimFollow() const;

	private:
		/// Rolls whether a tick is critical and scales its amount if so.
		/// @param amount The amount of the tick, multiplied on a crit.
		/// @param critChanceTaken What the victim adds to the caster's crit chance, in percent.
		/// @return true if the tick is critical.
		bool RollPeriodicCrit(int32& amount, float critChanceTaken) const;

		void HandlePeriodicDamage() const;

		void HandlePeriodicHeal() const;

		void HandlePeriodicEnergize();

		void HandlePeriodicTriggerSpell() const;

		void HandleProcForUnitTarget(GameUnitS& unit);

		void ForEachProcTarget(const proto::SpellEffect& effect, GameUnitS* instigator, const std::function<bool(GameUnitS&)>& proc);

		bool ExecuteSpellProc(const proto::SpellEntry* procSpell, const GameUnitS& unit) const;

	private:
		AuraContainer& m_container;
		int32 m_basePoints = 0;
		GameTime m_tickInterval = 0;
		const proto::SpellEffect& m_effect;
		Countdown m_tickCountdown;
		/// Ticks over one full base duration; spell power coefficients are split across these.
		uint32 m_totalTicks = 0;
		/// Ticks this effect may run in total; grows when the aura duration is refreshed.
		uint32 m_maxTicks = 0;
		uint32 m_tickCount = 0;
		scoped_connection m_onTick;
		bool m_isPeriodic = false;

		float m_casterSpellPower = 0.0f;
		/// The caster's bonus healing and healing percentage at the time the effect was created.
		float m_casterSpellHeal = 0.0f;
		float m_casterHealingMultiplier = 1.0f;
		/// The caster's crit chance and multiplier at the time the effect was created, so ticks crit the
		/// same after the caster is gone. Empty without a caster: such ticks never crit.
		std::optional<SpellCritProfile> m_casterCrit;

	private:

		void StartPeriodicTimer() const;

		void OnTick();
	};

}
