// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "spell_cast_context.h"
#include "spell_crit_profile.h"
#include "game/damage_school.h"
#include "math/radian.h"
#include "math/vector3.h"

namespace mmo
{
	namespace proto
	{
		class SpellEffect;
	}

	class GameObjectS;
	class GameUnitS;
	class AuraContainer;

	/// Data packet passed to every free-function spell-effect handler.
	/// The caller (SingleCastState::ApplyEffect) fills this struct before
	/// dispatching so that handlers never need to reach back into
	/// SingleCastState private state.
	struct SpellEffectContext
	{
		/// Access to caster, spell, target, packet sending, world.
		SpellCastContext& castContext;

		/// The individual effect proto being applied this invocation.
		const proto::SpellEffect& effect;

		/// Base-point value pre-calculated by the caller via CalculateBasePoints.
		int32_t basePoints;

		/// Effect target list pre-resolved by the caller via GetEffectTargets.
		std::vector<GameObjectS*>& effectTargets;

		/// Delegate that retrieves (or lazily creates) an AuraContainer for a
		/// unit, mirroring SingleCastState::GetOrCreateAuraContainer without
		/// exposing the private member map.
		std::function<AuraContainer&(GameUnitS&)> getOrCreateAuraContainer;

		/// Delegate that records a target as affected by this cast, mirroring
		/// SingleCastState::MarkAffectedTarget.
		std::function<void(GameObjectS&)> markAffectedTarget;
	};

	/// Distance from the caster at which a Summon effect without a radius places its creatures.
	constexpr float DefaultSummonDistance = 3.0f;

	/// Positions for a Summon effect: count points spread evenly on a circle around the caster,
	/// the first one on the caster's right. Two summons therefore stand on opposite sides.
	/// @param origin The caster's position; the summons share its height.
	/// @param facing The caster's facing.
	/// @param count Number of creatures to place.
	/// @param distance Radius of the circle.
	/// @return One position per creature.
	std::vector<Vector3> SummonPositions(const Vector3& origin, const Radian& facing, int32 count, float distance);

	namespace SpellEffects
	{
		/// Pre-calculates the base-point value for an effect.
		/// Extracted from SingleCastState::CalculateEffectBasePoints so that
		/// handlers can call it without referencing SingleCastState internals.
		int32_t CalculateBasePoints(SpellCastContext& castCtx, const proto::SpellEffect& effect);

		/// Applies the executer's CritDamageBonus spell modifiers to a critical hit multiplier.
		/// The modifiers scale only the bonus part of the crit: a +50% modifier turns a 1.5x crit
		/// into 1.75x and a 2.0x crit into 2.5x. Flat modifiers add percentage points to the bonus.
		/// The crit damage from the executer's attributes is added after the modifiers.
		/// @param executer The unit dealing the critical hit.
		/// @param spellId Id of the spell that crit, used to match the modifiers' family flags.
		/// @param critMultiplier The unmodified crit multiplier (e.g. 1.5).
		/// @returns The modified crit multiplier, never below 1.0.
		float ApplyCritDamageBonus(const GameUnitS& executer, uint32 spellId, float critMultiplier);

		/// Gets the crit chance and multiplier of a spell, attributes and spell modifiers (talents) included.
		/// Melee and ranged damage classes crit like weapon techniques, all others with the spell crit
		/// chance. Heals always use the spell crit chance and double the amount.
		/// @param caster The unit casting the spell.
		/// @param spell The spell that may crit.
		/// @param isHeal Whether the amount is healing instead of damage.
		/// @returns The caster's part of the crit roll.
		SpellCritProfile GetSpellCritProfile(const GameUnitS& caster, const proto::SpellEntry& spell, bool isHeal);

		// ------------------------------------------------------------------ //
		// One free function per handler, named Handle<MethodSuffix>.         //
		// The suffix is the part of the original method name after            //
		// "SpellEffect", except for InternalSpellEffectWeaponDamage which     //
		// maps to HandleInternalWeaponDamage.                                 //
		// ------------------------------------------------------------------ //

		void HandleInstantKill(SpellEffectContext& ctx);
		void HandleDummy(SpellEffectContext& ctx);
		void HandleSchoolDamage(SpellEffectContext& ctx);
		/// Deals school damage like SchoolDamage, then heals the caster for the damage dealt times
		/// the effect's multiplevalue (0 counts as 1.0).
		void HandleHealthLeech(SpellEffectContext& ctx);
		void HandleEnvironmentalDamage(SpellEffectContext& ctx);
		void HandleTeleportUnits(SpellEffectContext& ctx);
		void HandleApplyAura(SpellEffectContext& ctx);
		void HandlePersistentAreaAura(SpellEffectContext& ctx);
		void HandleDrainPower(SpellEffectContext& ctx);
		void HandleHeal(SpellEffectContext& ctx);
		void HandleBind(SpellEffectContext& ctx);
		void HandleQuestComplete(SpellEffectContext& ctx);
		void HandleWeaponDamageNoSchool(SpellEffectContext& ctx);
		void HandleCreateItem(SpellEffectContext& ctx);
		void HandleEnergize(SpellEffectContext& ctx);
		/// Restores basepoints percent of the maximum of the power in miscvaluea to targets using that power.
		void HandleEnergizePct(SpellEffectContext& ctx);
		void HandleWeaponPercentDamage(SpellEffectContext& ctx);
		void HandleOpenLock(SpellEffectContext& ctx);
		void HandleApplyAreaAuraParty(SpellEffectContext& ctx);
		void HandleDispel(SpellEffectContext& ctx);
		void HandleSummon(SpellEffectContext& ctx);
		void HandleSummonPet(SpellEffectContext& ctx);
		/// Tames the creature target of a player caster (GamePlayerS::TameCreature).
		void HandleTameCreature(SpellEffectContext& ctx);
		/// Teaches triggerspell to the player caster's summoned persistent pet.
		void HandleLearnPetSpell(SpellEffectContext& ctx);
		/// Summons the player caster's stored pet of pet entry miscvaluea (0 = the most recent one).
		void HandleSummonPersistentPet(SpellEffectContext& ctx);
		/// Grants the player caster a stored pet of pet entry miscvaluea.
		void HandleGrantPersistentPet(SpellEffectContext& ctx);
		/// Dismisses the player caster's summoned persistent pet.
		void HandleDismissPet(SpellEffectContext& ctx);
		/// Revives the player caster's dead stored pet of pet entry miscvaluea (0 = the most recent
		/// one) at basepoints percent of its health, and summons it.
		void HandleRevivePet(SpellEffectContext& ctx);
		void HandleWeaponDamage(SpellEffectContext& ctx);
		void HandleProficiency(SpellEffectContext& ctx);
		void HandlePowerBurn(SpellEffectContext& ctx);
		void HandleTriggerSpell(SpellEffectContext& ctx);
		void HandleScript(SpellEffectContext& ctx);
		void HandleAddComboPoints(SpellEffectContext& ctx);
		void HandleDuel(SpellEffectContext& ctx);
		void HandleCharge(SpellEffectContext& ctx);
		void HandleAttackMe(SpellEffectContext& ctx);
		void HandleNormalizedWeaponDamage(SpellEffectContext& ctx);
		void HandleStealBeneficialBuff(SpellEffectContext& ctx);
		void HandleInterruptSpellCast(SpellEffectContext& ctx);
		void HandleLearnSpell(SpellEffectContext& ctx);
		/// Unlocks the emote id in miscvaluea for every player target (used by emote scroll items).
		void HandleTeachEmote(SpellEffectContext& ctx);

		/// Learns the profession miscvaluea for player targets or raises its cap to basePoints; first-time learning also teaches SkillEntry.spells.
		/// @param ctx The spell effect context.
		void HandleTradeSkill(SpellEffectContext& ctx);
		void HandleScriptEffect(SpellEffectContext& ctx);
		void HandleDispelMechanic(SpellEffectContext& ctx);
		/// Prompts dead player targets to be revived, restoring an absolute amount of health
		/// (base points) at the cast location once they accept.
		void HandleRevive(SpellEffectContext& ctx);
		/// Like HandleRevive, but base points are treated as a percentage of the target's max health.
		void HandleRevivePct(SpellEffectContext& ctx);
		void HandleKnockBack(SpellEffectContext& ctx);
		void HandleSkill(SpellEffectContext& ctx);
		void HandleTransDoor(SpellEffectContext& ctx);
		void HandleResetAttributePoints(SpellEffectContext& ctx);
		void HandleParry(SpellEffectContext& ctx);
		void HandleBlock(SpellEffectContext& ctx);
		void HandleCriticalBlock(SpellEffectContext& ctx);
		void HandleDodge(SpellEffectContext& ctx);
		void HandleDualWield(SpellEffectContext& ctx);
		void HandleHealPct(SpellEffectContext& ctx);
		void HandleAddExtraAttacks(SpellEffectContext& ctx);
		void HandleResetTalents(SpellEffectContext& ctx);
		/// Switches the target player's active class to the class id in miscvaluea (added at class
		/// level 1 if not yet known). Subject to combat and race-legality checks.
		void HandleChangeClass(SpellEffectContext& ctx);

		/// Internal helper: applies weapon damage in a given school.
		/// Corresponds to SingleCastState::InternalSpellEffectWeaponDamage.
		/// @param basePointsArePct When true, the effect base points are interpreted as a
		///        percentage of the weapon's damage (100 = 100%) instead of a flat bonus.
		void HandleInternalWeaponDamage(SpellEffectContext& ctx, SpellSchool school, bool basePointsArePct = false);

	} // namespace SpellEffects

} // namespace mmo
