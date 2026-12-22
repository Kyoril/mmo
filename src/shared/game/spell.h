#pragma once

#include "base/typedefs.h"

#include <map>

namespace mmo
{
	namespace spell_facing_flags
	{
		enum Type
		{
			None = 0,

			TargetInFront = 1 << 0,

			BehindTarget = 1 << 1,
		};
	}

	namespace power_type
	{
		enum Type
		{
			/// The most common one, mobs actually have this or rage.
			Mana,

			/// This is what warriors use to cast their spells.
			Rage,

			/// Used by rogues to do their spells.
			Energy,

			///
			Health,

			Count_,
			Invalid_ = Count_
		};
	}

	typedef power_type::Type PowerType;

	namespace spell_mechanic
	{
		enum Type
		{
			None = 0,

			Charm,
			Disorient,
			Disarm,
			Distract,
			Fear,
			Root,
			Silence,
			Sleep,
			Snare,
			Stun,
			Freeze,
			Knockout,
			Bleed,
			Polymorph,
			Banish,
			Shield,
			Mount,
			Daze,

			Count_
		};
	}

	typedef spell_mechanic::Type SpellMechanic;

	namespace spell_power_bonus_type
	{
		enum Type
		{
			None = 0,

			SpellDamage = 1,

			AttackPower = 2
		};
	}

	typedef spell_power_bonus_type::Type SpellPowerBonusType;

	namespace spell_cast_target_flags
	{
		enum Type
		{
			Self = 0x00000000,

			Unit = 0x00000002,

			Item = 0x00000010,

			SourceLocation = 0x00000020,

			DestLocation = 0x00000040,

			Object = 0x00000800,

			TradeItem = 0x0000100,

			String = 0x0000200,

			Corpse = 0x0000400
		};
	}

	typedef spell_cast_target_flags::Type SpellCastTargetFlags;

	namespace spell_cooldown_flags
	{
		enum Type
		{
			None = 0,

			/// Spell cooldown starts when the cast starts instead of when cast succeeds.
			StartOnCastStart = 1 << 0,

			// Bit (1 << 1) was formerly UseGlobalCooldown. It is intentionally left reserved so
			// old data that still has the bit set does not get reinterpreted as NoGlobalCooldown.

			/// Spell is NOT affected by the global cooldown. By default every spell triggers and
			/// respects the global cooldown; setting this flag opts the spell out entirely (it
			/// neither triggers the global cooldown nor is blocked by an active one).
			NoGlobalCooldown = 1 << 2
		};
	}

	typedef spell_cooldown_flags::Type SpellCooldownFlags;

	namespace spell_miss_info
	{
		enum Type
		{
			None = 0,
			Miss = 1,
			Resist = 2,
			Dodge = 3,
			Parry = 4,
			Block = 5,
			Evade = 6,
			Immune = 7,
			Deflect = 8,
			Absorb = 9,
			Reflect = 10
		};
	}

	typedef spell_miss_info::Type SpellMissInfo;

	namespace spell_dmg_class
	{
		enum Type
		{
			None = 0,
			Magic = 1,
			Melee = 2,
			Ranged = 3
		};
	}

	typedef spell_dmg_class::Type SpellDmgClass;

	namespace spell_school
	{
		enum Type
		{
			Normal = 0,
			Holy = 1,
			Fire = 2,
			Nature = 3,
			Frost = 4,
			Shadow = 5,
			Arcane = 6,
			End = 7
		};
	}

	typedef spell_school::Type SpellSchool;

	namespace spell_mod_op
	{
		enum Type
		{
			/// Spell damage modified. Percentages also apply to direct heals and healing ticks.
			Damage,

			/// Spell aura duration modified.
			Duration,

			/// Spell threat modified.
			Threat,

			/// Spell charges modified.
			Charges,

			/// Spell range modified.
			Range,

			/// Spell radius modified.
			Radius,

			/// Spell critical hit chance modified.
			CritChance,

			/// All effect base points modified.
			AllEffects,

			/// Amount of spell delay on hit while casting modified.
			PreventSpellDelay,

			/// Spell cast time modified (also cast time for channeled spells)
			CastTime,

			/// Spell cooldown modified.
			Cooldown,

			/// Spell cost modified.
			Cost,

			/// Critical spell damage modified.
			CritDamageBonus,

			/// Chance to miss or resist this spell modified.
			ResistMissChance,

			/// Increases the proc chance
			ChanceOfSuccess,

			ActivationTime,

			/// Global cooldown modified.
			GlobalCooldown,

			/// Bonus damage modified (? we already have Damage...).
			BonusDamage,

			PeriodicBasePoints,

			/// Resist dispel chance modified.
			ResistDispelChance,

			/// Since this is a bitmask, this marks the maximum number of spellmods so far
			Count_
		};
	}

	typedef spell_mod_op::Type SpellModOp;

	namespace spell_cast_result
	{
		enum Type
		{
			FailedAffectingCombat,
			FailedAlreadyAtFullHealth,
			FailedAlreadyAtFullPower,
			FailedBadTargets,
			FailedCasterDead,
			FailedError,
			FailedInterrupted,
			FailedLevelRequirement,
			FailedMoving,
			FailedNotKnown,
			FailedNotReady,
			FailedNoPower,
			FailedOnlyIndoors,
			FailedOnlyStealthed,
			FailedOutOfRange,
			FailedReagents,
			FailedSpellInProgress,
			FailedTargetNotDead,
			FailedUnitNotBehind,
			FailedUnitNotInfront,
			FailedLineOfSight,
			/// The caster's profession skill is missing or below the recipe's requirement.
			FailedSkillTooLow,
			/// The caster's bags cannot hold the item the spell creates.
			FailedInventoryFull,
			/// A summon would exceed the cap of its pet group, and the summon fails at the cap.
			FailedTooManyPets,
			/// There is no stored pet to summon, or no dead pet to revive.
			FailedNoPet,
			/// The stored pet to summon is a dead tamed pet, which needs to be revived first.
			FailedPetDead,
			/// The stored pet belongs to another class than the caster's active class.
			FailedPetWrongClass,
			/// The caster already has a stored pet of the pet entry to grant.
			FailedAlreadyHavePet,
			/// Every stored pet slot of the caster is used.
			FailedNoFreePetSlot,
			/// The target cannot be tamed.
			FailedNotTamable,
			/// The target's level is above the caster's level.
			FailedTargetTooHighLevel,
			/// The caster does not have the weapon (or shield, or off-hand weapon) equipped that the spell requires.
			FailedEquippedItemRequirement,
			/// There is no path to the target, or only one much longer than the spell range (charge).
			FailedNoPath,

			/// Custom value used if no error occurred (will not be sent to the client)
			CastOkay = 0xFF
		};
	}

	typedef spell_cast_result::Type SpellCastResult;

	namespace spell_attributes
	{
		enum Type
		{
			Channeled = 0x00000001,

			/// Spell requires ammo.
			Ranged = 0x00000002,

			/// Spell is executed on next weapon swing.
			OnNextSwing = 0x00000004,

			/// Allows the aura to be applied by multiple casters on the same target.
			OnlyOneStackTotal = 0x00000008,

			/// Spell is a player ability.
			Ability = 0x00000010,

			///
			TradeSpell = 0x00000020,

			/// Spell is a passive spell-
			Passive = 0x00000040,

			/// Spell does not appear in the players spell book.
			HiddenClientSide = 0x00000080,

			/// Spell won't display cast time.
			HiddenCastTime = 0x00000100,

			/// Client will automatically target the mainhand item.
			TargetMainhandItem = 0x00000200,

			/// Spell can be cast on dead units. If this is not set, spells can't be cast on dead units.
			CanTargetDead = 0x00000400,

			/// Starts the first tick immediately on application.
			StartPeriodicAtApply = 0x00000800,

			/// Spell is only executable at day.
			DaytimeOnly = 0x00001000,

			/// Spell is only executable at night
			NightOnly = 0x00002000,

			/// Spell is only executable while indoor.
			IndoorOnly = 0x00004000,

			/// Spell is only executable while outdoor.
			OutdoorOnly = 0x00008000,

			/// Spell is only executable while not shape shifted.
			NotShapeshifted = 0x00010000,

			/// Spell is only executable while in stealth mode.
			OnlyStealthed = 0x00020000,

			/// Spell does not change the players sheath state.
			DontAffectSheathState = 0x00040000,

			///
			LevelDamageCalc = 0x00080000,

			/// Spell will stop auto attack.
			StopAttackTarget = 0x00100000,

			/// Spell can't be blocked / dodged / parried
			NoDefense = 0x00200000,

			/// Executer will always look at target while casting this spell.
			CastTrackTarget = 0x00400000,

			/// Spell is usable while caster is dead.
			CastableWhileDead = 0x00800000,

			/// Spell is usable while caster is mounted.
			CastableWhileMounted = 0x01000000,

			///
			DisabledWhileActive = 0x02000000,

			///
			Negative = 0x04000000,

			/// Cast is usable while caster is sitting.
			CastableWhileSitting = 0x08000000,

			/// Cast is not usable while caster is in combat.
			NotInCombat = 0x10000000,

			/// Spell is usable even on invulnerable targets.
			IgnoreInvulnerability = 0x20000000,

			/// Aura of this spell will break on damage.
			BreakableByDamage = 0x40000000,

			/// Aura can't be cancelled by player.
			CantCancel = 0x80000000
		};
	}

	typedef spell_attributes::Type SpellAttributes;

	namespace spell_attributes_b
	{
		enum Type
		{
			MeleeCombatStart = 1 << 0,

			HiddenAura = 1 << 1,

			Talent = 1 << 2,

			/// Spell will auto-repeat on a timer (e.g. Auto Shot for ranged weapons).
			/// The repeat interval is determined by the weapon's attack speed.
			AutoRepeat = 1 << 3,

			UsableWhileStunned = 1 << 4,
			UsableWhileFeared = 1 << 5,
			UsableWhileSleeping = 1 << 6,

			/// Spell can be cast regardless of line of sight between caster and target.
			/// When absent, all unit-targeted spells require an unobstructed LOS.
			IgnoreLineOfSight = 1 << 7,

			/// Spell may only be cast on player characters (never on NPCs / creatures).
			/// The client uses this to block the cast attempt early; the server still validates.
			CanOnlyTargetPlayers = 1 << 8,

			/// Casting this spell does not trigger the "Casting Spell" aura interrupt on the caster,
			/// so it will not remove ANY of the caster's auras flagged to break on casting (not just
			/// Stealth). Use for utility spells that should be castable without breaking such auras
			/// (e.g. a Sprint buff cast while stealthed).
			NotBreakCastInterruptAuras = 1 << 9,

			/// A client-initiated cast of this spell seats the caster (stand state Sit) instead
			/// of standing them up. Used by food and drink, whose auras carry the NotSeated
			/// interrupt flag and so need a seated state to break out of.
			SitsCaster = 1 << 10,
			/// Interrupt effects (kicks) cannot stop this cast or channel. For boss abilities that
			/// are answered by positioning rather than by an interrupt, e.g. a telegraphed cleave.
			CannotBeInterrupted = 1 << 11,
			/// The caster's off-hand slot must hold an item of class Weapon (dual wield strikes).
			RequiresOffhandWeapon = 1 << 12,
			/// A proc from this spell triggers at most once per cast, however many targets the cast hits.
			ProcOncePerCast = 1 << 13,
			/// Every effect of this spell's aura applies its base points multiplied by the aura's
			/// stack count; a stack change re-applies the effects with the new magnitude. Without
			/// the bit a stacking aura keeps one stack's magnitude.
			ScaleWithStacks = 1 << 14,
		};
	}

	typedef spell_attributes::Type SpellAttributes;

	namespace spell_proc_flags
	{
		enum Type
		{
			/// No proc.
			None = 0x00000000,

			/// Killed by aggressor.
			Killed = 0x00000001,

			/// Killed a target.
			Kill = 0x00000002,

			/// Done melee attack.
			DoneMeleeAutoAttack = 0x00000004,

			/// Taken melee attack.
			TakenMeleeAutoAttack = 0x00000008,

			///
			DoneSpellMeleeDmgClass = 0x00000010,

			///
			TakenSpellMeleeDmgClass = 0x00000020,

			/// Done ranged auto attack.
			DoneRangedAutoAttack = 0x00000040,

			/// Taken ranged auto attack.
			TakenRangedAutoAttack = 0x00000080,

			///
			DoneSpellRangedDmgClass = 0x00000100,

			///
			TakenSpellRangedDmgClass = 0x00000200,

			///
			DoneSpellNoneDmgClassPos = 0x00000400,

			///
			TakenSpellNoneDmgClassPos = 0x00000800,

			///
			DoneSpellNoneDmgClassNeg = 0x00001000,

			///
			TakenSpellNoneDmgClassNeg = 0x00002000,

			///
			DoneSpellMagicDmgClassPos = 0x00004000,

			///
			TakenSpellMagicDmgClassPos = 0x00008000,

			///
			DoneSpellMagicDmgClassNeg = 0x00010000,

			///
			TakenSpellMagicDmgClassNeg = 0x00020000,

			/// On periodic tick done.
			DonePeriodicDamage = 0x00040000,

			/// On periodic tick received.
			TakenPeriodicDamage = 0x00080000,

			/// On any damage taken.
			TakenDamage = 0x00100000,

			/// On trap activation.
			DoneTrapActivation = 0x00200000,

			/// Done main hand attack.
			DoneMainhandAttack = 0x00400000,

			/// Done off hand attack.
			DoneOffhandAttack = 0x00800000,

			/// Died in any way.
			Death = 0x01000000,

			DonePeriodicHeal = 0x02000000,

			TakenPeriodicHeal = 0x04000000,
		};
	}

	typedef spell_proc_flags::Type SpellProcFlags;

	namespace spell_proc_flags_ex
	{
		enum Type
		{
			None = 0x0000000,
			NormalHit = 0x0000001,
			CriticalHit = 0x0000002,
			Miss = 0x0000004,
			Resist = 0x0000008,
			Dodge = 0x0000010,
			Parry = 0x0000020,
			Block = 0x0000040,
			Evade = 0x0000080,
			Immune = 0x0000100,
			Deflect = 0x0000200,
			Absorb = 0x0000400,
			Reflect = 0x0000800,
			Interrupt = 0x0001000,
			TriggerAlways = 0x0002000,
			TriggerOnce = 0x0004000,
			InternalHot = 0x0008000,
			InternalDot = 0x0010000,
		};
	}

	typedef spell_proc_flags_ex::Type SpellProcFlagsEx;

	namespace victim_state
	{
		enum Type
		{
			Unknown1 = 0,
			Normal = 1,
			Dodge = 2,
			Parry = 3,
			Interrupt = 4,
			Blocks = 5,
			Evades = 6,
			IsImmune = 7,
			Deflects = 8
		};
	}

	typedef victim_state::Type VictimState;

	namespace hit_info
	{
		enum Type
		{
			NormalSwing = 0x00000000,
			LeftSwing = 0x00000001,
			Miss = 0x00000002,
			Absorb = 0x00000004,
			Resist = 0x00000008,
			CriticalHit = 0x00000010,
			Glancing = 0x00000020,
			Crushing = 0x00000040,
			NoAction = 0x00000080,
			Block = 0x00000100,
			Immune = 0x00000200,
		};
	}

	typedef hit_info::Type HitInfo;

	struct HitResult final
	{
		uint32 procAttacker;
		uint32 procVictim;
		uint32 procEx;
		uint32 amount;

		explicit HitResult(const uint32 attackerProc, const uint32 victimProc, const HitInfo& hitInfo, const VictimState& victimState, const float resisted = 0.0f, const uint32 damage = 0, const uint32 absorbed = 0, const bool isDamage = false)
			: procAttacker(attackerProc)
			, procVictim(victimProc)
			, procEx(spell_proc_flags_ex::None)
			, amount(0)
		{
			Add(hitInfo, victimState, resisted, damage, absorbed, isDamage);
		}

		void Add(const HitInfo& hitInfo, const VictimState& victimState, const float resisted = 0.0f, const uint32 damage = 0, const uint32 absorbed = 0, const bool isDamage = false)
		{
			amount += damage - absorbed;
			amount += damage * (resisted / 100.0f);

			switch (hitInfo)
			{
			case hit_info::Miss:
				procEx |= spell_proc_flags_ex::Miss;
				break;
			case hit_info::CriticalHit:
				procEx |= spell_proc_flags_ex::CriticalHit;
				break;
			default:
				procEx |= spell_proc_flags_ex::NormalHit;
				break;
			}

			switch (victimState)
			{
			case victim_state::Dodge:
				procEx |= spell_proc_flags_ex::Dodge;
				break;
			case victim_state::Parry:
				procEx |= spell_proc_flags_ex::Parry;
				break;
			case victim_state::Interrupt:
				procEx |= spell_proc_flags_ex::Interrupt;
				break;
			case victim_state::Blocks:
				procEx |= spell_proc_flags_ex::Block;
				break;
			case victim_state::Evades:
				procEx |= spell_proc_flags_ex::Evade;
				break;
			case victim_state::IsImmune:
				procEx |= spell_proc_flags_ex::Immune;
				break;
			case victim_state::Deflects:
				procEx |= spell_proc_flags_ex::Deflect;
				break;
			default:
				break;
			}

			if (resisted == 100.0f)
			{
				procEx |= spell_proc_flags_ex::Resist;
				procEx &= ~spell_proc_flags_ex::NormalHit;
			}
			else if (damage && absorbed)
			{
				if (absorbed == damage)
				{
					procEx &= ~spell_proc_flags_ex::NormalHit;
				}
				procEx |= spell_proc_flags_ex::Absorb;
			}
			else if (amount && isDamage)
			{
				procVictim |= spell_proc_flags::TakenDamage;
			}
		}
	};

	typedef std::map<uint64, HitResult> HitResultMap;

	namespace spell_effects
	{
		// WARNING: These values are serialized as raw integers in binary spell data files (spells.data).
		// The numeric assignments MUST NEVER change and entries MUST NEVER be reordered or removed.
		// New spell effect types must ALWAYS be appended before Count_ with the next sequential value.
		enum Type
		{
			None                    = 0,
			InstantKill             = 1,
			SchoolDamage            = 2,
			Dummy                   = 3,
			PortalTeleport          = 4,
			TeleportUnits           = 5,
			ApplyAura               = 6,
			EnvironmentalDamage     = 7,
			PowerDrain              = 8,
			HealthLeech             = 9,
			Heal                    = 10,
			Bind                    = 11,
			Portal                  = 12,
			QuestComplete           = 13,
			WeaponDamageNoSchool    = 14,
			/// Revives a dead player target, restoring an absolute amount of health (base points).
			/// The target is prompted to accept and, if accepted, is teleported to the cast location.
			Revive                  = 15,
			AddExtraAttacks         = 16,
			Dodge                   = 17,
			Evade                   = 18,
			Parry                   = 19,
			Block                   = 20,
			CreateItem              = 21,
			Weapon                  = 22,
			Defense                 = 23,
			PersistentAreaAura      = 24,
			Summon                  = 25,
			Leap                    = 26,
			Energize                = 27,
			WeaponPercentDamage     = 28,
			TriggerMissile          = 29,
			OpenLock                = 30,
			LearnSpell              = 31,
			SpellDefense            = 32,
			Dispel                  = 33,
			Language                = 34,
			DualWield               = 35,
			TeleportUnitsFaceCaster = 36,
			SkillStep               = 37,
			Spawn                   = 38,
			TradeSkill              = 39,
			Stealth                 = 40,
			Detect                  = 41,
			TameCreature            = 42,
			SummonPet               = 43,
			LearnPetSpell           = 44,
			WeaponDamage            = 45,
			ResetAttributePoints    = 46,
			HealPct                 = 47,
			Charge                  = 48,
			ApplyAreaAura           = 49,
			InterruptSpellCast      = 50,
			ResetTalents            = 51,
			Proficiency             = 52,
			TriggerSpell            = 53,
			CriticalBlock           = 54,
			/// Like Revive, but restores a percentage of the target's maximum health (base points = percent).
			RevivePct               = 55,
			/// Switches the caster's active class to the class identified by miscvaluea.
			/// If the class is not yet known, it is added at class level 1. Subject to race legality.
			ChangeClass             = 56,
			/// Unlocks the emote identified by miscvaluea for the player target (emote scrolls).
			TeachEmote              = 57,
			/// Summons the caster's stored pet of PetEntry miscvaluea (0 = most recently summoned). pet_group, pet_max_count, pet_limit_policy and pet_level_source apply.
			SummonPersistentPet     = 58,
			/// Adds a stored persistent pet of PetEntry miscvaluea to the caster if it does not have one yet (learn-style grant); the summon spell is separate.
			GrantPersistentPet      = 59,
			/// Dismisses (stores) the caster's summoned persistent pet. Temporary pets are not touched; the pet bar's Dismiss command despawns those.
			DismissPet              = 60,
			/// Revives a dead stored pet of the caster at basepoints % health.
			RevivePet               = 61,
			/// Restores basepoints % of the target's maximum of the power in miscvaluea (power_type::Type).
			/// Does nothing to a target that uses another power.
			EnergizePct             = 62,

			// Add new spell effect types HERE (append only — never insert above an existing entry).

			Count_,
			Invalid_ = 0
		};
	}

	typedef spell_effects::Type SpellEffect;
}
