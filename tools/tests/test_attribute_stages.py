# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""The bonuses of the attribute stages: 5 universal ones and 25 per class, each with a stage 2 and a stage 3
(docs/superpowers/specs/2026-12-22-attribute-rework-design.md, "Stages"). The numbers below are copied from the
design, not from the tool that writes the data.

    py -m unittest tools.tests.test_attribute_stages
"""

import re
import subprocess
import sys
import unittest
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/attributes"))

try:
    import google.protobuf  # noqa: F401
except ImportError as exc:
    raise unittest.SkipTest(f"protobuf is not installed: {exc}")

import data_io  # noqa: E402

MIGHT, FINESSE, FORTITUDE, FERVOR, INSTINCT = range(5, 10)
ATTRIBUTES = (MIGHT, FINESSE, FORTITUDE, FERVOR, INSTINCT)
MAGE, WARRIOR, CLERIC, ACOLYTE, SCOUT = range(5)
STAGES = (2, 3)

# game/spell.h: attributes, effects, targets, modifiers
PASSIVE, ONLY_ONE_STACK_TOTAL = 0x40, 0x8
HIDDEN_AURA, SCALE_WITH_STACKS = 0x2, 0x4000
CHANNELED = 0x1
APPLY_AURA, ENERGIZE, HEAL_PCT, TRIGGER_SPELL, ENERGIZE_PCT = 6, 27, 47, 53, 62
SCHOOL_DAMAGE, HEALTH_LEECH, HEAL, PERSISTENT_AREA_AURA, APPLY_AREA_AURA = 2, 9, 10, 24, 49
WEAPON_EFFECTS = {14, 28, 45}
CASTER, TARGET_ENEMY, TARGET_ALLY, INSTIGATOR = 0, 5, 14, 18
OP_DAMAGE, OP_CAST_TIME, OP_COST = 0, 9, 11
MANA, RAGE, ENERGY = range(3)
# game/aura.h
PERIODIC_HEAL, PERIODIC_TRIGGER, PROC_TRIGGER, PERIODIC_DAMAGE = 2, 9, 12, 13
ATTACK_SPEED, SPEED, ADD_FLAT, ADD_PCT, DAMAGE_DONE, DAMAGE_TAKEN = 3, 14, 18, 19, 23, 24
ARMOR_PCT, POWER_REGEN, HEALING_DONE, CRIT_DAMAGE, MAX_HEALTH, RAGE_GENERATION = 30, 39, 50, 51, 52, 53
PERIODIC_DAMAGE_DONE = 54
# game_unit_s.h: proc events and their results
KILL, DONE_SWING, TAKEN_SWING, DONE_TECHNIQUE, TAKEN_TECHNIQUE = 0x2, 0x4, 0x8, 0x10, 0x20
CAST_FRIENDLY, CAST_HOSTILE, DONE_HEAL, DONE_SPELL_DAMAGE, DONE_TICK = 0x400, 0x1000, 0x4000, 0x10000, 0x40000
CRIT, DODGE, PARRY, BLOCK = 0x2, 0x20, 0x40, 0x80
HIT_IN_MELEE = TAKEN_SWING | TAKEN_TECHNIQUE

FIRST_STAGE_SPELL, LAST_STAGE_SPELL = 2100, 2209
LOCALES = {1, 2, 3, 4}

# Attribute: (aura, misc value, percent) of the stage 1 spell
UNIVERSAL = {
    MIGHT: {(DAMAGE_DONE, 0, 3), (HEALING_DONE, 0, 3)},
    FINESSE: {(CRIT_DAMAGE, 0, 10)},
    FORTITUDE: {(MAX_HEALTH, 0, 5)},
    FERVOR: {(POWER_REGEN, MANA, 5), (RAGE_GENERATION, 0, 5), (POWER_REGEN, ENERGY, 5)},
    INSTINCT: {(DAMAGE_TAKEN, 0, -3)},
}

MAGE_DAMAGE = {"Frostbolt", "Fireball", "Frostburn", "Fire Blast", "Fire Barrage", "Fire Barrage Projectile",
               "Frost Nova", "Ice Lance", "Arcane Pulse"}
CLERIC_HEALS = {"Healing Light", "Renewing Light", "Hymn of Dawn"}
CLERIC_PAID = CLERIC_HEALS | {"Divine Vitality", "Smite", "Holy Fire", "Dawnbreak", "Sanctuary Dome", "Resurrection"}

# What the generic wordings of the bonuses can mean. Every active spell of a class, its trainer and its talents is
# listed with all that are true for it, so a new spell has to be entered here, and WORDINGS says whether a bonus
# has to know it.
COST, HEALS, DAMAGE, CAST_TIME, WEAPON = "cost", "heals", "damage", "cast time", "weapon damage"
ACTIVE = {
    MAGE: {
        "Frostbolt": {COST, DAMAGE, CAST_TIME},
        "Fireball": {COST, DAMAGE, CAST_TIME},
        "Frostburn": {COST, DAMAGE, CAST_TIME},
        "Frost Armor": {COST},
        "Fire Blast": {COST, DAMAGE},
        "Aether Flow": {COST},
        "Frost Nova": {COST, DAMAGE},
        "Sleep": {COST, CAST_TIME},
        "Arcane Disruption": {COST},
        "Conjure Lesser Manastone": {COST, CAST_TIME},
        "Fire Barrage": {COST, DAMAGE},
        "Ice Lance": {COST, DAMAGE},
        "Arcane Pulse": {COST, DAMAGE},
    },
    WARRIOR: {
        "Strike": {COST, DAMAGE, WEAPON},
        "Battlecry": {COST},
        "Rend": {COST, DAMAGE},
        "Charge": {DAMAGE, WEAPON},
        "Execute": {DAMAGE, WEAPON},
        "Bloodrush": set(),
        "Crippling Strike": {COST, DAMAGE, WEAPON},
        "Skullbash": {COST, DAMAGE},
        "Shockwave": {COST, DAMAGE},
        "Shield Slam": {COST, DAMAGE},
        "Last Stand": set(),
        "Cleave": {COST, DAMAGE, WEAPON},
        "Provoke": {COST, DAMAGE},
        "Demoralizing Shout": {COST, DAMAGE},
        "Hold the Line": set(),
        "Mirrored Shield": {COST},
        "Berserker's Oath": set(),
        "Spear Whirl": {COST, DAMAGE, WEAPON},
        "Impale": {COST, DAMAGE, WEAPON},
        "Spear Storm": {COST, DAMAGE, WEAPON},
        "Earthsplitter": {COST, DAMAGE, WEAPON},
        "Twin Strike": {COST, DAMAGE, WEAPON},
    },
    CLERIC: {
        "Healing Light": {COST, HEALS, CAST_TIME},
        "Smite": {COST, DAMAGE, CAST_TIME},
        "Divine Vitality": {COST},
        "Healing Aura": set(),
        "Holy Fire": {COST, DAMAGE, CAST_TIME},
        "Protective Aura": set(),
        "Renewing Light": {COST, HEALS},
        "Resurrection": {COST, CAST_TIME},
        "Hymn of Dawn": {COST, HEALS, CAST_TIME},
        "Sanctuary Dome": {COST},
        "Dawnbreak": {COST, DAMAGE},
    },
    ACOLYTE: {
        "Shadowbolt": {COST, DAMAGE, CAST_TIME},
        "Corrupting Touch": {COST, DAMAGE, CAST_TIME},
        "Veil of Shadows": {COST},
        "Fear": {COST, CAST_TIME},
        "Shadow Lore: Murkbind": {CAST_TIME},
        "Embrace of Dread": {COST},
        "Curse of Frailty": {COST},
        "Drain Essence": {COST, DAMAGE},
        "Curse of the Mire": {COST},
        "Wasting Plague": {COST, DAMAGE},
        "Call Gloomlings": {COST},
        "Rot Field": {COST, DAMAGE, CAST_TIME},
        "Empower Duskling": {COST},
        "Brood Horror": {COST},
        "Tangled Tongue": {COST},
        "Wail of the Lost": {COST},
    },
    SCOUT: {
        "Sprint": set(),
        "Wounding Strike": {COST, DAMAGE, WEAPON},
        "Ruthless Strike": {COST, DAMAGE, WEAPON},
        "Knockout": {COST},
        "Quick Cut": {COST, DAMAGE, WEAPON},
        "Evasive Step": {COST},
        "Throwing Knife": {COST, DAMAGE},
        "Twin Slash": {COST, DAMAGE, WEAPON},
        "Mark Weakness": set(),
        "Fever Pitch": set(),
        "Steady Hand": set(),
        "Smoke and Mirrors": set(),
    },
}
# Every class has these, no bonus means them: opening things, the auto-attack, changing to the class
COMMON = {39: "Open", 153: "Attack", 235: "Open Door"}
CHANGE_CLASS = 56


@dataclass
class Bonus:
    """What stage 2 and stage 3 of a class bonus do. Pairs are (stage 2, stage 3)."""
    # When: proc events, the results they need (0: any hit), the abilities they need (empty: any), chance, seconds
    events: int
    # What the triggered spell does: ("effect", type, misc) or ("aura", aura, misc) or ("mod", aura, operation, abilities)
    does: tuple
    values: tuple
    results: int = 0
    abilities: frozenset = frozenset()
    chance: tuple = (100, 100)
    cooldown: float = 0
    duration: tuple = (0, 0)
    stacks: int = 0
    # "Your next ...": this many of the abilities it modifies use the buff up
    charges: tuple = (0, 0)
    # Who gets it, if not the character: the unit that was healed or that attacked
    target: int = CASTER


BONUSES = {
    # After Charge, your next weapon technique within 8 s deals 20 / 40 % more damage
    (WARRIOR, MIGHT): Bonus(DONE_TECHNIQUE, ("mod", ADD_PCT, OP_DAMAGE, {"Strike", "Execute", "Crippling Strike", "Cleave"}),
                            (20, 40), abilities={"Charge"}, duration=(8, 8), charges=(1, 1)),
    # Critical melee hits grant 5 / 10 rage (ICD 3 s)
    (WARRIOR, FINESSE): Bonus(DONE_SWING | DONE_TECHNIQUE, ("effect", ENERGIZE, RAGE), (5, 10), results=CRIT, cooldown=3),
    # Battlecry restores 8 / 16 % of your maximum health (ICD 60 s)
    (WARRIOR, FORTITUDE): Bonus(CAST_FRIENDLY, ("effect", HEAL_PCT, 0), (8, 16), abilities={"Battlecry"}, cooldown=60),
    # Kills grant 8 / 16 rage
    (WARRIOR, FERVOR): Bonus(KILL, ("effect", ENERGIZE, RAGE), (8, 16)),
    # After a dodge, parry or block: +10 / 20 % armor for 6 s
    (WARRIOR, INSTINCT): Bonus(TAKEN_SWING, ("aura", ARMOR_PCT, 0), (10, 20), results=DODGE | PARRY | BLOCK, duration=(6, 6)),

    # After a kill, your next damaging spell within 10 s deals 12 / 24 % more damage
    (MAGE, MIGHT): Bonus(KILL, ("mod", ADD_PCT, OP_DAMAGE, MAGE_DAMAGE), (12, 24), duration=(10, 10), charges=(1, 1)),
    # After a spell crit, your next spell / your next two spells within 10 s cast 0.3 s faster
    (MAGE, FINESSE): Bonus(DONE_SPELL_DAMAGE, ("mod", ADD_FLAT, OP_CAST_TIME, {"Frostbolt", "Fireball", "Frostburn", "Sleep",
                                                                                  "Conjure Lesser Manastone"}),
                           (-300, -300), results=CRIT, abilities=MAGE_DAMAGE, duration=(10, 10), charges=(1, 2)),
    # Frost Nova lowers the damage you take by 10 / 20 % for 8 s
    (MAGE, FORTITUDE): Bonus(DONE_SPELL_DAMAGE, ("aura", DAMAGE_TAKEN, 0), (-10, -20), abilities={"Frost Nova"}, duration=(8, 8)),
    # After a kill, +50 % mana regeneration for 6 / 12 s
    (MAGE, FERVOR): Bonus(KILL, ("aura", POWER_REGEN, MANA), (50, 50), duration=(6, 12)),
    # When hit in melee: +20 / 40 % movement speed for 3 s (ICD 15 s)
    (MAGE, INSTINCT): Bonus(HIT_IN_MELEE, ("aura", SPEED, 0), (20, 40), duration=(3, 3), cooldown=15),

    # After Smite or Holy Fire, your next heal within 10 s is 10 / 20 % stronger
    (CLERIC, MIGHT): Bonus(DONE_SPELL_DAMAGE, ("mod", ADD_PCT, OP_DAMAGE, CLERIC_HEALS), (10, 20),
                           abilities={"Smite", "Holy Fire"}, duration=(10, 10), charges=(1, 1)),
    # Critical spells and heals restore 2 / 4 % of your maximum mana (ICD 3 s)
    (CLERIC, FINESSE): Bonus(DONE_SPELL_DAMAGE | DONE_HEAL, ("effect", ENERGIZE_PCT, MANA), (2, 4), results=CRIT,
                             abilities={"Smite", "Holy Fire", "Dawnbreak", "Healing Light", "Hymn of Dawn"}, cooldown=3),
    # Healing Light lowers the damage its target takes by 3 / 6 % for 6 s
    (CLERIC, FORTITUDE): Bonus(DONE_HEAL, ("aura", DAMAGE_TAKEN, 0), (-3, -6), abilities={"Healing Light"},
                               duration=(6, 6), target=TARGET_ALLY),
    # Healing Light has a 5 / 10 % chance to make your next spell within 10 s free
    (CLERIC, FERVOR): Bonus(DONE_HEAL, ("mod", ADD_PCT, OP_COST, CLERIC_PAID), (-100, -100), abilities={"Healing Light"},
                            chance=(5, 10), duration=(10, 10), charges=(1, 1)),
    # When hit in melee, your next Healing Light within 8 s casts 0.5 / 1.0 s faster (ICD 10 s)
    (CLERIC, INSTINCT): Bonus(HIT_IN_MELEE, ("mod", ADD_FLAT, OP_CAST_TIME, {"Healing Light"}), (-500, -1000), cooldown=10,
                              duration=(8, 8), charges=(1, 1)),

    # Corrupting Touch ticks increase the damage of your next Shadowbolt by 2 / 4 %, up to 5 stacks
    # (the design names no duration: 10 s, longer than the 2 s between two ticks)
    (ACOLYTE, MIGHT): Bonus(DONE_TICK, ("mod", ADD_PCT, OP_DAMAGE, {"Shadowbolt"}), (2, 4), abilities={"Corrupting Touch"},
                            duration=(10, 10), stacks=5, charges=(1, 1)),
    # Critical Shadowbolts: +5 / 10 % periodic damage for 10 s
    (ACOLYTE, FINESSE): Bonus(DONE_SPELL_DAMAGE, ("aura", PERIODIC_DAMAGE_DONE, 0), (5, 10), results=CRIT,
                              abilities={"Shadowbolt"}, duration=(10, 10)),
    # Kills heal you for 5 / 10 % of your maximum health
    (ACOLYTE, FORTITUDE): Bonus(KILL, ("effect", HEAL_PCT, 0), (5, 10)),
    # Drain Essence has a 45 % chance per tick to restore 1 / 2 % of your maximum mana
    (ACOLYTE, FERVOR): Bonus(DONE_SPELL_DAMAGE, ("effect", ENERGIZE_PCT, MANA), (1, 2), abilities={"Drain Essence"},
                             chance=(45, 45)),
    # Enemies hitting you in melee deal 5 / 10 % less damage for 6 s
    (ACOLYTE, INSTINCT): Bonus(HIT_IN_MELEE, ("aura", DAMAGE_DONE, 0), (-5, -10), duration=(6, 6), target=TARGET_ENEMY),

    # After Throwing Knife, your next melee technique within 6 s deals 15 / 30 % more damage
    (SCOUT, MIGHT): Bonus(DONE_SPELL_DAMAGE,
                          ("mod", ADD_PCT, OP_DAMAGE, {"Ruthless Strike", "Wounding Strike", "Twin Slash", "Quick Cut"}),
                          (15, 30), abilities={"Throwing Knife"}, duration=(6, 6), charges=(1, 1)),
    # Critical melee hits: +4 / 8 % attack speed for 6 s
    (SCOUT, FINESSE): Bonus(DONE_SWING | DONE_TECHNIQUE, ("aura", ATTACK_SPEED, 0), (4, 8), results=CRIT, duration=(6, 6)),
    # Evasive Step heals you for 5 / 10 % of your maximum health
    (SCOUT, FORTITUDE): Bonus(CAST_FRIENDLY, ("effect", HEAL_PCT, 0), (5, 10), abilities={"Evasive Step"}),
    # Quick Cut has a 15 / 30 % chance to refund 20 energy
    (SCOUT, FERVOR): Bonus(DONE_TECHNIQUE, ("effect", ENERGIZE, ENERGY), (20, 20), abilities={"Quick Cut"}, chance=(15, 30)),
    # After a dodge: +15 / 30 % movement speed for 4 s
    (SCOUT, INSTINCT): Bonus(TAKEN_SWING, ("aura", SPEED, 0), (15, 30), results=DODGE, duration=(4, 4)),
}

# Bonuses with a generic wording: (what makes a spell part of it, the spells it leaves out on purpose). True: the
# spells that trigger the bonus, False: those it modifies
WORDINGS = {
    # "Your next weapon technique": the same ones as in the Honed Steel talent, so not Charge itself and not the
    # techniques of the weapon paths
    (WARRIOR, MIGHT, False): ({WEAPON}, {"Charge", "Spear Whirl", "Impale", "Spear Storm", "Earthsplitter", "Twin Strike"}),
    # "Your next damaging spell"
    (MAGE, MIGHT, False): ({DAMAGE}, set()),
    # "A critical hit with a spell", "your next spell with a cast time"
    (MAGE, FINESSE, True): ({DAMAGE}, set()),
    (MAGE, FINESSE, False): ({CAST_TIME}, set()),
    # "Your next healing spell"
    (CLERIC, MIGHT, False): ({HEALS}, set()),
    # "Your critical hits with spells and heals". Ticks do not trigger anything that needs a crit
    (CLERIC, FINESSE, True): ({DAMAGE, HEALS}, {"Renewing Light"}),
    # "Your next spell costs no mana"
    (CLERIC, FERVOR, False): ({COST}, set()),
    # "Your next melee technique"
    (SCOUT, MIGHT, False): ({WEAPON}, set()),
}


class AttributeStageTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            m = data_io.load_modules()
            spells = data_io.read(m["spells"], "Spells", "spells.data")
        except (OSError, FileNotFoundError, subprocess.CalledProcessError) as exc:
            raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
        cls.spells = {entry.id: entry for entry in spells.entry}
        cls.classes = {entry.id: entry for entry in data_io.read(m["classes"], "Classes", "classes.data").entry}
        cls.attributes = {entry.id: entry for entry in data_io.read(m["attributes"], "Attributes", "attributes.data").entry}
        cls.races = data_io.read(m["races"], "Races", "races.data").entry
        cls.talents = data_io.read(m["talents"], "Talents", "talents.data").entry
        cls.tabs = data_io.read(m["talent_tabs"], "TalentTabs", "talent_tabs.data").entry
        cls.trainers = data_io.read(m["trainers"], "Trainers", "trainers.data").entry
        cls.items = data_io.read(m["items"], "Items", "items.data").entry

    def bonus_spells(self):
        """(class, attribute, stage, passive) of every class bonus in the data"""
        for class_id, entry in self.classes.items():
            for row in entry.attributeStages:
                yield class_id, row.attribute, row.stage, self.spells[row.spell]

    def stage_spells(self):
        yield from (self.spells[attribute.stageSpell] for attribute in self.attributes.values() if attribute.stageSpell)
        yield from (spell for *_, spell in self.bonus_spells())

    def abilities_of(self, class_id, triggered=True):
        """Everything the class can cast, and what that triggers."""
        tabs = {tab.id for tab in self.tabs if tab.class_id == class_id}
        ids = {row.spell for row in self.classes[class_id].spells}
        ids |= {row.spell for trainer in self.trainers if trainer.type == 0 and trainer.classid == class_id
                for row in trainer.spells}
        ids |= {rank for talent in self.talents if talent.tab in tabs for rank in talent.ranks}
        if triggered:
            ids |= {effect.triggerspell for i in ids for effect in self.spells[i].effects
                    if effect.triggerspell in self.spells}
        return [spell for spell in (self.spells[i] for i in ids) if spell.effects and not spell.attributes[0] & PASSIVE]

    def matched(self, class_id, mask):
        """Names of the class abilities with one of the family flags. Every rank has to match, or none."""
        spells = self.abilities_of(class_id)
        names = {spell.name for spell in spells if spell.familyflags & mask}
        for spell in spells:
            if spell.name in names:
                self.assertTrue(spell.familyflags & mask, f"{spell.id} {spell.name} is missed by {mask:#x}")
        return names

    def kinds_of(self, spell):
        """What the generic wordings can mean and is true for the spell, spells it casts as a part of itself included."""
        kinds = {kind for kind, true in ((COST, spell.cost), (CAST_TIME, spell.casttime and not spell.attributes[0] & CHANNELED))
                 if true}
        seen, open_spells = set(), [spell]
        while open_spells:
            current = open_spells.pop()
            seen.add(current.id)
            for effect in current.effects:
                aura = effect.aura if effect.type in (APPLY_AURA, APPLY_AREA_AURA) else 0
                if effect.type in WEAPON_EFFECTS:
                    kinds |= {DAMAGE, WEAPON}
                elif effect.type in (SCHOOL_DAMAGE, HEALTH_LEECH) or aura == PERIODIC_DAMAGE:
                    kinds.add(DAMAGE)
                elif effect.type == HEAL or aura == PERIODIC_HEAL:
                    kinds.add(HEALS)
                elif effect.type in (TRIGGER_SPELL, PERSISTENT_AREA_AURA) or aura == PERIODIC_TRIGGER:
                    if effect.triggerspell in self.spells and effect.triggerspell not in seen:
                        open_spells.append(self.spells[effect.triggerspell])
        return kinds

    def active_spells(self, class_id):
        """What a player of the class can cast: spells of the class, its trainer and its talents."""
        return [spell for spell in self.abilities_of(class_id, triggered=False)
                if spell.id not in COMMON and spell.effects[0].type != CHANGE_CLASS]

    def test_every_active_spell_is_listed_with_what_the_wordings_mean(self):
        for class_id, listed in ACTIVE.items():
            found = {}
            for spell in self.active_spells(class_id):
                kinds = self.kinds_of(spell)
                self.assertEqual(kinds, found.setdefault(spell.name, kinds), f"ranks of {spell.name}")
            with self.subTest(entry=self.classes[class_id].name):
                self.assertEqual(listed, found)

    def test_generic_wordings_know_every_spell_they_mean(self):
        for (class_id, attribute, trigger), (kinds, left_out) in WORDINGS.items():
            meant = {name for name, true in ACTIVE[class_id].items() if true & kinds}
            self.assertLessEqual(left_out, meant)
            for stage in STAGES:
                passive = next(spell for *key, spell in self.bonus_spells() if key == [class_id, attribute, stage])
                mask = passive.procfamily if trigger else self.spells[passive.effects[0].triggerspell].effects[0].affectmask
                with self.subTest(entry=self.classes[class_id].name, attribute=attribute, stage=stage, trigger=trigger):
                    known = {spell.name for spell in self.active_spells(class_id) if spell.familyflags & mask}
                    self.assertEqual(meant - left_out, known)

    def test_flags_of_the_spells_only_the_bonuses_name_concern_nothing_else(self):
        for spell_id in (124, 179, 1203, 1214):
            flags = self.spells[spell_id].familyflags
            with self.subTest(spell=self.spells[spell_id].name):
                self.assertTrue(flags)
                for other in self.spells.values():
                    if not FIRST_STAGE_SPELL <= other.id <= LAST_STAGE_SPELL:
                        masks = [other.procfamily] + [e.affectmask for e in other.effects if e.type == APPLY_AURA]
                        self.assertFalse(any(mask & flags for mask in masks), f"{other.id} {other.name}")
                        if other.classmask & self.spells[spell_id].classmask and other.id != spell_id:
                            self.assertFalse(other.familyflags & flags, f"{other.id} {other.name}")

    def test_every_attribute_has_three_ascending_thresholds_and_a_universal_bonus(self):
        self.assertEqual(set(ATTRIBUTES), set(self.attributes))
        for attribute in self.attributes.values():
            with self.subTest(attribute=attribute.name):
                self.assertEqual([5, 10, 15], list(attribute.stageThresholds))
                spell = self.spells[attribute.stageSpell]
                effects = {(e.aura, e.miscvaluea, e.basepoints) for e in spell.effects}
                self.assertEqual(UNIVERSAL[attribute.id], effects)
                self.assertTrue(all(e.type == APPLY_AURA and e.targeta == CASTER for e in spell.effects))
                self.assertEqual(0, spell.dmgclass)

    def test_every_class_has_both_stages_of_every_attribute(self):
        self.assertEqual(set(range(5)), set(self.classes))
        for class_id, entry in self.classes.items():
            with self.subTest(entry=entry.name):
                rows = [(row.attribute, row.stage) for row in entry.attributeStages]
                self.assertEqual([(attribute, stage) for attribute in ATTRIBUTES for stage in STAGES], rows)
        ids = [spell.id for spell in self.stage_spells()]
        self.assertEqual(55, len(ids))
        self.assertEqual(55, len(set(ids)))

    def test_bonuses_trigger_as_designed(self):
        found = {(class_id, attribute, stage): spell for class_id, attribute, stage, spell in self.bonus_spells()}
        self.assertEqual({(*key, stage) for key in BONUSES for stage in STAGES}, set(found))
        for (class_id, attribute, stage), spell in found.items():
            with self.subTest(entry=self.classes[class_id].name, attribute=attribute, stage=stage):
                bonus = BONUSES[class_id, attribute]
                self.assertEqual(bonus.events, spell.procflags)
                self.assertEqual(bonus.results, spell.procexflags)
                self.assertEqual(bonus.chance[stage - 2], spell.procchance)
                self.assertEqual(bonus.cooldown * 1000, spell.proccooldown)
                self.assertEqual(0, spell.proccharges)
                self.assertEqual(set(bonus.abilities), self.matched(class_id, spell.procfamily) if spell.procfamily else set())
                self.assertEqual([(APPLY_AURA, PROC_TRIGGER)], [(e.type, e.aura) for e in spell.effects])
                effect = spell.effects[0]
                self.assertEqual(CASTER, effect.targeta)
                self.assertEqual(CASTER if bonus.target == CASTER else INSTIGATOR, effect.targetb)

    def test_bonuses_do_what_the_design_says(self):
        for class_id, attribute, stage, passive in self.bonus_spells():
            with self.subTest(entry=self.classes[class_id].name, attribute=attribute, stage=stage):
                bonus = BONUSES[class_id, attribute]
                spell = self.spells[passive.effects[0].triggerspell]
                self.assertEqual(1, len(spell.effects))
                effect = spell.effects[0]
                self.assertEqual(bonus.values[stage - 2], effect.basepoints)
                self.assertEqual((0, 0), (effect.basedice, effect.diesides))
                self.assertEqual(bonus.target, effect.targeta)
                self.assertEqual(bonus.duration[stage - 2] * 1000, spell.duration)
                self.assertEqual(0, spell.dmgclass)
                kind, what, misc = bonus.does[:3]
                self.assertEqual(misc, effect.miscvaluea)
                if kind == "effect":
                    self.assertEqual(what, effect.type)
                else:
                    self.assertEqual((APPLY_AURA, what), (effect.type, effect.aura))
                if kind == "mod":
                    self.assertEqual(set(bonus.does[3]), self.matched(class_id, effect.affectmask))

                # Casts use the charge of a modifier, proc events have no part in it
                self.assertEqual(bonus.charges[stage - 2], spell.proccharges)
                self.assertTrue(kind == "mod" or not any(bonus.charges))
                self.assertEqual((0, 0), (spell.procflags, spell.procfamily))

                self.assertEqual(bonus.stacks, spell.stackamount)
                self.assertEqual(bool(bonus.stacks), bool(spell.attributes[1] & SCALE_WITH_STACKS))
                if bonus.stacks:
                    self.assertEqual(1, spell.stack_reset_policy)

    def test_stage_3_and_stage_2_effects_replace_each_other(self):
        """The same base spell without ranks: the newer one wins, in both directions."""
        effects = {}
        for class_id, attribute, stage, passive in self.bonus_spells():
            effects.setdefault((class_id, attribute), []).append(self.spells[passive.effects[0].triggerspell])
        for key, spells in effects.items():
            with self.subTest(bonus=key):
                if spells[0].duration:
                    self.assertEqual(1, len({spell.baseid or spell.id for spell in spells}))
                    self.assertEqual({0}, {spell.rank for spell in spells})
                    self.assertTrue(all(spell.attributes[0] & ONLY_ONE_STACK_TOTAL for spell in spells))

    def test_stage_spells_are_hidden_passives_that_carry_their_auras_themselves(self):
        """The server removes only the auras of the stage spell itself, and saves every aura that is not passive."""
        for spell in self.stage_spells():
            with self.subTest(spell=spell.id):
                self.assertTrue(spell.attributes[0] & PASSIVE)
                self.assertTrue(spell.attributes[1] & HIDDEN_AURA)
                self.assertEqual({APPLY_AURA}, {effect.type for effect in spell.effects})
                self.assertNotIn(TRIGGER_SPELL, [effect.type for effect in spell.effects])
                self.assertEqual((0, 0, 0), (spell.duration, spell.cost, spell.casttime))

    def test_no_stage_spell_can_be_learned_or_worn(self):
        ids = {spell.id for spell in self.stage_spells()}
        ids |= {effect.triggerspell for spell in self.stage_spells() for effect in spell.effects if effect.triggerspell}
        sources = {
            "class": {row.spell for entry in self.classes.values() for row in entry.spells},
            "race": {spell for race in self.races for spell in race.racialSpells},
            "talent": {rank for talent in self.talents for rank in talent.ranks},
            "trainer": {row.spell for trainer in self.trainers for row in trainer.spells},
            "item": {row.spell for item in self.items for row in item.spells},
        }
        for name, spells in sources.items():
            with self.subTest(list=name):
                self.assertTrue(spells)
                self.assertEqual(set(), ids & spells)

    def test_names_texts_and_icons(self):
        stage_spells = {spell.id: spell for spell in self.stage_spells()}
        triggered = {effect.triggerspell for spell in stage_spells.values() for effect in spell.effects if effect.triggerspell}
        for spell in (*stage_spells.values(), *(self.spells[i] for i in triggered)):
            with self.subTest(spell=spell.id):
                self.assertTrue(FIRST_STAGE_SPELL <= spell.id <= LAST_STAGE_SPELL)
                self.assertTrue((ROOT / "data/client" / spell.icon).is_file(), spell.icon)
                self.assertEqual(LOCALES, {text.locale for text in spell.name_loc if text.value})
                texts = {}
                if spell.id in stage_spells:
                    texts["description"] = spell.description_loc
                    self.assertTrue(spell.description)
                if spell.duration:
                    # Visible: name, icon and duration are shown, the text says what it does
                    self.assertFalse(spell.attributes[1] & HIDDEN_AURA)
                    self.assertTrue(spell.auratext)
                    texts["aura text"] = spell.auratext_loc
                for field, localized in texts.items():
                    self.assertEqual(LOCALES, {text.locale for text in localized if text.value}, field)
                    self.assertEqual(4, len({text.value for text in localized}), f"{field} is not translated")

    def test_texts_write_seconds_like_the_durations_of_the_client(self):
        """$D becomes "10 seconds" (FORMAT_DURATION_SECONDS): no other spelling beside it."""
        units = {1: ("deDE", "Sekunden"), 2: ("enUS", "seconds"), 3: ("frFR", "secondes"), 4: ("ruRU", "сек")}
        abbreviations = {1: r"\bSek\b", 2: r"\bsecs?\b", 3: r"\d s\b", 4: r"секунд|\bс\.|сек\. [а-я]"}
        for locale, (folder, unit) in units.items():
            strings = (ROOT / f"data/client/Locales/Locale_{folder}/Localization.txt").read_text(encoding="utf-8")
            self.assertIn(f'(key = "FORMAT_DURATION_SECONDS", string = "%.0f {unit}")', strings)
            for spell in self.spells.values():
                if FIRST_STAGE_SPELL <= spell.id <= LAST_STAGE_SPELL:
                    for text in (*spell.description_loc, *spell.auratext_loc):
                        if text.locale == locale:
                            self.assertIsNone(re.search(abbreviations[locale], text.value), text.value)

    def test_russian_durations_are_translated(self):
        strings = (ROOT / "data/client/Locales/Locale_ruRU/Localization.txt").read_text(encoding="utf-8")
        found = dict(re.findall(r'key = "FORMAT_DURATION_(\w+)", string = "([^"]*)"', strings))
        self.assertEqual({"HOURS": "%.0f ч", "HOURS_PRECISE": "%.2f ч", "MINUTES": "%.0f мин",
                          "MINUTES_PRECISE": "%.2f мин", "SECONDS": "%.0f сек", "SECONDS_PRECISE": "%.2f сек"}, found)

    def test_names_repeat_no_other_spell(self):
        ours = [spell for spell in self.spells.values() if FIRST_STAGE_SPELL <= spell.id <= LAST_STAGE_SPELL]
        self.assertTrue(ours)
        others = [spell for spell in self.spells.values() if not FIRST_STAGE_SPELL <= spell.id <= LAST_STAGE_SPELL]
        for locale in LOCALES:
            taken = {text.value.lower() for spell in others for text in spell.name_loc if text.locale == locale}
            names = {text.value.lower() for spell in ours for text in spell.name_loc if text.locale == locale}
            with self.subTest(locale=locale):
                self.assertEqual(set(), names & taken)
                self.assertEqual(30, len(names), "every bonus has a name of its own")

    def test_client_has_the_editor_files(self):
        for name in ("attributes.data", "classes.data", "spells.data"):
            with self.subTest(file=name):
                self.assertEqual((data_io.EDITOR / name).read_bytes(), (data_io.CLIENT_DB / name).read_bytes())

    def test_running_the_tool_again_changes_nothing(self):
        result = subprocess.run([sys.executable, str(ROOT / "tools/attributes/author_stages.py")],
                                capture_output=True, text=True, encoding="utf-8", check=True)
        self.assertEqual("Nothing to change.", result.stdout.strip())


if __name__ == "__main__":
    unittest.main()
