# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Damage or healing over 60 seconds per class at level 10, before and after the attribute rework
(docs/superpowers/specs/2026-12-22-attribute-rework-design.md, "Verification").

    py tools/attributes/balance_report.py

Expected values, no random rolls. The damage of a single hit follows the server step by step
(spell_effects.cpp, aura_effect.cpp, game_unit_s.cpp): every dice result is enumerated and every
step to an integer is kept: ticks and heals are rounded after the percentages of the caster, direct damage is cut
off, a weapon roll only once after all of them. "Before" are the rules before the rework: flat spell damage in full
on top of the (lower) power factor for direct spells, heals and weapon techniques at a flat 5 % crit, ticks
that never crit.

Simplifications:
- A single target of level 10 that is attacked from the front, never dies and never hits back, so
  there is no rage from damage taken and no interrupted cast. It dodges and parries auto-attacks;
  spells and weapon techniques always hit, as on the server.
- The rage of every hit is kept until it is spent: the maximum of 100 rage is not applied.
- Abilities of level 10 that no rotation uses: Execute, Shockwave, Crippling Strike and Skullbash (Warrior),
  Twin Slash and Throwing Knife (Scout), Fire Blast and Frost Nova (Mage), Healing Aura (Cleric), Rot Field and
  Gloomlings (Acolyte).
- What Drain Essence heals is not counted.
- No talents, no racial abilities, no buffs. Buffs add about the same to both sides and would only
  hide differences.
- Casts are counted as fractions: a rotation spends time and power at its average rate, so one more
  point of an attribute never jumps to a whole extra cast. Short fights are therefore less exact.
- Casters do not swing their weapon.

The attribute stages are compared for the four kinds of maximal spreads (3/2/1/-/-, 3/1/1/1/1, 2/2/2/1/-, 2/2/1/1/1
stages over the five attributes, "Stages" in the design) in every assignment of the attributes. No spread may do more
than SPREAD_LIMIT over the average of its class. The bonuses are read from the data; what they need is estimated:
- Three enemies one after the other, FIGHT_SECONDS / PULLS seconds each: that many kills, and that many Charges for the
  bonus after Charge (the rotation itself still has one). A bonus after a kill is used in full.
- In melee somebody is hit every SECONDS_PER_HIT_TAKEN seconds.
- An Acolyte uses Drain Essence as a second filler beside Shadowbolt, in the share of the casts that deals the most
  damage. The comparison with the rules before the rework is made without it: they counted flat spell damage in full
  on every tick of it, which made it by far the best filler.
- "Your next ..." bonuses count for everything one cast does. They always meet the filler of the rotation, that of a
  Mage a Fire Barrage with all of its projectiles, and the ability that triggers them (Smite, Throwing Knife) costs
  nothing: both make the bonus better than in the game, so the limit is on the safe side. What Cleave and Twin Slash
  gain on several enemies is not in the numbers, which are for a single target.
- Percentages on the damage of a spell leave out the part from spell power, those on heals and on periodic damage do not.
- A spell is never faster than the global cooldown, which starts with the cast.
- A crit of a Mage speeds up as many of the next spells as the bonus has charges, and a new one gives all of them back.
- A buff that every crit renews is up with the chance of at least one crit within its duration.
- Bonuses on abilities that no rotation uses count nothing, and neither do bonuses on speed.
- Endurance is maximum health plus what bonuses heal, divided by the share of physical damage of a level 10 attacker
  that gets through armor, dodge and bonuses. It has no limit: Fortitude is meant to raise it.
"""

import argparse
import copy
import itertools
import sys
from dataclasses import dataclass, field, replace

from data_io import load_modules, read
from stat_model import (ACOLYTE, CLERIC, LEVEL_10_GEAR, MAGE, SCOUT, WARRIOR, class_values, f32, gear_points,
                        load_baseline)

# The limits of the design are for this duration
FIGHT_SECONDS = 60.0
# Shown for information
SHORT_FIGHTS = (20.0, 40.0)
LEVEL = 10
POINTS = 15

# Every spell is granted by the class or taught by its trainer by level 10. "filler" fills what time and power
# are left, "periodic" spells are kept on the target, all others are used on cooldown. The order is the priority.
FROSTBOLT, FROSTBURN, FROST_NOVA = 18, 5, 68
HEALING_LIGHT, RENEWING_LIGHT = 61, 170
SHADOWBOLT, CORRUPTING_TOUCH, WASTING_PLAGUE = 74, 24, 1334
CHARGE, BLOODRUSH, SHIELD_SLAM, REND, STRIKE = 48, 62, 142, 19, 71
QUICK_CUT, QUICK_CUT_ENERGY, WOUNDING_STRIKE, WOUNDED, RUTHLESS_STRIKE = 163, 164, 160, 165, 77
SMITE, HOLY_FIRE = 57, 58
THROWING_KNIFE, EVASIVE_STEP = 167, 166
FIREBALL = 1427
FIRE_BARRAGE, FIRE_BARRAGE_PROJECTILE = 150, 152
DRAIN_ESSENCE = 1331
DRAIN_ESSENCE_TICK = 1332
VOID_RESURGENCE = 121

# Before the rework: power factors of the direct damage, and the mana regeneration of an Acolyte that did not come
# from Spirit, which Void Resurgence doubled
OLD_POWER_FACTORS = {FIREBALL: 0.333, FROSTBOLT: 0.45, SHADOWBOLT: 0.357, DRAIN_ESSENCE_TICK: 0.15}
OLD_ACOLYTE_FLAT_MANA_REGEN = 6.0


@dataclass(frozen=True)
class CasterRotation:
    """Spells paid with mana."""
    filler: int
    periodic: tuple = ()
    # Cast once, then its duration is reset by every filler (Frostburn: "Dealing Frost damage to the target
    # resets the duration")
    refreshed_by_filler: tuple = ()
    # A channel that takes the place of some fillers, as many as are worth it
    second_filler: int = 0


CASTER_ROTATIONS = {
    MAGE: CasterRotation(filler=FROSTBOLT, refreshed_by_filler=(FROSTBURN,)),
    CLERIC: CasterRotation(filler=HEALING_LIGHT, periodic=(RENEWING_LIGHT,)),
    ACOLYTE: CasterRotation(filler=SHADOWBOLT, periodic=(CORRUPTING_TOUCH, WASTING_PLAGUE)),
}
# The stages are compared with everything a class has to spend its mana on
STAGE_ROTATIONS = {**CASTER_ROTATIONS, ACOLYTE: replace(CASTER_ROTATIONS[ACOLYTE], second_filler=DRAIN_ESSENCE)}
# Shown in the report without a limit: the Cleric is judged as a healer
CLERIC_DAMAGE_ROTATION = CasterRotation(filler=SMITE, periodic=(HOLY_FIRE,))
# Also without a limit: a single spell and nothing else
SINGLE_SPELLS = ((MAGE, FIREBALL), (MAGE, FROSTBOLT), (ACOLYTE, SHADOWBOLT))
# Warrior: Charge and Bloodrush once, Shield Slam on cooldown, Rend kept up, Strike with the remaining rage.
# Scout: Quick Cut on cooldown, Wounding Strike and Ruthless Strike in turns with the remaining energy.

# Skeleton Warrior (unit 18) at level 10
TARGET_UNIT = 18
TARGET_ARMOR = 651
TARGET_DODGE = 6.35
# Spell 35, GameUnitS::ParryChance
TARGET_PARRY = 5.0

# GameUnitS::GetUnitMissChance, MeleeMissChance; OffhandRageFactor and MaxDamageRatio in auto_attack_rage.cpp
MISS_CHANCE = 5.0
OFFHAND_MISS_PENALTY = 19.0
OFFHAND_RAGE_FACTOR = 0.5
MAX_RAGE_DAMAGE_RATIO = 3.0
REGEN_TICK_SECONDS = 2.0
MAX_ENERGY = 100

# Attribute stages
MIGHT, FINESSE, FORTITUDE, FERVOR, INSTINCT = range(5, 10)
STAGE_ATTRIBUTES = (MIGHT, FINESSE, FORTITUDE, FERVOR, INSTINCT)
# The stages of the five attributes that a level 10 character can afford at most
SPREADS = ((3, 2, 1, 0, 0), (3, 1, 1, 1, 1), (2, 2, 2, 1, 0), (2, 2, 1, 1, 1))
SPREAD_LIMIT = 0.15
# Shares of the second filler that are compared, in steps of 1 / SHARE_STEPS
SHARE_STEPS = 100
PULLS = 3
SECONDS_PER_HIT_TAKEN = 2.0

# game/spell.h, game/aura.h
SCHOOL_DAMAGE, APPLY_AURA, HEALTH_LEECH, HEAL, ENERGIZE = 2, 6, 9, 10, 27
WEAPON_DAMAGE_NO_SCHOOL, WEAPON_PERCENT, WEAPON_DAMAGE = 14, 28, 45
PERIODIC_HEAL, PERIODIC_TRIGGER, PERIODIC_ENERGIZE, PROC_TRIGGER, PERIODIC_DAMAGE = 2, 9, 10, 12, 13
ADD_FLAT, ADD_PCT, HEALING_DONE, SPELL_DAMAGE_DONE = 18, 19, 20, 32
DAMAGE_DONE_PCT, DAMAGE_TAKEN_PCT, CRIT_DAMAGE_BONUS, MAX_HEALTH_PCT, RAGE_GENERATION_PCT = 23, 24, 51, 52, 53
MOD_DAMAGE, MOD_COST = 0, 11
DMG_CLASS_MELEE, DMG_CLASS_RANGED = 2, 3
TRIGGER_ON_EQUIP = 1


@dataclass
class Fighter:
    """A geared level 10 character. stats are the values of stat_model.class_values."""
    class_id: int
    stats: dict
    old_rules: bool
    spells: dict
    settings: object
    # Flat spell damage and healing of worn items
    item_damage: float = 0.0
    item_healing: float = 0.0
    weapons: list = field(default_factory=list)
    procs: list = field(default_factory=list)
    # Attribute stages: {attribute: ClassBonus} of stage 2 or 3, and the effects of the stage 1 spells
    bonuses: dict = field(default_factory=dict)
    done_pct: float = 0.0
    regen_pct: float = 0.0
    taken_pct: float = 0.0

    @property
    def spell_damage(self):
        return f32(self.stats["spell_damage"] + self.item_damage)

    @property
    def healing(self):
        return f32(self.stats["healing"] + self.item_healing)

    @property
    def done(self):
        """Factor on all damage and healing."""
        return f32(1.0 + self.done_pct / 100.0)

    def crit_multiplier(self, base):
        return f32(base + self.stats["crit_damage"] / 100.0)

    def crit_of(self, spell, heal=False):
        """(chance, multiplier) of a heal or of GetSpellCritProfile."""
        s = self.settings
        if heal:
            chance = 5.0 if self.old_rules else s.spell_default_crit_chance + self.stats["spell_crit"]
            return chance, self.crit_multiplier(2.0)
        if spell.dmgclass in (DMG_CLASS_MELEE, DMG_CLASS_RANGED):
            return self.technique_crit()
        return self.spell_crit()

    def spell_crit(self):
        return (self.settings.spell_default_crit_chance + self.stats["spell_crit"],
                self.crit_multiplier(self.settings.spell_crit_multiplier))

    def technique_crit(self):
        chance = self.settings.spell_weapon_default_crit_chance
        if not self.old_rules:
            chance += self.stats["crit"]
        return chance, self.crit_multiplier(self.settings.spell_weapon_crit_multiplier)


@dataclass
class ClassBonus:
    """The stage 2 or stage 3 spell of an attribute and what it triggers."""
    passive: object
    effect: object

    @property
    def value(self):
        return abs(self.effect.effects[0].basepoints)

    @property
    def seconds(self):
        return self.effect.duration / 1000.0

    @property
    def cooldown(self):
        return self.passive.proccooldown / 1000.0

    def times(self, events, seconds):
        """How often it triggers if that many events are spread over the time."""
        if events <= 0.0:
            return 0.0
        return seconds / (self.cooldown + seconds / events) * self.passive.procchance / 100.0

    def uptime(self, events, seconds):
        """Share of the time the effect is up if every event renews it."""
        return 1.0 - (1.0 - min(events / seconds, 1.0)) ** self.seconds


def mean_with_crit(amounts, crit):
    """Average of integer amounts of which chance % are multiplied and truncated."""
    chance, multiplier = crit
    share = min(max(chance, 0.0), 100.0) / 100.0
    return sum((1.0 - share) * amount + share * int(amount * multiplier) for amount in amounts) / len(amounts)


def rounded(amount):
    """std::round of an amount that is not negative."""
    return int(amount + 0.5)


def spell_mod(amount, pct):
    """GameUnitS::ApplySpellMod with a percentage."""
    return amount + rounded(f32(amount * pct / 100.0))


def base_points(spell, effect):
    """All equally likely results of SpellEffects::CalculateBasePoints."""
    level = LEVEL
    if 0 < spell.maxlevel < level:
        level = spell.maxlevel
    elif level < spell.baselevel:
        level = spell.baselevel
    level -= spell.spelllevel
    points = int(f32(effect.basepoints + level * effect.pointsperlevel))
    dice = int(f32(effect.diesides + level * effect.diceperlevel))
    rolls = range(effect.basedice, dice + 1) if effect.basedice < dice else [effect.basedice]
    return [points + roll for roll in rolls]


def effect_of(spell, effect_type, aura=None):
    return next(e for e in spell.effects if e.type == effect_type and (aura is None or e.aura == aura))


def direct_effect(spell):
    """The effect that deals the direct damage of a spell."""
    return next(e for e in spell.effects if e.type in (SCHOOL_DAMAGE, HEALTH_LEECH))


def direct_damage(fighter, spell, base_pct=0.0, tick_pct=None):
    """DealSchoolDamage on a target that can not block. base_pct: spell modifier, which leaves out the part from
    spell power. tick_pct: percentage on periodic damage if the spell is the tick of a channel."""
    effect = direct_effect(spell)
    amounts = []
    for amount in base_points(spell, effect):
        amount = spell_mod(amount, base_pct)
        if fighter.spell_damage > 0 and effect.powerbonusfactor > 0:
            amount += int(fighter.spell_damage * effect.powerbonusfactor)
        if fighter.old_rules:
            amount = int(amount + fighter.spell_damage)
        amount = f32(amount * fighter.done)
        amounts.append(int(amount) if tick_pct is None else rounded(f32(amount * f32(1.0 + tick_pct / 100.0))))
    return mean_with_crit(amounts, fighter.spell_crit())


def direct_heal(fighter, spell, pct=0.0):
    """HandleHeal. pct: spell modifier, which covers the part from bonus healing too."""
    effect = effect_of(spell, HEAL)
    factor = f32(fighter.done * f32(1.0 + pct / 100.0))
    amounts = [rounded(f32((amount + int(fighter.healing * effect.powerbonusfactor)) * factor))
               for amount in base_points(spell, effect)]
    return mean_with_crit(amounts, fighter.crit_of(spell, heal=True))


def tick(fighter, spell, done_pct=0.0):
    """One tick of the periodic damage or healing of a spell (HandlePeriodicDamage, HandlePeriodicHeal).
    done_pct: percentage on the whole tick (ModPeriodicDamageDonePct)."""
    effect = next(e for e in spell.effects if e.type == APPLY_AURA and e.aura in (PERIODIC_DAMAGE, PERIODIC_HEAL))
    heal = effect.aura == PERIODIC_HEAL
    ticks = spell.duration // effect.amplitude
    power = fighter.healing if heal else fighter.spell_damage
    amounts = [rounded(f32(f32((amount + int(power * effect.powerbonusfactor / ticks)) * fighter.done)
                           * f32(1.0 + done_pct / 100.0)))
               for amount in base_points(spell, effect)]
    return mean_with_crit(amounts, (0.0, 1.0) if fighter.old_rules else fighter.crit_of(spell, heal))


def tick_seconds(spell):
    return next(e.amplitude for e in spell.effects
                if e.type == APPLY_AURA and e.aura in (PERIODIC_DAMAGE, PERIODIC_HEAL)) / 1000.0


def after_armor(fighter, amount):
    s = fighter.settings
    reduction = TARGET_ARMOR / (TARGET_ARMOR + s.armor_constant + s.armor_level_factor * LEVEL)
    return amount - int(amount * min(reduction, s.max_armor_reduction_pct))


def weapon_rolls(fighter, weapon):
    """A fine grid over the uniform roll between the least and the highest weapon damage + 1, attack power included."""
    steps = 400
    attack_power = f32(fighter.stats["attack_power"] / 14.0 * weapon.delay / 1000.0)
    low, high = attack_power + weapon.damage.mindmg, attack_power + weapon.damage.maxdmg + 1.0
    return [low + (high - low) * (step + 0.5) / steps for step in range(steps)]


def technique(fighter, spell, damage_pct=0):
    """ApplyWeaponDamageSingleTarget for a technique with the main hand. damage_pct: spell modifier."""
    effect = next(e for e in spell.effects if e.type in (WEAPON_DAMAGE, WEAPON_DAMAGE_NO_SCHOOL, WEAPON_PERCENT))
    amounts = []
    for bonus in base_points(spell, effect):
        for roll in weapon_rolls(fighter, fighter.weapons[0]):
            amount = roll * bonus / 100.0 if effect.type == WEAPON_PERCENT else roll + bonus
            amount = after_armor(fighter, int(f32(amount * fighter.done)))
            amounts.append(spell_mod(amount, damage_pct))
    return mean_with_crit(amounts, fighter.technique_crit())


@dataclass
class Swings:
    damage: float
    rage: float
    hits: float
    crits: float


def swings(fighter, seconds=FIGHT_SECONDS):
    """Auto-attacks of all weapons over the fight: the combat table of RollMeleeOutcomeAgainst."""
    s = fighter.settings
    total = Swings(0.0, 0.0, 0.0, 0.0)
    for hand, weapon in enumerate(fighter.weapons):
        speed = weapon.delay / 1000.0
        count = seconds / speed
        hand_factor = s.offhand_damage_multiplier if hand else 1.0
        avoided = MISS_CHANCE + (OFFHAND_MISS_PENALTY if hand else 0.0) + TARGET_DODGE + TARGET_PARRY
        crit = min(5.0 + fighter.stats["crit"], 100.0 - avoided - s.glancing_base_chance) / 100.0
        # A glancing blow on a target of the same level takes no damage away, it only can not crit
        normal = 1.0 - avoided / 100.0 - crit
        multiplier = fighter.crit_multiplier(s.melee_crit_multiplier)
        average = (weapon.damage.mindmg + weapon.damage.maxdmg) / 2.0
        average = (average + fighter.stats["attack_power"] / 14.0 * speed) * hand_factor * fighter.done

        rolls = [int(f32(roll * hand_factor * fighter.done)) for roll in weapon_rolls(fighter, weapon)]
        for share, amounts in ((normal, rolls), (crit, [int(roll * multiplier) for roll in rolls])):
            total.damage += count * share * sum(after_armor(fighter, amount) for amount in amounts) / len(amounts)
            ratio = sum(min(amount / average, MAX_RAGE_DAMAGE_RATIO) for amount in amounts) / len(amounts)
            total.rage += (count * share * s.rage_per_weapon_second * speed * ratio
                           * (OFFHAND_RAGE_FACTOR if hand else 1.0)
                           * (1.0 + fighter.stats["rage_generation"] / 100.0))
        total.hits += count * (normal + crit)
        total.crits += count * crit
    return total


def proc_damage(fighter, hits, seconds):
    """Periodic damage that worn items apply with a chance per melee hit, e.g. the Coffin Nail Dagger."""
    total = 0.0
    for proc in fighter.procs:
        applied = fighter.spells[effect_of(proc, APPLY_AURA, PROC_TRIGGER).triggerspell]
        per_second = hits * proc.procchance / 100.0 / seconds
        # A new proc resets the duration: it runs whenever the last duration seconds had one
        uptime = 1.0 - (1.0 - min(per_second, 1.0)) ** (applied.duration / 1000.0)
        total += seconds * uptime / tick_seconds(applied) * tick(fighter, applied)
    return total


def cast_seconds(fighter, spell):
    return max(spell.casttime, fighter.settings.global_cooldown_ms) / 1000.0


def zero_of(falling, low, high):
    """Where a falling function crosses zero, or high if it never does."""
    if falling(high) >= 0.0:
        return high
    for _ in range(60):
        middle = (low + high) / 2.0
        low, high = (middle, high) if falling(middle) > 0.0 else (low, middle)
    return low


def mana_regen_pct(fighter, seconds):
    """Percentages on mana regeneration from the attribute stages."""
    pct = fighter.regen_pct
    if fighter.class_id == MAGE and FERVOR in fighter.bonuses:
        bonus = fighter.bonuses[FERVOR]
        pct += bonus.value * min(1.0, PULLS * bonus.seconds / seconds)
    return pct


def filler_seconds(fighter, filler, heals):
    """Average seconds per cast of the filler with the bonuses on its cast time."""
    normal = cast_seconds(fighter, filler)
    share = 0.0
    bonus = None
    if fighter.class_id == MAGE and FINESSE in fighter.bonuses:
        bonus = fighter.bonuses[FINESSE]
        # Any of the last casts was a crit
        share = 1.0 - (1.0 - min(fighter.spell_crit()[0], 100.0) / 100.0) ** bonus.effect.proccharges
    elif fighter.class_id == CLERIC and INSTINCT in fighter.bonuses and heals:
        bonus = fighter.bonuses[INSTINCT]
        share = min(1.0, normal / (bonus.cooldown + SECONDS_PER_HIT_TAKEN))
    if not share:
        return normal
    faster = max(filler.casttime - bonus.value, fighter.settings.global_cooldown_ms) / 1000.0
    return share * min(faster, normal) + (1.0 - share) * normal


def bonus_mana(fighter, filler, heals, rate):
    """Mana per second the bonuses give or save at this many casts of the filler or the second filler per second."""
    if rate <= 0.0:
        return 0.0
    if fighter.class_id == ACOLYTE and FERVOR in fighter.bonuses and filler.id == DRAIN_ESSENCE:
        bonus = fighter.bonuses[FERVOR]
        return bonus.times(rate * channel_ticks(filler), 1.0) * int(fighter.stats["mana"] * bonus.value / 100.0)
    if fighter.class_id != CLERIC:
        return 0.0
    mana = 0.0
    if FINESSE in fighter.bonuses:
        bonus = fighter.bonuses[FINESSE]
        crits = rate * min(fighter.crit_of(filler, heals)[0], 100.0) / 100.0
        mana += bonus.times(crits, 1.0) * int(fighter.stats["mana"] * bonus.value / 100.0)
    if FERVOR in fighter.bonuses and heals:
        mana += fighter.bonuses[FERVOR].times(rate, 1.0) * filler.cost
    return mana


def boosted_amount(fighter, filler, casts, heals, seconds):
    """What "your next spell" bonuses add to the damage or healing over the fight."""
    bonus = fighter.bonuses.get(MIGHT)
    if not bonus:
        return 0.0

    def gain(spell, pct):
        return direct_damage(fighter, spell, pct) - direct_damage(fighter, spell)

    if fighter.class_id == MAGE:
        waves = channel_ticks(fighter.spells[FIRE_BARRAGE])
        return PULLS * max(gain(filler, bonus.value),
                           waves * gain(fighter.spells[FIRE_BARRAGE_PROJECTILE], bonus.value))
    if fighter.class_id == CLERIC and heals:
        return min(casts, seconds / bonus.seconds) * (
            direct_heal(fighter, filler, bonus.value) - direct_heal(fighter, filler))
    if fighter.class_id == ACOLYTE:
        ticks = seconds / tick_seconds(fighter.spells[CORRUPTING_TOUCH])
        stacks = min(ticks / casts, bonus.effect.stackamount) if casts else 0.0
        # Between two casts with a whole number of stacks
        fewer = int(stacks)
        return casts * ((1.0 - stacks + fewer) * gain(filler, fewer * bonus.value)
                        + (stacks - fewer) * gain(filler, (fewer + 1) * bonus.value))
    return 0.0


def periodic_average(fighter, casts, seconds, amount):
    """Average of amount(percentage on periodic damage). An Acolyte has one for a while after a critical filler, on
    running effects included."""
    if fighter.class_id != ACOLYTE or FINESSE not in fighter.bonuses:
        return amount(0.0)
    bonus = fighter.bonuses[FINESSE]
    uptime = bonus.uptime(casts * min(fighter.spell_crit()[0], 100.0) / 100.0, seconds)
    return (1.0 - uptime) * amount(0.0) + uptime * amount(bonus.value)


def channel_ticks(spell):
    return spell.duration // effect_of(spell, APPLY_AURA, PERIODIC_TRIGGER).amplitude


def caster_total(fighter, rotation, fight_seconds=FIGHT_SECONDS):
    """{spell name: amount} with the best share of the second filler."""
    if not rotation.second_filler:
        return caster_total_at(fighter, rotation, fight_seconds, 0.0)
    return max((caster_total_at(fighter, rotation, fight_seconds, step / SHARE_STEPS) for step in range(SHARE_STEPS + 1)),
               key=lambda result: sum(result.values()))


def caster_total_at(fighter, rotation, fight_seconds, second_share):
    """{spell name: amount}. Casts at full speed until the mana is gone, then whenever there is enough again.
    second_share: share of the second filler in the casts of both."""
    spells = fighter.spells
    filler = spells[rotation.filler]
    second = spells[rotation.second_filler] if rotation.second_filler else None
    periodic = [spells[spell_id] for spell_id in rotation.periodic]
    opener = [spells[spell_id] for spell_id in rotation.refreshed_by_filler]

    # Mana per second, and within five seconds of a cast
    regen = fighter.stats["mana_regen"] / REGEN_TICK_SECONDS * (1.0 + mana_regen_pct(fighter, fight_seconds) / 100.0)
    casting_regen = regen * fighter.settings.casting_mana_regen_percent / 100.0
    five_seconds = fighter.settings.five_second_rule_ms / 1000.0

    opener_seconds = sum(cast_seconds(fighter, spell) for spell in opener)
    seconds = fight_seconds - opener_seconds
    mana = fighter.stats["mana"] - sum(spell.cost for spell in opener) + opener_seconds * casting_regen

    periodic_rate = {spell.id: 1000.0 / spell.duration for spell in periodic}
    periodic_cost = sum(periodic_rate[spell.id] * spell.cost for spell in periodic)
    busy = sum(periodic_rate[spell.id] * cast_seconds(fighter, spell) for spell in periodic)
    heals = any(e.type == HEAL for e in filler.effects)
    average_seconds = (1.0 - second_share) * filler_seconds(fighter, filler, heals)
    average_cost = (1.0 - second_share) * filler.cost
    if second:
        average_seconds += second_share * cast_seconds(fighter, second)
        average_cost += second_share * second.cost

    def gained_mana(rate):
        if second:
            return bonus_mana(fighter, second, heals, rate * second_share)
        return bonus_mana(fighter, filler, heals, rate)

    full_rate = (1.0 - busy) / average_seconds
    spending = periodic_cost + full_rate * average_cost - gained_mana(full_rate)
    full_seconds = min(seconds, mana / (spending - casting_regen)) if spending > casting_regen else seconds

    def balance(filler_rate, share=1.0):
        """Mana per second that is left when casting at a steady rate. share: of the periodic casts."""
        gap = 1.0 / (filler_rate + share * sum(periodic_rate.values()))
        income = casting_regen if gap <= five_seconds else (
            casting_regen * five_seconds + regen * (gap - five_seconds)) / gap
        return income + gained_mana(filler_rate) - share * periodic_cost - filler_rate * average_cost

    # Without mana in the pool the periodic spells come first; the filler gets the rest
    slow_seconds = seconds - full_seconds
    slow_share, slow_rate = 1.0, 0.0
    if periodic and balance(0.0) < 0.0:
        slow_share = zero_of(lambda share: balance(0.0, share), 1e-6, 1.0)
    else:
        slow_rate = zero_of(balance, 1e-6, full_rate)

    both_casts = full_seconds * full_rate + slow_seconds * slow_rate
    filler_casts = both_casts * (1.0 - second_share)
    periodic_seconds = full_seconds + slow_seconds * slow_share
    direct = direct_heal if heals else direct_damage
    result = {filler.name: filler_casts * direct(fighter, filler)
              + boosted_amount(fighter, filler, filler_casts, heals, fight_seconds)}
    if second:
        trigger = spells[effect_of(second, APPLY_AURA, PERIODIC_TRIGGER).triggerspell]
        result[second.name] = both_casts * second_share * channel_ticks(second) * periodic_average(
            fighter, filler_casts, fight_seconds, lambda pct: direct_damage(fighter, trigger, tick_pct=pct))
    if any(e.type == APPLY_AURA and e.aura in (PERIODIC_DAMAGE, PERIODIC_HEAL) for e in filler.effects):
        # The next cast resets the duration and keeps the rhythm of the ticks
        duration = filler.duration / 1000.0
        covered = full_seconds * min(1.0, duration * full_rate) + slow_seconds * min(1.0, duration * slow_rate)
        result[f"{filler.name} over time"] = covered / tick_seconds(filler) * tick(fighter, filler)
    for spell in periodic:
        amount = periodic_seconds / tick_seconds(spell) * periodic_average(
            fighter, filler_casts, fight_seconds, lambda pct: tick(fighter, spell, pct))
        if any(e.type == SCHOOL_DAMAGE for e in spell.effects):
            amount += periodic_seconds * periodic_rate[spell.id] * direct_damage(fighter, spell)
        result[spell.name] = amount
    for spell in opener:
        # It runs out if the next filler comes later than its duration
        uptime = min(1.0, spell.duration / 1000.0 * slow_rate)
        ticks = (full_seconds + slow_seconds * uptime) / tick_seconds(spell)
        result[spell.name] = ticks * tick(fighter, spell)
    return result


def warrior_total(fighter, seconds=FIGHT_SECONDS):
    spells = fighter.spells
    auto = swings(fighter, seconds)
    charge, bloodrush, slam, rend, strike = (spells[i] for i in (CHARGE, BLOODRUSH, SHIELD_SLAM, REND, STRIKE))
    energize = effect_of(bloodrush, APPLY_AURA, PERIODIC_ENERGIZE)
    rage = (auto.rage + effect_of(charge, ENERGIZE).basepoints + effect_of(bloodrush, ENERGIZE).basepoints
            + bloodrush.duration // energize.amplitude * energize.basepoints)
    gcd = fighter.settings.global_cooldown_ms / 1000.0
    casts = seconds / gcd - 2.0
    if FERVOR in fighter.bonuses:
        rage += PULLS * fighter.bonuses[FERVOR].value
    if FINESSE in fighter.bonuses:
        # Without the crits of techniques: with the internal cooldown they add little
        rage += fighter.bonuses[FINESSE].times(auto.crits, seconds) * fighter.bonuses[FINESSE].value

    def use(spell, most):
        nonlocal rage, casts
        count = min(most, rage / spell.cost, casts)
        rage -= count * spell.cost
        casts -= count
        return count

    slams = use(slam, seconds * 1000.0 / slam.cooldown)
    rends = use(rend, seconds * 1000.0 / rend.duration)
    strikes = use(strike, seconds * 1000.0 / strike.cooldown)
    rend_ticks = rends * rend.duration / 1000.0 / tick_seconds(rend)
    boosted = min(PULLS, strikes) * fighter.bonuses[MIGHT].value / 100.0 if MIGHT in fighter.bonuses else 0.0
    return {
        "Attack": auto.damage,
        charge.name: technique(fighter, charge),
        slam.name: slams * direct_damage(fighter, slam),
        rend.name: rend_ticks * tick(fighter, rend),
        strike.name: (strikes + boosted) * technique(fighter, strike),
    }


def scout_total(fighter, seconds=FIGHT_SECONDS):
    spells = fighter.spells
    auto = swings(fighter, seconds)
    quick, refund, wounding, wounded, ruthless = (spells[i] for i in (QUICK_CUT, QUICK_CUT_ENERGY, WOUNDING_STRIKE,
                                                                      WOUNDED, RUTHLESS_STRIKE))
    energy = MAX_ENERGY + seconds * fighter.settings.energy_regen_per_second * (
        1.0 + fighter.stats["energy_regen"] / 100.0) * (1.0 + fighter.regen_pct / 100.0)
    quicks = seconds * 1000.0 / quick.cooldown
    energy -= quicks * (quick.cost - effect_of(refund, ENERGIZE).basepoints)
    if FERVOR in fighter.bonuses:
        energy += fighter.bonuses[FERVOR].times(quicks, seconds) * fighter.bonuses[FERVOR].value

    # Wounding Strike makes the next Ruthless Strike cheaper and stronger
    modifiers = {(e.aura, e.miscvaluea): e.basepoints for e in wounding.effects if e.aura in (ADD_FLAT, ADD_PCT)}
    pair_cost = wounding.cost + ruthless.cost + modifiers[ADD_FLAT, MOD_COST]
    pairs = min(energy / pair_cost, seconds * 1000.0 / fighter.settings.global_cooldown_ms / 2.0)
    boosted = 0.0
    if MIGHT in fighter.bonuses:
        # Throwing Knife on cooldown, always followed by the strongest technique
        knives = min(seconds * 1000.0 / fighter.spells[THROWING_KNIFE].cooldown, pairs)
        boosted = knives * fighter.bonuses[MIGHT].value / 100.0
    haste = 1.0
    if FINESSE in fighter.bonuses:
        crits = auto.crits + (quicks + 2.0 * pairs) * min(fighter.technique_crit()[0], 100.0) / 100.0
        haste += fighter.bonuses[FINESSE].uptime(crits, seconds) * fighter.bonuses[FINESSE].value / 100.0
    # Every Wounding Strike resets the wound
    wound_seconds = min(pairs * wounded.duration / 1000.0, seconds)
    return {
        "Attack": auto.damage * haste,
        quick.name: quicks * technique(fighter, quick),
        wounding.name: pairs * technique(fighter, wounding),
        ruthless.name: (pairs + boosted) * technique(fighter, ruthless, damage_pct=modifiers[ADD_PCT, MOD_DAMAGE]),
        wounded.name: wound_seconds / tick_seconds(wounded) * tick(fighter, wounded),
        "Item procs": proc_damage(fighter, auto.hits * haste + quicks + 2.0 * pairs, seconds),
    }


def rotation_total(fighter, rotation=None, seconds=FIGHT_SECONDS):
    """{source: damage or healing over the fight}"""
    if fighter.class_id == WARRIOR:
        return warrior_total(fighter, seconds)
    if fighter.class_id == SCOUT:
        return scout_total(fighter, seconds)
    return caster_total(fighter, rotation or CASTER_ROTATIONS[fighter.class_id], seconds)


def endurance(fighter, seconds=FIGHT_SECONDS):
    """Physical damage of a level 10 attacker the character survives over the fight."""
    s = fighter.settings
    bonuses = fighter.bonuses
    hits = seconds / SECONDS_PER_HIT_TAKEN
    dodge = min(s.base_dodge_chance + fighter.stats["dodge"], 100.0) / 100.0
    health = fighter.stats["health"]
    armor = fighter.stats["armor"]
    taken = 1.0 - fighter.taken_pct / 100.0
    if FORTITUDE in bonuses:
        bonus = bonuses[FORTITUDE]
        if fighter.class_id == MAGE:
            taken *= 1.0 - bonus.value / 100.0 * min(1.0, bonus.seconds * 1000.0 / fighter.spells[FROST_NOVA].cooldown)
        elif fighter.class_id == CLERIC:
            taken *= 1.0 - bonus.value / 100.0
        else:
            uses = {WARRIOR: 1.0, ACOLYTE: PULLS, SCOUT: seconds * 1000.0 / fighter.spells[EVASIVE_STEP].cooldown}
            health *= 1.0 + uses[fighter.class_id] * bonus.value / 100.0
    if INSTINCT in bonuses:
        bonus = bonuses[INSTINCT]
        if fighter.class_id == WARRIOR:
            # Dodged or parried
            armor *= 1.0 + bonus.value / 100.0 * bonus.uptime(hits * (dodge + TARGET_PARRY / 100.0), seconds)
        elif fighter.class_id == ACOLYTE:
            taken *= 1.0 - bonus.value / 100.0
    reduction = armor / (armor + s.armor_constant + s.armor_level_factor * LEVEL)
    return health / (taken * (1.0 - min(reduction, s.max_armor_reduction_pct)) * (1.0 - dodge))


def void_resurgence(balance, fighter):
    """Mana regeneration per tick of an Acolyte while Void Resurgence lasts."""
    regen = fighter.stats["mana_regen"]
    if fighter.old_rules:
        return OLD_ACOLYTE_FLAT_MANA_REGEN + 2.0 * (regen - OLD_ACOLYTE_FLAT_MANA_REGEN)
    return regen * (1.0 + balance.spells[VOID_RESURGENCE].effects[0].basepoints / 100.0)


class Balance:
    """Fighters of all classes, built from the live data and from the snapshot of the values before the rework."""

    def __init__(self):
        m = load_modules()
        self.classes = {entry.id: entry for entry in read(m["classes"], "Classes", "classes.data").entry}
        self.items = {entry.id: entry for entry in read(m["items"], "Items", "items.data").entry}
        self.spells = {entry.id: entry for entry in read(m["spells"], "Spells", "spells.data").entry}
        self.old_spells = dict(self.spells)
        for spell_id, factor in OLD_POWER_FACTORS.items():
            self.old_spells[spell_id] = copy.deepcopy(self.spells[spell_id])
            direct_effect(self.old_spells[spell_id]).powerbonusfactor = factor
        # Fields that are not in the file have their schema default, as on the server
        self.settings = read(m["combat_settings"], "CombatSettingsFile", "combat_settings").settings
        self.attributes = read(m["attributes"], "Attributes", "attributes.data").entry
        self.baseline = load_baseline()

    def before(self, class_id):
        return self._fighter(class_id, self.baseline["gear"][class_id], old_rules=True)

    def after(self, class_id, points=None):
        """points: {attribute id: assigned points}"""
        gear = gear_points(LEVEL_10_GEAR[class_id], self.items)
        return self._fighter(class_id, class_values(self.classes[class_id], LEVEL, points, gear), old_rules=False)

    def with_stages(self, class_id, stages):
        """A character with the points of these stages, {attribute id: stage}, and their bonuses."""
        attributes = {entry.id: entry for entry in self.attributes}
        points = {attribute: attributes[attribute].stageThresholds[stage - 1] for attribute, stage in stages.items()
                  if stage}
        fighter = self.after(class_id, points)
        rows = {(row.attribute, row.stage): self.spells[row.spell] for row in self.classes[class_id].attributeStages}
        for attribute, stage in stages.items():
            if stage >= 1:
                self.apply_stage_one(fighter, self.spells[attributes[attribute].stageSpell])
            if stage >= 2:
                passive = rows[attribute, stage]
                fighter.bonuses[attribute] = ClassBonus(passive, self.spells[passive.effects[0].triggerspell])
        return fighter

    @staticmethod
    def apply_stage_one(fighter, spell):
        for effect in spell.effects:
            if effect.aura == DAMAGE_DONE_PCT:
                # The healing percentage beside it is the same
                fighter.done_pct += effect.basepoints
            elif effect.aura == CRIT_DAMAGE_BONUS:
                fighter.stats["crit_damage"] += effect.basepoints
            elif effect.aura == MAX_HEALTH_PCT:
                fighter.stats["health"] *= 1.0 + effect.basepoints / 100.0
            elif effect.aura == RAGE_GENERATION_PCT:
                fighter.stats["rage_generation"] += effect.basepoints
                fighter.regen_pct += effect.basepoints
            elif effect.aura == DAMAGE_TAKEN_PCT:
                fighter.taken_pct -= effect.basepoints

    def _fighter(self, class_id, stats, old_rules):
        items = [self.items[item_id] for item_id in LEVEL_10_GEAR[class_id]]
        equipped = [self.spells[entry.spell] for item in items for entry in item.spells
                    if entry.trigger == TRIGGER_ON_EQUIP]
        effects = [effect for spell in equipped for effect in spell.effects]
        return Fighter(class_id, stats, old_rules, self.old_spells if old_rules else self.spells, self.settings,
                       item_damage=sum(e.basepoints for e in effects if e.aura == SPELL_DAMAGE_DONE),
                       item_healing=sum(e.basepoints for e in effects if e.aura == HEALING_DONE),
                       weapons=[item for item in items if item.HasField("damage")],
                       procs=[spell for spell in equipped if any(e.aura == PROC_TRIGGER for e in spell.effects)])


@dataclass
class SpreadResult:
    """One maximal spread of a class."""
    spread: tuple
    stages: dict
    amount: float
    endurance: float


def stage_amount(fighter):
    """Damage or healing over the fight in the comparison of the stages."""
    return sum(rotation_total(fighter, STAGE_ROTATIONS.get(fighter.class_id)).values())


def spread_results(balance, class_id):
    """Every assignment of the attributes to the maximal spreads."""
    results = []
    for spread in SPREADS:
        for order in sorted(set(itertools.permutations(spread)), reverse=True):
            stages = dict(zip(STAGE_ATTRIBUTES, order))
            fighter = balance.with_stages(class_id, stages)
            results.append(SpreadResult(spread, stages, stage_amount(fighter), endurance(fighter)))
    return results


def average(values):
    values = list(values)
    return sum(values) / len(values)


def print_spreads(balance, class_id):
    results = spread_results(balance, class_id)
    amount = average(result.amount for result in results)
    lasting = average(result.endurance for result in results)
    names = {entry.id: entry.name for entry in balance.attributes}
    print(f"\n{balance.classes[class_id].name}: average of {len(results)} spreads {amount:.0f}, endurance {lasting:.0f}")
    print(f"  {'spread':<11}{'average':>8}{'lowest':>9}{'highest':>9}   best assignment")
    for spread in SPREADS:
        group = [result for result in results if result.spread == spread]
        best = max(group, key=lambda result: result.amount)
        assignment = ", ".join(f"{names[attribute]} {stage}" for attribute, stage
                               in sorted(best.stages.items(), key=lambda item: -item[1]) if stage)
        print(f"  {'/'.join(str(stage or '-') for stage in spread):<11}"
              f"{average(r.amount for r in group) / amount - 1.0:>+8.1%}"
              f"{min(r.amount for r in group) / amount - 1.0:>+9.1%}{best.amount / amount - 1.0:>+9.1%}"
              f"   {assignment} (endurance {best.endurance / lasting - 1.0:+.1%})"
              f"{'  OVER THE LIMIT' if best.amount / amount - 1.0 > SPREAD_LIMIT else ''}")
    toughest = max(results, key=lambda result: result.endurance)
    balanced = max(results, key=lambda result: result.amount * result.endurance)
    print(f"  most endurance {toughest.endurance / lasting - 1.0:+.1%} at {toughest.amount / amount - 1.0:+.1%}"
          " damage or healing;"
          f" best product of both {balanced.amount * balanced.endurance / (amount * lasting) - 1.0:+.1%}")
    # What the bonuses add to the points alone
    cells = []
    for attribute in STAGE_ATTRIBUTES:
        gains = [stage_amount(balance.with_stages(class_id, {attribute: stage}))
                 / stage_amount(balance.after(class_id, {attribute: points})) - 1.0
                 for stage, points in ((1, 5), (2, 10), (3, 15))]
        cells.append(f"{names[attribute]} " + "/".join(f"{gain:+.1%}" for gain in gains))
    print("  gain by the bonuses of stage 1/2/3 alone: " + ", ".join(cells))


def print_rotation(balance, class_id, rotation=None, label=""):
    name = balance.classes[class_id].name + label
    before, after = balance.before(class_id), balance.after(class_id)
    old, new = rotation_total(before, rotation), rotation_total(after, rotation)
    total = sum(new.values())
    change = total / sum(old.values()) - 1.0
    print(f"{name:<17}{sum(old.values()):>7.0f} ->{total:>6.0f}  {change:>+6.1%}"
          f"   health {before.stats['health']:>4} ->{after.stats['health']:>4}"
          f"   mana {before.stats['mana']:>4} ->{after.stats['mana']:>5}")
    print("    " + ", ".join(f"{source} {old[source]:.0f} -> {new[source]:.0f}" for source in old))
    gains = []
    for attribute in balance.attributes:
        with_points = balance.after(class_id, {attribute.id: POINTS})
        amount = sum(rotation_total(with_points, rotation).values())
        gains.append(f"{attribute.name} {amount:.0f} ({amount / total - 1.0:+.1%})")
    print(f"    with {POINTS} points: " + ", ".join(gains))


def print_durations(balance, name, class_id, rotation=None):
    """One line with the total before and after for every fight duration."""
    cells = []
    for seconds in (*SHORT_FIGHTS, FIGHT_SECONDS):
        old, new = (sum(rotation_total(fighter, rotation, seconds).values())
                    for fighter in (balance.before(class_id), balance.after(class_id)))
        cells.append(f"{seconds:.0f} s {old:>5.0f} ->{new:>5.0f} {new / old - 1.0:>+6.1%}")
    print(f"{name:<17}" + "   ".join(cells))


def print_mana_regen(name, old, new, casting):
    print(f"{name:<25}{old:>5.1f} ->{new:>5.1f} {new / old - 1.0:>+6.1%}"
          f"   while casting {old * casting:>4.1f} ->{new * casting:>4.1f}")


def main():
    argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter).parse_args()
    sys.stdout.reconfigure(encoding="utf-8")
    balance = Balance()
    print(f"Damage (Cleric: healing) over {FIGHT_SECONDS:.0f} s, level {LEVEL} with gear, before -> after the rework\n")
    for class_id in balance.classes:
        print_rotation(balance, class_id)
    print("\nNot limited, for information:")
    print_rotation(balance, CLERIC, CLERIC_DAMAGE_ROTATION, " (damage)")
    print_rotation(balance, ACOLYTE, STAGE_ROTATIONS[ACOLYTE], " (drain)")
    print("\nBy duration of the fight:")
    for class_id, entry in balance.classes.items():
        print_durations(balance, entry.name, class_id)
    print_durations(balance, "Cleric (damage)", CLERIC, CLERIC_DAMAGE_ROTATION)
    print("\nA single spell and nothing else:")
    for class_id, spell_id in SINGLE_SPELLS:
        print_durations(balance, balance.spells[spell_id].name, class_id, CasterRotation(filler=spell_id))

    print("\nMana regeneration per tick of 2 s:")
    casting = balance.settings.casting_mana_regen_percent / 100.0
    for class_id in CASTER_ROTATIONS:
        old, new = (fighter.stats["mana_regen"] for fighter in (balance.before(class_id), balance.after(class_id)))
        print_mana_regen(balance.classes[class_id].name, old, new, casting)
    old, new = (void_resurgence(balance, fighter) for fighter in (balance.before(ACOLYTE), balance.after(ACOLYTE)))
    print_mana_regen("Acolyte, Void Resurgence", old, new, casting)

    print(f"\nMaximal spreads of attribute stages, damage (Cleric: healing) over {FIGHT_SECONDS:.0f} s against the"
          f" average of the class, limit {SPREAD_LIMIT:+.0%}")
    for class_id in balance.classes:
        print_spreads(balance, class_id)


if __name__ == "__main__":
    main()
