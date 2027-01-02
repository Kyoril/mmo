// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Real implementations of all spell-effect free functions.
// Handlers access SingleCastState state exclusively through SpellEffectContext.

#include "spell_effects.h"

#include "base/clock.h"
#include "game_server/objects/game_item_s.h"
#include "game_server/objects/game_player_s.h"
#include "game_server/item_notify.h"
#include "game_server/objects/game_world_object_s.h"
#include "game_server/spells/aura_container.h"
#include "game_server/spells/charge_path.h"
#include "base/utilities.h"
#include "game/spell_points.h"
#include "game_server/objects/game_creature_s.h"
#include "game_server/world/world_instance.h"
#include "game_server/ai/creature_ai.h"
#include "game_server/pets/pet_manager.h"
#include "math/math_utils.h"
#include "proto_data/trigger_helper.h"

#include "proto_data/project.h"
#include "world/universe.h"

#include <cmath>
#include <algorithm>
#include <limits>

namespace mmo
{
	std::vector<Vector3> SummonPositions(const Vector3& origin, const Radian& facing, const int32 count, const float distance)
	{
		std::vector<Vector3> positions;
		positions.reserve(static_cast<size_t>(std::max(count, 0)));

		// Spread evenly on a circle, starting at the caster's right: two summons stand on
		// opposite sides of the caster, never both in front where the tank is.
		const float start = facing.GetValueRadians() - Pi * 0.5f;
		for (int32 i = 0; i < count; ++i)
		{
			const float angle = start + 2.0f * Pi * static_cast<float>(i) / static_cast<float>(count);
			positions.push_back(origin + FacingToDirection(Radian(angle)) * distance);
		}

		return positions;
	}

	namespace SpellEffects
	{
		int32_t CalculateBasePoints(SpellCastContext& castCtx, const proto::SpellEffect& effect)
		{
			// TODO
			const int32_t comboPoints = 0;

			const proto::SpellEntry& spell = castCtx.GetSpell();
			GameUnitS& executer = castCtx.GetExecutor();

			int32_t level = static_cast<int32_t>(executer.Get<uint32>(object_fields::Level));
			if (level > spell.maxlevel() && spell.maxlevel() > 0)
			{
				level = spell.maxlevel();
			}
			else if (level < spell.baselevel())
			{
				level = spell.baselevel();
			}
			level -= spell.spelllevel();

			// Calculate the damage done
			// Multiply before truncating: fractional per-level factors must accumulate over levels.
			const int32_t basePoints = ScaleSpellPointsByLevel(effect.basepoints(), effect.pointsperlevel(), level);
			const int32_t randomPoints = ScaleSpellPointsByLevel(effect.diesides(), effect.diceperlevel(), level);
			const int32_t comboDamage = static_cast<int32_t>(effect.pointspercombopoint()) * comboPoints;

			std::uniform_int_distribution<int> distribution(effect.basedice(), randomPoints);
			const int32_t randomValue = (effect.basedice() >= randomPoints ? effect.basedice() : distribution(randomGenerator));

			int32_t outBasePoints = basePoints + randomValue + comboDamage;

			// Apply spell base point modifications
			executer.ApplySpellMod(spell_mod_op::AllEffects, spell.id(), outBasePoints);

			if (effect.type() == spell_effects::ApplyAura)
			{
				if (effect.aura() == aura_type::PeriodicDamage ||
					effect.aura() == aura_type::PeriodicHeal)
				{
					executer.ApplySpellMod(spell_mod_op::PeriodicBasePoints, spell.id(), outBasePoints);

					// Also apply damage done bonus for now
					if (effect.aura() == aura_type::PeriodicDamage)
					{
						executer.ApplySpellMod(spell_mod_op::Damage, spell.id(), outBasePoints);
					}
				}
			}

			return outBasePoints;
		}

		float ApplyCritDamageBonus(const GameUnitS& executer, const uint32 spellId, const float critMultiplier)
		{
			float bonusPct = (critMultiplier - 1.0f) * 100.0f;
			executer.ApplySpellMod(spell_mod_op::CritDamageBonus, spellId, bonusPct);
			bonusPct += executer.GetCritDamageBonus();
			return std::max(1.0f, 1.0f + bonusPct / 100.0f);
		}

		/// Crit of spells: the caster's base chance (combat settings and attributes), then its CritChance
		/// modifiers (talents).
		static SpellCritProfile GetMagicCritProfile(const GameUnitS& caster, const uint32 spellId, const float critMultiplier)
		{
			float chance = caster.GetBaseSpellCritChance();
			caster.ApplySpellMod(spell_mod_op::CritChance, spellId, chance);
			return { chance, ApplyCritDamageBonus(caster, spellId, critMultiplier) };
		}

		/// Crit of weapon techniques.
		static SpellCritProfile GetTechniqueCritProfile(const GameUnitS& caster, const uint32 spellId)
		{
			const auto& combatSettings = caster.GetCombatSettings();
			float chance = combatSettings.spell_weapon_default_crit_chance();
			// Only players add their attribute crit: a creature's technique rolls the configured chance.
			if (caster.IsPlayer())
			{
				chance += caster.GetMeleeCritChanceFromAttributes();
			}

			caster.ApplySpellMod(spell_mod_op::CritChance, spellId, chance);

			// Melee crit bonus from ModMeleeCritChance auras (technique hits are melee attacks)
			chance += caster.GetMeleeCritChanceBonus();
			return { chance, ApplyCritDamageBonus(caster, spellId, combatSettings.spell_weapon_crit_multiplier()) };
		}

		SpellCritProfile GetSpellCritProfile(const GameUnitS& caster, const proto::SpellEntry& spell, const bool isHeal)
		{
			if (isHeal)
			{
				return GetMagicCritProfile(caster, spell.id(), 2.0f);
			}

			if (spell.dmgclass() == spell_dmg_class::Melee || spell.dmgclass() == spell_dmg_class::Ranged)
			{
				return GetTechniqueCritProfile(caster, spell.id());
			}

			return GetMagicCritProfile(caster, spell.id(), caster.GetCombatSettings().spell_crit_multiplier());
		}

		void HandleInstantKill(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				return;
			}

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				targetObject->AsUnit().Kill(&ctx.castContext.GetExecutor());
			}
		}

		void HandleDummy(SpellEffectContext& ctx)
		{
			// A dummy effect does nothing by itself. It only records its targets as hit by the
			// spell, so that content can react with an OnSpellHit trigger - a quest item used on a
			// creature. Without this the cast went off and no trigger ever heard of it.
			for (auto* targetObject : ctx.effectTargets)
			{
				if (targetObject != nullptr)
				{
					ctx.markAffectedTarget(*targetObject);
				}
			}
		}

		/// Applies the percentages of the caster to the damage of a spell hit, those on periodic damage included.
		/// A tick is rounded once after all of them, like the ticks of damage auras: small ticks would lose
		/// small percentages completely otherwise. Direct hits are cut off after every step.
		/// @param damage The damage before unit_mods::Damage.
		/// @param multiplier Further percentages as a factor.
		static uint32 ApplyDamageDonePercentages(const SpellEffectContext& ctx, const uint32 damage, const float multiplier)
		{
			const GameUnitS& executer = ctx.castContext.GetExecutor();
			const float modified = executer.CalculateModifiedValue(unit_mods::Damage, static_cast<float>(damage));
			if (ctx.castContext.IsPeriodicTick())
			{
				return static_cast<uint32>(std::max(0.0f, std::round(modified * multiplier * executer.GetPeriodicDamageDoneMultiplier())));
			}

			return static_cast<uint32>(static_cast<float>(static_cast<uint32>(modified)) * multiplier);
		}

		/// Applies the percentages of the caster to a weapon damage roll, those on periodic damage included, and cuts
		/// it off once after all of them. Cutting off the roll itself would lose small percentages on weak weapons.
		/// @param rolledDamage The roll before unit_mods::Damage, with its fraction.
		static uint32 ApplyWeaponDamageDonePercentages(const SpellEffectContext& ctx, const float rolledDamage)
		{
			const GameUnitS& executer = ctx.castContext.GetExecutor();
			float damage = executer.CalculateModifiedValue(unit_mods::Damage, rolledDamage) * executer.GetPowerThresholdDamageMultiplier();
			if (ctx.castContext.IsPeriodicTick())
			{
				damage *= executer.GetPeriodicDamageDoneMultiplier();
			}

			return static_cast<uint32>(std::max(0.0f, damage));
		}

		/// Deals the effect's school damage to one unit (immunity, modifiers, crit, block, threat,
		/// combat log and procs). Shared by SchoolDamage and HealthLeech.
		/// @returns The damage actually dealt to the target; 0 if it was immune or took nothing.
		static uint32 DealSchoolDamage(SpellEffectContext& ctx, GameUnitS& unitTarget)
		{
			const proto::SpellEntry& spell = ctx.castContext.GetSpell();
			GameUnitS& executer = ctx.castContext.GetExecutor();

			// If the target is immune to this spell's damage school, report the immunity to
			// clients (so the floating combat text shows "Immune") and skip damage entirely.
			if (unitTarget.IsImmuneToSchool(spell.spellschool()))
			{
				executer.SpellDamageLog(unitTarget.GetGuid(), 0, spell.spellschool(), DamageFlags::Immune, spell);
				return 0;
			}

			// TODO: Miss chance and resists.
			uint32 damageAmount = std::max<int32_t>(0, ctx.basePoints);
			executer.ApplySpellMod(spell_mod_op::Damage, spell.id(), damageAmount);

			// Add the flat spell damage through the power factor, without its percentages: those follow
			// below for the whole damage.
			const float flatSpellDamage = executer.GetModifierValue(unit_mods::SpellDamage, unit_mod_type::BaseValue)
				+ executer.GetModifierValue(unit_mods::SpellDamage, unit_mod_type::TotalValue);
			if (flatSpellDamage > 0.0f && ctx.effect.powerbonusfactor() > 0.0f)
			{
				damageAmount += static_cast<uint32>(flatSpellDamage * ctx.effect.powerbonusfactor());
			}

			// Apply Damage mods, then the SpellDamage percentages.
			damageAmount = ApplyDamageDonePercentages(ctx, damageAmount,
				executer.GetModifierValue(unit_mods::SpellDamage, unit_mod_type::BasePct)
				* executer.GetModifierValue(unit_mods::SpellDamage, unit_mod_type::TotalPct));

			// Roll for a critical hit: the caster's part, then the victim's own vulnerability
			// (ModCritChanceTaken), added last so the caster's percentage modifiers do not
			// scale it — the same order as the weapon-damage spells below. School damage always
			// uses the spell crit chance, whatever the spell's damage class.
			const SpellCritProfile critProfile = GetMagicCritProfile(executer, spell.id(), executer.GetCombatSettings().spell_crit_multiplier());
			const float critChance = Clamp(critProfile.chance + unitTarget.GetCritChanceTakenBonus(), 0.0f, 100.0f);

			bool isCrit = false;
			if (critChance > 0.0f)
			{
				std::uniform_real_distribution critDistribution(0.0f, 100.0f);
				if (critDistribution(randomGenerator) < critChance)
				{
					isCrit = true;
					damageAmount = static_cast<uint32>(static_cast<float>(damageAmount) * critProfile.multiplier);
				}
			}

			// Roll for a block. Only physical damage from the front can be blocked; the helper
			// returns no block for other schools, so this is a no-op for magical spells.
			uint32 blockedDamage = 0;
			const BlockResult block = unitTarget.RollMeleeBlock(executer, static_cast<SpellSchool>(spell.spellschool()), damageAmount);
			if (block.blocked)
			{
				blockedDamage = block.blockedAmount;
				damageAmount -= blockedDamage;
				unitTarget.OnBlock();
			}

			damageAmount = static_cast<uint32>(static_cast<float>(damageAmount) * unitTarget.GetIncomingDamageTakenMultiplier(&executer, static_cast<SpellDmgClass>(spell.dmgclass())));

			const uint32 dealt = static_cast<uint32>(std::max<int32>(0, unitTarget.Damage(damageAmount, spell.spellschool(), &executer, damage_type::MagicalAbility)));
			if (dealt > 0)
			{
				float threat = static_cast<float>(damageAmount) * spell.threat_multiplier();
				executer.ApplySpellMod(spell_mod_op::Threat, spell.id(), threat);
				unitTarget.threatened(executer, threat);
			}

			uint8 damageFlags = DamageFlags::None;
			if (isCrit) damageFlags |= DamageFlags::Crit;
			if (block.blocked) damageFlags |= DamageFlags::Block;

			// Log spell damage to client
			executer.SpellDamageLog(unitTarget.GetGuid(), damageAmount, spell.spellschool(), static_cast<DamageFlags>(damageFlags), spell, blockedDamage);

			// Trigger proc events for spell damage. Crits carry CriticalHit so "on critical
			// strike" procs (procexflags) can fire.
			const uint32 procEx = proc_ex_flags::NormalHit | (isCrit ? proc_ex_flags::CriticalHit : 0);
			executer.TriggerProcEvent(spell_proc_flags::DoneSpellMagicDmgClassNeg, &unitTarget, damageAmount, procEx, spell.spellschool(), false, spell.familyflags());
			unitTarget.TriggerProcEvent(spell_proc_flags::TakenSpellMagicDmgClassNeg, &executer, damageAmount, procEx, spell.spellschool(), false, spell.familyflags());

			return dealt;
		}

		void HandleSchoolDamage(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			const proto::SpellEntry& spell = ctx.castContext.GetSpell();
			GameUnitS& executer = ctx.castContext.GetExecutor();

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				auto& unitTarget = targetObject->AsUnit();

				DealSchoolDamage(ctx, unitTarget);
			}
		}

		void HandleHealthLeech(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			const proto::SpellEntry& spell = ctx.castContext.GetSpell();
			GameUnitS& executer = ctx.castContext.GetExecutor();

			// multiplevalue is the share of the damage dealt that heals the caster; 0 means unset (1.0).
			const float ratio = ctx.effect.multiplevalue() > 0.0f ? ctx.effect.multiplevalue() : 1.0f;

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				const uint32 dealt = DealSchoolDamage(ctx, targetObject->AsUnit());
				const uint32 healingAmount = static_cast<uint32>(static_cast<float>(dealt) * ratio);
				if (healingAmount == 0)
				{
					continue;
				}

				const int32 effectiveHealing = executer.Heal(healingAmount, &executer);
				if (effectiveHealing <= 0)
				{
					continue;
				}

				const uint32 spellId = spell.id();
				const uint32 healed = static_cast<uint32>(effectiveHealing);
				ctx.castContext.SendPacketFromCaster(
					[&executer, spellId, healed](game::OutgoingPacket& out_packet)
					{
						out_packet.Start(game::realm_client_packet::SpellHealLog);
						out_packet
							<< io::write_packed_guid(executer.GetGuid())
							<< io::write_packed_guid(executer.GetGuid())
							<< io::write<uint32>(spellId)
							<< io::write<uint32>(healed)
							<< io::write<uint8>(0);
						out_packet.Finish();
					});
			}
		}

		void HandleEnvironmentalDamage(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			const proto::SpellEntry& spell = ctx.castContext.GetSpell();
			GameUnitS& executer = ctx.castContext.GetExecutor();

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				auto& unitTarget = targetObject->AsUnit();

				// Environmental damage uses base points as a percentage of max HP
				const uint32 maxHealth = unitTarget.GetMaxHealth();
				uint32 damageAmount = static_cast<uint32>(std::ceil(static_cast<float>(maxHealth) * static_cast<float>(ctx.basePoints) / 100.0f));
				if (damageAmount < 1)
				{
					damageAmount = 1;
				}

				// Apply as physical damage (school from spell). Damage a unit takes from its surroundings
				// is cast by the unit itself; it is no attack, so it names no instigator (a player would
				// otherwise fight themselves).
				GameUnitS* instigator = &unitTarget != &executer ? &executer : nullptr;
				const DamageType damageType = instigator ? damage_type::PhysicalAbility : damage_type::Environmental;
				const uint32 actualDamage = unitTarget.Damage(damageAmount, spell.spellschool(), instigator, damageType);

				// Out of combat a unit regenerates about as fast as a hazard hurts it, which would make
				// standing in a fire harmless.
				if (actualDamage > 0)
				{
					constexpr GameTime regenPause = 3000;
					unitTarget.PauseHealthRegeneration(GetAsyncTimeMs() + regenPause);
				}

				// Determine environmental damage type from miscvaluea (0=Fall, 1=Drowning, 2=Lava, 3=Fire)
				const auto envDamageType = static_cast<EnvironmentalDamageType>(ctx.effect.miscvaluea());

				// Send environmental damage log to the target's net watcher
				unitTarget.EnvironmentalDamageLog(unitTarget.GetGuid(), actualDamage, envDamageType);
			}
		}

		void HandleTeleportUnits(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			const proto::SpellEntry& spell = ctx.castContext.GetSpell();
			GameUnitS& executer = ctx.castContext.GetExecutor();

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				auto& unitTarget = targetObject->AsUnit();
				uint32 targetMap;
				Vector3 targetLocation;
				Radian targetRotation;

				switch (ctx.effect.targetb())
				{
				case spell_effect_targets::DatabaseLocation:
					targetMap = spell.targetmap();
					targetLocation = { spell.targetx(), spell.targety(), spell.targetz() };
					targetRotation = { spell.targeto() };
					break;
				case spell_effect_targets::CasterLocation:
					targetMap = ctx.castContext.GetWorldInstance()->GetMapId();
					targetLocation = executer.GetPosition();
					targetRotation = executer.GetFacing();
					break;
				case spell_effect_targets::Home:
					targetMap = executer.GetBindMap();
					targetLocation = executer.GetBindPosition();
					targetRotation = executer.GetBindFacing();
					break;
				default:
					WLOG("Unsupported teleport target location value for spell " << spell.id());
					return;
				}

				if (targetMap != ctx.castContext.GetWorldInstance()->GetMapId())
				{
					WLOG("TODO: Teleport to different map is not yet implemented!");
				}
				else
				{
					unitTarget.TeleportOnMap(targetLocation, targetRotation);
				}
			}
		}

		void HandleApplyAura(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			const proto::SpellEntry& spell = ctx.castContext.GetSpell();
			GameUnitS& executer = ctx.castContext.GetExecutor();

			if (ctx.effectTargets.empty())
			{
				WLOG("No targets found for spell " << spell.id() << " [" << spell.name() << "] effect " << ctx.effect.index());
				return;
			}

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);
				auto& unitTarget = targetObject->AsUnit();

				// Threaten target on aura application if the target is not ourself
				if (unitTarget.GetGuid() != executer.GetGuid())
				{
					unitTarget.threatened(executer, 0.0f);
				}

				auto& container = ctx.getOrCreateAuraContainer(unitTarget);
				container.AddAuraEffect(ctx.effect, ctx.basePoints);
			}
		}

		void HandlePersistentAreaAura(SpellEffectContext& ctx)
		{
			GameUnitS& executer = ctx.castContext.GetExecutor();
			WorldInstance* world = ctx.castContext.GetWorldInstance();
			const proto::SpellEntry& spell = ctx.castContext.GetSpell();
			if (!world)
			{
				return;
			}

			if (ctx.effect.radius() <= 0.0f || spell.duration() <= 0)
			{
				ELOG("PersistentAreaAura effect of spell " << spell.id() << " needs a radius and a spell duration");
				return;
			}

			// The zone goes where the spell was aimed: a ground location, else under the unit
			// target (a boss marks the ground under a player), else under the caster.
			Vector3 position = executer.GetPosition();
			const SpellTargetMap& target = ctx.castContext.GetTarget();
			if (target.HasDestTarget())
			{
				target.GetDestLocation(position.x, position.y, position.z);
			}
			else if (const GameUnitS* unitTarget = ctx.castContext.FindUnitByGuid(target.GetUnitTarget()))
			{
				position = unitTarget->GetPosition();
			}

			// The zone lives for the spell duration, which Duration spell mods change like a summon's.
			// SpellZoneStart carries this modified duration, so the client's visual lasts as long.
			int32 duration = spell.duration();
			executer.ApplySpellMod(spell_mod_op::Duration, spell.id(), duration);
			duration = std::max(duration, 1);

			world->CreateSpellZone(executer, spell.id(), ctx.effect.triggerspell(), position, ctx.effect.radius(),
				static_cast<GameTime>(duration), static_cast<GameTime>(std::max(ctx.effect.amplitude(), 0)));
		}

		void HandleDrainPower(SpellEffectContext& /*ctx*/) {}

		void HandleHeal(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			const proto::SpellEntry& spell = ctx.castContext.GetSpell();
			GameUnitS& executer = ctx.castContext.GetExecutor();

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);
				auto& unitTarget = targetObject->AsUnit();

				// TODO: Miss chance and resists.
				uint32 healingAmount = std::max<int32_t>(0, ctx.basePoints);

				// Add spell power to heal
				const float spellHealing = executer.GetFlatHealingDone();
				if (spellHealing > 0.0f && ctx.effect.powerbonusfactor() > 0.0f)
				{
					healingAmount += static_cast<uint32>(spellHealing * ctx.effect.powerbonusfactor());
				}

				// The healer's percentage covers the rolled amount and the bonus healing together.
				healingAmount = static_cast<uint32>(std::round(static_cast<float>(healingAmount) * executer.GetSpellHealingMultiplier(spell.id())));

				const float healingTakenBonus = unitTarget.GetCalculatedModifierValue(unit_mods::HealingTaken);
				if (healingTakenBonus > 0.0f || -healingTakenBonus < healingAmount)
				{
					healingAmount += static_cast<uint32>(healingTakenBonus);
				}
				else
				{
					healingAmount = 0;
				}

				const SpellCritProfile critProfile = GetSpellCritProfile(executer, spell, true);
				const float critChance = Clamp(critProfile.chance, 0.0f, 100.0f);

				bool isCrit = false;
				if (critChance > 0.0f)
				{
					std::uniform_real_distribution<float> critDistribution(0.0f, 100.0f);
					if (critDistribution(randomGenerator) < critChance)
					{
						// Crit heal (double healing amount, scaled by CritDamageBonus modifiers)
						healingAmount = static_cast<uint32>(static_cast<float>(healingAmount) * critProfile.multiplier);
						isCrit = true;
					}
				}

				// Heal() applies the target's healing taken percentage; combat text and procs report
				// the same scaled amount so they show what lands.
				const uint32 scaledHealing = unitTarget.ScaleHealingTaken(healingAmount);
				const int32 effectiveHealing = unitTarget.Heal(healingAmount, &executer);

				// Healing a unit that is under attack generates threat on its attackers and pulls
				// the healer into combat, just like dealing damage would.
				unitTarget.GenerateHealingThreat(executer, static_cast<uint32>(std::max<int32>(0, effectiveHealing)));

				uint32 procFlags = proc_ex_flags::NormalHit;
				if (isCrit)
				{
					procFlags |= proc_ex_flags::CriticalHit;
				}

				// Trigger proc events for healing
				executer.TriggerProcEvent(spell_proc_flags::DoneSpellMagicDmgClassPos, &unitTarget, scaledHealing, procFlags, spell.spellschool(), false, spell.familyflags());
				unitTarget.TriggerProcEvent(spell_proc_flags::TakenSpellMagicDmgClassPos, &executer, scaledHealing, procFlags, spell.spellschool(), false, spell.familyflags());

				const uint32 spellId = spell.id();
				ctx.castContext.SendPacketFromCaster(
					[&unitTarget, &executer, spellId, scaledHealing, isCrit](game::OutgoingPacket& out_packet)
					{
						out_packet.Start(game::realm_client_packet::SpellHealLog);
						out_packet
							<< io::write_packed_guid(unitTarget.GetGuid())
							<< io::write_packed_guid(executer.GetGuid())
							<< io::write<uint32>(spellId)
							<< io::write<uint32>(scaledHealing)
							<< io::write<uint8>(isCrit);
						out_packet.Finish();
					});
			}
		}

		void HandleBind(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);
				auto& unitTarget = targetObject->AsUnit();
				unitTarget.SetBinding(
					unitTarget.GetWorldInstance()->GetMapId(),
					unitTarget.GetPosition(),
					unitTarget.GetFacing());
			}
		}

		void HandleQuestComplete(SpellEffectContext& /*ctx*/) {}

		void HandleWeaponDamageNoSchool(SpellEffectContext& ctx)
		{
			HandleInternalWeaponDamage(ctx, SpellSchool::Normal);
		}

		void HandleCreateItem(SpellEffectContext& ctx)
		{
			// Get item entry
			const auto* item = ctx.castContext.GetExecutor().GetProject().items.getById(ctx.effect.itemtype());
			if (!item)
			{
				ELOG("Could not find item by id " << ctx.effect.itemtype());
				return;
			}

			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			const proto::SpellEntry& spell = ctx.castContext.GetSpell();

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsPlayer())
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);
				auto& playerTarget = targetObject->AsPlayer();

				const int32_t itemCount = ctx.basePoints;
				if (itemCount <= 0)
				{
					WLOG("Effect base points of spell " << spell.id() << " resulted in <= 0, so no items could be created");
					return;
				}

				std::map<uint16, uint16> addedBySlot;
				const InventoryChangeFailure result = playerTarget.GetInventory().CreateItems(*item, itemCount, &addedBySlot);
				if (result != inventory_change_failure::Okay)
				{
					ELOG("Failed to add item: " << result);
					return;
				}

				// Let the player (and their group) know about the created items: one notification per
				// created stack, even if it was split across several inventory slots. The client only
				// uses the push for chat output, so the first slot stands for the whole stack.
				if (const auto push = AggregateAddedItems(addedBySlot))
				{
					playerTarget.OnItemAdded(push->slot, push->amount, false, true);
				}
			}
		}

		/// Adds power to a unit, up to its maximum, and logs what it gained to clients.
		static void EnergizeUnit(SpellEffectContext& ctx, GameUnitS& unitTarget, const int32 powerType, uint32 power)
		{
			GameUnitS& executer = ctx.castContext.GetExecutor();
			const uint32 spellId = ctx.castContext.GetSpell().id();

			// Nothing settles an idle unit: without this, the rage granted here would decay for all the
			// time the unit has stood around before.
			unitTarget.SettleRegeneration();

			uint32 curPower = unitTarget.Get<uint32>(object_fields::Mana + powerType);
			const uint32 maxPower = unitTarget.Get<uint32>(object_fields::MaxMana + powerType);
			if (curPower + power > maxPower)
			{
				power = maxPower - curPower;
				curPower = maxPower;
			}
			else
			{
				curPower += power;
			}

			unitTarget.Set<uint32>(object_fields::Mana + powerType, curPower);

			ctx.castContext.SendPacketFromCaster(
				[&unitTarget, &executer, spellId, powerType, power](game::OutgoingPacket& out_packet)
				{
					out_packet.Start(game::realm_client_packet::SpellEnergizeLog);
					out_packet
						<< io::write_packed_guid(unitTarget.GetGuid())
						<< io::write_packed_guid(executer.GetGuid())
						<< io::write<uint32>(spellId)
						<< io::write<uint32>(powerType)
						<< io::write<uint32>(power);
					out_packet.Finish();
				});
		}

		void HandleEnergize(SpellEffectContext& ctx)
		{
			int32_t powerType = ctx.effect.miscvaluea();
			if (powerType < 0 || powerType > 2)
			{
				return;
			}

			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);
				EnergizeUnit(ctx, targetObject->AsUnit(), powerType, static_cast<uint32>(ctx.basePoints));
			}
		}

		void HandleEnergizePct(SpellEffectContext& ctx)
		{
			const int32 powerType = ctx.effect.miscvaluea();
			if (powerType < power_type::Mana || powerType > power_type::Energy)
			{
				return;
			}

			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			const uint64 percent = static_cast<uint64>(Clamp(ctx.basePoints, 0, 100));
			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);

				// Every unit has a maximum for rage and energy, whether it uses them or not: the power
				// type tells which one is real.
				auto& unitTarget = targetObject->AsUnit();
				if (unitTarget.GetPowerType() != static_cast<uint32>(powerType) || unitTarget.GetMaxPower() == 0)
				{
					continue;
				}

				// A small pool gets at least one point
				const uint64 power = percent > 0 ? std::max<uint64>(1, unitTarget.GetMaxPower() * percent / 100) : 0;
				EnergizeUnit(ctx, unitTarget, powerType, static_cast<uint32>(power));
			}
		}

		void HandleWeaponPercentDamage(SpellEffectContext& ctx)
		{
			HandleInternalWeaponDamage(ctx, static_cast<SpellSchool>(ctx.castContext.GetSpell().spellschool()), true);
		}

		void HandleOpenLock(SpellEffectContext& ctx)
		{
			GamePlayerS* playerCaster = ctx.castContext.GetPlayerExecutor();
			if (!playerCaster)
			{
				WLOG("Only players can open locks!");
				return;
			}

			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			const uint32 spellLockTypeId = static_cast<uint32>(ctx.effect.miscvaluea());

			for (auto* targetObject : ctx.effectTargets)
			{
				if (targetObject->IsWorldObject())
				{
					// Symmetric lock matching: a lock-specific spell only opens objects with that
					// lock type, and unlocked objects (lock 0) only accept the generic open spell
					// (miscvaluea 0). Otherwise e.g. the instant door spell could open chests.
					const uint32 objectLockTypeId = targetObject->AsObject().Get<uint32>(object_fields::LockEntry);
					if (objectLockTypeId != spellLockTypeId)
					{
						WLOG("OpenLock: lock type mismatch — spell requires " << spellLockTypeId << ", object has " << objectLockTypeId);
						continue;
					}

					targetObject->AsObject().UseUnlocked(*playerCaster);
				}
			}
		}

		void HandleApplyAreaAuraParty(SpellEffectContext& /*ctx*/) {}

		void HandleDispel(SpellEffectContext& /*ctx*/) {}

		void HandleSummon(SpellEffectContext& ctx)
		{
			GameUnitS& executer = ctx.castContext.GetExecutor();
			WorldInstance* world = ctx.castContext.GetWorldInstance();
			if (!world)
			{
				return;
			}

			const uint32 entryId = ctx.effect.summonunit() != 0 ? ctx.effect.summonunit() : static_cast<uint32>(ctx.effect.miscvaluea());
			const proto::UnitEntry* unitEntry = executer.GetProject().units.getById(entryId);
			if (!unitEntry)
			{
				ELOG("Summon effect of spell " << ctx.castContext.GetSpell().id() << " names unknown creature entry " << entryId);
				return;
			}

			const std::vector<Vector3> positions = SummonPositions(
				executer.GetPosition(), executer.GetFacing(), std::max(1, ctx.basePoints),
				ctx.effect.radius() > 0.0f ? ctx.effect.radius() : DefaultSummonDistance);
			// The summons live for the spell duration, which Duration spell mods change like an aura's.
			int32 duration = ctx.castContext.GetSpell().duration();
			// A negative mod must not turn a timed summon into a permanent one (0 = no despawn).
			if (duration > 0)
			{
				executer.ApplySpellMod(spell_mod_op::Duration, ctx.castContext.GetSpell().id(), duration);
				duration = std::max(duration, 1);
			}
			const uint32 despawnMs = duration > 0 ? static_cast<uint32>(duration) : 0;

			// The summons join the caster's fight: the caster's victim, or the unit the spell was cast at.
			std::weak_ptr<GameUnitS> weakAggroTarget;
			if (GameUnitS* victim = executer.GetVictim())
			{
				weakAggroTarget = std::static_pointer_cast<GameUnitS>(victim->shared_from_this());
			}
			else if (GameUnitS* unitTarget = ctx.castContext.FindUnitByGuid(ctx.castContext.GetTarget().GetUnitTarget()); unitTarget && unitTarget != &executer)
			{
				weakAggroTarget = std::static_pointer_cast<GameUnitS>(unitTarget->shared_from_this());
			}

			std::weak_ptr<GameUnitS> weakOwner = std::static_pointer_cast<GameUnitS>(executer.shared_from_this());
			const float facing = executer.GetFacing().GetValueRadians();

			// Same deferral as the SummonCreature trigger action: spawning must not happen inside the
			// world update tick, which is where creature AI casts its spells.
			world->GetUniverse().Post([world, unitEntry, positions, facing, despawnMs, weakOwner, weakAggroTarget]()
				{
					for (const Vector3& position : positions)
					{
						auto summon = world->CreateTemporaryCreature(*unitEntry, position, facing, 0.0f);
						if (!summon)
						{
							continue;
						}
						summon->ClearFieldChanges();
						summon->SetGrantsKillRewards(false);

						// The summon fights for whoever called it: its damage is the caster's own
						// work when the kill rewards are handed out.
						summon->SetSummonOwner(weakOwner.lock());
						if (const auto summonOwner = weakOwner.lock())
						{
							summon->SetOwnerGuid(summonOwner->GetGuid());
						}

						GameCreatureS* summonPtr = summon.get();
						summon->killed.connect([world, weakOwner, summonPtr](GameUnitS* /*killer*/)
							{
								if (const auto owner = weakOwner.lock())
								{
									owner->RaiseTrigger(trigger_event::OnSummonedUnitDied, summonPtr);
									return;
								}

								world->RaiseInstanceTrigger(trigger_event::OnSummonedUnitDied, summonPtr);
							});

						world->AddGameObject(*summon);
						if (despawnMs > 0)
						{
							summon->TriggerDespawnTimer(despawnMs);
						}

						if (const auto target = weakAggroTarget.lock(); target && target->IsAlive())
						{
							summon->threatened(*target, 1.0f);
						}
					}
				});
		}

		void HandleSummonPet(SpellEffectContext& ctx)
		{
			GameUnitS& executer = ctx.castContext.GetExecutor();
			WorldInstance* world = ctx.castContext.GetWorldInstance();
			if (!world)
			{
				return;
			}

			const proto::SpellEntry& spell = ctx.castContext.GetSpell();
			const uint32 entryId = ctx.effect.summonunit() != 0 ? ctx.effect.summonunit() : static_cast<uint32>(ctx.effect.miscvaluea());
			const proto::UnitEntry* unitEntry = executer.GetProject().units.getById(entryId);
			if (!unitEntry)
			{
				ELOG("SummonPet effect of spell " << spell.id() << " names unknown creature entry " << entryId);
				return;
			}

			const uint32 count = static_cast<uint32>(std::max(1, ctx.basePoints));
			const uint32 group = GetSummonPetGroup(ctx.effect, spell.id());
			const uint32 maxCount = GetSummonPetMaxCount(ctx.effect, count);
			const auto policy = static_cast<pet_limit_policy::Type>(ctx.effect.pet_limit_policy());
			const auto levelSource = static_cast<pet_level_source::Type>(ctx.effect.pet_level_source());

			const std::vector<Vector3> positions = SummonPositions(
				executer.GetPosition(), executer.GetFacing(), static_cast<int32>(count),
				ctx.effect.radius() > 0.0f ? ctx.effect.radius() : DefaultSummonDistance);
			// Duration spell mods change the pets' lifetime like an aura's (Swarm Lore).
			int32 duration = spell.duration();
			if (duration > 0)
			{
				// A negative mod must not turn a timed summon into a permanent one (0 = no despawn).
				executer.ApplySpellMod(spell_mod_op::Duration, spell.id(), duration);
				duration = std::max(duration, 1);
			}
			const uint32 despawnMs = duration > 0 ? static_cast<uint32>(duration) : 0;

			std::weak_ptr<GameUnitS> weakOwner = std::static_pointer_cast<GameUnitS>(executer.shared_from_this());
			const float facing = executer.GetFacing().GetValueRadians();

			// Deferred like HandleSummon: spawning must not happen inside the world update tick.
			world->GetUniverse().Post([world, unitEntry, positions, facing, despawnMs, weakOwner, group, maxCount, policy, levelSource]()
				{
					// The owner may have died, left the world or been destroyed since the cast. Its
					// world is only touched while the owner is still in it, which keeps it alive.
					const std::shared_ptr<GameUnitS> owner = weakOwner.lock();
					if (!owner || owner->GetWorldInstance() != world || !owner->IsAlive())
					{
						return;
					}

					PetManager& pets = owner->GetPets();
					for (const Vector3& position : positions)
					{
						if (pets.CanAddToGroup(group, maxCount, policy) != pet_result::Ok)
						{
							break;
						}

						auto pet = world->CreateTemporaryCreature(*unitEntry, position, facing, 0.0f);
						if (!pet)
						{
							continue;
						}

						// The pet keeps its own faction template: owner-aware friendliness makes it
						// act with its owner's faction.
						pet->SetGrantsKillRewards(false);
						pet->SetSummonOwner(owner);
						pet->SetOwnerGuid(owner->GetGuid());
						pet->SetPetGroup(group);
						pet->SetLevel(ResolvePetLevel(levelSource, *owner, *unitEntry));
						pet->ClearFieldChanges();

						world->AddGameObject(*pet);
						pets.AddTemporaryPet(*pet, group, maxCount, policy);

						if (despawnMs > 0)
						{
							pet->TriggerDespawnTimer(despawnMs);
						}

						if (CreatureAI* ai = pet->GetAI())
						{
							ai->EnterPetMode(*owner);
						}
					}
				});
		}

		void HandleTameCreature(SpellEffectContext& ctx)
		{
			auto* player = dynamic_cast<GamePlayerS*>(&ctx.castContext.GetExecutor());
			if (!player)
			{
				return;
			}

			for (GameObjectS* target : ctx.effectTargets)
			{
				if (auto* creature = dynamic_cast<GameCreatureS*>(target))
				{
					ctx.markAffectedTarget(*creature);
					player->TameCreature(*creature);
					return;
				}
			}

			// Players and objects cannot be tamed.
			player->NotifyPetResult(pet_result::NotTamable);
		}

		void HandleLearnPetSpell(SpellEffectContext& ctx)
		{
			auto* player = dynamic_cast<GamePlayerS*>(&ctx.castContext.GetExecutor());
			if (!player)
			{
				return;
			}

			const uint32 spellId = ctx.effect.triggerspell();
			if (spellId == 0)
			{
				ELOG("LearnPetSpell effect of spell " << ctx.castContext.GetSpell().id() << " has no trigger spell");
				return;
			}

			player->LearnPetSpell(spellId);
		}

		void HandleSummonPersistentPet(SpellEffectContext& ctx)
		{
			if (auto* player = dynamic_cast<GamePlayerS*>(&ctx.castContext.GetExecutor()))
			{
				player->SummonStoredPet(static_cast<uint32>(std::max(0, ctx.effect.miscvaluea())));
			}
		}

		void HandleGrantPersistentPet(SpellEffectContext& ctx)
		{
			// Granted to the effect's player targets, not the caster: a trainer may bind a pet to the
			// player it casts on. A self-targeted effect still grants to a casting player.
			const uint32 petEntry = static_cast<uint32>(std::max(0, ctx.effect.miscvaluea()));
			for (auto* targetObject : ctx.effectTargets)
			{
				if (auto* player = dynamic_cast<GamePlayerS*>(targetObject))
				{
					ctx.markAffectedTarget(*player);
					player->GrantPersistentPet(petEntry);
				}
			}
		}

		void HandleDismissPet(SpellEffectContext& ctx)
		{
			if (auto* player = dynamic_cast<GamePlayerS*>(&ctx.castContext.GetExecutor()))
			{
				player->DismissPersistentPet(false);
			}
		}

		void HandleRevivePet(SpellEffectContext& ctx)
		{
			if (auto* player = dynamic_cast<GamePlayerS*>(&ctx.castContext.GetExecutor()))
			{
				const uint32 healthPercent = ctx.basePoints > 0 ? static_cast<uint32>(ctx.basePoints) : 100;
				player->RevivePet(static_cast<uint32>(std::max(0, ctx.effect.miscvaluea())), healthPercent);
			}
		}

		void HandleWeaponDamage(SpellEffectContext& ctx)
		{
			HandleInternalWeaponDamage(ctx, static_cast<SpellSchool>(ctx.castContext.GetSpell().spellschool()));
		}

		void HandleProficiency(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			// Get proficiency ID from the effect's miscvaluea field
			const uint32 proficiencyId = ctx.effect.miscvaluea();
			if (proficiencyId == 0)
			{
				WLOG("Spell " << ctx.castContext.GetSpell().id() << " has Proficiency effect with no proficiency ID");
				return;
			}

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);
				auto& unitTarget = targetObject->AsUnit();

				// Add the proficiency by ID
				unitTarget.AddProficiency(proficiencyId);
			}
		}

		void HandlePowerBurn(SpellEffectContext& /*ctx*/) {}

		void HandleTriggerSpell(SpellEffectContext& ctx)
		{
			const uint32 triggerSpellId = ctx.effect.triggerspell();
			if (!triggerSpellId)
			{
				ELOG("TriggerSpell effect has no trigger spell set for spell " << ctx.castContext.GetSpell().id());
				return;
			}

			GameUnitS& executer = ctx.castContext.GetExecutor();

			const proto::SpellEntry* triggerSpell = executer.GetProject().spells.getById(triggerSpellId);
			if (!triggerSpell)
			{
				ELOG("Unable to find trigger spell " << triggerSpellId << " referenced by spell " << ctx.castContext.GetSpell().id());
				return;
			}

			// Roll the proc chance taken from the casting spell. A value of 0 is treated
			// as "always proc" so designers only need to set a proc chance when they
			// actually want a chance-based trigger.
			const uint32 procChance = ctx.castContext.GetSpell().procchance();
			if (procChance > 0 && procChance < 100)
			{
				std::uniform_real_distribution<float> distribution(0.0f, 100.0f);
				if (distribution(randomGenerator) > static_cast<float>(procChance))
				{
					// Failed the proc chance roll - nothing happens.
					return;
				}
			}

			// Determine the target for the triggered spell. If the effect resolved to a
			// unit target other than the caster we forward it (so offensive triggers can
			// hit the original victim); otherwise we cast it on the caster itself, which
			// covers self-buffs like energy/health restoration.
			SpellTargetMap targetMap;
			GameUnitS* triggerTarget = nullptr;
			for (auto* targetObject : ctx.effectTargets)
			{
				if (targetObject->IsUnit())
				{
					triggerTarget = &targetObject->AsUnit();
					break;
				}
			}

			if (triggerTarget && triggerTarget != &executer)
			{
				targetMap.SetUnitTarget(triggerTarget->GetGuid());
				targetMap.SetTargetMap(spell_cast_target_flags::Unit);
			}
			else
			{
				targetMap.SetTargetMap(spell_cast_target_flags::Self);
			}

			ctx.markAffectedTarget(executer);

			// Defer the triggered cast to avoid re-entering the spell cast pipeline while
			// the current effect is still being applied. This mirrors how aura procs
			// trigger their spells.
			WorldInstance* worldInstance = executer.GetWorldInstance();
			if (!worldInstance)
			{
				return;
			}

			// A known spell (a passive talent rank) that is unlearned before the deferred cast runs must not
			// leave its triggered aura behind: GameUnitS::RemoveSpell already cleaned up what it triggered.
			const uint32 sourceSpellId = ctx.castContext.GetSpell().id();
			const bool sourceKnown = executer.HasSpell(sourceSpellId);

			auto strongCaster = std::static_pointer_cast<GameUnitS>(executer.shared_from_this());
			const SubSpellOrigin origin{ executer.GetCastSpellMods(), ctx.castContext.IsPeriodicTick() };
			worldInstance->GetUniverse().Post([strongCaster, targetMap, triggerSpell, sourceSpellId, sourceKnown, origin]()
				{
					if (sourceKnown && !strongCaster->HasSpell(sourceSpellId))
					{
						return;
					}

					strongCaster->CastSpell(targetMap, *triggerSpell, 0, true, 0, false, origin);
				});
		}

		void HandleScript(SpellEffectContext& /*ctx*/) {}

		void HandleAddComboPoints(SpellEffectContext& /*ctx*/) {}

		void HandleDuel(SpellEffectContext& /*ctx*/) {}

		void HandleCharge(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			GameUnitS& executer = ctx.castContext.GetExecutor();

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);
				auto& unitTarget = targetObject->AsUnit();

				const Vector3 target = GetChargeDestination(executer, unitTarget);

				// For player controlled units this notifies the client first and only starts
				// the movement once the client acknowledged the charge; AI units start moving
				// immediately.
				executer.StartCharge(target, 35.0f, executer.GetMeleeReach() * 0.8f);
			}
		}

		void HandleAttackMe(SpellEffectContext& /*ctx*/) {}

		void HandleNormalizedWeaponDamage(SpellEffectContext& ctx)
		{
			HandleInternalWeaponDamage(ctx, static_cast<SpellSchool>(ctx.castContext.GetSpell().spellschool()));
		}

		void HandleStealBeneficialBuff(SpellEffectContext& /*ctx*/) {}

		void HandleInterruptSpellCast(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			const proto::SpellEntry& spell = ctx.castContext.GetSpell();

			// The lockout is the spell's duration. Interrupts create no aura, so the Duration spell
			// mod (e.g. Silencing Glyph) has to be applied here rather than in the aura container.
			GameTime lockoutDuration = spell.duration();
			if (lockoutDuration != 0)
			{
				ctx.castContext.GetExecutor().ApplySpellMod(spell_mod_op::Duration, spell.id(), lockoutDuration);
			}

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				// Interrupt spell cast (and apply cooldown)
				targetObject->AsUnit().CancelCast(spell_interrupt_flags::Interrupt, lockoutDuration);
			}
		}

		void HandleLearnSpell(SpellEffectContext& ctx)
		{
			const uint32 spellId = ctx.effect.triggerspell();
			if (!spellId)
			{
				ELOG("No spell index to learn set for spell id " << ctx.castContext.GetSpell().id());
				return;
			}

			// Look for spell
			const auto* spell = ctx.castContext.GetExecutor().GetProject().spells.getById(spellId);
			if (!spell)
			{
				ELOG("Unknown spell index to learn set for spell id " << ctx.castContext.GetSpell().id() << ": " << spellId);
				return;
			}

			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);
				auto& unitTarget = targetObject->AsUnit();
				unitTarget.AddSpell(spellId);
			}
		}

		void HandleTeachEmote(SpellEffectContext& ctx)
		{
			const uint32 emoteId = ctx.effect.miscvaluea();
			if (!emoteId)
			{
				ELOG("No emote id to teach set for spell id " << ctx.castContext.GetSpell().id());
				return;
			}

			// Look for emote
			if (ctx.castContext.GetExecutor().GetProject().emotes.getById(emoteId) == nullptr)
			{
				ELOG("Unknown emote id to teach set for spell id " << ctx.castContext.GetSpell().id() << ": " << emoteId);
				return;
			}

			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			for (auto* targetObject : ctx.effectTargets)
			{
				if (targetObject->GetTypeId() != ObjectTypeId::Player)
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);
				static_cast<GamePlayerS&>(targetObject->AsUnit()).AddEmote(emoteId);
			}
		}

		void HandleTradeSkill(SpellEffectContext& ctx)
		{
			const proto::Project& project = ctx.castContext.GetExecutor().GetProject();
			const uint32 skillId = static_cast<uint32>(ctx.effect.miscvaluea());
			const proto::SkillEntry* skill = project.skills.getById(skillId);
			if (!skill)
			{
				ELOG("TradeSkill effect of spell " << ctx.castContext.GetSpell().id() << " references unknown skill " << skillId);
				return;
			}

			if (ctx.basePoints <= 0)
			{
				WLOG("TradeSkill effect of spell " << ctx.castContext.GetSpell().id() << " has no skill cap");
				return;
			}

			const uint16 cap = static_cast<uint16>(std::min<int32>(ctx.basePoints, std::numeric_limits<uint16>::max()));
			for (auto* targetObject : ctx.effectTargets)
			{
				if (targetObject->GetTypeId() != ObjectTypeId::Player)
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);
				auto& player = static_cast<GamePlayerS&>(targetObject->AsUnit());
				const auto result = player.GetTradeSkills().LearnOrRaise(skillId, cap);
				if (result == TradeSkillBook::LearnResult::Unchanged)
				{
					continue;
				}

				if (result == TradeSkillBook::LearnResult::Learned)
				{
					for (const uint32 spellId : skill->spells())
					{
						player.AddSpell(spellId, true);
					}
				}

				player.tradeSkillLearned(skillId);
			}
		}

		void HandleScriptEffect(SpellEffectContext& /*ctx*/) {}

		void HandleDispelMechanic(SpellEffectContext& /*ctx*/) {}

		namespace
		{
			/// Shared implementation for the Revive / RevivePct effects. Prompts every dead player
			/// target to accept a revival; on acceptance (handled by the owning connection) the
			/// target is teleported to the cast location and restored to @p computeHealth health.
			/// @param usePercent When true, base points are a percentage of the target's max health.
			void HandleReviveInternal(SpellEffectContext& ctx, bool usePercent)
			{
				if (ctx.effectTargets.empty())
				{
					return;
				}

				SpellCastContext& castContext = ctx.castContext;
				GameUnitS& executer = castContext.GetExecutor();

				// Capture the location the spell was cast at — this is where accepted targets are teleported to.
				const WorldInstance* world = castContext.GetWorldInstance();
				if (!world)
				{
					return;
				}

				const uint32 mapId = world->GetMapId();
				const Vector3 castPosition = executer.GetPosition();
				const Radian castFacing = executer.GetFacing();
				const uint32 spellId = castContext.GetSpell().id();
				const uint64 casterGuid = executer.GetGuid();

				for (auto* targetObject : ctx.effectTargets)
				{
					if (!targetObject->IsUnit())
					{
						continue;
					}

					GameUnitS& unitTarget = targetObject->AsUnit();

					// Revival is player-only and only valid while the target is dead. NPCs and living
					// units are silently skipped here (the cast-level validation already rejects the
					// common single-target cases; this guards multi-target / AoE revival).
					if (!unitTarget.IsPlayer() || unitTarget.IsAlive())
					{
						continue;
					}

					NetUnitWatcherS* watcher = unitTarget.GetNetUnitWatcher();
					if (!watcher)
					{
						continue;
					}

					// Resolve the absolute amount of health to restore on acceptance.
					uint32 reviveHealth;
					if (usePercent)
					{
						const uint32 maxHealth = unitTarget.Get<uint32>(object_fields::MaxHealth);
						const int32 pct = std::clamp<int32>(ctx.basePoints, 0, 100);
						reviveHealth = static_cast<uint32>(static_cast<uint64>(maxHealth) * pct / 100);
					}
					else
					{
						reviveHealth = static_cast<uint32>(std::max<int32>(0, ctx.basePoints));
					}

					// Always restore at least 1 health so the target does not arrive dead again.
					reviveHealth = std::max<uint32>(1, reviveHealth);

					ctx.markAffectedTarget(*targetObject);
					watcher->OnReviveOffer(casterGuid, spellId, reviveHealth, mapId, castPosition, castFacing);
				}
			}
		}

		void HandleRevive(SpellEffectContext& ctx)
		{
			HandleReviveInternal(ctx, false);
		}

		void HandleRevivePct(SpellEffectContext& ctx)
		{
			HandleReviveInternal(ctx, true);
		}

		void HandleKnockBack(SpellEffectContext& /*ctx*/) {}

		void HandleSkill(SpellEffectContext& /*ctx*/) {}

		void HandleTransDoor(SpellEffectContext& /*ctx*/) {}

		void HandleResetAttributePoints(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				WLOG("Unable to resolve effect unit target!");
				return;
			}

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);

				if (const std::shared_ptr<GamePlayerS> playerTarget = std::dynamic_pointer_cast<GamePlayerS>(targetObject->AsUnit().shared_from_this()))
				{
					DLOG("Resetting attribute points for player!");
					playerTarget->ResetAttributePoints();
				}
				else
				{
					WLOG("Target is not a player character!");
				}
				break; // Only process first unit target, matching original GetEffectUnitTarget behavior
			}
		}

		void HandleParry(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);
				auto& unitTarget = targetObject->AsUnit();
				unitTarget.NotifyCanParry(unitTarget.MeetsWeaponRequirement(ctx.castContext.GetSpell()));
			}
		}

		void HandleBlock(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);
				auto& unitTarget = targetObject->AsUnit();
				unitTarget.NotifyCanBlock(unitTarget.MeetsWeaponRequirement(ctx.castContext.GetSpell()));
			}
		}

		void HandleCriticalBlock(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);
				auto& unitTarget = targetObject->AsUnit();
				unitTarget.NotifyCanCriticalBlock(unitTarget.MeetsWeaponRequirement(ctx.castContext.GetSpell()));
			}
		}

		void HandleDodge(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);
				auto& unitTarget = targetObject->AsUnit();
				unitTarget.NotifyCanDodge(unitTarget.MeetsWeaponRequirement(ctx.castContext.GetSpell()));
			}
		}

		void HandleDualWield(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);
				auto& unitTarget = targetObject->AsUnit();
				unitTarget.NotifyCanDualWield(unitTarget.MeetsWeaponRequirement(ctx.castContext.GetSpell()));
			}
		}

		void HandleHealPct(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			const proto::SpellEntry& spell = ctx.castContext.GetSpell();
			GameUnitS& executer = ctx.castContext.GetExecutor();

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);
				auto& unitTarget = targetObject->AsUnit();

				// TODO: Do real calculation including crit chance, miss chance, resists, etc.
				int32_t basePoints = ctx.basePoints;
				if (basePoints <= 0 || basePoints > 100)
				{
					WLOG("Spell " << spell.id() << " has invalid base points for spell Effect HealPct: " << basePoints << ". Will be clamped to 1-100.");
					return;
				}

				basePoints = Clamp(basePoints, 1, 100);

				const uint32 healAmount = static_cast<uint32>(floor(static_cast<float>(unitTarget.GetMaxHealth()) * (static_cast<float>(basePoints) / 100.0f)));
				const int32 effectiveHealing = unitTarget.Heal(healAmount, &executer);

				// Healing a unit under attack generates threat on its attackers and pulls the healer into combat.
				unitTarget.GenerateHealingThreat(executer, static_cast<uint32>(std::max<int32>(0, effectiveHealing)));

				// TODO: Heal log to show healing numbers at the clients
			}
		}

		void HandleAddExtraAttacks(SpellEffectContext& ctx)
		{
			const int32_t numAttacks = ctx.basePoints;
			if (numAttacks <= 0)
			{
				WLOG("Unable to perform extra attacks, because base points of spell " << ctx.castContext.GetSpell().id() << " rolled for " << numAttacks << " but have to be >= 1");
				return;
			}

			GameUnitS& executer = ctx.castContext.GetExecutor();
			for (int32_t i = 0; i < numAttacks; ++i)
			{
				ctx.markAffectedTarget(executer);
				executer.OnAttackSwing();
			}
		}

		void HandleResetTalents(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				ELOG("Failed to cast spell effect: Unable to resolve effect targets");
				return;
			}

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);

				if (targetObject->IsPlayer())
				{
					targetObject->AsPlayer().ResetTalents();
				}
				else
				{
					WLOG("Target is not a player character!");
				}
			}
		}

		void HandleChangeClass(SpellEffectContext& ctx)
		{
			if (ctx.effectTargets.empty())
			{
				WLOG("ChangeClass: unable to resolve effect target");
				return;
			}

			const uint32 targetClassId = static_cast<uint32>(ctx.effect.miscvaluea());

			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				ctx.markAffectedTarget(*targetObject);

				if (targetObject->IsPlayer())
				{
					targetObject->AsPlayer().ChangeClass(targetClassId);
				}
				else
				{
					WLOG("ChangeClass target is not a player character!");
				}
			}
		}

		// Applies a single weapon-damage roll against one unit target. Caster-side
		// values are recomputed per target so each victim gets an independent roll.
		static void ApplyWeaponDamageSingleTarget(SpellEffectContext& ctx, SpellSchool school, bool basePointsArePct, GameUnitS& unitTarget)
		{
			ctx.markAffectedTarget(unitTarget);

			auto& executer = ctx.castContext.GetExecutor();
			const proto::SpellEntry& spell = ctx.castContext.GetSpell();
			const uint32 casterLevel = executer.Get<uint32>(object_fields::Level);
			const int32_t bonus = ctx.basePoints;
			const auto& combatSettings = executer.GetCombatSettings();

			// Auto-attack spells (AutoRepeat) use the full melee combat table and send
			// AttackerStateUpdate (white damage text) instead of SpellDamageLog (yellow).
			const bool isAutoAttack = (spell.attributes(1) & spell_attributes_b::AutoRepeat) != 0;

			// Determine the swinging hand. Auto-attacks may be driven by the off-hand swing timer,
			// in which case the weapon damage range is sourced from the off-hand weapon and reduced
			// by the configurable off-hand damage multiplier.
			// Techniques pick their hand per effect: miscvaluea 1 hits with the off-hand weapon, which
			// is scaled by the same off-hand multiplier as an off-hand swing. 0 stays main hand.
			const bool isOffhandEffect = !isAutoAttack && ctx.effect.miscvaluea() == 1;
			const WeaponAttack swingHand = isAutoAttack
				? executer.GetCurrentAutoAttackType()
				: (isOffhandEffect ? weapon_attack::OffhandAttack : weapon_attack::BaseAttack);
			const bool isOffhandSwing = (swingHand == weapon_attack::OffhandAttack);

			// Without a usable (non-broken) off-hand weapon an off-hand effect has nothing to hit with.
			if (isOffhandEffect && !executer.HasUsableOffhandWeapon())
			{
				return;
			}

			// Source the weapon damage range. Auto-attacks and off-hand effects use the hand's
			// weapon; other weapon-damage abilities keep using the main-hand MinDamage/MaxDamage
			// object fields.
			float minDamage, maxDamage;
			if (isAutoAttack || isOffhandEffect)
			{
				executer.GetAutoAttackDamageRange(swingHand, minDamage, maxDamage);
			}
			else
			{
				minDamage = executer.Get<float>(object_fields::MinDamage);
				maxDamage = executer.Get<float>(object_fields::MaxDamage);
			}

			const float offhandMultiplier = isOffhandSwing ? combatSettings.offhand_damage_multiplier() : 1.0f;

			// Rolls the base weapon damage for this swing. When the effect base points are a
			// percentage (WeaponPercentDamage) the rolled weapon damage is scaled by that
			// percentage; otherwise the base points are added as a flat bonus (WeaponDamage).
			// Off-hand swings additionally scale the rolled weapon damage by the off-hand multiplier.
			auto scaleWeaponDamage = [&](const float weaponDamage) -> float
			{
				if (basePointsArePct)
				{
					return weaponDamage * (static_cast<float>(bonus) / 100.0f) * offhandMultiplier;
				}

				return (weaponDamage + static_cast<float>(bonus)) * offhandMultiplier;
			};
			auto rollBaseWeaponDamage = [&]() -> float
			{
				std::uniform_real_distribution<float> distribution(minDamage, maxDamage + 1.0f);
				return scaleWeaponDamage(distribution(randomGenerator));
			};
			if (isAutoAttack)
			{
				// Roll the full melee combat table for the swinging hand
				const MeleeAttackOutcome outcome = executer.RollMeleeOutcomeAgainst(unitTarget, swingHand);

				// Calculate base weapon damage with the damage mods
				uint32 totalDamage = ApplyWeaponDamageDonePercentages(ctx, rollBaseWeaponDamage());

				// An average normal hit of this hand, through the same multipliers: the reference the
				// swing's rage is measured against.
				const float averageDamage = executer.CalculateModifiedValue(unit_mods::Damage, scaleWeaponDamage((minDamage + maxDamage) * 0.5f)) *
					executer.GetPowerThresholdDamageMultiplier();

				// LeftSwing flags the swing as an off-hand attack so the client can react accordingly.
				uint32 hitInfo = isOffhandSwing ? hit_info::LeftSwing : hit_info::NormalSwing;
				uint32 victimState = victim_state::Normal;
				bool hit = true;

				switch (outcome)
				{
				case melee_attack_outcome::Crit:
					hitInfo |= hit_info::CriticalHit;
					totalDamage = static_cast<uint32>(totalDamage * executer.GetAutoAttackCritMultiplier());
					break;

				case melee_attack_outcome::Crushing:
					hitInfo |= hit_info::Crushing;
					totalDamage = static_cast<uint32>(totalDamage * combatSettings.crushing_damage_multiplier());
					break;

				case melee_attack_outcome::Glancing:
					hitInfo |= hit_info::Glancing;
					{
						const int32_t skillDiff = unitTarget.GetMaxSkillValueForLevel(unitTarget.GetLevel()) - executer.GetMaxSkillValueForLevel(casterLevel);
						float damageReduction = std::min(combatSettings.glancing_max_reduction(), static_cast<float>(skillDiff) * combatSettings.glancing_reduction_per_skill_diff());
						float glancingMod = 1.0f - (damageReduction / 100.0f);
						totalDamage = static_cast<uint32>(totalDamage * glancingMod);
					}
					break;

				case melee_attack_outcome::Miss:
					hitInfo |= hit_info::Miss;
					victimState = victim_state::Normal;
					hit = false;
					totalDamage = 0;
					break;

				case melee_attack_outcome::Parry:
					hitInfo |= hit_info::Miss;
					victimState = victim_state::Parry;
					hit = false;
					totalDamage = 0;
					break;

				case melee_attack_outcome::Dodge:
					hitInfo |= hit_info::Miss;
					victimState = victim_state::Dodge;
					hit = false;
					totalDamage = 0;
					break;

				case melee_attack_outcome::Normal:
					break;

				default:
					break;
				}

				// If the target is immune to this weapon's damage school, negate the swing entirely
				// but still report it so the client can display an "Immune" floating combat text.
				if (hit && unitTarget.IsImmuneToSchool(school))
				{
					hitInfo |= hit_info::Immune;
					victimState = victim_state::IsImmune;
					hit = false;
					totalDamage = 0;
				}

				// Check for block after hit determination (physical, front attacks only).
				uint32 blockedDamage = 0;
				if (hit)
				{
					const BlockResult block = unitTarget.RollMeleeBlock(executer, static_cast<SpellSchool>(school), totalDamage);
					if (block.blocked)
					{
						blockedDamage = block.blockedAmount;
						totalDamage -= blockedDamage;

						hitInfo |= hit_info::Block;
						victimState = victim_state::Blocks;

						unitTarget.OnBlock();
					}
				}

				// Rage is measured before armor, so the target's armor does not change it.
				const uint32 damageBeforeArmor = hit ? totalDamage : 0;

				// Apply armor reduction for physical damage
				if (hit && totalDamage > 0 && school == spell_school::Normal)
				{
					totalDamage = unitTarget.CalculateArmorReducedDamage(casterLevel, totalDamage);
				}

				// Apply spell mods
				if (hit && totalDamage > 0)
				{
					executer.ApplySpellMod(spell_mod_op::Damage, spell.id(), totalDamage);
					totalDamage = static_cast<uint32>(static_cast<float>(totalDamage) * unitTarget.GetIncomingDamageTakenMultiplier(&executer, spell_dmg_class::Melee));
				}

				// Deal damage
				uint32 absorbedDamage = 0;
				if (hit && totalDamage > 0)
				{
					if (unitTarget.Damage(totalDamage, school, &executer, damage_type::AttackSwing) > 0)
					{
						unitTarget.threatened(executer, static_cast<float>(totalDamage));
					}
				}
				else
				{
					// A swing that dealt no damage (miss, dodge, parry, immune, fully blocked)
					// must still engage the target in combat. Generate zero threat so the victim
					// is added to its threat list and enters combat.
					unitTarget.threatened(executer, 0.0f);
				}

				// Trigger defense events
				if (outcome == melee_attack_outcome::Parry)
				{
					unitTarget.OnParry();
				}
				else if (outcome == melee_attack_outcome::Dodge)
				{
					unitTarget.OnDodge();
				}

				// Send melee damage packet (white text) instead of SpellDamageLog (yellow text)
				executer.SendAttackerStateUpdate(unitTarget.GetGuid(), hitInfo, victimState, totalDamage, school, absorbedDamage, 0, blockedDamage);

				// Generate rage relative to the hand's weapon potential
				if (damageBeforeArmor > 0)
				{
					executer.GainAutoAttackRage(swingHand, static_cast<float>(damageBeforeArmor), averageDamage);
				}

				// Trigger melee auto-attack proc events. Misses, dodges and parries raise them too,
				// without a hit flag, so "after you dodge" procs can react (see AuraContainer::HandleProc).
				const bool avoided = outcome == melee_attack_outcome::Miss || outcome == melee_attack_outcome::Dodge || outcome == melee_attack_outcome::Parry;
				if (hit || avoided)
				{
					uint32 procEx = 0;
					if (!hit)
					{
						procEx |= outcome == melee_attack_outcome::Miss ? proc_ex_flags::MissHit : 0;
					}
					else if (hitInfo & hit_info::CriticalHit)
					{
						procEx |= proc_ex_flags::CriticalHit;
					}
					else
					{
						procEx |= proc_ex_flags::NormalHit;
					}

					if (victimState == victim_state::Dodge)
					{
						procEx |= proc_ex_flags::Dodge;
					}
					else if (victimState == victim_state::Parry)
					{
						procEx |= proc_ex_flags::Parry;
					}
					else if (victimState == victim_state::Blocks)
					{
						procEx |= proc_ex_flags::Block;
					}

					// Flag off-hand swings so procs that care about the swinging hand can react.
					const SpellProcFlags attackerProcFlags = isOffhandSwing
						? static_cast<SpellProcFlags>(spell_proc_flags::DoneMeleeAutoAttack | spell_proc_flags::DoneOffhandAttack)
						: spell_proc_flags::DoneMeleeAutoAttack;

					executer.TriggerProcEvent(attackerProcFlags, &unitTarget, totalDamage, procEx, school, false);
					unitTarget.TriggerProcEvent(spell_proc_flags::TakenMeleeAutoAttack, &executer, totalDamage, procEx, school, false);
				}
			}
			else
			{
				// Regular weapon damage spell (e.g., Heroic Strike, Mortal Strike)
				// Uses simplified crit roll and SpellDamageLog

				// If the target is immune to this weapon's damage school, report the immunity to
				// clients (so the floating combat text shows "Immune") and skip damage entirely.
				if (unitTarget.IsImmuneToSchool(school))
				{
					executer.SpellDamageLog(unitTarget.GetGuid(), 0, school, DamageFlags::Immune, spell);
					return;
				}

				// Calculate damage between minimum and maximum damage with the damage mods
				uint32 totalDamage = ApplyWeaponDamageDonePercentages(ctx, rollBaseWeaponDamage());

				// Physical damage is reduced by armor
				if (school == spell_school::Normal)
				{
					totalDamage = unitTarget.CalculateArmorReducedDamage(casterLevel, totalDamage);
				}

				executer.ApplySpellMod(spell_mod_op::Damage, spell.id(), totalDamage);

				// Weapon damage always crits as a technique, whatever the spell's damage class. The
				// target's own vulnerability (ModCritChanceTaken) comes last: HandleSchoolDamage and the
				// melee attack table apply it the same way.
				const SpellCritProfile critProfile = GetTechniqueCritProfile(executer, spell.id());
				const float critChance = Clamp(critProfile.chance + unitTarget.GetCritChanceTakenBonus(), 0.0f, 100.0f);
				std::uniform_real_distribution critDistribution(0.0f, 100.0f);

				bool isCrit = false;
				if (critDistribution(randomGenerator) < critChance)
				{
					isCrit = true;
					totalDamage = static_cast<uint32>(static_cast<float>(totalDamage) * critProfile.multiplier);
				}

				// Roll for a block (physical front attacks only) — reduces the post-crit damage by a flat amount.
				uint32 blockedDamage = 0;
				const BlockResult block = unitTarget.RollMeleeBlock(executer, static_cast<SpellSchool>(school), totalDamage);
				if (block.blocked)
				{
					blockedDamage = block.blockedAmount;
					totalDamage -= blockedDamage;
					unitTarget.OnBlock();
				}

				totalDamage = static_cast<uint32>(static_cast<float>(totalDamage) * unitTarget.GetIncomingDamageTakenMultiplier(&executer, spell_dmg_class::Melee));

				uint8 damageFlags = DamageFlags::None;
				if (isCrit) damageFlags |= DamageFlags::Crit;
				if (block.blocked) damageFlags |= DamageFlags::Block;

				// Log spell damage to client
				if (unitTarget.Damage(totalDamage, school, &executer, damage_type::PhysicalAbility) > 0)
				{
					float threat = static_cast<float>(totalDamage) * spell.threat_multiplier();
					executer.ApplySpellMod(spell_mod_op::Threat, spell.id(), threat);
					unitTarget.threatened(executer, threat);
				}
				executer.SpellDamageLog(unitTarget.GetGuid(), totalDamage, school, static_cast<DamageFlags>(damageFlags), spell, blockedDamage);

				// Trigger proc events for spell damage
				const uint32 procEx = proc_ex_flags::NormalHit | (isCrit ? proc_ex_flags::CriticalHit : 0);
				// An off-hand technique hit also counts as an off-hand attack (Frenzy)
				const SpellProcFlags doneFlags = isOffhandEffect
					? static_cast<SpellProcFlags>(spell_proc_flags::DoneSpellMeleeDmgClass | spell_proc_flags::DoneOffhandAttack)
					: static_cast<SpellProcFlags>(spell_proc_flags::DoneSpellMeleeDmgClass);
				executer.TriggerProcEvent(doneFlags, &unitTarget, totalDamage, procEx, spell.spellschool(), false, spell.familyflags());
				unitTarget.TriggerProcEvent(spell_proc_flags::TakenSpellMeleeDmgClass, &executer, totalDamage, procEx, spell.spellschool(), false, spell.familyflags());
			}
		}

		void HandleInternalWeaponDamage(SpellEffectContext& ctx, SpellSchool school, bool basePointsArePct)
		{
			if (ctx.effectTargets.empty())
			{
				return;
			}

			// Apply weapon damage to every resolved unit target. Single-target weapon
			// spells resolve to exactly one unit; multi-target target types (such as
			// TargetSecondaryEnemy or cleave-style area targets) resolve to several,
			// and each victim takes a full, independent weapon-damage roll.
			for (auto* targetObject : ctx.effectTargets)
			{
				if (!targetObject->IsUnit())
				{
					continue;
				}

				ApplyWeaponDamageSingleTarget(ctx, school, basePointsArePct, targetObject->AsUnit());
			}
		}

	} // namespace SpellEffects

} // namespace mmo
