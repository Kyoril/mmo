// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

namespace mmo
{
	namespace spell_aura_interrupt_flags
	{
		enum Type
		{
			None = 0x0000000,

			/// Removed when getting hit by a negative spell.
			HitBySpell = 0x00000001,

			/// Removed by any damage.
			Damage = 0x00000002,

			/// Removed on crowd control effect.
			CrowdControl = 0x00000004,

			/// Removed by any movement.
			Move = 0x00000008,

			/// Removed by any turning.
			Turning = 0x00000010,

			/// Removed by entering combat.
			EnterCombat = 0x00000020,

			/// Removed by unmounting.
			NotMounted = 0x00000040,

			/// Removed by entering water (start swimming).
			NotAboveWater = 0x00000080,

			/// Removed by leaving water.
			NotUnderWater = 0x00000100,

			/// Removed by unsheathing.
			NotSheathed = 0x00000200,

			/// Removed when talking to an npc or loot a creature.
			Talk = 0x00000400,

			/// Removed when mining/using/opening/interact with game object.
			Use = 0x00000800,

			/// Removed by attacking.
			Attack = 0x00001000,

			Cast = 0x00002000,

			/// Removed on transformation.
			Transform = 0x00008000,

			/// Removed when mounting.
			Mount = 0x00020000,

			/// Removed when standing up.
			NotSeated = 0x00040000,

			/// Removed when leaving the map.
			ChangeMap = 0x00080000,

			Unattackable = 0x00100000,

			/// Removed when teleported.
			Teleported = 0x00400000,

			/// Removed by entering pvp combat.
			EnterPvPCombat = 0x00800000,

			/// Removed by any direct damage.
			DirectDamage = 0x01000000,

			/// TODO
			NotVictim = (HitBySpell | Damage | DirectDamage)
		};
	}

	typedef spell_aura_interrupt_flags::Type SpellAuraInterruptFlags;

	namespace aura_type
	{
		// WARNING: These values are serialized as raw integers in binary spell data files (spells.data).
		// The numeric assignments MUST NEVER change and entries MUST NEVER be reordered or removed.
		// New aura types must ALWAYS be appended before Count_ with the next sequential value.
		enum Type
		{
			None                  = 0,
			Dummy                 = 1,
			PeriodicHeal          = 2,
			ModAttackSpeed        = 3,
			ModDamageDone         = 4,
			ModDamageTaken        = 5,
			ModHealth             = 6,
			ModMana               = 7,
			ModResistance         = 8,
			PeriodicTriggerSpell  = 9,
			PeriodicEnergize      = 10,
			ModStat               = 11,
			ProcTriggerSpell      = 12,
			PeriodicDamage        = 13,
			ModIncreaseSpeed      = 14,
			ModDecreaseSpeed      = 15,
			ModSpeedAlways        = 16,
			ModSpeedNonStacking   = 17,
			AddFlatModifier       = 18,
			AddPctModifier        = 19,
			ModHealingDone        = 20,
			ModAttackPower        = 21,
			ModHealingTaken       = 22,
			ModDamageDonePct      = 23,
			ModDamageTakenPct     = 24,
			ModRoot               = 25,
			ModSleep              = 26,
			ModStun               = 27,
			ModFear               = 28,
			ModVisibility         = 29,
			ModResistancePct      = 30,
			ModStatPct            = 31,
			ModSpellDamageDone    = 32,
			ModSpellDamageDonePct = 33,
			ModDisorient          = 34,

			/// Grants the target immunity to damage of the school of the aura's spell.
			/// Damage of that school is fully negated, but still reported to clients with
			/// an "immune" flag so the floating combat text can display "Immune".
			DamageImmunity        = 35,

			/// Increases the target's chance to dodge melee attacks. The aura's base points
			/// are treated as a flat percentage (e.g. base points 5 = +5% dodge chance).
			ModDodgeChance        = 36,

			/// Puts the unit into stealth. Visibility to other units is evaluated per
			/// observer (level difference + front cone); party members always see the unit.
			/// This is a separate system from ModVisibility (true invisibility).
			ModStealth            = 37,

			/// Increases the owner's health regeneration per tick by a percentage. The aura's
			/// base points are the percentage (50 = +50%). Accumulated into a cached scalar on
			/// apply and misapply, so the regeneration tick costs one multiply and never walks
			/// the aura list.
			ModHealthRegenPercent = 38,

			/// Increases the owner's regeneration of one power type by a percentage. The
			/// effect's miscvaluea selects the power type (power_type::Type) and the base
			/// points are the percentage. Only positive regeneration is scaled: rage
			/// regenerates by decaying, and scaling that would drain it faster.
			ModPowerRegenPercent  = 39,

			/// Increases every attacker's chance to critically hit this unit. The aura's base
			/// points are flat percentage points (100 = every landed attack crits).
			ModCritChanceTaken    = 40,

			/// Raises the share of the owner's normal mana regeneration that keeps flowing
			/// while it is casting (the five seconds after it last spent mana). The aura's base
			/// points are percentage points added to combat_settings.casting_mana_regen_percent
			/// (10 = +10% of normal regeneration). Accumulated into a cached scalar like
			/// ModHealthRegenPercent.
			ModCastingManaRegenPercent = 41,

			/// Raises (positive) or lowers (negative) the cast time of every spell the owner casts,
			/// channel length included, but not procs. The aura's base points are a percentage
			/// (+30 = cast times x1.30, -20 = x0.80). Several auras add their percentages. Spell
			/// mods only reach the owner's own family-flagged spells, which is why this exists.
			ModCastingSpeedPct = 42,

			/// Scales every heal the owner receives (direct, periodic, percentage and leech heals)
			/// by a percentage on top of the flat ModHealingTaken. The aura's base points are a
			/// percentage (-20 = heals x0.80, +30 = x1.30). Several auras add their percentages;
			/// the multiplier never drops below 0.
			ModHealingTakenPct = 43,

			/// Empowers the owner's persistent pet. miscvaluea picks the stat (pet_stat_kind:
			/// 0 = melee damage, 1 = max health); the aura's base points are a percentage
			/// (+30 = x1.30). Several auras add their percentages. Applied when the pet spawns and
			/// re-applied to the summoned pet when the aura comes or goes (health ratio kept).
			ModPetStatsPct = 44,

			/// While the owner has this aura, the passive spell in the effect's triggerspell is
			/// cast by the owner's persistent pet on itself: right away if a pet is summoned, and
			/// on every later summon. Removing the owner aura removes the spell's aura from the pet.
			PetPassive = 45,

			/// Marks the unit as claimed: while this aura is on it, a spell with an ApplyAura
			/// effect aimed at it by anyone else fails with "Invalid target" instead of applying.
			/// The unit's own casts on itself are not affected. Content uses this to hand a
			/// creature to exactly one player - a quest item that makes a creature follow its
			/// user applies it, so a second use (by that player or by another one) cannot take
			/// the creature over. The aura needs a duration: when its owner never hands the
			/// creature in, the mark has to expire for the creature to become claimable again.
			/// The claim ends the follow it started: when the mark goes and the creature is
			/// following the unit that claimed it, it stops and runs back to its spawn point,
			/// so an abandoned follower is found where it belongs and not halfway across a field.
			PreventAuraApplication = 46,

			/// Drains the owner's Vigor while the aura is on it. Basepoints are Vigor per second.
			/// When Vigor runs out, every aura of this type is removed (this ends Dash).
			DrainVigor = 47,

			/// Adds a flat percentage to the owner's crit chance with auto-attacks and melee
			/// techniques. Basepoints are percentage points (5 = +5%).
			ModMeleeCritChance = 48,

			/// Raises the owner's outgoing melee damage (auto-attacks and weapon techniques) by a
			/// percentage while one of its powers is at or above a threshold. Basepoints are the
			/// percentage (10 = +10%), miscvaluea the power type (spell.h power_type), miscvalueb the
			/// threshold. Evaluated when damage is dealt, so it follows the power with no state.
			ModDamageDonePctAbovePower = 49,

			/// Raises the direct heals and healing ticks the owner casts by a percentage: the rolled
			/// amount together with the bonus healing that reaches it through the power factor.
			/// Basepoints are the percentage (3 = +3%). Several auras add their percentages. Ticks keep
			/// the value the caster had when the effect was applied. HealPct and leech heals are not
			/// affected: they are shares of maximum health and of damage dealt.
			ModHealingDonePct = 50,

			/// Adds percentage points to the multiplier of all the owner's critical hits: auto-attacks,
			/// weapon techniques, spells, heals and ticks (10 = x2.0 becomes x2.1, x1.5 becomes x1.6).
			/// Added to the crit damage from attributes; several auras add up.
			ModCritDamageBonus = 51,

			/// Raises the owner's maximum health by a percentage, after all flat parts. Basepoints are
			/// the percentage (5 = +5%). Several auras add their percentages. Current health does not
			/// rise with it and is capped when the aura goes.
			ModMaxHealthPct = 52,

			/// Raises the rage the owner gains from auto-attacks and from damage taken. Basepoints are
			/// percentage points added to the bonus from attributes (x1.225 becomes x1.275 with 5).
			ModRageGenerationPct = 53,

			/// Raises all periodic damage the owner deals by a percentage while the aura is active, also of
			/// effects which are already running: damage ticks of auras, and what channels, periodic triggers
			/// and spell zones deal on each tick (leeches included). Basepoints are the percentage (10 = +10%).
			/// Several auras add their percentages.
			ModPeriodicDamageDonePct = 54,

			/// Changes how long the owner can hold its breath, in percent of the normal duration (100 = twice as
			/// long, -50 = half as long). Several auras add their percentages. The filled share of the breath stays.
			/// Only players have breath.
			ModMaxBreathPct = 55,

			/// The owner does not need to breathe: no breath bar and no drowning while the aura is on it.
			WaterBreathing = 56,

			/// Changes the owner's swim speed by a percentage (50 = +50%, -30 = -30%). The strongest bonus and the
			/// strongest malus count. Bonuses for running (ModIncreaseSpeed) do not apply in water, general slows do.
			ModSwimSpeed = 57,

			// Add new aura types HERE (append only — never insert above an existing entry).

			Count_,
			Invalid_ = Count_
		};
	}

	typedef aura_type::Type AuraType;
}
