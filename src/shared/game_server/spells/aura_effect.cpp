// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "aura_effect.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <unordered_map>

#include "aura_container.h"
#include "spell_cast.h"
#include "spell_effects.h"
#include "vector_sink.h"
#include "base/utilities.h"
#include "log/default_log_levels.h"
#include "objects/game_creature_s.h"
#include "objects/game_player_s.h"
#include "pets/persistent_pet_spawner.h"
#include "pets/pet_manager.h"
#include "objects/game_unit_s.h"
#include "world/universe.h"

namespace mmo
{
	AuraEffect::AuraEffect(AuraContainer& container, const proto::SpellEffect& effect, TimerQueue& timers, int32 basePoints)
		: m_container(container)
		, m_basePoints(basePoints)
		, m_tickInterval(effect.amplitude())
		, m_effect(effect)
		, m_tickCountdown(timers)
	{
		if (const auto* caster = m_container.GetCaster())
		{
			m_casterSpellPower = caster->GetCalculatedModifierValue(unit_mods::SpellDamage);
			m_casterSpellHeal = caster->GetFlatHealingDone();
			m_casterHealingMultiplier = caster->GetSpellHealingMultiplier(m_container.GetSpellId());
			m_casterCrit = SpellEffects::GetSpellCritProfile(*caster, m_container.GetSpell(), GetType() == aura_type::PeriodicHeal);
		}

		m_onTick = m_tickCountdown.ended.connect(this, &AuraEffect::OnTick);

		if (m_effect.amplitude() > 0)
		{
			m_totalTicks = m_container.GetDuration() / m_effect.amplitude();
			m_maxTicks = m_totalTicks;
		}
	}

	int32 AuraEffect::GetBasePoints() const
	{
		if (!m_container.ScalesWithStacks())
		{
			return m_basePoints;
		}

		return m_basePoints * static_cast<int32>(m_container.GetStackCount());
	}

	bool AuraEffect::CachesMagnitude() const
	{
		switch (GetType())
		{
		case AuraType::ModStat:
		case AuraType::ModStatPct:
		case AuraType::ModDamageDone:
		case AuraType::ModDamageDonePct:
		case AuraType::ModSpellDamageDone:
		case AuraType::ModSpellDamageDonePct:
		case AuraType::ModHealingDone:
		case AuraType::ModHealingTaken:
		case AuraType::ModAttackSpeed:
		case AuraType::ModAttackPower:
		case AuraType::ModResistance:
		case AuraType::ModResistancePct:
		case AuraType::ModSpeedAlways:
		case AuraType::ModIncreaseSpeed:
		case AuraType::ModDecreaseSpeed:
		case AuraType::ModSpeedNonStacking:
		case AuraType::AddFlatModifier:
		case AuraType::AddPctModifier:
		case AuraType::ModDodgeChance:
		case AuraType::ModHealthRegenPercent:
		case AuraType::ModPowerRegenPercent:
		case AuraType::ModCritChanceTaken:
		case AuraType::ModCastingManaRegenPercent:
		case AuraType::ModCastingSpeedPct:
		case AuraType::ModHealingTakenPct:
		case AuraType::ModPetStatsPct:
		case AuraType::DrainVigor:
		case AuraType::ModMeleeCritChance:
		case AuraType::ModHealingDonePct:
		case AuraType::ModCritDamageBonus:
		case AuraType::ModMaxHealthPct:
		case AuraType::ModRageGenerationPct:
		case AuraType::ModPeriodicDamageDonePct:
		case AuraType::ModMaxBreathPct:
		case AuraType::ModSwimSpeed:
			return true;
		default:
			return false;
		}
	}

	void AuraEffect::OnDurationRefreshed(const GameTime expiration)
	{
		// Permanent periodic auras (no tick budget) and non-periodic effects are unaffected
		if (!m_isPeriodic || m_tickInterval == 0 || m_maxTicks == 0)
		{
			return;
		}

		// The tick timer stops once the budget is spent, which can happen before the aura
		// expires (the last tick lands on or just before expiration). Resume it.
		if (!m_tickCountdown.IsRunning())
		{
			StartPeriodicTimer();
		}

		// Keep the current tick phase and allow every tick that lands up to the new expiration
		const GameTime nextTick = m_tickCountdown.GetEnd();
		uint32 remainingTicks = 0;
		if (expiration >= nextTick)
		{
			remainingTicks = static_cast<uint32>((expiration - nextTick) / m_tickInterval) + 1;
		}

		m_maxTicks = m_tickCount + remainingTicks;
	}

	void AuraEffect::HandleEffect(bool apply)
	{
		// An expired aura deals the tick that was due at expiry. Not when the container is being
		// destroyed (its owner despawning): the tick needs a strong reference to the container,
		// which no longer exists, and a unit leaving the world takes no more damage.
		if (!apply && m_isPeriodic && m_container.IsExpired() && !m_container.weak_from_this().expired())
		{
			OnTick();
		}

		static const std::unordered_map<AuraType, std::function<void(AuraEffect&, bool)>> kHandlers = {
			{ AuraType::ModStat,               [](AuraEffect& self, bool apply){ self.HandleModStat(apply); } },
			{ AuraType::ModStatPct,            [](AuraEffect& self, bool apply){ self.HandleModStatPct(apply); } },
			{ AuraType::ModDamageDone,         [](AuraEffect& self, bool apply){ self.HandleModDamageDone(apply); } },
			{ AuraType::ModDamageDonePct,      [](AuraEffect& self, bool apply){ self.HandleModDamageDone(apply); } },
			{ AuraType::ModSpellDamageDone,    [](AuraEffect& self, bool apply){ self.HandleModDamageDone(apply); } },
			{ AuraType::ModSpellDamageDonePct, [](AuraEffect& self, bool apply){ self.HandleModDamageDone(apply); } },
			{ AuraType::ModHealingDone,        [](AuraEffect& self, bool apply){ self.HandleModHealingDone(apply); } },
			{ AuraType::ModHealingTaken,       [](AuraEffect& self, bool apply){ self.HandleModHealingTaken(apply); } },
			{ AuraType::ModDamageTaken,        [](AuraEffect& self, bool apply){ self.HandleModDamageTaken(apply); } },
			{ AuraType::ModDamageTakenPct,     [](AuraEffect& self, bool apply){ self.HandleModDamageTaken(apply); } },
			{ AuraType::ModAttackSpeed,        [](AuraEffect& self, bool apply){ self.HandleModAttackSpeed(apply); } },
			{ AuraType::ModAttackPower,        [](AuraEffect& self, bool apply){ self.HandleModAttackPower(apply); } },
			{ AuraType::ModResistance,         [](AuraEffect& self, bool apply){ self.HandleModResistance(apply); } },
			{ AuraType::ModResistancePct,      [](AuraEffect& self, bool apply){ self.HandleModResistancePct(apply); } },
			{ AuraType::ModSpeedAlways,        [](AuraEffect& self, bool apply){ self.HandleRunSpeedModifier(apply); } },
			{ AuraType::ModIncreaseSpeed,      [](AuraEffect& self, bool apply){ self.HandleRunSpeedModifier(apply); } },
			{ AuraType::ModDecreaseSpeed,      [](AuraEffect& self, bool apply){ self.HandleRunSpeedModifier(apply); self.HandleSwimSpeedModifier(apply); self.HandleFlySpeedModifier(apply); } },
			{ AuraType::ModSpeedNonStacking,   [](AuraEffect& self, bool apply){ self.HandleRunSpeedModifier(apply); self.HandleSwimSpeedModifier(apply); self.HandleFlySpeedModifier(apply); } },
			{ AuraType::AddFlatModifier,       [](AuraEffect& self, bool apply){ self.HandleAddModifier(apply); } },
			{ AuraType::AddPctModifier,        [](AuraEffect& self, bool apply){ self.HandleAddModifier(apply); } },
			{ AuraType::ModRoot,               [](AuraEffect& self, bool apply){ self.HandleModRoot(apply); } },
			{ AuraType::ModSleep,              [](AuraEffect& self, bool apply){ self.HandleModSleep(apply); } },
			{ AuraType::ModStun,               [](AuraEffect& self, bool apply){ self.HandleModStun(apply); } },
			{ AuraType::ModFear,               [](AuraEffect& self, bool apply){ self.HandleModFear(apply); } },
			{ AuraType::ModDisorient,          [](AuraEffect& self, bool apply){ self.HandleModDisorient(apply); } },
			{ AuraType::ModVisibility,         [](AuraEffect& self, bool apply){ self.HandleModVisibility(apply); } },
			{ AuraType::ModStealth,            [](AuraEffect& self, bool apply){ self.HandleModStealth(apply); } },
			{ AuraType::DamageImmunity,        [](AuraEffect& self, bool apply){ self.HandleDamageImmunity(apply); } },
			{ AuraType::ModDodgeChance,        [](AuraEffect& self, bool apply){ self.HandleModDodgeChance(apply); } },
			{ AuraType::ModHealthRegenPercent, [](AuraEffect& self, bool apply){ self.HandleModHealthRegenPercent(apply); } },
			{ AuraType::ModPowerRegenPercent,  [](AuraEffect& self, bool apply){ self.HandleModPowerRegenPercent(apply); } },
			{ AuraType::ModCritChanceTaken,    [](AuraEffect& self, bool apply){ self.HandleModCritChanceTaken(apply); } },
			{ AuraType::ModCastingManaRegenPercent, [](AuraEffect& self, bool apply){ self.HandleModCastingManaRegenPercent(apply); } },
			{ AuraType::ModCastingSpeedPct, [](AuraEffect& self, bool apply){ self.HandleModCastingSpeedPct(apply); } },
			{ AuraType::ModHealingTakenPct, [](AuraEffect& self, bool apply){ self.HandleModHealingTakenPct(apply); } },
			{ AuraType::ModPetStatsPct,     [](AuraEffect& self, bool apply){ self.HandleModPetStatsPct(apply); } },
			{ AuraType::PetPassive,         [](AuraEffect& self, bool apply){ self.HandlePetPassive(apply); } },
			{ AuraType::PreventAuraApplication, [](AuraEffect& self, bool apply){ self.HandlePreventAuraApplication(apply); } },
			{ AuraType::DrainVigor,         [](AuraEffect& self, bool apply){ self.HandleDrainVigor(apply); } },
			{ AuraType::ModMeleeCritChance, [](AuraEffect& self, bool apply){ self.HandleModMeleeCritChance(apply); } },
			{ AuraType::ModDamageDonePctAbovePower, [](AuraEffect& self, bool apply){ self.HandleModDamageDonePctAbovePower(apply); } },
			{ AuraType::ModHealingDonePct,  [](AuraEffect& self, bool apply){ self.HandleModHealingDonePct(apply); } },
			{ AuraType::ModCritDamageBonus, [](AuraEffect& self, bool apply){ self.HandleModCritDamageBonus(apply); } },
			{ AuraType::ModMaxHealthPct,    [](AuraEffect& self, bool apply){ self.HandleModMaxHealthPct(apply); } },
			{ AuraType::ModRageGenerationPct, [](AuraEffect& self, bool apply){ self.HandleModRageGenerationPct(apply); } },
			{ AuraType::ModPeriodicDamageDonePct, [](AuraEffect& self, bool apply){ self.HandleModPeriodicDamageDonePct(apply); } },
			{ AuraType::ModMaxBreathPct,    [](AuraEffect& self, bool apply){ self.HandleModMaxBreathPct(apply); } },
			{ AuraType::WaterBreathing,     [](AuraEffect& self, bool apply){ self.HandleWaterBreathing(apply); } },
			{ AuraType::ModSwimSpeed,       [](AuraEffect& self, bool apply){ self.HandleSwimSpeedModifier(apply); } },
			{ AuraType::PeriodicTriggerSpell,  [](AuraEffect& self, bool apply){ if (apply) self.HandlePeriodicBase(); } },
			{ AuraType::PeriodicHeal,          [](AuraEffect& self, bool apply){ if (apply) self.HandlePeriodicBase(); } },
			{ AuraType::PeriodicEnergize,      [](AuraEffect& self, bool apply){ if (apply) self.HandlePeriodicBase(); } },
			{ AuraType::PeriodicDamage,        [](AuraEffect& self, bool apply){ if (apply) self.HandlePeriodicBase(); } },
		};
		const auto it = kHandlers.find(GetType());
		if (it != kHandlers.end()) { it->second(*this, apply); }
	}

	void AuraEffect::HandlePeriodicBase()
	{
		// Toggle periodic flag
		m_isPeriodic = true;

		// First tick at apply
		if (m_container.GetSpell().attributes(0) & spell_attributes::StartPeriodicAtApply)
		{
			OnTick();
		}
		else
		{
			StartPeriodicTimer();
		}
	}

	void AuraEffect::HandleModStat(const bool apply) const
	{
		const int32 stat = GetEffect().miscvaluea();

		if (stat < 0 || stat >= static_cast<int32>(MaxAttributes))
		{
			ELOG("AURA_TYPE_MOD_STAT: Invalid stat index " << stat);
			return;
		}

		// Apply stat modifier
		m_container.GetOwner().UpdateModifierValue(GameUnitS::GetUnitModByStat(stat),
			unit_mod_type::TotalValue,
			GetBasePoints(),
			apply);
	}

	void AuraEffect::HandleModStatPct(bool apply) const
	{
		const int32 stat = GetEffect().miscvaluea();

		if (stat < 0 || stat >= static_cast<int32>(MaxAttributes))
		{
			ELOG("AURA_TYPE_MOD_STAT_PCT: Invalid stat index " << stat);
			return;
		}

		// Apply stat modifier
		m_container.GetOwner().UpdateModifierValue(GameUnitS::GetUnitModByStat(stat),
			unit_mod_type::TotalPct,
			GetBasePoints(),
			apply);
	}

	bool AuraEffect::ExecuteSpellProc(const proto::SpellEntry* procSpell, const GameUnitS& unit) const
	{
		// Check if castable on dead unit
		if (!(procSpell->attributes(0) & spell_attributes::CanTargetDead) && !unit.IsAlive())
		{
			return false;
		}

		SpellTargetMap targetMap;
		targetMap.SetUnitTarget(unit.GetGuid());
		targetMap.SetTargetMap(spell_cast_target_flags::Unit);

		if (GameUnitS* caster = m_container.GetCaster())
		{
			auto strongCaster = std::static_pointer_cast<GameUnitS>(caster->shared_from_this());
			caster->GetWorldInstance()->GetUniverse().Post([strongCaster, targetMap, procSpell]()
				{
					const auto result = strongCaster->CastSpell(targetMap, *procSpell, 0, true, 0);
				});
		}

		return true;
	}

	void AuraEffect::HandleProcEffect(GameUnitS* instigator)
	{
		switch (m_effect.aura())
		{
		case aura_type::ProcTriggerSpell:
			{
				const proto::SpellEntry& spell = m_container.GetSpell();
				const proto::SpellEntry* procSpell = m_container.GetOwner().GetProject().spells.getById(m_effect.triggerspell());
				if (!procSpell)
				{
					ELOG("Unable to find proc trigger spell " << m_effect.triggerspell() << "!");
					return;
				}

				// Apply to all targets
				ForEachProcTarget(m_effect,
					instigator,
					[&](const GameUnitS& unit)
					{
						return ExecuteSpellProc(procSpell, unit);
					});
			}
			break;
		}

	}

	void AuraEffect::HandleModDamageDone(const bool apply) const
	{
		const bool isPct = (m_effect.aura() == aura_type::ModDamageDonePct || m_effect.aura() == aura_type::ModSpellDamageDonePct);
		const bool isSpellDamage = (m_effect.aura() == aura_type::ModSpellDamageDone || m_effect.aura() == aura_type::ModSpellDamageDonePct);

		m_container.GetOwner().UpdateModifierValue(
			isSpellDamage ? unit_mods::SpellDamage : unit_mods::Damage,
			isPct ? unit_mod_type::TotalPct : unit_mod_type::TotalValue,
			GetBasePoints(),
			apply);
	}

	void AuraEffect::HandleModDamageTaken(bool apply) const
	{
		// Incoming damage taken modifiers are evaluated dynamically in the damage pipeline
		// so they can respect caster identity and damage-class filters.
	}

	void AuraEffect::HandleModHealingDone(const bool apply) const
	{
		m_container.GetOwner().UpdateModifierValue(unit_mods::HealingDone,
			unit_mod_type::TotalValue,
			GetBasePoints(),
			apply);
	}

	void AuraEffect::HandleModHealingTaken(bool apply) const
	{
		m_container.GetOwner().UpdateModifierValue(unit_mods::HealingTaken,
			unit_mod_type::TotalValue,
			GetBasePoints(),
			apply);
	}

	void AuraEffect::HandleModAttackPower(bool apply) const
	{
		m_container.GetOwner().UpdateModifierValue(unit_mods::AttackPower,
			unit_mod_type::TotalValue,
			GetBasePoints(),
			apply);
	}

	void AuraEffect::HandleModAttackSpeed(bool apply) const
	{
		// Base points are a percentage of attack speed: +30 swings 30% faster, -15 slower.
		m_container.GetOwner().ModifyAttackSpeedPctBonus(static_cast<float>(GetBasePoints()), apply);
	}

	void AuraEffect::HandleModResistance(const bool apply) const
	{
		const int32 resistance = GetEffect().miscvaluea();

		if (resistance < 0 || resistance > 6)
		{
			ELOG("AURA_TYPE_MOD_RESISTANCE: Invalid resistance index " << resistance);
			return;
		}

		m_container.GetOwner().UpdateModifierValue(static_cast<UnitMods>(static_cast<uint32>(unit_mods::Armor) + resistance),
			unit_mod_type::TotalValue,
			GetBasePoints(),
			apply);
	}

	void AuraEffect::HandleModResistancePct(bool apply) const
	{
		const int32 resistance = GetEffect().miscvaluea();

		if (resistance < 0 || resistance > 6)
		{
			ELOG("AURA_TYPE_MOD_RESISTANCE_PCT: Invalid resistance index " << resistance);
			return;
		}

		m_container.GetOwner().UpdateModifierValue(static_cast<UnitMods>(static_cast<uint32>(unit_mods::Armor) + resistance),
			unit_mod_type::TotalPct,
			GetBasePoints(),
			apply);
	}

	void AuraEffect::HandleRunSpeedModifier(bool apply) const
	{
		m_container.GetOwner().NotifySpeedChanged(movement_type::Run);
	}

	void AuraEffect::HandleSwimSpeedModifier(bool apply) const
	{
		m_container.GetOwner().NotifySpeedChanged(movement_type::Swim);
		m_container.GetOwner().NotifySpeedChanged(movement_type::SwimBackwards);
	}

	void AuraEffect::HandleFlySpeedModifier(bool apply) const
	{
		m_container.GetOwner().NotifySpeedChanged(movement_type::Flight);
	}

	void AuraEffect::HandleAddModifier(const bool apply) const
	{
		if (m_effect.miscvaluea() >= spell_mod_op::Count_)
		{
			ELOG("Invalid spell mod operation!");
			return;
		}

		const SpellModifier mod = GetSpellModifier();
		if (mod.mask == 0)
		{
			WLOG("Invalid mod mask for spell " << m_container.GetSpellId());
		}

		m_container.GetOwner().ModifySpellMod(mod, apply);
	}

	bool AuraEffect::IsSpellModifier() const
	{
		return GetType() == aura_type::AddFlatModifier || GetType() == aura_type::AddPctModifier;
	}

	SpellModifier AuraEffect::GetSpellModifier() const
	{
		SpellModifier mod;
		mod.op = static_cast<spell_mod_op::Type>(m_effect.miscvaluea());
		mod.value = GetBasePoints();
		mod.type = GetType() == aura_type::AddFlatModifier ? spell_mod_type::Flat : spell_mod_type::Pct;
		mod.spellId = m_container.GetSpellId();
		mod.effectId = 0;	// TODO
		mod.charged = m_container.GetSpell().proccharges() > 0;
		mod.mask = m_effect.affectmask();
		if (mod.mask == 0) mod.mask = m_effect.itemtype();
		return mod;
	}

	void AuraEffect::TakeOverPeriodicStrength(const AuraEffect& incoming)
	{
		if (GetType() != aura_type::PeriodicDamage && GetType() != aura_type::PeriodicHeal)
		{
			return;
		}

		m_basePoints = incoming.m_basePoints;
		m_casterSpellPower = incoming.m_casterSpellPower;
		m_casterSpellHeal = incoming.m_casterSpellHeal;
		m_casterHealingMultiplier = incoming.m_casterHealingMultiplier;
		m_casterCrit = incoming.m_casterCrit;
	}

	void AuraEffect::HandleModRoot(bool apply) const
	{
		// weak_from_this, not shared_from_this: ~GameUnitS clears its auras, which removes this
		// effect while the owner is being destroyed, and shared_from_this then aborts (no exceptions).
		// The same holds for the other crowd control handlers below.
		std::shared_ptr<GameUnitS> owner = std::static_pointer_cast<GameUnitS>(
			m_container.GetOwner().weak_from_this().lock());
		if (!owner || !owner->GetWorldInstance())
		{
			return;
		}

		// During login aura restore the notification must run synchronously so the resulting
		// movement flag is baked into the spawn packet and the immediate-apply (no ack) path is
		// taken while IsRestoringAuras() is still true. In normal play it is deferred to avoid
		// re-entrancy during aura application.
		if (owner->IsRestoringAuras())
		{
			owner->NotifyRootChanged();
			return;
		}

		std::weak_ptr weakOwner = owner;
		owner->GetWorldInstance()->GetUniverse().Post([weakOwner]()
			{
				if (const auto owner = weakOwner.lock())
				{
					owner->NotifyRootChanged();
				}
			});
	}

	void AuraEffect::HandleModStun(bool apply) const
	{
		std::shared_ptr<GameUnitS> owner = std::static_pointer_cast<GameUnitS>(
			m_container.GetOwner().weak_from_this().lock());
		if (!owner || !owner->GetWorldInstance())
		{
			return;
		}

		if (apply) owner->IncrementStunCount();
		else        owner->DecrementStunCount();

		// See HandleModRoot: restore must notify synchronously so the flag reaches the spawn packet.
		if (owner->IsRestoringAuras())
		{
			owner->NotifyStunChanged();
			return;
		}

		std::weak_ptr weakOwner = owner;
		owner->GetWorldInstance()->GetUniverse().Post([weakOwner]()
			{
				if (const auto o = weakOwner.lock())
				{
					o->NotifyStunChanged();
				}
			});
	}

	void AuraEffect::HandleModFear(bool apply) const
	{
		std::shared_ptr<GameUnitS> owner = std::static_pointer_cast<GameUnitS>(
			m_container.GetOwner().weak_from_this().lock());
		if (!owner || !owner->GetWorldInstance())
		{
			return;
		}

		if (apply) owner->IncrementFearCount();
		else        owner->DecrementFearCount();

		// See HandleModRoot: restore must notify synchronously so the flag reaches the spawn packet.
		if (owner->IsRestoringAuras())
		{
			owner->NotifyFearChanged();
			return;
		}

		std::weak_ptr weakOwner = owner;
		owner->GetWorldInstance()->GetUniverse().Post([weakOwner]()
			{
				if (const auto o = weakOwner.lock())
				{
					o->NotifyFearChanged();
				}
			});
	}

	void AuraEffect::HandleModSleep(bool apply) const
	{
		std::shared_ptr<GameUnitS> owner = std::static_pointer_cast<GameUnitS>(
			m_container.GetOwner().weak_from_this().lock());
		if (!owner || !owner->GetWorldInstance())
		{
			return;
		}

		if (apply) owner->IncrementSleepCount();
		else        owner->DecrementSleepCount();

		// See HandleModRoot: restore must notify synchronously so the flag reaches the spawn packet.
		if (owner->IsRestoringAuras())
		{
			owner->NotifySleepChanged();
			return;
		}

		std::weak_ptr weakOwner = owner;
		owner->GetWorldInstance()->GetUniverse().Post([weakOwner]()
			{
				if (const auto o = weakOwner.lock())
				{
					o->NotifySleepChanged();
				}
			});
	}

	void AuraEffect::HandleModDisorient(bool apply) const
	{
		std::shared_ptr<GameUnitS> owner = std::static_pointer_cast<GameUnitS>(
			m_container.GetOwner().weak_from_this().lock());
		if (!owner || !owner->GetWorldInstance())
		{
			return;
		}

		if (apply) owner->IncrementDisorientCount();
		else        owner->DecrementDisorientCount();

		// See HandleModRoot: restore must notify synchronously so the flag reaches the spawn packet.
		if (owner->IsRestoringAuras())
		{
			owner->NotifyDisorientChanged();
			return;
		}

		std::weak_ptr weakOwner = owner;
		owner->GetWorldInstance()->GetUniverse().Post([weakOwner]()
			{
				if (const auto o = weakOwner.lock())
				{
					o->NotifyDisorientChanged();
				}
			});
	}

	void AuraEffect::HandleModVisibility(bool apply) const
	{
		std::shared_ptr<GameUnitS> owner = std::static_pointer_cast<GameUnitS>(
			m_container.GetOwner().weak_from_this().lock());
		if (!owner || !owner->GetWorldInstance())
		{
			return;
		}

		std::weak_ptr weakOwner = owner;
		owner->GetWorldInstance()->GetUniverse().Post([weakOwner]()
			{
				if (const auto owner = weakOwner.lock())
				{
					owner->NotifyVisibilityChanged();
				}
			});
	}

	void AuraEffect::HandleModStealth(bool apply) const
	{
		std::shared_ptr<GameUnitS> owner = std::static_pointer_cast<GameUnitS>(
			m_container.GetOwner().weak_from_this().lock());
		if (!owner || !owner->GetWorldInstance())
		{
			return;
		}

		std::weak_ptr weakOwner = owner;
		owner->GetWorldInstance()->GetUniverse().Post([weakOwner]()
			{
				if (const auto owner = weakOwner.lock())
				{
					owner->NotifyVisibilityChanged();
				}
			});
	}

	void AuraEffect::HandleDamageImmunity(bool apply) const
	{
		// miscvaluea is a mask of damage schools (bit = school). Without it the immunity school is
		// the school of the aura's spell. While the aura is active the owner is immune to all
		// incoming damage of those schools.
		const uint32 schoolMask = m_effect.miscvaluea() != 0
			? static_cast<uint32>(m_effect.miscvaluea())
			: 1u << m_container.GetSpell().spellschool();

		for (uint32 school = 0; school < spell_school::End; ++school)
		{
			if ((schoolMask & (1u << school)) == 0)
			{
				continue;
			}

			if (apply)
			{
				m_container.GetOwner().AddSchoolImmunity(school);
			}
			else
			{
				m_container.GetOwner().RemoveSchoolImmunity(school);
			}
		}
	}

	void AuraEffect::HandleModDodgeChance(bool apply) const
	{
		// Base points are treated as a flat percentage bonus to the owner's dodge chance.
		m_container.GetOwner().ModifyDodgeChanceBonus(static_cast<float>(GetBasePoints()), apply);
	}

	void AuraEffect::HandleModMeleeCritChance(const bool apply) const
	{
		// Base points are percentage points added to the owner's melee crit chance.
		m_container.GetOwner().ModifyMeleeCritChanceBonus(static_cast<float>(GetBasePoints()), apply);
		m_container.GetOwner().UpdateCombatStatFields();
	}

	void AuraEffect::HandleModDamageDonePctAbovePower(const bool /*apply*/) const
	{
		// Evaluated dynamically when damage is dealt, so it can compare the owner's power at that moment.
	}

	void AuraEffect::HandleModHealthRegenPercent(const bool apply) const
	{
		// Base points are the percentage bonus applied to health regenerated per tick.
		m_container.GetOwner().ModifyHealthRegenPercentBonus(static_cast<float>(GetBasePoints()), apply);
	}

	void AuraEffect::HandleModPowerRegenPercent(const bool apply) const
	{
		const int32 powerType = GetEffect().miscvaluea();

		if (powerType < 0 || powerType >= static_cast<int32>(power_type::Count_))
		{
			ELOG("AURA_TYPE_MOD_POWER_REGEN_PERCENT: Invalid power type " << powerType);
			return;
		}

		// Base points are the percentage bonus applied to that power's regeneration per tick.
		m_container.GetOwner().ModifyPowerRegenPercentBonus(
			static_cast<PowerType>(powerType), static_cast<float>(GetBasePoints()), apply);

		// The character sheet shows mana regeneration, and this scalar does not go through
		// RefreshStats().
		m_container.GetOwner().UpdateCombatStatFields();
	}

	void AuraEffect::HandleModCritChanceTaken(const bool apply) const
	{
		// Base points are flat percentage points added to any attacker's crit chance.
		m_container.GetOwner().ModifyCritChanceTakenBonus(static_cast<float>(GetBasePoints()), apply);
	}

	void AuraEffect::HandleModCastingManaRegenPercent(const bool apply) const
	{
		// Base points are percentage points of normal mana regeneration added to the casting share.
		m_container.GetOwner().ModifyCastingManaRegenPercentBonus(static_cast<float>(GetBasePoints()), apply);

		// Not part of RefreshStats(), so refresh the character sheet value here.
		m_container.GetOwner().UpdateCombatStatFields();
	}

	void AuraEffect::HandleModCastingSpeedPct(const bool apply) const
	{
		// Base points are a percentage added to the owner's cast time multiplier.
		m_container.GetOwner().ModifyCastingSpeedPctBonus(m_container.GetSpellId(), static_cast<float>(GetBasePoints()), apply);
	}

	void AuraEffect::HandleModHealingTakenPct(const bool apply) const
	{
		// Base points are a percentage added to the owner's healing taken multiplier.
		m_container.GetOwner().ModifyHealingTakenPctBonus(m_container.GetSpellId(), static_cast<float>(GetBasePoints()), apply);
	}

	void AuraEffect::HandleModHealingDonePct(const bool apply) const
	{
		m_container.GetOwner().UpdateTotalPctPoints(unit_mods::HealingDone, static_cast<float>(GetBasePoints()), apply);
	}

	void AuraEffect::HandleModCritDamageBonus(const bool apply) const
	{
		m_container.GetOwner().ModifyCritDamageBonus(static_cast<float>(GetBasePoints()), apply);
	}

	void AuraEffect::HandleModMaxHealthPct(const bool apply) const
	{
		m_container.GetOwner().UpdateTotalPctPoints(unit_mods::Health, static_cast<float>(GetBasePoints()), apply);
	}

	void AuraEffect::HandleModPeriodicDamageDonePct(const bool apply) const
	{
		m_container.GetOwner().ModifyPeriodicDamageDonePctBonus(static_cast<float>(GetBasePoints()), apply);
	}

	void AuraEffect::HandleModRageGenerationPct(const bool apply) const
	{
		m_container.GetOwner().ModifyRageGenerationPctBonus(static_cast<float>(GetBasePoints()), apply);
	}

	void AuraEffect::HandleModPetStatsPct(const bool apply) const
	{
		// miscvaluea picks the pet stat, base points are a percentage added to its multiplier.
		GameUnitS& owner = m_container.GetOwner();
		owner.ModifyPetStatPctBonus(static_cast<uint8>(m_effect.miscvaluea()), static_cast<float>(GetBasePoints()), apply);

		// A summoned pet picks the change up at once; a pet summoned later at its spawn.
		if (const PetManager* pets = owner.FindPets())
		{
			if (GameCreatureS* pet = pets->GetPersistentPet())
			{
				RefreshPersistentPetOwnerStats(*pet, owner);
			}
		}
	}

	void AuraEffect::HandlePetPassive(const bool apply) const
	{
		const uint32 spellId = m_effect.triggerspell();
		if (spellId == 0)
		{
			return;
		}

		GameUnitS& owner = m_container.GetOwner();
		owner.ModifyPetPassiveSpell(spellId, apply);

		const PetManager* pets = owner.FindPets();
		GameCreatureS* pet = pets ? pets->GetPersistentPet() : nullptr;
		if (!pet)
		{
			return;
		}

		if (apply)
		{
			ApplyPetPassiveSpell(*pet, spellId);
			return;
		}

		// Another PetPassive aura of the owner may still grant the same spell.
		const auto& remaining = owner.GetPetPassiveSpells();
		if (std::find(remaining.begin(), remaining.end(), spellId) == remaining.end())
		{
			RemovePetPassiveSpell(*pet, spellId);
		}
	}

	void AuraEffect::HandlePreventAuraApplication(const bool apply) const
	{
		// Setting the mark needs nothing here: SingleCastState::ValidateTargetRequirements reads it
		// and refuses the casts other units aim at the claimed unit.
		if (!apply)
		{
			EndClaimFollow();
		}
	}

	void AuraEffect::HandleModMaxBreathPct(const bool apply) const
	{
		if (GameUnitS& owner = m_container.GetOwner(); owner.IsPlayer())
		{
			owner.AsPlayer().ModifyMaxBreath(GetBasePoints(), apply);
		}
	}

	void AuraEffect::HandleWaterBreathing(const bool apply) const
	{
		if (GameUnitS& owner = m_container.GetOwner(); owner.IsPlayer())
		{
			owner.AsPlayer().ModifyWaterBreathing(apply);
		}
	}

	void AuraEffect::HandleDrainVigor(const bool apply) const
	{
		GameUnitS& owner = m_container.GetOwner();
		if (!owner.IsPlayer())
		{
			return;
		}

		// The player settles Vigor at the old drain before the new one applies.
		owner.AsPlayer().ModifyVigorDrain(GetBasePoints(), apply);
	}

	void AuraEffect::EndClaimFollow() const
	{
		GameUnitS& owner = m_container.GetOwner();

		// No world instance left means the owner is being torn down (despawn, logout) rather than a
		// claim ending in the world, and there is nothing left to send home.
		WorldInstance* world = owner.GetWorldInstance();
		if (!world)
		{
			return;
		}

		auto* creature = dynamic_cast<GameCreatureS*>(&owner);
		if (!creature || creature->GetAI() == nullptr)
		{
			return;
		}

		// Only a follow this very claim started ends with it. A creature following somebody else,
		// or nobody, is none of this aura's business.
		const auto followed = creature->GetFollowedUnit();
		if (!followed || followed->GetGuid() != m_container.GetCasterId())
		{
			return;
		}

		// Posted: this runs while the aura is still being taken off its owner, and resetting a
		// creature removes auras of its own.
		std::weak_ptr<GameCreatureS> weakCreature = std::static_pointer_cast<GameCreatureS>(creature->shared_from_this());
		const uint64 casterId = m_container.GetCasterId();
		world->GetUniverse().Post([weakCreature, casterId]()
			{
				const auto claimed = weakCreature.lock();
				if (!claimed || !claimed->GetWorldInstance() || claimed->GetAI() == nullptr)
				{
					return;
				}

				// Somebody may have claimed, delivered or killed the creature in between.
				const auto followed = claimed->GetFollowedUnit();
				if (!followed || followed->GetGuid() != casterId || !claimed->IsAlive())
				{
					return;
				}

				claimed->ClearFollowedUnit();

				// A creature in a fight is left to the fight: it resets by itself once that ends,
				// and evading here would hand out a free heal to whoever started the fight.
				if (!claimed->IsInCombat())
				{
					claimed->GetAI()->Reset();
				}
			});
	}

	bool AuraEffect::RollPeriodicCrit(int32& amount, const float critChanceTaken) const
	{
		if (!m_casterCrit || amount <= 0)
		{
			return false;
		}

		const float critChance = Clamp(m_casterCrit->chance + critChanceTaken, 0.0f, 100.0f);
		std::uniform_real_distribution<float> critDistribution(0.0f, 100.0f);
		if (critDistribution(randomGenerator) >= critChance)
		{
			return false;
		}

		amount = static_cast<int32>(static_cast<float>(amount) * m_casterCrit->multiplier);
		return true;
	}

	void AuraEffect::HandlePeriodicDamage() const
	{
		auto strongContainer = m_container.shared_from_this();

		const uint32 school = strongContainer->GetSpell().spellschool();
		int32 damage = GetBasePoints();

		// Apply spell power bonus damage but divide it by number of ticks
		if (m_casterSpellPower > 0.0f && m_effect.powerbonusfactor() > 0.0f && m_totalTicks > 0)
		{
			damage += static_cast<int32>(m_casterSpellPower * m_effect.powerbonusfactor() / static_cast<float>(m_totalTicks));
		}

		if (const auto* caster = strongContainer->GetCaster())
		{
			damage += static_cast<int32>(caster->GetModifierValue(unit_mods::Damage, unit_mod_type::TotalValue));
			// Rounded: a small tick would lose a small percentage completely otherwise.
			damage = static_cast<int32>(std::round(static_cast<float>(damage) * caster->GetModifierValue(unit_mods::Damage, unit_mod_type::TotalPct)
				* caster->GetPeriodicDamageDoneMultiplier()));
		}

		// The caster modifiers above can drive the value negative, which would wrap when passed to
		// Damage()'s uint32 parameter and read as an instant kill. HandlePeriodicHeal clamps for
		// the same reason.
		damage = std::max(damage, 0);

		const bool isCrit = RollPeriodicCrit(damage, strongContainer->GetOwner().GetCritChanceTakenBonus());

		// Apply the victim's incoming damage taken modifiers (ModDamageTakenPct auras), using the
		// damage class of the spell that applied this aura. This has to happen before the log
		// packet is built so the client's floating combat text matches the health it will see,
		// and before the threat and proc values below are derived from the same number.
		if (damage > 0)
		{
			damage = static_cast<int32>(static_cast<float>(damage) *
				strongContainer->GetOwner().GetIncomingDamageTakenMultiplier(
					strongContainer->GetCaster(),
					static_cast<SpellDmgClass>(strongContainer->GetSpell().dmgclass())));
		}

		// Apply damage bonus from casters spell power

		// Send event to all subscribers in sight
		std::vector<char> buffer;
		io::VectorSink sink(buffer);
		game::OutgoingPacket packet(sink);

		packet.Start(game::realm_client_packet::PeriodicAuraLog);
		packet
			<< io::write_packed_guid(strongContainer->GetOwner().GetGuid())
			<< io::write_packed_guid(strongContainer->GetCasterId())
			<< io::write<uint32>(strongContainer->GetSpell().id())
			<< io::write<uint32>(GetType())
			<< io::write<uint8>(isCrit)
			<< io::write<uint32>(damage)
			<< io::write<uint32>(school)
			<< io::write<uint32>(0) // Absorbed
			<< io::write<uint32>(0); // Resisted
		packet.Finish();

		strongContainer->GetOwner().ForEachSubscriberInSight([&packet, &buffer](TileSubscriber& subscriber)
			{
				subscriber.SendPacket(packet, buffer, true);
			});

		// Update health
		if (strongContainer->GetOwner().Damage(damage, school, strongContainer->GetCaster(), damage_type::Periodic) > 0)
		{
			if (m_container.GetCaster())
			{
				float threat = static_cast<float>(damage) * m_container.GetSpell().threat_multiplier();
				m_container.GetCaster()->ApplySpellMod(spell_mod_op::Threat, m_container.GetSpellId(), threat);
				strongContainer->GetOwner().threatened(*m_container.GetCaster(), threat);
			}
		}
		else if (m_container.GetCaster())
		{
			// A tick that landed for no health loss - fully mitigated by a ModDamageTakenPct aura,
			// truncated to zero, or negated by immunity - must still put its caster on the victim's
			// threat list, exactly as a swing that deals no damage does in ExecuteAutoAttackSwing().
			// Without this a DoT could tick indefinitely while its caster stayed untargeted.
			strongContainer->GetOwner().threatened(*m_container.GetCaster(), 0.0f);
		}
		
		// Trigger proc events for periodic damage. A critical tick stays a NormalHit: "after a crit"
		// procs react to direct hits only, or effects like Smoldering Wounds would feed themselves.
		if (strongContainer->GetCaster())
		{
			strongContainer->GetCaster()->TriggerProcEvent(spell_proc_flags::DonePeriodicDamage, &strongContainer->GetOwner(), damage, proc_ex_flags::NormalHit, school, false, strongContainer->GetSpell().familyflags());
		}

		strongContainer->GetOwner().TriggerProcEvent(spell_proc_flags::TakenPeriodicDamage, strongContainer->GetCaster(), damage, proc_ex_flags::NormalHit, school, false, strongContainer->GetSpell().familyflags());
	}

	void AuraEffect::HandlePeriodicHeal() const
	{
		int32 heal = GetBasePoints();

		// Apply spell power bonus damage but divide it by number of ticks
		if (m_casterSpellHeal > 0.0f && m_effect.powerbonusfactor() > 0.0f && m_totalTicks > 0)
		{
			heal += static_cast<int32>(m_casterSpellHeal * m_effect.powerbonusfactor() / static_cast<float>(m_totalTicks));
		}

		// The caster's percentage covers the rolled amount and the bonus healing together.
		heal = static_cast<int32>(std::round(static_cast<float>(heal) * m_casterHealingMultiplier));

		const float healingTakenBonus = m_container.GetOwner().GetCalculatedModifierValue(unit_mods::HealingTaken);
		if (m_totalTicks > 0)
		{
			heal += static_cast<int32>(healingTakenBonus / static_cast<float>(m_totalTicks));
		}

		heal = std::max(heal, 0);

		// The target's chance to be crit does not apply to heals, exactly as for direct ones.
		const bool isCrit = RollPeriodicCrit(heal, 0.0f);

		// Heal() applies the owner's healing taken percentage; the log and procs report the same
		// scaled amount so they show what lands.
		const uint32 scaledHeal = m_container.GetOwner().ScaleHealingTaken(static_cast<uint32>(heal));

		// Send event to all subscribers in sight
		std::vector<char> buffer;
		io::VectorSink sink(buffer);
		game::OutgoingPacket packet(sink);

		packet.Start(game::realm_client_packet::PeriodicAuraLog);
		packet
			<< io::write_packed_guid(m_container.GetOwner().GetGuid())
			<< io::write_packed_guid(m_container.GetCasterId())
			<< io::write<uint32>(m_container.GetSpell().id())
			<< io::write<uint32>(GetType())
			<< io::write<uint8>(isCrit)
			<< io::write<uint32>(scaledHeal);
		packet.Finish();

		m_container.GetOwner().ForEachSubscriberInSight([&packet, &buffer](TileSubscriber& subscriber)
			{
				subscriber.SendPacket(packet, buffer, true);
			});

		// Update health
		const int32 effectiveHealing = m_container.GetOwner().Heal(heal, m_container.GetCaster());

		// Periodic healing of a unit under attack generates threat on its attackers and keeps the
		// healer in combat, mirroring direct heals.
		if (GameUnitS* caster = m_container.GetCaster())
		{
			m_container.GetOwner().GenerateHealingThreat(*caster, static_cast<uint32>(std::max<int32>(0, effectiveHealing)));
		}

		// Trigger proc events for periodic healing; a critical tick stays a NormalHit, as for damage
		if (m_container.GetCaster())
		{
			m_container.GetCaster()->TriggerProcEvent(spell_proc_flags::DonePeriodicHeal, &m_container.GetOwner(), scaledHeal, proc_ex_flags::NormalHit, m_container.GetSpell().spellschool(), false, m_container.GetSpell().familyflags());
		}
		m_container.GetOwner().TriggerProcEvent(spell_proc_flags::TakenPeriodicHeal, m_container.GetCaster(), scaledHeal, proc_ex_flags::NormalHit, m_container.GetSpell().spellschool(), false, m_container.GetSpell().familyflags());
	}

	void AuraEffect::HandlePeriodicEnergize()
	{
		int32 powerType = m_effect.miscvaluea();
		if (powerType < 0 || powerType > 2)
		{
			return;
		}

		uint32 power = GetBasePoints();

		// The granted power must not decay for the time before this tick
		m_container.GetOwner().SettleRegeneration();

		uint32 curPower = m_container.GetOwner().Get<uint32>(object_fields::Mana + powerType);
		const uint32 maxPower = m_container.GetOwner().Get<uint32>(object_fields::MaxMana + powerType);
		if (curPower + power > maxPower)
		{
			power = maxPower - curPower;
			curPower = maxPower;
		}
		else
		{
			curPower += power;
		}

		m_container.GetOwner().Set<uint32>(object_fields::Mana + powerType, curPower);

		// Send event to all subscribers in sight
		std::vector<char> buffer;
		io::VectorSink sink(buffer);
		game::OutgoingPacket packet(sink);

		packet.Start(game::realm_client_packet::PeriodicAuraLog);
		packet
			<< io::write_packed_guid(m_container.GetOwner().GetGuid())
			<< io::write_packed_guid(m_container.GetCasterId())
			<< io::write<uint32>(m_container.GetSpell().id())
			<< io::write<uint32>(GetType())
			<< io::write<uint8>(0) // Energizing never crits
			<< io::write<uint32>(power);
		packet.Finish();

		m_container.GetOwner().ForEachSubscriberInSight([&packet, &buffer](TileSubscriber& subscriber)
			{
				subscriber.SendPacket(packet, buffer, true);
			});

	}

	void AuraEffect::HandlePeriodicTriggerSpell() const
	{
		// Resolve the caster who will cast the triggered spell
		SubSpellOrigin origin{ m_container.GetCastSpellMods(), true };
		GameUnitS* caster = m_container.GetCaster();
		if (!caster)
		{
			// The owner casts a spell of its own then: it has no part in the modifiers of the caster who is gone.
			caster = &m_container.GetOwner();
			origin = {};
		}

		SpellTargetMap targetMap;
		if (!BuildTriggerSpellTargetMap(*caster, targetMap))
		{
			WLOG("HandlePeriodicTriggerSpell: No enemy target available for trigger spell " << m_effect.triggerspell());
			return;
		}

		// Cast trigger spell if we know it
		if (const proto::SpellEntry* triggerSpell = m_container.GetOwner().GetProject().spells.getById(m_effect.triggerspell()))
		{
			caster->CastSpell(targetMap, *triggerSpell, 0, true, 0, false, origin);
		}
		else
		{
			WLOG("Failed to cast trigger spell: unknown spell id " << m_effect.triggerspell());
		}
	}

	bool AuraEffect::BuildTriggerSpellTargetMap(const GameUnitS& caster, SpellTargetMap& targetMap) const
	{
		switch (m_effect.targetb())
		{
		case spell_effect_targets::Caster:
			targetMap.SetTargetMap(spell_cast_target_flags::Self);
			break;

		case spell_effect_targets::TargetEnemy:
		case spell_effect_targets::TargetAny:
		case spell_effect_targets::TargetAlly:
			{
				// Stay on the unit the spell was cast at: a channel is bound to its target (it ends when
				// that target dies or despawns), so changing selection mid-channel must not redirect it.
				// Only fall back to the caster's current selection if the spell had no unit target.
				uint64 targetGuid = m_container.GetSpellTargetGuid();
				if (targetGuid == 0)
				{
					targetGuid = caster.Get<uint64>(object_fields::TargetUnit);
				}
				if (targetGuid == 0)
				{
					return false;
				}

				targetMap.SetTargetMap(spell_cast_target_flags::Unit);
				targetMap.SetUnitTarget(targetGuid);
			}
			break;

		default:
			// Fallback: target the caster itself
			targetMap.SetUnitTarget(m_container.GetCasterId());
			break;
		}

		return true;
	}

	void AuraEffect::HandleProcForUnitTarget(GameUnitS& unit)
	{

	}

	void AuraEffect::ForEachProcTarget(const proto::SpellEffect& effect, GameUnitS* instigator, const std::function<bool(GameUnitS&)>& proc)
	{
		uint32 targets = 0;

		switch (effect.targetb())
		{
		case spell_effect_targets::Caster:
			if (m_container.GetCaster())
			{
				proc(*m_container.GetCaster());
			}
			break;

		case spell_effect_targets::Instigator:
			if (instigator)
			{
				proc(*instigator);
			}
			break;

		case spell_effect_targets::TargetAny:
		case spell_effect_targets::TargetEnemy:
		case spell_effect_targets::TargetAlly:
			proc(m_container.GetOwner());
			break;

		case spell_effect_targets::TargetArea:
		case spell_effect_targets::TargetAreaEnemy:
		{
			const float range = effect.radius();
			const Vector3& position = m_container.GetOwner().GetPosition();
			m_container.GetOwner().GetWorldInstance()->GetUnitFinder().FindUnits(Circle(position.x, position.z, range), [&effect, &proc, &targets, this](GameUnitS& unit) -> bool
				{
					// Limit hit targets
					if (m_container.GetSpell().maxtargets() != 0 && targets >= m_container.GetSpell().maxtargets())
					{
						return true;
					}

					if (effect.targetb() == spell_effect_targets::TargetAreaEnemy)
					{
						if (!m_container.GetCaster())
						{
							return true;
						}

						if (m_container.GetCaster()->UnitIsFriendly(unit))
						{
							return true;
						}
					}

					if (proc(unit))
					{
						targets++;
					}
					return true;
				});
		}
		break;
		case spell_effect_targets::NearbyAlly:
		case spell_effect_targets::NearbyEnemy:
		case spell_effect_targets::CasterAreaParty:
		case spell_effect_targets::NearbyParty:
		{
			const float range = effect.radius();
			const Vector3& position = m_container.GetOwner().GetPosition();
			m_container.GetOwner().GetWorldInstance()->GetUnitFinder().FindUnits(Circle(position.x, position.z, range), [&proc, &targets, this](GameUnitS& unit) -> bool
				{
					// Limit hit targets
					if (m_container.GetSpell().maxtargets() != 0 && targets >= m_container.GetSpell().maxtargets())
					{
						return true;
					}

					if (unit.GetGuid() == m_container.GetCasterId())
					{
						if (proc(unit))
						{
							targets++;
						}
						return true;
					}

					if (!m_container.GetCaster())
					{
						return true;
					}

					if (m_container.GetCaster()->IsPlayer())
					{
						auto& casterPlayer = m_container.GetCaster()->AsPlayer();
						if (casterPlayer.GetGroupId() == 0)
						{
							return true;
						}

						if (!unit.IsPlayer() || unit.AsPlayer().GetGroupId() != casterPlayer.GetGroupId())
						{
							return true;
						}
					}

					if (proc(unit))
					{
						targets++;
					}
					return true;
				});
		}
		break;
		}
	}

	void AuraEffect::StartPeriodicTimer() const
	{
		m_tickCountdown.SetEnd(GetAsyncTimeMs() + m_tickInterval);
	}

	void AuraEffect::OnTick()
	{
		// No more ticks
		if (m_maxTicks > 0 &&
			m_tickCount >= m_maxTicks)
		{
			return;
		}

		// Prevent this aura from being deleted. This can happen in the
		// dealDamage-Methods, when a creature dies from that damage.
		auto strongThis = shared_from_this();

		// Increase tick counter
		if (m_maxTicks > 0)
		{
			m_tickCount++;
		}

		static const std::unordered_map<AuraType, std::function<void(AuraEffect&)>> kTickHandlers = {
			{ aura_type::PeriodicDamage,       [](AuraEffect& self){ self.HandlePeriodicDamage(); } },
			{ aura_type::PeriodicHeal,         [](AuraEffect& self){ self.HandlePeriodicHeal(); } },
			{ aura_type::PeriodicEnergize,     [](AuraEffect& self){ self.HandlePeriodicEnergize(); } },
			{ aura_type::PeriodicTriggerSpell, [](AuraEffect& self){ self.HandlePeriodicTriggerSpell(); } },
		};
		const auto tickIt = kTickHandlers.find(GetType());
		if (tickIt != kTickHandlers.end()) { tickIt->second(*this); }

		// Start another tick
		if (m_tickCount < m_maxTicks)
		{
			StartPeriodicTimer();
		}
	}

	AuraType AuraEffect::GetType() const
	{
		return static_cast<AuraType>(m_effect.aura());
	}
}
