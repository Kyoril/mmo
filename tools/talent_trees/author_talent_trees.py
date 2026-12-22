# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Author the constellation talent trees of every class (talents, talent tabs and their spells).

    py tools/talent_trees/author_talent_trees.py              # validate only
    py tools/talent_trees/author_talent_trees.py --summary    # print the per-class overview
    py tools/talent_trees/author_talent_trees.py --apply      # write editor + ClientDB

Idempotent: re-running rewrites the same talent and spell ids. ClientDB receives a byte copy
of the editor blobs, exactly what mmo_edit's ExportToClient does, so the two cannot drift.

Layout: each class tab has a hub (the class emblem) and three paths 120 degrees apart, or four
paths on the diagonals around a raised hub (see LAYOUTS). Every path has nine nodes on four rings (see SLOTS): three roots on the inner ring connected to the
hub, two flank nodes plus the spine node on the second ring, two flank nodes on the third and
the capstone on the outer ring. A capstone costs 6 of the 9 talent points a class earns, so
a player completes one path and dips into a second.

Design rules that are easy to undo by accident:

* One point = one noticeable effect. At most two ranks, and rarely.
* Real talents use only mechanics the server runs: spell modifiers (matched by family flags),
  stat auras, ProcTriggerSpell and active spells. Anything else is a placeholder: shown in the
  tree with its planned effect, refused by the server, dimmed by the client.
* A spell has rank info only when it has several ranks. Single-rank talent spells use rank 0 and
  baseid 0, unless higher ranks continue them (a trainer rank whose baseid points at the talent
  spell, e.g. Fireball rank 2, baseid 4): then the talent spell is rank 1 with baseid set to
  itself. The talent tree's tooltip leaves the spell rank out (it shows the talent's points).
* Descriptions use literal numbers for modifiers: the tooltip formatter prints $s raw, so a
  negative cast time modifier would read "-400".
* Old rank spells that a talent no longer uses are neutered: effects removed, and hidden passive
  without cost, cooldown or visualization. The server resets talents whose saved rank no longer
  exists and does not restore Talent spells from the saved spell list (SetKnownSpells), so a
  character loses them at load; the neutered data is the second line of defence.
"""

import argparse
import math
import shutil
import subprocess
import sys
import tempfile
from datetime import datetime
from pathlib import Path

from google.protobuf import descriptor_pb2, descriptor_pool, json_format, message_factory

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-spell-designer/scripts"))
from proto_runtime import find_protoc  # noqa: E402

OUT = ROOT / "generated/talent_trees"
ICONS = "Interface/Icons/Spells/"

# --- Enum values (src/shared/game/spell.h, aura.h, spell_target_map.h) -------------------------
APPLY_AURA, SCHOOL_DAMAGE, HEAL, APPLY_AREA_AURA, SUMMON = 6, 2, 10, 49, 25
SUMMON_PET = 43
PET_LEVEL_CLASS = 2     # pet_level_source (src/shared/game/pet_defines.h): the caster's class level
ENERGIZE, WEAPON_PERCENT_DAMAGE = 27, 28
EXTRA_ATTACKS, TRIGGER_SPELL = 16, 53
MOD_STAT_PCT, ADD_FLAT, ADD_PCT, PROC_TRIGGER = 31, 18, 19, 12
MOD_ATTACK_SPEED, MOD_DECREASE_SPEED, MOD_FEAR = 3, 15, 28
PERIODIC_DAMAGE, MOD_ROOT, MOD_STUN, MOD_CRIT_TAKEN = 13, 25, 27, 40
MOD_CASTING_SPEED_PCT = 42
MOD_MELEE_CRIT = 48
MOD_DMG_ABOVE_POWER = 49
DAMAGE_IMMUNITY = 35                   # miscvaluea: school mask (bit = school), 0 = the spell's school
MOD_HEALING_TAKEN_PCT = 43
MOD_PET_STATS_PCT, PET_PASSIVE = 44, 45
PET_STAT_DAMAGE, PET_STAT_HEALTH = 0, 1
DMG_DONE_PCT, DMG_TAKEN_PCT, MOD_DODGE, MOD_POWER_REGEN_PCT, MOD_RESIST_PCT = 23, 24, 36, 39, 30
OP_DAMAGE, OP_DURATION, OP_RANGE, OP_CRIT, OP_ALL_EFFECTS = 0, 1, 4, 6, 7
OP_CAST, OP_COOLDOWN, OP_COST, OP_CRIT_DAMAGE, OP_PERIODIC = 9, 10, 11, 12, 18
MIGHT, FINESSE, FORTITUDE, FERVOR, INSTINCT = 5, 6, 7, 8, 9  # attributes.data
DMG_CLASS_MELEE = 2
POWER_MANA, POWER_RAGE, POWER_ENERGY = 0, 1, 2
KILL, DONE_MELEE_SPELL, DONE_MAGIC_NEG, DONE_PERIODIC = 0x2, 0x10, 0x10000, 0x40000
DONE_MELEE_AUTO = 0x4
DONE_OFFHAND_ATTACK = 0x800000         # raised together with DONE_MELEE_AUTO by off-hand swings only
TAKEN_MELEE_AUTO, DONE_NONE_POS, DONE_NONE_NEG = 0x8, 0x400, 0x1000
TAKEN_MELEE_AUTO_ATTACK, DONE_SPELL_NONE_NEG = TAKEN_MELEE_AUTO, DONE_NONE_NEG
EX_CRIT, EX_DODGE, EX_BLOCK = 0x2, 0x20, 0x80   # proc_ex_flags (game_unit_s.h), not spell_proc_flags_ex
T_CASTER, T_PET, T_ENEMY, T_SOURCE_AREA_ENEMY, T_CASTER_AREA_PARTY, T_INSTIGATOR = 0, 4, 5, 9, 13, 18
T_LINE_ENEMY = 20                      # spell_effect_targets::LineEnemy (radius = length, miscvalueb = width)
SCHOOL_PHYSICAL, SCHOOL_HOLY, SCHOOL_FIRE, SCHOOL_FROST, SCHOOL_SHADOW, SCHOOL_ARCANE = 0, 1, 2, 4, 5, 6
MECHANIC_STUN, MECHANIC_ROOT = 10, 11       # MECHANIC_ROOT is Freeze (frost roots)
MECHANIC_FEAR, MECHANIC_ROOTED, MECHANIC_SNARE = 5, 6, 9
# The acolyte's damage spells: Corrupting Touch, Shadowbolt, Drain Essence, Wasting Plague, Rot Field.
ACOLYTE_DAMAGE_MASK = 0x2 | 0x10 | 0x80 | 0x200 | 0x800
# Every damage school but physical (holy, fire, nature, frost, shadow, arcane).
MAGIC_SCHOOLS_MASK = 0x7E

# Single attribute bits (spell_attributes / spell_attributes_b in src/shared/game/spell.h).
ATTR_PASSIVE = 0x40
ATTR_B_HIDDEN_AURA = 0x2
ATTR_B_REQUIRES_OFFHAND_WEAPON = 0x1000   # the off hand must hold a weapon (dual wield)
ATTR_B_PROC_ONCE_PER_CAST = 0x2000     # a multi-target cast rolls the proc once
ATTR_B_SCALE_WITH_STACKS = 0x4000      # aura effects apply basepoints x stack count

# Weapon requirements (itemclass Weapon, itemsubclassmask bit = weapon subclass).
# Armor class requirements check the off hand (shields).
ITEM_CLASS_WEAPON, ITEM_CLASS_ARMOR = 1, 2
SUB_TWO_HAND_SWORD, SUB_TWO_HAND_MACE, SUB_TWO_HAND_AXE, SUB_SPEAR = 2, 4, 6, 28
SUB_SHIELD = 9
SPEAR_MASK = 1 << SUB_SPEAR
TWO_HAND_MASK = 1 << SUB_TWO_HAND_SWORD | 1 << SUB_TWO_HAND_MACE | 1 << SUB_TWO_HAND_AXE
DUAL_WIELD_MASK = 0xAA                 # the one-handed subclasses 1, 3, 5 and 7 in the main hand
SHIELD_MASK = 1 << SUB_SHIELD

# Attribute words, copied from working spells of the same kind.
PASSIVE_ATTRS = [0x80000050, 134]      # talent passives (Burning Soul)
DEBUFF_ATTRS = [0, 128]                # proc debuffs on the victim (Chilled)
BUFF_ATTRS = [0x18, 128]               # proc buffs on the caster (Void Resurgence buff)
SELF_ACTIVE_ATTRS = [16, 132]          # self-cast cooldowns (Last Stand)
AOE_ACTIVE_ATTRS = [67108880, 4]       # instant AoE around the caster (Arcane Pulse)
HEAL_ACTIVE_ATTRS = [16, 0]            # cast-time heals (Healing Light)
ENERGIZE_ATTRS = [144, 128]            # triggered energy gains (Quick Cut Energy Restoration)
STRIKE_ATTRS = [16, 0]                 # weapon strikes (Quick Cut)
WEAPON_AOE_ATTRS = [67108880, 5]       # warrior area techniques (Cleave)
PROC_ONCE_PASSIVE_ATTRS = [PASSIVE_ATTRS[0], PASSIVE_ATTRS[1] | ATTR_B_PROC_ONCE_PER_CAST]

DE, EN, FR, RU = 1, 2, 3, 4

# --- Layout ------------------------------------------------------------------------------------
CANVAS_W, CANVAS_H = 2300, 1420
# The talent window is about twice as wide as high, so the rings are ellipses: horizontal
# distances are stretched by this factor. It also gives the two lower paths, which run mostly
# sideways, the room they need.
STRETCH = 1.4
# slot -> (ring radius, angle offset within the path in degrees, required points, node scale,
#          parent slot or None for a hub root, tier)
SLOTS = {
    "A1": (245, -32, 0, 0.80, None, 0),
    "A2": (245, 0, 0, 0.95, None, 0),
    "A3": (245, 32, 0, 0.80, None, 0),
    "B1": (410, -19, 2, 0.80, "A1", 1),
    "M": (410, 0, 2, 0.95, "A2", 1),
    "B2": (410, 19, 2, 0.80, "A3", 1),
    "C1": (570, -16, 4, 0.80, "B1", 2),
    "C2": (570, 16, 4, 0.80, "B2", 2),
    "CAP": (720, 0, 5, 1.20, "M", 3),
}
# Three paths: top, lower left, lower right (screen space, y down) around a hub below the
# canvas center, so the long top path and the two short lower ones share the height.
HUB = (1150, 900)
PATH_ANGLES = (-90, 150, 30)
# Four paths: upper left, upper right, lower right, lower left (clockwise) around the canvas
# center. 47 degrees off the horizontal instead of 45 because the stretch already spreads the
# upper and lower pairs apart, while neighbours beside the hub are separated vertically only.
HUB_FOUR = (1150, 710)
PATH_ANGLES_FOUR = (-133, -47, 47, 133)
# path count -> (hub, path angles in path order)
LAYOUTS = {3: (HUB, PATH_ANGLES), 4: (HUB_FOUR, PATH_ANGLES_FOUR)}
# Canvas units the backdrop texture covers vertically from the hub to its edge (make_backdrop.py,
# TalentFrame.lua); nodes stay inside this ellipse.
BACKDROP_RADIUS = 860
# Node, hub and label sizes in canvas units at node scale 1 (TalentFrame.lua).
NODE_SIZE, HUB_SIZE = 128, 190
LABEL_WIDTH, LABEL_HEIGHT = 420, 60
# Path labels sit just outside their capstone: above it for upper paths, below it otherwise.
LABEL_GAP = 125


def layout(path_count):
    _require(path_count in LAYOUTS, f"no talent layout for {path_count} paths")
    return LAYOUTS[path_count]


def polar(radius, degrees, hub=HUB):
    rad = math.radians(degrees)
    return round(hub[0] + radius * math.cos(rad) * STRETCH), round(hub[1] + radius * math.sin(rad))


def label_position(angle, hub=HUB):
    x, y = polar(SLOTS["CAP"][0], angle, hub)
    return x, y - LABEL_GAP if math.sin(math.radians(angle)) < 0 else y + LABEL_GAP


def layout_nodes(path_count):
    """Yields (path index, slot, x, y, node scale) of every node of a tab with that many paths."""
    hub, angles = layout(path_count)
    for path_index, angle in enumerate(angles):
        for slot, (radius, offset, _, scale, _, _) in SLOTS.items():
            x, y = polar(radius, angle + offset, hub)
            yield path_index, slot, x, y, scale


# --- Spell builders ----------------------------------------------------------------------------

def loc(texts):
    return [{"locale": locale, "value": value} for locale, value in zip((DE, EN, FR, RU), texts)]


def text_fields(name, description, auratext=None):
    fields = {"name": name[1], "name_loc": loc(name), "description": description[1],
              "description_loc": loc(description)}
    if auratext:
        fields.update({"auratext": auratext[1], "auratext_loc": loc(auratext)})
    return fields


def mod(op, mask, points, pct=False):
    return {"type": APPLY_AURA, "aura": ADD_PCT if pct else ADD_FLAT, "miscvaluea": op,
            "affectmask": str(mask), "basepoints": points, "targeta": T_CASTER}


def aura(aura_type, points=0, misc=0, target=T_CASTER):
    effect = {"type": APPLY_AURA, "aura": aura_type, "basepoints": points, "targeta": target}
    if misc:
        effect["miscvaluea"] = misc
    return effect


def proc(trigger_spell, target=T_INSTIGATOR):
    return {"type": APPLY_AURA, "aura": PROC_TRIGGER, "triggerspell": trigger_spell,
            "targeta": T_CASTER, "targetb": target}


def pet_passive(pet_spell):
    """Owner aura that makes the persistent pet carry ``pet_spell`` (a self-targeted passive)."""
    return {"type": APPLY_AURA, "aura": PET_PASSIVE, "triggerspell": pet_spell, "targeta": T_CASTER}


class Spell:
    """A spell draft. ``existing`` drafts patch a live spell, new drafts replace the entry."""

    def __init__(self, spell_id, fields, existing=False, keep_effects=False):
        self.id = spell_id
        self.fields = fields
        self.existing = existing
        self.keep_effects = keep_effects
        # spell_attributes_b bits OR-ed into the spell (also into a patched spell's live attributes).
        self.attr_b = 0


def passive(spell_id, name, description, icon, school, effects, **extra):
    fields = {"attributes": PASSIVE_ATTRS, "spellSchool": school, "icon": ICONS + icon,
              "effects": effects, **text_fields(name, description), **extra}
    return Spell(spell_id, fields)


def placeholder(spell_id, name, description, icon, school):
    return passive(spell_id, name, description, icon, school, [])


def power_threshold_damage(power_type, threshold, pct):
    """+pct% melee damage while the caster has at least ``threshold`` of ``power_type``."""
    return {"type": APPLY_AURA, "aura": MOD_DMG_ABOVE_POWER, "miscvaluea": power_type, "miscvalueb": threshold,
            "basepoints": pct, "targeta": T_CASTER}


def energize(spell_id, points, name, icon, power=POWER_ENERGY, visualization=115):
    """A triggered power gain for the caster (proc result). 115: Scout - Energy Gain."""
    fields = {
        "attributes": ENERGIZE_ATTRS, "spellSchool": SCHOOL_PHYSICAL, "positive": 1, "icon": ICONS + icon,
        "effects": [{"type": ENERGIZE, "basepoints": points, "miscvaluea": power}],
        **text_fields(name, ("", "", "", ""))}
    if visualization:
        fields["visualization_id"] = visualization
    return Spell(spell_id, fields)


def patch(spell_id, name=None, description=None, effects=None, icon=None):
    """Patches an existing spell: optional new texts, effects and icon."""
    fields = {}
    if name and description:
        fields.update(text_fields(name, description))
    elif name:
        fields.update({"name": name[1], "name_loc": loc(name)})
    if effects is not None:
        fields["effects"] = effects
    if icon:
        fields["icon"] = ICONS + icon
    return Spell(spell_id, fields, existing=True, keep_effects=effects is None)


# --- Content -----------------------------------------------------------------------------------
# Each path: (label key, label texts, accent color, {slot: talent}).
# A talent: dict(id=talent id, ranks=[Spell or int spell id], placeholder=bool, extra=[Spell])
# ``extra`` holds spells the talent needs but does not rank in (proc results).

def talent(talent_id, *ranks, extra=(), is_placeholder=False):
    return {"id": talent_id, "ranks": list(ranks), "extra": list(extra), "placeholder": is_placeholder}


def ph(talent_id, spell):
    return talent(talent_id, spell, is_placeholder=True)


MAGE = {
    "class_id": 0, "tab_id": 3, "classmask": 0x80000000, "icon": "S_Class_Mage.htex",
    "paths": [
        ("TALENT_PATH_ARCANE", ("Äther", "Aether", "Éther", "Эфир"), 0xFFC08CFF, {
            "A1": talent(100, passive(1000,
                ("Klarer Geist", "Lucid Mind", "Esprit lucide", "Ясный разум"),
                ("Erhöht Euren Eifer um $s0%.", "Increases your Fervor by $s0%.",
                 "Augmente votre Ferveur de $s0%.", "Увеличивает ваше рвение на $s0%."),
                "T_Icon_Arcane_96.htex", SCHOOL_ARCANE, [aura(MOD_STAT_PCT, 8, FERVOR)])),
            "A2": talent(27, patch(193,
                ("Bemessenes Wirken", "Measured Casting", "Incantation mesurée", "Размеренное колдовство"),
                ("Verringert die Manakosten deiner Arkanzauber um 20%.",
                 "Reduces the mana cost of your Arcane spells by 20%.",
                 "Réduit de 20% le coût en mana de vos sorts d'Arcanes.",
                 "Снижает затраты маны на ваши заклинания тайной магии на 20%."),
                [mod(OP_COST, 0x3C0, -20, pct=True)], icon="T_Icon_Arcane_15.htex")),
            "A3": talent(28, patch(196,
                ("Traumweber", "Dreamweaver", "Tisseur de rêves", "Ткач снов"),
                ("Verringert die Zauberzeit von Schlaf um 0,5 Sek. und erhöht seine Dauer um 30%.",
                 "Reduces the cast time of Sleep by 0.5 sec and increases its duration by 30%.",
                 "Réduit le temps d'incantation de Sommeil de 0,5 s et augmente sa durée de 30%.",
                 "Сокращает время произнесения «Сна» на 0,5 сек. и увеличивает его длительность на 30%."),
                [mod(OP_CAST, 0x40, -500), mod(OP_DURATION, 0x40, 30, pct=True)])),
            "B1": talent(101, passive(1001,
                ("Glyphe des Schweigens", "Silencing Glyph", "Glyphe de mutisme", "Глиф безмолвия"),
                ("Verringert die Abklingzeit von Arkane Störung um 10 Sek. und verlängert die Stille um 2 Sek.",
                 "Reduces the cooldown of Arcane Disruption by 10 sec and silences 2 sec longer.",
                 "Réduit le temps de recharge de Perturbation arcanique de 10 s et prolonge le silence de 2 s.",
                 "Сокращает время восстановления «Чародейского сбоя» на 10 сек. и продлевает немоту на 2 сек."),
                "T_Icon_Arcane_49.htex", SCHOOL_ARCANE,
                [mod(OP_COOLDOWN, 0x80, -10000), mod(OP_DURATION, 0x80, 2000)])),
            "M": talent(102, passive(1002,
                ("Quellfluss", "Wellspring", "Source vive", "Живой родник"),
                ("Deine Schadenszauber haben eine Chance von 10%, eine Quelle des Äthers anzuzapfen: Dein nächster Zauber innerhalb von 15 Sek. kostet kein Mana.",
                 "Your damaging spells have a 10% chance to tap a wellspring of aether: your next spell within 15 sec costs no mana.",
                 "Vos sorts de dégâts ont 10% de chances de puiser à une source d'éther : votre prochain sort dans les 15 s ne coûte pas de mana.",
                 "Ваши атакующие заклинания с вероятностью 10% открывают родник эфира: следующее заклинание в течение 15 сек. не расходует ману."),
                "T_Icon_Arcane_74.htex", SCHOOL_ARCANE, [proc(1003, T_CASTER)],
                procflags=DONE_MAGIC_NEG, procchance=10),
                extra=[Spell(1003, {
                    "attributes": BUFF_ATTRS, "spellSchool": SCHOOL_ARCANE, "positive": 1,
                    "icon": ICONS + "T_Icon_Arcane_74.htex", "duration": 15000,
                    "effects": [mod(OP_COST, 0x7FF, -100, pct=True)],
                    "procflags": DONE_MAGIC_NEG, "procchance": 100, "proccharges": 1,
                    **text_fields(
                        ("Quellfluss", "Wellspring", "Source vive", "Живой родник"),
                        ("", "", "", ""),
                        ("Dein nächster Zauber kostet kein Mana.", "Your next spell costs no mana.",
                         "Votre prochain sort ne coûte pas de mana.", "Следующее заклинание не расходует ману."))})]),
            "B2": ph(103, placeholder(1004,
                ("Schlummerwache", "Slumber Ward", "Garde du sommeil", "Страж сна"),
                ("Wenn dein Schlaf endet, wird das Ziel 4 Sek. lang um 50% verlangsamt.",
                 "When your Sleep breaks, the target is slowed by 50% for 4 sec.",
                 "Quand votre Sommeil se dissipe, la cible est ralentie de 50% pendant 4 s.",
                 "Когда ваш «Сон» прерывается, цель замедляется на 50% на 4 сек."),
                "T_Icon_Arcane_108.htex", SCHOOL_ARCANE)),
            "C1": ph(104, placeholder(1005,
                ("Ätherschild", "Aether Ward", "Garde éthérée", "Эфирный заслон"),
                ("Absorbiert Schaden auf Kosten deines Manas: Jeder Schadenspunkt verbraucht stattdessen 2 Mana.",
                 "Absorbs damage at the cost of your mana: each point of damage drains 2 mana instead.",
                 "Absorbe les dégâts au prix de votre mana : chaque point de dégâts consomme 2 points de mana à la place.",
                 "Поглощает урон за счёт маны: каждая единица урона вместо этого сжигает 2 ед. маны."),
                "T_Icon_Arcane_75.htex", SCHOOL_ARCANE)),
            "C2": ph(105, placeholder(1006,
                ("Sternenschritt", "Starstep", "Pas stellaire", "Звёздный шаг"),
                ("Teleportiert dich 15 Meter nach vorn und befreit dich von Bewegungsunfähigkeit und Betäubung.",
                 "Teleports you 15 yards forward and frees you from roots and stuns.",
                 "Vous téléporte 15 mètres en avant et vous libère des immobilisations et étourdissements.",
                 "Переносит вас на 15 м вперёд и освобождает от обездвиживания и оглушения."),
                "T_Icon_Arcane_106.htex", SCHOOL_ARCANE)),
            "CAP": talent(29, patch(198)),
        }),
        ("TALENT_PATH_FROST", ("Raureif", "Rime", "Givre", "Иней"), 0xFF66CCFF, {
            "A1": talent(106,
                passive(1010,
                    ("Splitternde Kälte", "Splintering Cold", "Froid éclatant", "Раскалывающий холод"),
                    ("Erhöht den kritischen Schadensbonus deiner Frostzauber um $s0%.",
                     "Increases the critical strike damage bonus of your Frost spells by $s0%.",
                     "Augmente de $s0% le bonus aux dégâts critiques de vos sorts de Givre.",
                     "Увеличивает бонус к критическому урону ваших заклинаний льда на $s0%."),
                    "T_Icon_Frost_57.htex", SCHOOL_FROST, [mod(OP_CRIT_DAMAGE, 0x401, 50, pct=True)],
                    rank=1, baseid=1010),
                passive(1011,
                    ("Splitternde Kälte", "Splintering Cold", "Froid éclatant", "Раскалывающий холод"),
                    ("Erhöht den kritischen Schadensbonus deiner Frostzauber um $s0%.",
                     "Increases the critical strike damage bonus of your Frost spells by $s0%.",
                     "Augmente de $s0% le bonus aux dégâts critiques de vos sorts de Givre.",
                     "Увеличивает бонус к критическому урону ваших заклинаний льда на $s0%."),
                    "T_Icon_Frost_57.htex", SCHOOL_FROST, [mod(OP_CRIT_DAMAGE, 0x401, 100, pct=True)],
                    rank=2, baseid=1010)),
            "A2": talent(6, patch(85,
                ("Eilender Raureif", "Quickening Rime", "Givre empressé", "Скорый иней"),
                ("Verringert die Zauberzeit deines Frostblitzes um 0,4 Sek.",
                 "Reduces the cast time of your Frostbolt by 0.4 sec.",
                 "Réduit le temps d'incantation de votre Éclair de givre de 0,4 s.",
                 "Сокращает время произнесения «Ледяной стрелы» на 0,4 сек."),
                [mod(OP_CAST, 0x2, -400)], icon="T_Icon_Frost_101.htex")),
            "A3": talent(21,
                patch(182, ("Raureifklinge", "Hoarfrost Edge", "Fil de givre", "Кромка изморози"),
                      ("Erhöht die kritische Trefferchance deiner Frostzauber um $s0%.",
                       "Increases the critical strike chance of your Frost spells by $s0%.",
                       "Augmente de $s0% les chances de coup critique de vos sorts de Givre.",
                       "Увеличивает шанс критического удара ваших заклинаний льда на $s0%."),
                      [mod(OP_CRIT, 0x401, 4)]),
                patch(183, ("Raureifklinge", "Hoarfrost Edge", "Fil de givre", "Кромка изморози"),
                      ("Erhöht die kritische Trefferchance deiner Frostzauber um $s0%.",
                       "Increases the critical strike chance of your Frost spells by $s0%.",
                       "Augmente de $s0% les chances de coup critique de vos sorts de Givre.",
                       "Увеличивает шанс критического удара ваших заклинаний льда на $s0%."),
                      [mod(OP_CRIT, 0x401, 8)])),
            "B1": talent(107, passive(1012,
                ("Gletschergriff", "Glacial Grip", "Étreinte glaciaire", "Ледниковая хватка"),
                ("Dein Frostblitz hat eine Chance von 15%, das Ziel 3 Sek. lang festzufrieren.",
                 "Your Frostbolt has a 15% chance to freeze the target in place for 3 sec.",
                 "Votre Éclair de givre a 15% de chances de geler la cible sur place pendant 3 s.",
                 "Ваша «Ледяная стрела» с вероятностью 15% сковывает цель на 3 сек."),
                "T_Icon_Frost_49.htex", SCHOOL_FROST, [proc(1013)],
                procflags=DONE_MAGIC_NEG, procchance=15, procfamily=0x2),
                extra=[Spell(1013, {
                    "attributes": DEBUFF_ATTRS, "spellSchool": SCHOOL_FROST, "duration": 3000,
                    "mechanic": MECHANIC_ROOT, "icon": ICONS + "T_Icon_Frost_49.htex",
                    "visualization_id": 47, "effects": [aura(MOD_ROOT, target=T_ENEMY)],
                    **text_fields(("Gletschergriff", "Glacial Grip", "Étreinte glaciaire", "Ледниковая хватка"),
                                  ("", "", "", ""),
                                  ("Festgefroren.", "Frozen in place.", "Gelé sur place.", "Скован льдом."))})]),
            "M": talent(22, patch(185,
                ("Tiefer Winter", "Deep Winter", "Hiver profond", "Глубокая зима"),
                ("Erhöht die Dauer deiner Frosteffekte um 30%.",
                 "Increases the duration of your Frost effects by 30%.",
                 "Augmente de 30% la durée de vos effets de Givre.",
                 "Увеличивает длительность ваших эффектов льда на 30%."),
                [mod(OP_DURATION, 0x7, 30, pct=True)], icon="T_Icon_Frost_41.htex")),
            "B2": talent(108, passive(1014,
                ("Frostspröde", "Frostbrittle", "Fragilité du givre", "Ледяная хрупкость"),
                ("Von deiner Frostnova eingefrorene Gegner werden 5 Sek. lang mit 50% höherer Chance kritisch getroffen.",
                 "Enemies frozen by your Frost Nova are 50% more likely to be critically hit for 5 sec.",
                 "Les ennemis gelés par votre Nova de givre ont 50% de chances supplémentaires de subir un coup critique pendant 5 s.",
                 "Враги, скованные вашей «Ледяной новой», в течение 5 сек. получают критические удары с вероятностью на 50% выше."),
                "T_Icon_Frost_63.htex", SCHOOL_FROST, [proc(1015)],
                procflags=DONE_MAGIC_NEG, procchance=100, procfamily=0x4),
                extra=[Spell(1015, {
                    "attributes": DEBUFF_ATTRS, "spellSchool": SCHOOL_FROST, "duration": 5000,
                    "icon": ICONS + "T_Icon_Frost_63.htex",
                    "effects": [aura(MOD_CRIT_TAKEN, 50, target=T_ENEMY)],
                    **text_fields(("Spröde", "Brittle", "Fragilisé", "Хрупкость"),
                                  ("", "", "", ""),
                                  ("Chance, kritisch getroffen zu werden, um $s0% erhöht.",
                                   "Chance to be critically hit increased by $s0%.",
                                   "Chances de subir un coup critique augmentées de $s0%.",
                                   "Вероятность получить критический удар повышена на $s0%."))})]),
            "C1": ph(109, placeholder(1016,
                ("Gletschermantel", "Glacier Mantle", "Manteau de glacier", "Ледниковая мантия"),
                ("Hüllt dich in einen Eisschild, der 60 Sek. lang Schaden absorbiert.",
                 "Encases you in a shield of ice that absorbs damage for 60 sec.",
                 "Vous enveloppe d'un bouclier de glace qui absorbe les dégâts pendant 60 s.",
                 "Окружает вас ледяным щитом, поглощающим урон в течение 60 сек."),
                "T_Icon_Frost_82.htex", SCHOOL_FROST)),
            "C2": ph(110, placeholder(1017,
                ("Ruf des Winters", "Winter's Recall", "Rappel de l'hiver", "Зов зимы"),
                ("Beendet sofort die Abklingzeit all deiner Frostzauber.",
                 "Finishes the cooldown of all your Frost spells.",
                 "Termine le temps de recharge de tous vos sorts de Givre.",
                 "Мгновенно завершает восстановление всех ваших заклинаний льда."),
                "T_Icon_Frost_69.htex", SCHOOL_FROST)),
            "CAP": talent(23, patch(187)),
        }),
        ("TALENT_PATH_FIRE", ("Glut", "Cinder", "Braise", "Угли"), 0xFFFF8A3D, {
            "A1": talent(24,
                patch(188, ("Brennende Seele", "Burning Soul", "Âme ardente", "Пылающая душа"),
                      ("Erhöht den Schaden deiner Feuerzauber um $s0%.",
                       "Increases the damage of your Fire spells by $s0%.",
                       "Augmente de $s0% les dégâts de vos sorts de Feu.",
                       "Увеличивает урон ваших заклинаний огня на $s0%."),
                      [mod(OP_DAMAGE, 0x38, 5, pct=True)], icon="T_Icon_Fire_100.htex"),
                patch(189, ("Brennende Seele", "Burning Soul", "Âme ardente", "Пылающая душа"),
                      ("Erhöht den Schaden deiner Feuerzauber um $s0%.",
                       "Increases the damage of your Fire spells by $s0%.",
                       "Augmente de $s0% les dégâts de vos sorts de Feu.",
                       "Увеличивает урон ваших заклинаний огня на $s0%."),
                      [mod(OP_DAMAGE, 0x38, 10, pct=True)], icon="T_Icon_Fire_100.htex")),
            "A2": talent(111, patch(4)),
            "A3": talent(25, patch(191,
                ("Stichflamme", "Flash Fire", "Embrasement éclair", "Вспышка пламени"),
                ("Verringert die Abklingzeit deiner Feuerexplosion um 2 Sek.",
                 "Reduces the cooldown of your Fire Blast by 2 sec.",
                 "Réduit de 2 s le temps de recharge de votre Trait de feu.",
                 "Сокращает время восстановления «Огненного взрыва» на 2 сек."),
                [mod(OP_COOLDOWN, 0x10, -2000)])),
            "B1": talent(112, passive(1020,
                ("Entfachte Wut", "Kindled Fury", "Fureur attisée", "Разожжённая ярость"),
                ("Erhöht die kritische Trefferchance deiner Feuerzauber um $s0%.",
                 "Increases the critical strike chance of your Fire spells by $s0%.",
                 "Augmente de $s0% les chances de coup critique de vos sorts de Feu.",
                 "Увеличивает шанс критического удара ваших заклинаний огня на $s0%."),
                "T_Icon_Fire_140.htex", SCHOOL_FIRE, [mod(OP_CRIT, 0x38, 8)])),
            "M": talent(113, passive(1021,
                ("Schwelende Wunden", "Smoldering Wounds", "Plaies fumantes", "Тлеющие раны"),
                ("Kritische Treffer deiner Feuerzauber setzen das Ziel in Brand und verursachen 4 Sek. lang zusätzlich $1022o0 Feuerschaden.",
                 "Critical strikes of your Fire spells set the target ablaze, dealing additional $1022o0 fire damage over 4 sec.",
                 "Les coups critiques de vos sorts de Feu embrasent la cible, infligeant $1022o0 points de dégâts de Feu supplémentaires en 4 s.",
                 "Критические удары ваших заклинаний огня поджигают цель, нанося дополнительно $1022o0 ед. урона от огня в течение 4 сек."),
                "T_Icon_Fire_18.htex", SCHOOL_FIRE, [proc(1022)],
                procflags=DONE_MAGIC_NEG, procchance=100, procfamily=0x38, procexflags=EX_CRIT),
                extra=[Spell(1022, {
                    "attributes": DEBUFF_ATTRS, "spellSchool": SCHOOL_FIRE, "duration": 4000,
                    "familyflags": str(0x800), "icon": ICONS + "T_Icon_Fire_18.htex",
                    "maxlevel": 10, "baselevel": 1, "spelllevel": 1,
                    "effects": [{**aura(PERIODIC_DAMAGE, 4, target=T_ENEMY), "pointsperlevel": 0.8,
                                 "amplitude": 1000}],
                    **text_fields(("Schwelende Wunden", "Smoldering Wounds", "Plaies fumantes", "Тлеющие раны"),
                                  ("", "", "", ""),
                                  ("Erleidet $s0 Feuerschaden alle $I0. Hält $D an.",
                                   "Suffers $s0 fire damage every $I0. Lasts $D.",
                                   "Subit $s0 points de dégâts de Feu toutes les $I0. Dure $D.",
                                   "Получает $s0 ед. урона от огня каждые $I0. Длится $D."))})]),
            "B2": talent(114, passive(1023,
                ("Glut schüren", "Stoke the Flames", "Attiser les flammes", "Раздуть пламя"),
                ("Deine Feuerexplosion heizt dich auf: Dein Feuerhagel verursacht 8 Sek. lang 40% mehr Schaden.",
                 "Your Fire Blast heats you up: your Fire Barrage deals 40% more damage for 8 sec.",
                 "Votre Trait de feu vous réchauffe : votre Barrage de feu inflige 40% de dégâts supplémentaires pendant 8 s.",
                 "Ваш «Огненный взрыв» разогревает вас: «Огненный шквал» в течение 8 сек. наносит на 40% больше урона."),
                "T_Icon_Fire_83.htex", SCHOOL_FIRE, [proc(1024, T_CASTER)],
                procflags=DONE_MAGIC_NEG, procchance=100, procfamily=0x10),
                extra=[Spell(1024, {
                    "attributes": BUFF_ATTRS, "spellSchool": SCHOOL_FIRE, "positive": 1,
                    "duration": 8000, "icon": ICONS + "T_Icon_Fire_83.htex",
                    "effects": [mod(OP_DAMAGE, 0x20, 40, pct=True)],
                    **text_fields(("Glut schüren", "Stoke the Flames", "Attiser les flammes", "Раздуть пламя"),
                                  ("", "", "", ""),
                                  ("Feuerhagel verursacht $s0% mehr Schaden.",
                                   "Fire Barrage deals $s0% more damage.",
                                   "Barrage de feu inflige $s0% de dégâts supplémentaires.",
                                   "«Огненный шквал» наносит на $s0% больше урона."))})]),
            "C1": ph(115, placeholder(1025,
                ("Herz des Lauffeuers", "Wildfire Heart", "Cœur de feu sauvage", "Сердце пожара"),
                ("Deine nächsten 3 Feuerzauber innerhalb von 10 Sek. treffen garantiert kritisch.",
                 "Your next 3 Fire spells within 10 sec are guaranteed critical strikes.",
                 "Vos 3 prochains sorts de Feu dans les 10 s sont des coups critiques assurés.",
                 "Ваши следующие 3 заклинания огня в течение 10 сек. гарантированно наносят критический урон."),
                "T_Icon_Fire_108.htex", SCHOOL_FIRE)),
            "C2": ph(116, placeholder(1026,
                ("Essenatem", "Furnace Breath", "Souffle de fournaise", "Дыхание горна"),
                ("Speit einen Feuerkegel, der Gegnern vor dir Schaden zufügt und sie 3 Sek. lang desorientiert.",
                 "Breathes a cone of fire that damages enemies in front of you and disorients them for 3 sec.",
                 "Crache un cône de feu qui blesse les ennemis devant vous et les désoriente pendant 3 s.",
                 "Выдыхает конус пламени, нанося урон врагам перед вами и дезориентируя их на 3 сек."),
                "T_Icon_Fire_105.htex", SCHOOL_FIRE)),
            "CAP": talent(26, patch(150)),
        }),
    ],
}

def trigger(spell_id):
    """Casts ``spell_id`` on the caster whenever the spell is cast (talent sub-passives)."""
    return {"type": TRIGGER_SPELL, "triggerspell": spell_id, "targeta": T_CASTER}


def weapon_strike(spell_id, name, description, icon, weapon_pct, target, radius, cost, cooldown, visualization,
                  width=0, maxtargets=0):
    """An instant warrior area technique without an explicit target: weapon damage around the caster
    (SourceAreaEnemy) or along its facing (LineEnemy, ``width`` yards wide). Fields follow Cleave."""
    effect = {"type": WEAPON_PERCENT_DAMAGE, "basepoints": weapon_pct, "targeta": target, "radius": radius}
    if width:
        effect["miscvalueb"] = width
    fields = {"attributes": WEAPON_AOE_ATTRS, "spellSchool": SCHOOL_PHYSICAL, "icon": ICONS + icon,
              "powertype": POWER_RAGE, "cost": cost, "cooldown": str(cooldown), "visualization_id": visualization,
              "effects": [effect], **text_fields(name, description)}
    if maxtargets:
        fields["maxtargets"] = maxtargets
    return Spell(spell_id, fields)


def weapon_path(mask, slots, item_class=ITEM_CLASS_WEAPON, off_hand=False):
    """Gives every spell of a path (ranks and extra spells) the path's weapon requirement, unless the
    spell names its own (Weapon Mastery's per-subclass sub-passives). ``off_hand`` also demands a
    weapon in the off hand (Dual Wield)."""
    for node in slots.values():
        for draft in node["ranks"] + node["extra"]:
            draft.fields.setdefault("itemclass", item_class)
            draft.fields.setdefault("itemsubclassmask", mask)
            if off_hand:
                draft.attr_b |= ATTR_B_REQUIRES_OFFHAND_WEAPON
    return slots


# Spear: the Momentum buff, granted by Momentum procs and by Whirling Momentum on every Spear Whirl.
# Each stack adds 10% attack speed and 10% Spear Storm damage; every proc refreshes the duration.
MOMENTUM_BUFF = Spell(1131, {
    "attributes": [BUFF_ATTRS[0], BUFF_ATTRS[1] | ATTR_B_SCALE_WITH_STACKS], "spellSchool": SCHOOL_PHYSICAL,
    "positive": 1, "duration": 30000, "stackamount": 5, "stack_reset_policy": 1,
    "icon": ICONS + "T_Icon_Nature_111.htex", "visualization_id": 161,  # Warrior - Momentum
    "effects": [aura(MOD_ATTACK_SPEED, 10), mod(OP_DAMAGE, 0x10000, 10, pct=True)],
    **text_fields(("Schwung", "Momentum", "Élan", "Натиск"), ("", "", "", ""),
                  ("Angriffstempo um $s0% je Stapel erhöht.", "Attack speed increased by $s0% per stack.",
                   "Vitesse d'attaque augmentée de $s0% par cumul.", "Скорость атаки повышена на $s0% за каждый заряд."))})


def mastery_passive(spell_id, subclass, name, icon, effects, **extra):
    """A hidden Weapon Mastery sub-passive, active only with a two-handed weapon of that subclass."""
    return passive(spell_id, name, ("", "", "", ""), icon, SCHOOL_PHYSICAL, effects,
                   itemclass=ITEM_CLASS_WEAPON, itemsubclassmask=1 << subclass, **extra)


# Two-Hander: Weapon Mastery's sub-passives (cast by its TriggerSpell effects) and what they trigger.
WEAPON_MASTERY_SPELLS = [
    mastery_passive(1142, SUB_TWO_HAND_AXE,
                    ("Waffenmeisterschaft: Axt", "Weapon Mastery: Axe", "Maîtrise des armes : hache", "Мастерство оружия: топор"),
                    "T_Icon_BloodCombat_119.htex", [aura(MOD_MELEE_CRIT, 5)]),
    mastery_passive(1143, SUB_TWO_HAND_SWORD,
                    ("Waffenmeisterschaft: Schwert", "Weapon Mastery: Sword", "Maîtrise des armes : épée", "Мастерство оружия: меч"),
                    "T_Icon_BloodCombat_97.htex", [proc(1144, T_CASTER)],
                    procflags=DONE_MELEE_AUTO, procchance=8, proccooldown=3000),
    Spell(1144, {
        "attributes": [0, 128], "spellSchool": SCHOOL_PHYSICAL, "icon": ICONS + "T_Icon_BloodCombat_97.htex",
        "itemclass": ITEM_CLASS_WEAPON, "itemsubclassmask": 1 << SUB_TWO_HAND_SWORD,
        "effects": [{"type": EXTRA_ATTACKS, "basepoints": 1, "targeta": T_CASTER}],
        **text_fields(("Zusätzlicher Angriff", "Extra Attack", "Attaque supplémentaire", "Дополнительная атака"),
                      ("", "", "", ""))}),
    mastery_passive(1145, SUB_TWO_HAND_MACE,
                    ("Waffenmeisterschaft: Streitkolben", "Weapon Mastery: Mace", "Maîtrise des armes : masse", "Мастерство оружия: булава"),
                    "T_Icon_BloodCombat_49.htex", [proc(1146)],
                    procflags=DONE_MELEE_AUTO, procchance=6, proccooldown=10000),
    Spell(1146, {
        "attributes": DEBUFF_ATTRS, "spellSchool": SCHOOL_PHYSICAL, "duration": 1500, "mechanic": MECHANIC_STUN,
        "icon": ICONS + "T_Icon_BloodCombat_35.htex",
        "itemclass": ITEM_CLASS_WEAPON, "itemsubclassmask": 1 << SUB_TWO_HAND_MACE,
        "effects": [aura(MOD_STUN, target=T_ENEMY)],
        **text_fields(("Betäubender Hieb", "Stunning Blow", "Coup étourdissant", "Оглушающий удар"),
                      ("", "", "", ""),
                      ("Betäubt.", "Stunned.", "Étourdi.", "Оглушён."))}),
]


WARRIOR = {
    "class_id": 1, "tab_id": 4, "classmask": 1, "icon": "S_Class_Warrior.htex",
    "paths": [
        ("TALENT_PATH_SPEAR", ("Speer", "Spear", "Lance", "Копьё"), 0xFF6FC7A0, weapon_path(SPEAR_MASK, {
            "A1": talent(249, *[passive(1128 + rank,
                ("Schwung", "Momentum", "Élan", "Натиск"),
                (f"Eure Treffer mit einem Speer haben eine Chance von {chance}%, Euch Schwung zu verleihen: Euer Angriffstempo steigt 30 Sek. lang um 10%, bis zu 5-mal stapelbar. Jeder neue Schwung erneuert die Dauer, auch bei 5 Stapeln.",
                 f"Your spear hits have a {chance}% chance to grant you Momentum: your attack speed is increased by 10% for 30 sec, stacking up to 5 times. Every proc refreshes the duration, even at 5 stacks.",
                 f"Vos coups de lance ont {chance}% de chances de vous conférer Élan : votre vitesse d'attaque augmente de 10% pendant 30 s, cumulable jusqu'à 5 fois. Chaque déclenchement renouvelle la durée, même à 5 cumuls.",
                 f"Ваши удары копьём с вероятностью {chance}% дают вам «Натиск»: скорость атаки повышается на 10% на 30 сек., суммируется до 5 раз. Каждое срабатывание обновляет длительность, даже при 5 зарядах."),
                "T_Icon_Nature_111.htex", SCHOOL_PHYSICAL, [proc(1131, T_CASTER)],
                attributes=PROC_ONCE_PASSIVE_ATTRS, procflags=DONE_MELEE_AUTO | DONE_MELEE_SPELL, procchance=chance)
                for rank, chance in enumerate((10, 20, 30))],
                extra=[MOMENTUM_BUFF]),
            "A3": talent(250, weapon_strike(1132,
                ("Speerwirbel", "Spear Whirl", "Tourbillon de lance", "Вихрь копья"),
                ("Ihr wirbelt Euren Speer umher und fügt allen Gegnern im Umkreis von 6,5 Metern $s0% Waffenschaden zu.",
                 "You whirl your spear around, dealing $s0% weapon damage to all enemies within 6.5 yards.",
                 "Vous faites tournoyer votre lance et infligez $s0% des dégâts de l'arme à tous les ennemis à moins de 6,5 mètres.",
                 "Вы раскручиваете копьё, нанося $s0% урона оружием всем врагам в радиусе 6,5 м."),
                "T_Icon_Nature_187.htex", 80, T_SOURCE_AREA_ENEMY, 6.5, cost=20, cooldown=8000, visualization=158)),  # Warrior - Spear Whirl
            "A2": talent(36, patch(213, ("Donnernder Ansturm", "Thundering Charge", "Charge tonitruante", "Громовой натиск"),
                                   icon="T_Icon_Nature_117.htex")),
            "B1": talent(251, weapon_strike(1133,
                ("Durchbohren", "Impale", "Empalement", "Пронзание"),
                ("Ihr stoßt Euren Speer nach vorn und fügt bis zu 5 Gegnern in einer 8 Meter langen Linie vor Euch $s0% Waffenschaden zu.",
                 "Thrust your spear forward, dealing $s0% weapon damage to up to 5 enemies in an 8 yard line in front of you.",
                 "Vous projetez votre lance en avant et infligez $s0% des dégâts de l'arme à 5 ennemis au maximum sur une ligne de 8 mètres devant vous.",
                 "Вы делаете выпад копьём, нанося $s0% урона оружием не более чем 5 врагам на линии длиной 8 м перед вами."),
                "T_Icon_Nature_45.htex", 120, T_LINE_ENEMY, 8, width=2, cost=25, cooldown=10000,
                visualization=159, maxtargets=5)),  # Warrior - Impale
            "M": talent(252, passive(1134,
                ("Speermeisterschaft", "Spear Mastery", "Maîtrise de la lance", "Мастерство копья"),
                ("Erhöht den Schaden Eures Speerwirbels und Eures Durchbohrens um $s0%.",
                 "Increases the damage of your Spear Whirl and Impale by $s0%.",
                 "Augmente de $s0% les dégâts de votre Tourbillon de lance et de votre Empalement.",
                 "Увеличивает урон «Вихря копья» и «Пронзания» на $s0%."),
                "T_Icon_Nature_20.htex", SCHOOL_PHYSICAL, [mod(OP_DAMAGE, 0x4000 | 0x8000, 15, pct=True)])),
            "B2": talent(253, passive(1135,
                ("Wirbelnder Schwung", "Whirling Momentum", "Élan tourbillonnant", "Вихревой натиск"),
                ("Jeder Speerwirbel, der einen Gegner trifft, verleiht Euch einen Stapel Schwung.",
                 "Every Spear Whirl that hits an enemy grants you a stack of Momentum.",
                 "Chaque Tourbillon de lance qui touche un ennemi vous confère un cumul d'Élan.",
                 "Каждый «Вихрь копья», поразивший врага, даёт вам один заряд «Натиска»."),
                "T_Icon_Nature_153.htex", SCHOOL_PHYSICAL, [proc(1131, T_CASTER)],
                attributes=PROC_ONCE_PASSIVE_ATTRS, procflags=DONE_MELEE_SPELL, procfamily=0x4000, procchance=100)),
            "C1": talent(254, passive(1136,
                ("Scharfe Spitze", "Keen Point", "Pointe acérée", "Острый наконечник"),
                ("Erhöht die kritische Trefferchance Eures Durchbohrens um $s0%.",
                 "Increases the critical strike chance of your Impale by $s0%.",
                 "Augmente de $s0% les chances de coup critique de votre Empalement.",
                 "Повышает шанс критического удара «Пронзания» на $s0%."),
                "T_Icon_Nature_118.htex", SCHOOL_PHYSICAL, [mod(OP_CRIT, 0x8000, 15)])),
            "C2": talent(255, passive(1137,
                ("Kampfrhythmus", "Battle Rhythm", "Rythme de bataille", "Боевой ритм"),
                ("Verringert die Abklingzeit Eures Durchbohrens um 2 Sek.",
                 "Reduces the cooldown of your Impale by 2 sec.",
                 "Réduit de 2 s le temps de recharge de votre Empalement.",
                 "Сокращает время восстановления «Пронзания» на 2 сек."),
                "T_Icon_Nature_124.htex", SCHOOL_PHYSICAL, [mod(OP_COOLDOWN, 0x8000, -2000)])),
            "CAP": talent(256, weapon_strike(1138,
                ("Speersturm", "Spear Storm", "Tempête de lances", "Буря копий"),
                ("Ihr entfesselt einen Sturm aus Speerstößen und fügt allen Gegnern im Umkreis von 6,5 Metern $s0% Waffenschaden zu. Jeder Stapel Schwung erhöht den Schaden um 10%, ohne verbraucht zu werden.",
                 "Unleash a storm of spear thrusts, dealing $s0% weapon damage to all enemies within 6.5 yards. Each stack of Momentum increases the damage by 10% and is not consumed.",
                 "Déchaînez une tempête de coups de lance qui inflige $s0% des dégâts de l'arme à tous les ennemis à moins de 6,5 mètres. Chaque cumul d'Élan augmente les dégâts de 10% sans être consommé.",
                 "Вы обрушиваете бурю ударов копьём, нанося $s0% урона оружием всем врагам в радиусе 6,5 м. Каждый заряд «Натиска» увеличивает урон на 10% и не расходуется."),
                "T_Icon_Nature_104.htex", 200, T_SOURCE_AREA_ENEMY, 6.5, cost=30, cooldown=20000, visualization=160)),  # Warrior - Spear Storm
        })),
        ("TALENT_PATH_ARMS", ("Zweihänder", "Two-Hander", "Arme à deux mains", "Двуручник"), 0xFFE65A45, weapon_path(TWO_HAND_MASK, {
            "A1": talent(9,
                patch(94, ("Gezackte Klinge", "Jagged Edge", "Lame dentelée", "Зазубренный клинок"),
                      ("Erhöht den Schaden Eures Verwundens um $s0%.", "Increases the damage of your Rend by $s0%.",
                       "Augmente de $s0% les dégâts de votre Pourfendre.", "Увеличивает урон «Кровопускания» на $s0%."),
                      [mod(OP_DAMAGE, 0x2, 20, pct=True)]),
                patch(95, ("Gezackte Klinge", "Jagged Edge", "Lame dentelée", "Зазубренный клинок"),
                      ("Erhöht den Schaden Eures Verwundens um $s0%.", "Increases the damage of your Rend by $s0%.",
                       "Augmente de $s0% les dégâts de votre Pourfendre.", "Увеличивает урон «Кровопускания» на $s0%."),
                      [mod(OP_DAMAGE, 0x2, 40, pct=True)])),
            "A2": talent(257, passive(1139,
                ("Rüstung zerschmettern", "Shatter Armor", "Briser l'armure", "Сокрушение брони"),
                ("Jeder Treffer mit Eurer Zweihandwaffe verringert die Rüstung des Ziels 20 Sek. lang um 3%, bis zu 5-mal stapelbar.",
                 "Each hit with your two-handed weapon reduces the target's armor by 3% for 20 sec, stacking up to 5 times.",
                 "Chaque coup porté avec votre arme à deux mains réduit l'armure de la cible de 3% pendant 20 s, cumulable jusqu'à 5 fois.",
                 "Каждый удар вашим двуручным оружием снижает броню цели на 3% на 20 сек., суммируется до 5 раз."),
                "T_Icon_BloodCombat_83.htex", SCHOOL_PHYSICAL, [proc(1140)],
                procflags=DONE_MELEE_AUTO | DONE_MELEE_SPELL, procchance=100),
                extra=[Spell(1140, {
                    "attributes": [DEBUFF_ATTRS[0], DEBUFF_ATTRS[1] | ATTR_B_SCALE_WITH_STACKS],
                    "spellSchool": SCHOOL_PHYSICAL, "duration": 20000, "stackamount": 5, "stack_reset_policy": 1,
                    "icon": ICONS + "T_Icon_BloodCombat_83.htex",
                    "effects": [aura(MOD_RESIST_PCT, -3, target=T_ENEMY)],
                    **text_fields(("Zerschmetterte Rüstung", "Shattered Armor", "Armure brisée", "Сокрушённая броня"),
                                  ("", "", "", ""),
                                  ("Rüstung verringert.", "Armor reduced.", "Armure réduite.", "Броня снижена."))})]),
            "A3": talent(132, passive(1123,
                ("Kampftrance", "Battle Trance", "Transe guerrière", "Боевой транс"),
                ("Nachdem Ihr einen Gegner getötet habt, verursacht Ihr 12 Sek. lang 10% mehr Schaden.",
                 "After killing an enemy, you deal 10% more damage for 12 sec.",
                 "Après avoir tué un ennemi, vous infligez 10% de dégâts supplémentaires pendant 12 s.",
                 "После убийства врага вы наносите на 10% больше урона в течение 12 сек."),
                "T_Icon_BloodCombat_80.htex", SCHOOL_PHYSICAL, [proc(1124, T_CASTER)],
                procflags=KILL, procchance=100),
                extra=[Spell(1124, {
                    "attributes": BUFF_ATTRS, "spellSchool": SCHOOL_PHYSICAL, "positive": 1,
                    "duration": 12000, "icon": ICONS + "T_Icon_BloodCombat_80.htex",
                    "visualization_id": 12, "effects": [aura(DMG_DONE_PCT, 10)],
                    **text_fields(("Kampftrance", "Battle Trance", "Transe guerrière", "Боевой транс"), ("", "", "", ""),
                                  ("Verursachter Schaden um $s0% erhöht.", "Damage dealt increased by $s0%.",
                                   "Dégâts infligés augmentés de $s0%.", "Наносимый урон увеличен на $s0%."))})]),
            "B1": talent(121, passive(1102,
                ("Anhaltende Wunden", "Lingering Wounds", "Plaies persistantes", "Незаживающие раны"),
                ("Euer Verwunden hält 6 Sek. länger an.", "Your Rend lasts 6 sec longer.",
                 "Votre Pourfendre dure 6 s de plus.", "«Кровопускание» длится на 6 сек. дольше."),
                "T_Icon_BloodCombat_87.htex", SCHOOL_PHYSICAL, [mod(OP_DURATION, 0x2, 6000)])),
            "M": talent(258, passive(1141,
                ("Waffenmeisterschaft", "Weapon Mastery", "Maîtrise des armes", "Мастерство оружия"),
                ("Hängt von Eurer Zweihandwaffe ab. Axt: Eure kritische Trefferchance im Nahkampf ist um 5% erhöht. Schwert: Eure automatischen Angriffe haben eine Chance von 8%, Euch einen zusätzlichen Angriff zu gewähren. Streitkolben: Eure automatischen Angriffe haben eine Chance von 6%, das Ziel 1,5 Sek. lang zu betäuben.",
                 "Depends on your two-handed weapon. Axe: your melee critical strike chance is increased by 5%. Sword: your auto-attacks have an 8% chance to grant you an extra attack. Mace: your auto-attacks have a 6% chance to stun the target for 1.5 sec.",
                 "Dépend de votre arme à deux mains. Hache : vos chances de coup critique en mêlée augmentent de 5%. Épée : vos attaques automatiques ont 8% de chances de vous accorder une attaque supplémentaire. Masse : vos attaques automatiques ont 6% de chances d'étourdir la cible pendant 1,5 s.",
                 "Зависит от вашего двуручного оружия. Топор: шанс критического удара в ближнем бою повышается на 5%. Меч: ваши автоатаки с вероятностью 8% дают вам дополнительную атаку. Булава: ваши автоатаки с вероятностью 6% оглушают цель на 1,5 сек."),
                "T_Icon_BloodCombat_13.htex", SCHOOL_PHYSICAL, [trigger(1142), trigger(1143), trigger(1145)]),
                extra=WEAPON_MASTERY_SPELLS),
            "B2": talent(122, passive(1103,
                ("Henker", "Headsman", "Bourreau", "Палач"),
                ("Verringert die Abklingzeit Eures Hinrichtens um 5 Sek. und erhöht seine kritische Trefferchance um 20%.",
                 "Reduces the cooldown of Execute by 5 sec and increases its critical strike chance by 20%.",
                 "Réduit de 5 s le temps de recharge d'Exécution et augmente ses chances de coup critique de 20%.",
                 "Сокращает время восстановления «Казни» на 5 сек. и повышает её шанс критического удара на 20%."),
                "T_Icon_BloodCombat_71.htex", SCHOOL_PHYSICAL,
                [mod(OP_COOLDOWN, 0x20, -5000), mod(OP_CRIT, 0x20, 20)])),
            "C1": talent(259, weapon_strike(1147,
                ("Erdspalter", "Earthsplitter", "Fend-la-terre", "Раскол земли"),
                ("Ihr schmettert Eure Waffe auf den Boden und fügt allen Gegnern in einer 10 Meter langen Linie vor Euch $s0% Waffenschaden zu.",
                 "Slam your weapon into the ground, dealing $s0% weapon damage to all enemies in a 10 yard line in front of you.",
                 "Vous abattez votre arme sur le sol et infligez $s0% des dégâts de l'arme à tous les ennemis sur une ligne de 10 mètres devant vous.",
                 "Вы обрушиваете оружие на землю, нанося $s0% урона оружием всем врагам на линии длиной 10 м перед вами."),
                "T_Icon_BloodCombat_68.htex", 110, T_LINE_ENEMY, 10, width=3, cost=25, cooldown=12000, visualization=37)),
            "C2": talent(120, passive(1100,
                ("Offene Adern", "Open Veins", "Veines ouvertes", "Вскрытые вены"),
                ("Kritische Treffer Eurer Waffentechniken lassen das Ziel 6 Sek. lang bluten.",
                 "Critical strikes of your weapon techniques make the target bleed for 6 sec.",
                 "Les coups critiques de vos techniques d'arme font saigner la cible pendant 6 s.",
                 "Критические удары ваших приёмов вызывают у цели кровотечение на 6 сек."),
                "T_Icon_BloodCombat_106.htex", SCHOOL_PHYSICAL, [proc(1101)],
                procflags=DONE_MELEE_SPELL, procchance=100, procexflags=EX_CRIT),
                extra=[Spell(1101, {
                    "attributes": DEBUFF_ATTRS, "spellSchool": SCHOOL_PHYSICAL, "dmgclass": DMG_CLASS_MELEE, "duration": 6000,
                    "icon": ICONS + "T_Icon_BloodCombat_106.htex", "visualization_id": 6,
                    "maxlevel": 10, "baselevel": 1, "spelllevel": 1,
                    "effects": [{**aura(PERIODIC_DAMAGE, 3, target=T_ENEMY), "pointsperlevel": 0.6,
                                 "amplitude": 2000}],
                    **text_fields(("Offene Ader", "Open Vein", "Veine ouverte", "Вскрытая вена"),
                                  ("", "", "", ""),
                                  ("Erleidet $s0 Schaden alle $I0.", "Suffers $s0 damage every $I0.",
                                   "Subit $s0 points de dégâts toutes les $I0.", "Получает $s0 ед. урона каждые $I0."))})]),
            "CAP": talent(34, patch(209)),
        })),
        ("TALENT_PATH_BATTLE", ("Zwei Waffen", "Dual Wield", "Ambidextrie", "Две руки"), 0xFFF0903C, weapon_path(DUAL_WIELD_MASK, {
            "A1": talent(129, passive(1120,
                ("Kochendes Blut", "Boiling Blood", "Sang bouillonnant", "Кипящая кровь"),
                ("Verringert die Abklingzeit von Blutrausch um 20 Sek.",
                 "Reduces the cooldown of Bloodrush by 20 sec.",
                 "Réduit de 20 s le temps de recharge de Ruée sanglante.",
                 "Сокращает время восстановления «Прилива крови» на 20 сек."),
                "T_Icon_Fire_115.htex", SCHOOL_PHYSICAL, [mod(OP_COOLDOWN, 0x8, -20000)])),
            "A2": talent(260, *[passive(1148 + rank,
                ("Raserei", "Frenzy", "Frénésie", "Бешенство"),
                (f"Jeder Treffer mit Eurer Nebenhandwaffe gewährt Euch {rage} Wut. Solange Ihr mindestens 50 Wut habt, verursacht Ihr {pct}% mehr Nahkampfschaden.",
                 f"Each hit with your off-hand weapon grants you {rage} Rage. While you have at least 50 Rage, you deal {pct}% more melee damage.",
                 f"Chaque coup porté avec votre arme de main gauche vous confère {rage} points de rage. Tant que vous avez au moins 50 points de rage, vous infligez {pct}% de dégâts de mêlée supplémentaires.",
                 f"Каждый удар оружием в левой руке даёт вам {rage} ед. ярости. Пока у вас не меньше 50 ед. ярости, вы наносите на {pct}% больше урона в ближнем бою."),
                "T_Icon_Fire_119.htex", SCHOOL_PHYSICAL,
                [proc(1150 + rank, T_CASTER), power_threshold_damage(POWER_RAGE, 50, pct)],
                procflags=DONE_OFFHAND_ATTACK, procchance=100)
                for rank, (rage, pct) in enumerate(((2, 5), (4, 10)))],
                extra=[energize(1150 + rank, rage, ("Raserei", "Frenzy", "Frénésie", "Бешенство"), "T_Icon_Fire_119.htex",
                                power=POWER_RAGE, visualization=None)
                       for rank, rage in enumerate((2, 4))]),
            "A3": talent(8, patch(93,
                ("Sparsame Bewegung", "Economy of Motion", "Économie de mouvement", "Экономия движений"),
                ("Verringert die Wutkosten Eures Schlags um 5.", "Reduces the Rage cost of your Strike by 5.",
                 "Réduit de 5 le coût en rage de votre Frappe.", "Снижает затраты ярости на «Удар» на 5."),
                [mod(OP_COST, 0x1, -5)], icon="T_Icon_Fire_120.htex")),
            "B1": talent(33,
                patch(206, ("Geschliffener Stahl", "Honed Steel", "Acier affûté", "Отточенная сталь"),
                      ("Erhöht den Schaden Eurer Waffentechniken um $s0%.", "Increases the damage of your weapon techniques by $s0%.",
                       "Augmente de $s0% les dégâts de vos techniques d'arme.", "Увеличивает урон ваших приёмов на $s0%."),
                      [mod(OP_DAMAGE, 0x1061, 5, pct=True)], icon="T_Icon_Fire_22.htex"),
                patch(207, ("Geschliffener Stahl", "Honed Steel", "Acier affûté", "Отточенная сталь"),
                      ("Erhöht den Schaden Eurer Waffentechniken um $s0%.", "Increases the damage of your weapon techniques by $s0%.",
                       "Augmente de $s0% les dégâts de vos techniques d'arme.", "Увеличивает урон ваших приёмов на $s0%."),
                      [mod(OP_DAMAGE, 0x1061, 10, pct=True)], icon="T_Icon_Fire_22.htex")),
            "M": talent(261, Spell(1152, {
                "attributes": STRIKE_ATTRS, "spellSchool": SCHOOL_PHYSICAL, "icon": ICONS + "T_Icon_Fire_30.htex",
                "powertype": POWER_RAGE, "cost": 20, "cooldown": "6000", "facing": 1, "rangetype": 6,
                "visualization_id": 103,  # Scout - Twin Slash
                "effects": [{"type": WEAPON_PERCENT_DAMAGE, "basepoints": 70, "targeta": T_ENEMY},
                            {"type": WEAPON_PERCENT_DAMAGE, "basepoints": 70, "miscvaluea": 1, "targeta": T_ENEMY}],
                **text_fields(("Zwillingsschlag", "Twin Strike", "Frappe jumelle", "Двойной удар"),
                              ("Ihr schlagt mit beiden Waffen zu und fügt dem Ziel $s0% Schaden Eurer Haupthandwaffe und $s1% Schaden Eurer Nebenhandwaffe zu.",
                               "Strike with both weapons, dealing $s0% main-hand weapon damage and $s1% off-hand weapon damage to the target.",
                               "Frappez avec vos deux armes et infligez à la cible $s0% des dégâts de votre arme de main droite et $s1% des dégâts de votre arme de main gauche.",
                               "Вы бьёте обоими оружиями, нанося цели $s0% урона оружием в правой руке и $s1% урона оружием в левой руке."))})),
            "B2": talent(262, passive(1153,
                ("Beidhändigkeit", "Ambidexterity", "Habileté ambidextre", "Обоерукость"),
                ("Erhöht die kritische Trefferchance Eures Zwillingsschlags um $s0%.",
                 "Increases the critical strike chance of your Twin Strike by $s0%.",
                 "Augmente de $s0% les chances de coup critique de votre Frappe jumelle.",
                 "Повышает шанс критического удара «Двойного удара» на $s0%."),
                "T_Icon_Fire_64.htex", SCHOOL_PHYSICAL, [mod(OP_CRIT, 0x40000, 15)])),
            "C1": talent(131, passive(1122,
                ("Stimme des Heerzugs", "Voice of the Warhost", "Voix de l'ost", "Голос воинства"),
                ("Erhöht die Dauer von Schlachtruf und Demoralisierendem Ruf um 50%.",
                 "Increases the duration of Battlecry and Demoralizing Shout by 50%.",
                 "Augmente de 50% la durée de Cri de guerre et de Cri démoralisant.",
                 "Увеличивает длительность «Боевого клича» и «Деморализующего крика» на 50%."),
                "T_Icon_Fire_88.htex", SCHOOL_PHYSICAL, [mod(OP_DURATION, 0xA00, 50, pct=True)])),
            "C2": talent(134, passive(1126,
                ("Verletzter Stolz", "Wounded Pride", "Fierté blessée", "Уязвлённая гордость"),
                ("Ein kritischer Nahkampftreffer gegen Euch versetzt Euch in Rage: Ihr verursacht 8 Sek. lang 15% mehr Schaden.",
                 "Taking a critical melee hit sends you into a rage, increasing damage dealt by 15% for 8 sec.",
                 "Subir un coup critique en mêlée vous enrage et augmente vos dégâts de 15% pendant 8 s.",
                 "Получив критический удар в ближнем бою, вы впадаете в ярость: наносимый урон повышается на 15% на 8 сек."),
                "T_Icon_Fire_79.htex", SCHOOL_PHYSICAL, [proc(1154, T_CASTER)],
                procflags=TAKEN_MELEE_AUTO_ATTACK, procexflags=EX_CRIT, procchance=100),
                extra=[Spell(1154, {
                    "attributes": BUFF_ATTRS, "spellSchool": SCHOOL_PHYSICAL, "positive": 1,
                    "duration": 8000, "icon": ICONS + "T_Icon_Fire_79.htex",
                    "visualization_id": 12, "effects": [aura(DMG_DONE_PCT, 15)],
                    **text_fields(("Verletzter Stolz", "Wounded Pride", "Fierté blessée", "Уязвлённая гордость"), ("", "", "", ""),
                                  ("Verursachter Schaden um $s0% erhöht.", "Damage dealt increased by $s0%.",
                                   "Dégâts infligés augmentés de $s0%.", "Наносимый урон увеличен на $s0%."))})]),
            "CAP": talent(135, Spell(1127, {
                "attributes": SELF_ACTIVE_ATTRS, "spellSchool": SCHOOL_PHYSICAL, "positive": 1,
                "icon": ICONS + "T_Icon_Fire_12.htex", "duration": 30000, "cooldown": "120000",
                "powertype": POWER_RAGE, "cost": 0, "visualization_id": 31,
                "effects": [aura(DMG_DONE_PCT, 20), aura(DMG_TAKEN_PCT, 10)],
                **text_fields(("Schwur des Berserkers", "Berserker's Oath", "Serment du berserker", "Клятва берсерка"),
                              ("Ihr verfallt $D lang in Raserei: Ihr verursacht $s0% mehr Schaden, erleidet aber auch 10% mehr Schaden.",
                               "You fall into a frenzy for $D: you deal $s0% more damage, but also take 10% more damage.",
                               "Vous entrez en frénésie pendant $D : vous infligez $s0% de dégâts en plus, mais en subissez aussi 10% de plus.",
                               "Вы впадаете в неистовство на $D: наносите на $s0% больше урона, но и получаете на 10% больше."),
                              ("Verursachter Schaden um $s0% erhöht, erlittener Schaden um 10% erhöht.",
                               "Damage dealt increased by $s0%, damage taken increased by 10%.",
                               "Dégâts infligés augmentés de $s0%, dégâts subis augmentés de 10%.",
                               "Наносимый урон увеличен на $s0%, получаемый — на 10%."))})),
        }, off_hand=True)),
        ("TALENT_PATH_PROTECTION", ("Bollwerk", "Bulwark", "Rempart", "Оплот"), 0xFF78AEE0, weapon_path(SHIELD_MASK, {
            "A1": talent(15,
                patch(139, ("Eisenhaut", "Ironhide", "Peau de fer", "Железная шкура"),
                      ("Erhöht Eure Rüstung um $s0%.", "Increases your armor by $s0%.",
                       "Augmente votre armure de $s0%.", "Увеличивает вашу броню на $s0%."),
                      [aura(MOD_RESIST_PCT, 5)], icon="T_Icon_Frost_23.htex"),
                patch(140, ("Eisenhaut", "Ironhide", "Peau de fer", "Железная шкура"),
                      ("Erhöht Eure Rüstung um $s0%.", "Increases your armor by $s0%.",
                       "Augmente votre armure de $s0%.", "Увеличивает вашу броню на $s0%."),
                      [aura(MOD_RESIST_PCT, 10)], icon="T_Icon_Frost_23.htex")),
            "A2": talent(30, patch(202,
                ("Unbeugsamer Blick", "Unyielding Glare", "Regard inflexible", "Непреклонный взгляд"),
                ("Erhöht die von Euren Kriegerfähigkeiten erzeugte Bedrohung um 30%.",
                 "Increases the threat generated by your warrior abilities by 30%.",
                 "Augmente de 30% la menace générée par vos techniques de guerrier.",
                 "Увеличивает угрозу от ваших способностей воина на 30%."), icon="T_Icon_Frost_95.htex")),
            "A3": talent(31, patch(204, icon="T_Icon_Frost_44.htex")),
            "B1": talent(35, patch(211, icon="T_Icon_Frost_38.htex")),
            "M": talent(125, passive(1110,
                ("Die Klinge lesen", "Read the Blade", "Lire la lame", "Читать клинок"),
                ("Erhöht Eure Chance, Nahkampfangriffen auszuweichen, um $s0%.",
                 "Increases your chance to dodge melee attacks by $s0%.",
                 "Augmente de $s0% vos chances d'esquiver les attaques en mêlée.",
                 "Повышает вероятность уклониться от атак ближнего боя на $s0%."),
                "T_Icon_Frost_26.htex", SCHOOL_PHYSICAL, [aura(MOD_DODGE, 4)])),
            "B2": talent(126, Spell(1111, {
                "attributes": SELF_ACTIVE_ATTRS, "spellSchool": SCHOOL_PHYSICAL, "positive": 1,
                "icon": ICONS + "T_Icon_Frost_48.htex", "duration": 10000, "cooldown": "180000",
                "powertype": POWER_RAGE, "cost": 0, "visualization_id": 36,
                "effects": [aura(DMG_TAKEN_PCT, -50)],
                **text_fields(("Die Linie halten", "Hold the Line", "Tenir la ligne", "Держать строй"),
                              ("Verringert $D lang den erlittenen Schaden um 50%.",
                               "Reduces all damage taken by 50% for $D.",
                               "Réduit tous les dégâts subis de 50% pendant $D.",
                               "Снижает весь получаемый урон на 50% на $D."),
                              ("Erlittener Schaden um 50% verringert.", "Damage taken reduced by 50%.",
                               "Dégâts subis réduits de 50%.", "Получаемый урон снижен на 50%."))})),
            "C1": talent(127, passive(1112,
                ("Eiserne Antwort", "Iron Answer", "Réponse de fer", "Железный ответ"),
                ("Nachdem Ihr einem Nahkampfangriff ausgewichen seid oder ihn geblockt habt, schlagt Ihr mit $1155s0% Waffenschaden zurück und erzeugt dabei hohe Bedrohung. Höchstens einmal alle 4 Sek.",
                 "After you dodge or block a melee attack, you counterattack for $1155s0% weapon damage and generate high threat. Can occur once every 4 sec.",
                 "Après avoir esquivé ou bloqué une attaque en mêlée, vous contre-attaquez en infligeant $1155s0% des dégâts de l'arme et générez une forte menace. Une fois toutes les 4 s au maximum.",
                 "После уклонения от атаки ближнего боя или её блокирования вы контратакуете, нанося $1155s0% урона оружием и создавая высокую угрозу. Не чаще раза в 4 сек."),
                "T_Icon_Frost_31.htex", SCHOOL_PHYSICAL, [proc(1155)],
                procflags=TAKEN_MELEE_AUTO_ATTACK, procexflags=EX_DODGE | EX_BLOCK, procchance=100, proccooldown=4000),
                extra=[Spell(1155, {
                    "attributes": DEBUFF_ATTRS, "spellSchool": SCHOOL_PHYSICAL, "icon": ICONS + "T_Icon_Frost_31.htex",
                    "visualization_id": 26,  # Warrior - Strike
                    # Shield Slam's "additional threat" is 2.0; the counterattack is a taunt in disguise.
                    "threat_multiplier": 3.0,
                    "effects": [{"type": WEAPON_PERCENT_DAMAGE, "basepoints": 75, "targeta": T_ENEMY}],
                    **text_fields(("Eiserne Antwort", "Iron Answer", "Réponse de fer", "Железный ответ"),
                                  ("", "", "", ""))})]),
            "C2": talent(128, Spell(1113, {
                "attributes": SELF_ACTIVE_ATTRS, "spellSchool": SCHOOL_PHYSICAL, "positive": 1,
                "icon": ICONS + "T_Icon_Frost_42.htex", "duration": 4000, "cooldown": "45000",
                "powertype": POWER_RAGE, "cost": 10, "visualization_id": 17,  # Immunity
                "effects": [aura(DAMAGE_IMMUNITY, misc=MAGIC_SCHOOLS_MASK)],
                **text_fields(("Spiegelschild", "Mirrored Shield", "Bouclier miroir", "Зеркальный щит"),
                              ("Hebt Euren Schild und ignoriert 4 Sek. lang jeglichen magischen Schaden.",
                               "Raise your shield and ignore all magic damage for 4 sec.",
                               "Levez votre bouclier et ignorez tous les dégâts magiques pendant 4 s.",
                               "Поднимите щит и игнорируйте весь магический урон в течение 4 сек."),
                              ("Immun gegen magischen Schaden.", "Immune to magic damage.",
                               "Insensible aux dégâts magiques.", "Невосприимчивость к магическому урону."))})),
            "CAP": talent(32, patch(205, icon="T_Icon_Frost_21.htex")),
        }, item_class=ITEM_CLASS_ARMOR)),
    ],
}

CLERIC = {
    "class_id": 2, "tab_id": 5, "classmask": 2, "icon": "S_Class_Cleric.htex",
    "paths": [
        ("TALENT_PATH_HOLY", ("Gnade", "Grace", "Grâce", "Благодать"), 0xFFFFD66E, {
            "A1": talent(38, patch(220)),
            "A2": talent(20,
                patch(176, ("Gesegnete Erneuerung", "Blessed Renewal", "Renouveau béni", "Благословенное обновление"),
                      ("Erhöht die Heilung deines Erneuernden Lichts um $s0%.",
                       "Increases the healing of your Renewing Light by $s0%.",
                       "Augmente de $s0% les soins de votre Lumière rénovatrice.",
                       "Увеличивает исцеление «Обновляющего света» на $s0%."),
                      [mod(OP_PERIODIC, 0x8, 15, pct=True)]),
                patch(177, ("Gesegnete Erneuerung", "Blessed Renewal", "Renouveau béni", "Благословенное обновление"),
                      ("Erhöht die Heilung deines Erneuernden Lichts um $s0%.",
                       "Increases the healing of your Renewing Light by $s0%.",
                       "Augmente de $s0% les soins de votre Lumière rénovatrice.",
                       "Увеличивает исцеление «Обновляющего света» на $s0%."),
                      [mod(OP_PERIODIC, 0x8, 30, pct=True)])),
            "A3": talent(42, patch(228, icon="T_Icon_Gold_46.htex")),
            "B1": talent(11, patch(104)),
            "M": talent(12,
                patch(105, ("Himmlisches Zielen", "Celestial Aim", "Visée céleste", "Небесная точность"),
                      ("Erhöht die kritische Trefferchance von Heilendem Licht, Göttlicher Strafe und Heiligem Feuer um $s0%.",
                       "Increases the critical strike chance of Healing Light, Smite and Holy Fire by $s0%.",
                       "Augmente de $s0% les chances de coup critique de Lumière guérisseuse, Châtiment et Flammes sacrées.",
                       "Повышает шанс критического эффекта «Исцеляющего света», «Кары» и «Священного огня» на $s0%."),
                      [mod(OP_CRIT, 0x5, 4)], icon="T_Icon_Gold_37.htex"),
                patch(106, ("Himmlisches Zielen", "Celestial Aim", "Visée céleste", "Небесная точность"),
                      ("Erhöht die kritische Trefferchance von Heilendem Licht, Göttlicher Strafe und Heiligem Feuer um $s0%.",
                       "Increases the critical strike chance of Healing Light, Smite and Holy Fire by $s0%.",
                       "Augmente de $s0% les chances de coup critique de Lumière guérisseuse, Châtiment et Flammes sacrées.",
                       "Повышает шанс критического эффекта «Исцеляющего света», «Кары» и «Священного огня» на $s0%."),
                      [mod(OP_CRIT, 0x5, 8)], icon="T_Icon_Gold_37.htex")),
            "B2": ph(140, placeholder(1200,
                ("Nachglühendes Licht", "Lingering Light", "Lumière persistante", "Неугасающий свет"),
                ("Bei deinem Tod wirst du 15 Sek. lang zu einem Geist des Lichts und kannst weiter heilen.",
                 "Upon death, become a spirit of light for 15 sec and keep healing your allies.",
                 "À votre mort, devenez un esprit de lumière pendant 15 s et continuez à soigner vos alliés.",
                 "После смерти вы на 15 сек. становитесь духом света и продолжаете исцелять союзников."),
                "T_Icon_Gold_02.htex", SCHOOL_HOLY)),
            "C1": ph(141, placeholder(1201,
                ("Schwingen des Hüters", "Wings of the Warden", "Ailes du gardien", "Крылья хранителя"),
                ("Ruft einen Schutzgeist, der einen Verbündeten 10 Sek. lang schützt: 40% mehr erhaltene Heilung und ein verhinderter tödlicher Schlag.",
                 "Calls a guardian spirit to protect an ally for 10 sec, increasing healing received by 40% and preventing one killing blow.",
                 "Invoque un esprit gardien qui protège un allié pendant 10 s : soins reçus augmentés de 40% et un coup fatal évité.",
                 "Призывает дух-хранитель, оберегающий союзника 10 сек.: получаемое исцеление +40%, один смертельный удар предотвращается."),
                "T_Icon_Gold_39.htex", SCHOOL_HOLY)),
            "C2": ph(142, placeholder(1202,
                ("Ring der Heilung", "Ring of Mending", "Anneau de guérison", "Кольцо исцеления"),
                ("Heilt bis zu 5 Gruppenmitglieder im Umkreis von 15 Metern um das Ziel.",
                 "Heals up to 5 party members within 15 yards of the target.",
                 "Soigne jusqu'à 5 membres du groupe à moins de 15 mètres de la cible.",
                 "Исцеляет до 5 участников группы в радиусе 15 м от цели."),
                "T_Icon_Gold_72.htex", SCHOOL_HOLY)),
            "CAP": talent(143, Spell(1203, {
                "attributes": HEAL_ACTIVE_ATTRS, "spellSchool": SCHOOL_HOLY, "positive": 1,
                "icon": ICONS + "T_Icon_Gold_88.htex", "casttime": 2500, "cost": 80,
                # Movement | Interrupt, like every other player spell with a cast time:
                # without it the cast survives the caster running away.
                "interruptflags": 5,
                "cooldown": "1500", "visualization_id": 70, "rangetype": 5,
                "maxlevel": 10, "baselevel": 1, "spelllevel": 1,
                "effects": [{"type": HEAL, "basepoints": 30, "diesides": 8, "pointsperlevel": 1.5,
                             "targeta": T_CASTER_AREA_PARTY, "radius": 30.0, "powerbonusfactor": 0.3}],
                **text_fields(("Hymne der Morgenröte", "Hymn of Dawn", "Hymne de l'aube", "Гимн рассвета"),
                              ("Heilt dich und deine Gruppenmitglieder im Umkreis von 30 Metern um $s0.",
                               "Heals you and your party members within 30 yards for $s0.",
                               "Rend $s0 points de vie à vous et aux membres de votre groupe à moins de 30 mètres.",
                               "Восполняет $s0 ед. здоровья вам и участникам группы в радиусе 30 м."))})),
        }),
        ("TALENT_PATH_FAITH", ("Ägide", "Aegis", "Égide", "Эгида"), 0xFF9AD8FF, {
            "A1": talent(10, patch(98, ("Überfließende Vitalität", "Abundant Vitality", "Vitalité débordante", "Избыточная жизненная сила"))),
            "A2": talent(19, patch(175)),
            "A3": talent(39, patch(222)),
            "B1": talent(40, patch(224, icon="T_Icon_Gold_81.htex")),
            "M": talent(144, passive(1210,
                ("Standhafter Glaube", "Steadfast Faith", "Foi inébranlable", "Непоколебимая вера"),
                ("Verringert jeglichen erlittenen Schaden um 6%.", "Reduces all damage taken by 6%.",
                 "Réduit tous les dégâts subis de 6%.", "Снижает весь получаемый урон на 6%."),
                "T_Icon_Gold_05.htex", SCHOOL_HOLY, [aura(DMG_TAKEN_PCT, -6)])),
            "B2": ph(145, placeholder(1211,
                ("Widerhallende Auren", "Resounding Auras", "Auras retentissantes", "Звучные ауры"),
                ("Verdoppelt 8 Sek. lang die Wirkung deiner Auren.", "Doubles the strength of your auras for 8 sec.",
                 "Double la puissance de vos auras pendant 8 s.", "Удваивает силу ваших аур на 8 сек."),
                "T_Icon_Gold_71.htex", SCHOOL_HOLY)),
            "C1": ph(146, placeholder(1212,
                ("Geist entfachen", "Kindle the Spirit", "Raviver l'esprit", "Разжечь дух"),
                ("Erfüllt einen Verbündeten mit Macht und erhöht sein Tempo 15 Sek. lang um 20%.",
                 "Infuses an ally with power, increasing their haste by 20% for 15 sec.",
                 "Insuffle de la puissance à un allié et augmente sa hâte de 20% pendant 15 s.",
                 "Наполняет союзника силой, повышая его скорость на 20% на 15 сек."),
                "T_Icon_Gold_83.htex", SCHOOL_HOLY)),
            "C2": ph(147, placeholder(1213,
                ("Schützende Hände", "Sheltering Hands", "Mains protectrices", "Оберегающие руки"),
                ("Verringert den Schaden, den ein Verbündeter erleidet, 8 Sek. lang um 40%.",
                 "Reduces the damage an ally takes by 40% for 8 sec.",
                 "Réduit de 40% les dégâts subis par un allié pendant 8 s.",
                 "Снижает получаемый союзником урон на 40% на 8 сек."),
                "T_Icon_Gold_96.htex", SCHOOL_HOLY)),
            "CAP": talent(148, Spell(1214, {
                "attributes": SELF_ACTIVE_ATTRS, "spellSchool": SCHOOL_HOLY, "positive": 1,
                "icon": ICONS + "T_Icon_Gold_116.htex", "duration": 8000, "cooldown": "120000",
                "cost": 60, "rangetype": 5, "visualization_id": 76,
                "effects": [{"type": APPLY_AREA_AURA, "aura": DMG_TAKEN_PCT, "basepoints": -20, "radius": 30.0}],
                **text_fields(("Kuppel der Zuflucht", "Sanctuary Dome", "Dôme sanctuaire", "Купол убежища"),
                              ("Du und deine Gruppenmitglieder im Umkreis von 30 Metern erleidet $D lang 20% weniger Schaden.",
                               "You and your party members within 30 yards take 20% less damage for $D.",
                               "Vous et les membres de votre groupe à moins de 30 mètres subissez 20% de dégâts en moins pendant $D.",
                               "Вы и участники группы в радиусе 30 м получаете на 20% меньше урона в течение $D."),
                              ("Erlittener Schaden um 20% verringert.", "Damage taken reduced by 20%.",
                               "Dégâts subis réduits de 20%.", "Получаемый урон снижен на 20%."))})),
        }),
        ("TALENT_PATH_WRATH", ("Strahlen", "Radiance", "Rayonnement", "Сияние"), 0xFFFF7E45, {
            "A1": talent(18,
                patch(171, ("Sengendes Licht", "Searing Light", "Lumière incendiaire", "Опаляющий свет"),
                      ("Erhöht den Schaden von Göttlicher Strafe und Heiligem Feuer um $s0%.",
                       "Increases the damage of Smite and Holy Fire by $s0%.",
                       "Augmente de $s0% les dégâts de Châtiment et de Flammes sacrées.",
                       "Увеличивает урон «Кары» и «Священного огня» на $s0%."),
                      [mod(OP_DAMAGE, 0x4, 10, pct=True)]),
                patch(172, ("Sengendes Licht", "Searing Light", "Lumière incendiaire", "Опаляющий свет"),
                      ("Erhöht den Schaden von Göttlicher Strafe und Heiligem Feuer um $s0%.",
                       "Increases the damage of Smite and Holy Fire by $s0%.",
                       "Augmente de $s0% les dégâts de Châtiment et de Flammes sacrées.",
                       "Увеличивает урон «Кары» и «Священного огня» на $s0%."),
                      [mod(OP_DAMAGE, 0x4, 20, pct=True)])),
            "A2": talent(149, passive(1220,
                ("Rasches Urteil", "Swift Verdict", "Verdict prompt", "Скорый приговор"),
                ("Verringert die Zauberzeit von Göttlicher Strafe und Heiligem Feuer um 0,4 Sek.",
                 "Reduces the cast time of Smite and Holy Fire by 0.4 sec.",
                 "Réduit de 0,4 s le temps d'incantation de Châtiment et de Flammes sacrées.",
                 "Сокращает время произнесения «Кары» и «Священного огня» на 0,4 сек."),
                "T_Icon_Gold_59.htex", SCHOOL_HOLY, [mod(OP_CAST, 0x4, -400)])),
            "A3": talent(41, patch(226,
                ("Gebündeltes Strahlen", "Focused Radiance", "Rayonnement focalisé", "Сосредоточенное сияние"),
                ("Verringert die Manakosten von Göttlicher Strafe und Heiligem Feuer um 15%.",
                 "Reduces the mana cost of Smite and Holy Fire by 15%.",
                 "Réduit de 15% le coût en mana de Châtiment et de Flammes sacrées.",
                 "Снижает затраты маны на «Кару» и «Священный огонь» на 15%."),
                [mod(OP_COST, 0x4, -15, pct=True)], icon="T_Icon_Gold_66.htex")),
            "B1": talent(150, passive(1221,
                ("Brennender Glaube", "Burning Faith", "Foi ardente", "Пылающая вера"),
                ("Erhöht den regelmäßigen Schaden deines Heiligen Feuers um $s0%.",
                 "Increases the periodic damage of your Holy Fire by $s0%.",
                 "Augmente de $s0% les dégâts périodiques de vos Flammes sacrées.",
                 "Увеличивает периодический урон «Священного огня» на $s0%."),
                "T_Icon_Gold_70.htex", SCHOOL_HOLY, [mod(OP_PERIODIC, 0x4, 50, pct=True)])),
            "M": talent(151, passive(1222,
                ("Blendender Tadel", "Dazzling Rebuke", "Réprimande éblouissante", "Ослепительный упрёк"),
                ("Göttliche Strafe und Heiliges Feuer haben eine Chance von 15%, das Ziel 2 Sek. lang zu betäuben.",
                 "Smite and Holy Fire have a 15% chance to stun the target for 2 sec.",
                 "Châtiment et Flammes sacrées ont 15% de chances d'étourdir la cible pendant 2 s.",
                 "«Кара» и «Священный огонь» с вероятностью 15% оглушают цель на 2 сек."),
                "T_Icon_Gold_106.htex", SCHOOL_HOLY, [proc(1223)],
                procflags=DONE_MAGIC_NEG, procchance=15, procfamily=0x4),
                extra=[Spell(1223, {
                    "attributes": DEBUFF_ATTRS, "spellSchool": SCHOOL_HOLY, "duration": 2000,
                    "mechanic": MECHANIC_STUN, "icon": ICONS + "T_Icon_Gold_106.htex",
                    "effects": [aura(MOD_STUN, target=T_ENEMY)],
                    **text_fields(("Geblendet", "Dazzled", "Ébloui", "Ослеплён"), ("", "", "", ""),
                                  ("Betäubt.", "Stunned.", "Étourdi.", "Оглушён."))})]),
            "B2": talent(152, passive(1224,
                ("Sonnenfeuermal", "Sunfire Brand", "Marque solaire", "Клеймо солнца"),
                ("Erhöht den kritischen Schadensbonus von Göttlicher Strafe und Heiligem Feuer um $s0%.",
                 "Increases the critical strike damage bonus of Smite and Holy Fire by $s0%.",
                 "Augmente de $s0% le bonus aux dégâts critiques de Châtiment et de Flammes sacrées.",
                 "Увеличивает бонус к критическому урону «Кары» и «Священного огня» на $s0%."),
                "T_Icon_Gold_53.htex", SCHOOL_HOLY, [mod(OP_CRIT_DAMAGE, 0x4, 100, pct=True)])),
            "C1": ph(153, placeholder(1225,
                ("Geweihter Boden", "Hallowed Ground", "Sol béni", "Освящённая земля"),
                ("Weiht den Boden unter dir und fügt Gegnern darauf 8 Sek. lang Heiligschaden zu.",
                 "Consecrates the ground beneath you, dealing holy damage to enemies standing in it over 8 sec.",
                 "Consacre le sol sous vos pieds et inflige des dégâts du Sacré aux ennemis qui s'y trouvent pendant 8 s.",
                 "Освящает землю под вами, нанося урон от светлой магии врагам на ней в течение 8 сек."),
                "T_Icon_Gold_120.htex", SCHOOL_HOLY)),
            "C2": ph(154, placeholder(1226,
                ("Dreifaches Licht", "Threefold Light", "Lumière triple", "Тройной свет"),
                ("Kanalisiert drei Lichtblitze, die einem Gegner Schaden zufügen oder einen Verbündeten heilen.",
                 "Channels three bolts of holy light that damage an enemy or heal an ally.",
                 "Canalise trois traits de lumière sacrée qui blessent un ennemi ou soignent un allié.",
                 "Направляет три луча света, которые ранят врага или исцеляют союзника."),
                "T_Icon_Gold_97.htex", SCHOOL_HOLY)),
            "CAP": talent(155, Spell(1227, {
                "attributes": AOE_ACTIVE_ATTRS, "spellSchool": SCHOOL_HOLY, "icon": ICONS + "T_Icon_Gold_86.htex",
                "cooldown": "15000", "cost": 60, "rangetype": 4, "familyflags": str(0x80),
                "maxlevel": 10, "baselevel": 0, "spelllevel": 0, "visualization_id": 9,
                "effects": [{"type": SCHOOL_DAMAGE, "basepoints": 26, "diesides": 8, "pointsperlevel": 1.2,
                             "targeta": T_SOURCE_AREA_ENEMY, "radius": 8.0, "powerbonusfactor": 0.3}],
                **text_fields(("Morgenbruch", "Dawnbreak", "Point du jour", "Рассветный удар"),
                              ("Entfesselt heiligen Zorn und fügt Gegnern in der Nähe $s0 Heiligschaden zu.",
                               "Unleashes holy wrath, dealing $s0 holy damage to nearby enemies.",
                               "Libère une colère divine qui inflige $s0 points de dégâts du Sacré aux ennemis proches.",
                               "Высвобождает священный гнев, нанося $s0 ед. урона от светлой магии врагам поблизости."))})),
        }),
    ],
}

ACOLYTE = {
    "class_id": 3, "tab_id": 2, "classmask": 4, "icon": "S_Class_Acolyte.htex",
    "paths": [
        # Summoner replaced Umbra (2026-11-02). Characters save talents as (talent id, rank index),
        # so the Summoner nodes take fresh ids (240-248) and Umbra's ids (160-167, 2) leave the data:
        # an unknown saved talent id makes GamePlayerS::InitializeTalents call ResetTalents, which
        # refunds every point. Reusing Umbra's ids would load Umbra ranks as Summoner talents.
        # Umbra's rank spells are neutered (RETIRED_RANK_SPELLS). 240+ stays clear of other
        # branches' new talents (scout rework uses 213-214).
        ("TALENT_PATH_SUMMONER", ("Beschwörer", "Summoner", "Invocateur", "Призыватель"), 0xFFB57AFF, {
            "A1": talent(240,
                passive(1340, ("Dunkles Band", "Dark Bond", "Lien obscur", "Тёмная связь"),
                        ("Erhöht den Schaden Eures Dämmerlings um $s0% und seine Gesundheit um $s1%.",
                         "Increases your Duskling's damage by $s0% and its health by $s1%.",
                         "Augmente de $s0% les dégâts de votre crépusculin et de $s1% sa santé.",
                         "Увеличивает урон вашего сумрачного бесёнка на $s0% и его здоровье на $s1%."),
                        "Acolyte_DarkBond.htex", SCHOOL_SHADOW,
                        [aura(MOD_PET_STATS_PCT, 15, PET_STAT_DAMAGE), aura(MOD_PET_STATS_PCT, 10, PET_STAT_HEALTH)],
                        rank=1, baseid=1340),
                passive(1341, ("Dunkles Band", "Dark Bond", "Lien obscur", "Тёмная связь"),
                        ("Erhöht den Schaden Eures Dämmerlings um $s0% und seine Gesundheit um $s1%.",
                         "Increases your Duskling's damage by $s0% and its health by $s1%.",
                         "Augmente de $s0% les dégâts de votre crépusculin et de $s1% sa santé.",
                         "Увеличивает урон вашего сумрачного бесёнка на $s0% и его здоровье на $s1%."),
                        "Acolyte_DarkBond.htex", SCHOOL_SHADOW,
                        [aura(MOD_PET_STATS_PCT, 30, PET_STAT_DAMAGE), aura(MOD_PET_STATS_PCT, 20, PET_STAT_HEALTH)],
                        rank=2, baseid=1340)),
            "A2": talent(241, passive(1342,
                ("Schwarmkunde", "Swarm Lore", "Science de l'essaim", "Знание роя"),
                ("„Düsterlinge rufen“ ruft einen Düsterling mehr herbei, und die so gerufenen Düsterlinge bleiben 5 Sek. länger.",
                 "Call Gloomlings calls one more Gloomling, and the Gloomlings it calls stay 5 sec longer.",
                 "Appel des ombrelins appelle un ombrelin de plus, et les ombrelins ainsi appelés restent 5 s de plus.",
                 "«Зов мрачных бесёнков» призывает на одного бесёнка больше, и призванные им бесёнки остаются на 5 сек. дольше."),
                "Acolyte_SwarmLore.htex", SCHOOL_SHADOW,
                [mod(OP_ALL_EFFECTS, 0x400, 1), mod(OP_DURATION, 0x400, 5000)])),
            "A3": talent(242, passive(1343,
                ("Schattensympathie", "Shadow Sympathy", "Sympathie des ombres", "Теневое родство"),
                ("Euer Dämmerling erleidet 20% weniger Schaden.", "Your Duskling takes 20% less damage.",
                 "Votre crépusculin subit 20% de dégâts en moins.", "Ваш сумрачный бесёнок получает на 20% меньше урона."),
                "Acolyte_ShadowSympathy.htex", SCHOOL_SHADOW, [pet_passive(1344)]),
                extra=[passive(1344,
                    ("Schattensympathie", "Shadow Sympathy", "Sympathie des ombres", "Теневое родство"),
                    ("", "", "", ""), "Acolyte_ShadowSympathy.htex", SCHOOL_SHADOW,
                    [aura(DMG_TAKEN_PCT, -20)])]),
            "B1": talent(243, passive(1346,
                ("Düstere Fessel", "Gloom Tether", "Attache lugubre", "Мрачная привязь"),
                ("Die Schadenseffekte Eurer Verderblichen Berührung haben eine Chance von 10%, 8 Sek. lang einen Düsterling an Eure Seite zu rufen.",
                 "The damage ticks of your Corrupting Touch have a 10% chance to call a Gloomling to your side for 8 sec.",
                 "Les dégâts périodiques de votre Toucher corrupteur ont 10% de chances d'appeler un ombrelin à vos côtés pendant 8 s.",
                 "Периодический урон «Порчи» с вероятностью 10% призывает вам на помощь мрачного бесёнка на 8 сек."),
                "Acolyte_GloomTether.htex", SCHOOL_SHADOW, [proc(1347)],
                procflags=DONE_PERIODIC, procchance=10, procfamily=0x2),
                extra=[Spell(1347, {
                    # No range type: the proc casts it at the Corrupting Touch victim, wherever that is.
                    "attributes": [0x10, 128], "spellSchool": SCHOOL_SHADOW, "duration": 8000,
                    "icon": ICONS + "Acolyte_GloomTether.htex",
                    "visualization_id": 150,  # Acolyte - Gloom Tether
                    "effects": [{"type": SUMMON_PET, "basepoints": 1, "targeta": T_ENEMY, "radius": 2.0, "summonunit": 123,
                                 "pet_max_count": 3, "pet_level_source": PET_LEVEL_CLASS}],
                    **text_fields(("Düstere Fessel", "Gloom Tether", "Attache lugubre", "Мрачная привязь"),
                                  ("Ruft $D lang einen Düsterling herbei.", "Calls a Gloomling for $D.",
                                   "Appelle un ombrelin pendant $D.", "Призывает мрачного бесёнка на $D."))})]),
            "M": talent(244, Spell(1345, {
                "attributes": [0x10, 4], "spellSchool": SCHOOL_SHADOW, "positive": 1,
                "icon": ICONS + "Acolyte_EmpowerDuskling.htex", "duration": 12000, "cooldown": "60000", "cost": 30,
                "visualization_id": 149,  # Acolyte - Empower Duskling
                "effects": [aura(DMG_DONE_PCT, 30, target=T_PET), aura(MOD_ATTACK_SPEED, 30, target=T_PET)],
                **text_fields(("Dämmerling stärken", "Empower Duskling", "Renforcer le crépusculin", "Усиление бесёнка"),
                              ("Erfüllt Euren Dämmerling $D lang mit Dunkelheit: Er verursacht 30% mehr Schaden und greift 30% schneller an.",
                               "Fills your Duskling with darkness for $D: it deals 30% more damage and attacks 30% faster.",
                               "Emplit votre crépusculin de ténèbres pendant $D : il inflige 30% de dégâts en plus et attaque 30% plus vite.",
                               "Наполняет вашего сумрачного бесёнка тьмой на $D: он наносит на 30% больше урона и атакует на 30% быстрее."),
                              ("Schaden um 30% erhöht, Angriffstempo um 30% erhöht.",
                               "Damage increased by 30%, attack speed increased by 30%.",
                               "Dégâts augmentés de 30%, vitesse d'attaque augmentée de 30%.",
                               "Урон увеличен на 30%, скорость атаки увеличена на 30%."))})),
            # A proc heal cannot see the damage that triggered it, so Shared Night heals a fixed,
            # level-scaled amount close to half a Drain Essence tick.
            "B2": talent(245, passive(1348,
                ("Geteilte Nacht", "Shared Night", "Nuit partagée", "Общая ночь"),
                ("Jeder Schadenseffekt Eures Essenzentzugs heilt außerdem Euren Dämmerling um $1349s0.",
                 "Every damage tick of your Drain Essence also heals your Duskling for $1349s0.",
                 "Chaque dégât de votre Drain d'essence soigne aussi votre crépusculin de $1349s0 points de vie.",
                 "Каждый тик урона «Похищения сущности» также исцеляет вашего сумрачного бесёнка на $1349s0 ед. здоровья."),
                "Acolyte_SharedNight.htex", SCHOOL_SHADOW, [proc(1349, T_CASTER)],
                procflags=DONE_MAGIC_NEG, procchance=100, procfamily=0x80),
                extra=[Spell(1349, {
                    "attributes": BUFF_ATTRS, "spellSchool": SCHOOL_SHADOW, "positive": 1,
                    "icon": ICONS + "Acolyte_SharedNight.htex", "maxlevel": 12, "baselevel": 4, "spelllevel": 4,
                    "visualization_id": 151,  # Acolyte - Shared Night
                    "effects": [{"type": HEAL, "basepoints": 5, "diesides": 2, "pointsperlevel": 0.5, "targeta": T_PET}],
                    **text_fields(("Geteilte Nacht", "Shared Night", "Nuit partagée", "Общая ночь"),
                                  ("Heilt Euren Dämmerling um $s0.", "Heals your Duskling for $s0.",
                                   "Rend $s0 points de vie à votre crépusculin.",
                                   "Восполняет вашему сумрачному бесёнку $s0 ед. здоровья."))})]),
            "C1": talent(246, passive(1350,
                ("Dunkle Lehre", "Dark Tutelage", "Tutelle obscure", "Тёмное наставничество"),
                ("Verringert die Abklingzeit von „Düsterlinge rufen“ um 30 Sek.",
                 "Reduces the cooldown of Call Gloomlings by 30 sec.",
                 "Réduit de 30 s le temps de recharge d'Appel des ombrelins.",
                 "Сокращает время восстановления «Зова мрачных бесёнков» на 30 сек."),
                "Acolyte_DarkTutelage.htex", SCHOOL_SHADOW, [mod(OP_COOLDOWN, 0x400, -30000)])),
            # The channel length is the cast time and its aura's ticks come from the duration, so
            # both grow by one tick interval.
            "C2": talent(247, passive(1351,
                ("Seelenheber", "Soul Siphon", "Siphon d'âme", "Высасывание души"),
                ("Euer Essenzentzug hält 1 Sek. länger an und verursacht einmal mehr Schaden.",
                 "Your Drain Essence lasts 1 sec longer and deals damage one more time.",
                 "Votre Drain d'essence dure 1 s de plus et inflige des dégâts une fois de plus.",
                 "«Похищение сущности» длится на 1 сек. дольше и наносит урон ещё один раз."),
                "Acolyte_SoulSiphon.htex", SCHOOL_SHADOW, [mod(OP_CAST, 0x80, 1000), mod(OP_DURATION, 0x80, 1000)])),
            "CAP": talent(248, Spell(1352, {
                "attributes": [0x10, 4], "spellSchool": SCHOOL_SHADOW, "icon": ICONS + "Acolyte_BroodHorror.htex",
                "duration": 20000, "cooldown": "180000", "cost": 80, "rangetype": 2,
                "visualization_id": 152,  # Acolyte - Brood Horror
                "effects": [{"type": SUMMON_PET, "basepoints": 1, "targeta": T_ENEMY, "radius": 3.0, "summonunit": 124,
                             "pet_level_source": PET_LEVEL_CLASS}],
                **text_fields(("Brutschrecken", "Brood Horror", "Horreur de la couvée", "Ужас выводка"),
                              ("Ruft $D lang einen Brutschrecken aus der Leere herbei. Er greift Euer Ziel an.",
                               "Calls a Brood Horror out of the void for $D. It attacks your target.",
                               "Appelle une horreur de la couvée hors du Vide pendant $D. Elle attaque votre cible.",
                               "Призывает из Бездны ужас выводка на $D. Он атакует вашу цель."))})),
        }),
        ("TALENT_PATH_DECAY", ("Fäule", "Blight", "Flétrissure", "Порча"), 0xFF8CD35E, {
            "A1": talent(3, patch(84,
                ("Rascher Verfall", "Rapid Decay", "Putréfaction rapide", "Стремительный распад"),
                ("Eure Verderbliche Berührung wird sofort gewirkt.", "Your Corrupting Touch becomes instant.",
                 "Votre Toucher corrupteur devient instantané.", "«Порча» применяется мгновенно."),
                [mod(OP_CAST, 0x2, -1500)])),
            "A2": talent(4, patch(25,
                ("Endloser Verfall", "Endless Decay", "Putréfaction sans fin", "Бесконечный тлен"),
                ("Erhöht die Dauer Eurer Verderblichen Berührung um $s0%.",
                 "Increases the duration of your Corrupting Touch by $s0%.",
                 "Augmente de $s0% la durée de votre Toucher corrupteur.",
                 "Увеличивает длительность «Порчи» на $s0%."),
                [mod(OP_DURATION, 0x2, 33, pct=True)])),
            "A3": talent(168,
                passive(1310, ("Verdorren", "Withering", "Flétrissure", "Иссушение"),
                        ("Erhöht den regelmäßigen Schaden Eurer Verderblichen Berührung um $s0%.",
                         "Increases the periodic damage of your Corrupting Touch by $s0%.",
                         "Augmente de $s0% les dégâts périodiques de votre Toucher corrupteur.",
                         "Увеличивает периодический урон «Порчи» на $s0%."),
                        "T_Icon_Unholy_116.htex", SCHOOL_SHADOW, [mod(OP_PERIODIC, 0x2, 10, pct=True)], rank=1, baseid=1310),
                passive(1311, ("Verdorren", "Withering", "Flétrissure", "Иссушение"),
                        ("Erhöht den regelmäßigen Schaden Eurer Verderblichen Berührung um $s0%.",
                         "Increases the periodic damage of your Corrupting Touch by $s0%.",
                         "Augmente de $s0% les dégâts périodiques de votre Toucher corrupteur.",
                         "Увеличивает периодический урон «Порчи» на $s0%."),
                        "T_Icon_Unholy_116.htex", SCHOOL_SHADOW, [mod(OP_PERIODIC, 0x2, 20, pct=True)], rank=2, baseid=1310)),
            # Rot Field ticks are proc casts, but their damage still fires DoneSpellMagicDmgClassNeg
            # (DealSchoolDamage never passes isProc), so Creeping Rot and Miasma can key on them.
            "B1": talent(169, passive(1356,
                ("Kriechende Fäulnis", "Creeping Rot", "Pourriture rampante", "Ползучая гниль"),
                ("Euer Fäulnisfeld hält 4 Sek. länger an und verlangsamt Gegner darin um 30%.",
                 "Your Rot Field lasts 4 sec longer and slows enemies inside by 30%.",
                 "Votre Champ de pourriture dure 4 s de plus et ralentit de 30% les ennemis à l'intérieur.",
                 "«Поле гнили» действует на 4 сек. дольше и замедляет врагов внутри на 30%."),
                "Acolyte_CreepingRot.htex", SCHOOL_SHADOW, [mod(OP_DURATION, 0x800, 4000), proc(1357)],
                procflags=DONE_MAGIC_NEG, procchance=100, procfamily=0x800),
                extra=[Spell(1357, {
                    "attributes": DEBUFF_ATTRS, "spellSchool": SCHOOL_SHADOW, "duration": 4000,
                    "mechanic": MECHANIC_SNARE, "icon": ICONS + "Acolyte_CreepingRot.htex",
                    "visualization_id": 153,  # Acolyte - Creeping Rot
                    "effects": [aura(MOD_DECREASE_SPEED, -30, target=T_ENEMY)],
                    **text_fields(("Kriechende Fäulnis", "Creeping Rot", "Pourriture rampante", "Ползучая гниль"),
                                  ("", "", "", ""),
                                  ("Bewegungstempo um 30% verringert.", "Movement speed reduced by 30%.",
                                   "Vitesse de déplacement réduite de 30%.", "Скорость передвижения снижена на 30%."))})]),
            "M": talent(170, passive(1313,
                ("Saugende Fäulnis", "Leeching Rot", "Pourriture sangsue", "Пиявочная гниль"),
                ("Jeder Schadenseffekt Eurer Verderblichen Berührung heilt Euch um einen kleinen Betrag.",
                 "Every damage tick of your Corrupting Touch heals you for a small amount.",
                 "Chaque dégât périodique de votre Toucher corrupteur vous soigne d'un petit montant.",
                 "Каждый тик урона «Порчи» немного исцеляет вас."),
                "T_Icon_Unholy_27.htex", SCHOOL_SHADOW, [proc(1314, T_CASTER)],
                procflags=DONE_PERIODIC, procchance=100, procfamily=0x2),
                extra=[Spell(1314, {
                    "attributes": BUFF_ATTRS, "spellSchool": SCHOOL_SHADOW, "positive": 1,
                    "icon": ICONS + "T_Icon_Unholy_27.htex", "maxlevel": 10, "baselevel": 1, "spelllevel": 1,
                    "visualization_id": 137,  # Acolyte - Leeching Rot
                    "effects": [{"type": HEAL, "basepoints": 2, "pointsperlevel": 0.5, "targeta": T_CASTER}],
                    **text_fields(("Saugende Fäulnis", "Leeching Rot", "Pourriture sangsue", "Пиявочная гниль"),
                                  ("Heilt Euch um $s0.", "Heals you for $s0.", "Vous rend $s0 points de vie.",
                                   "Восполняет вам $s0 ед. здоровья."))})]),
            "B2": talent(14, patch(116)),
            "C1": talent(171, passive(1355,
                ("Miasma", "Miasma", "Miasme", "Миазмы"),
                ("Euer Fäulnisfeld belegt die Gegner, denen es schadet, mit Eurer Verderblichen Berührung.",
                 "Your Rot Field afflicts the enemies it damages with your Corrupting Touch.",
                 "Votre Champ de pourriture afflige de votre Toucher corrupteur les ennemis qu'il blesse.",
                 "«Поле гнили» накладывает «Порчу» на врагов, которым наносит урон."),
                "Acolyte_Miasma.htex", SCHOOL_SHADOW, [proc(24)],
                procflags=DONE_MAGIC_NEG, procchance=100, procfamily=0x800)),
            "C2": talent(172, passive(1358,
                ("Giftiger Rückschlag", "Venomous Backlash", "Contrecoup venimeux", "Ядовитая отдача"),
                ("Werdet Ihr im Nahkampf getroffen, besteht eine Chance von 20%, den Angreifer mit Eurer Auszehrenden Seuche zu infizieren.",
                 "When you are hit in melee, you have a 20% chance to infect the attacker with your Wasting Plague.",
                 "Quand vous êtes touché en mêlée, vous avez 20% de chances d'infecter l'attaquant de votre Peste dévorante.",
                 "При получении удара в ближнем бою с вероятностью 20% заражает атакующего «Изнуряющей чумой»."),
                "Acolyte_VenomousBacklash.htex", SCHOOL_SHADOW, [proc(1334)],
                procflags=TAKEN_MELEE_AUTO_ATTACK, procchance=20)),
            "CAP": talent(5, patch(63,
                ("Pestträger", "Plaguebearer", "Porteur de peste", "Чумоносец"),
                ("Stirbt ein Gegner, der von Eurer Verderblichen Berührung befallen ist, springt sie auf bis zu 2 Gegner in der Nähe über.",
                 "When an enemy afflicted by your Corrupting Touch dies, it spreads to up to 2 nearby enemies.",
                 "Quand un ennemi affligé par votre Toucher corrupteur meurt, celui-ci se propage à 2 ennemis proches au plus.",
                 "Когда враг под действием вашей «Порчи» погибает, она переходит на 2 ближайших врагов."))),
        }),
        ("TALENT_PATH_DREAD", ("Grauen", "Dread", "Effroi", "Ужас"), 0xFFE0566E, {
            "A1": talent(173, passive(1320,
                ("Grauenhafte Präsenz", "Dread Presence", "Présence effroyable", "Ужасающее присутствие"),
                ("Verringert die Zauberzeit von Angst um 1 Sek.", "Reduces the cast time of Fear by 1 sec.",
                 "Réduit de 1 s le temps d'incantation de Peur.", "Сокращает время произнесения «Страха» на 1 сек."),
                "T_Icon_Shadow_103.htex", SCHOOL_SHADOW, [mod(OP_CAST, 0x4, -1000)])),
            "A2": talent(174, passive(1321,
                ("Grabeszähigkeit", "Grave Endurance", "Ténacité sépulcrale", "Могильная стойкость"),
                ("Erhöht Eure Zähigkeit um $s0%.", "Increases your Fortitude by $s0%.",
                 "Augmente votre Ténacité de $s0%.", "Увеличивает вашу стойкость на $s0%."),
                "T_Icon_Shadow_12.htex", SCHOOL_SHADOW, [aura(MOD_STAT_PCT, 8, FORTITUDE)])),
            "A3": talent(175, passive(1322,
                ("Mitternachtszehnt", "Midnight Tithe", "Dîme de minuit", "Полуночная дань"),
                ("Erhöht Eure Manaregeneration um $s0%.", "Increases your mana regeneration by $s0%.",
                 "Augmente votre régénération de mana de $s0%.", "Увеличивает восстановление маны на $s0%."),
                "T_Icon_Shadow_55.htex", SCHOOL_SHADOW, [aura(MOD_POWER_REGEN_PCT, 25, POWER_MANA)])),
            "B1": talent(176, Spell(1363, {
                "attributes": AOE_ACTIVE_ATTRS, "spellSchool": SCHOOL_SHADOW, "icon": ICONS + "Acolyte_WailOfTheLost.htex",
                "duration": 3000, "cooldown": "60000", "cost": 50, "maxtargets": 3, "mechanic": MECHANIC_FEAR,
                "familyflags": str(0x2000),
                "visualization_id": 156,  # Acolyte - Wail of the Lost
                "effects": [{"type": APPLY_AURA, "aura": MOD_FEAR, "targeta": T_SOURCE_AREA_ENEMY, "radius": 8.0}],
                **text_fields(("Klage der Verlorenen", "Wail of the Lost", "Plainte des égarés", "Плач потерянных"),
                              ("Stößt ein Klagegeheul aus, das bis zu 3 Gegner im Umkreis von 8 Metern $D lang in Angst fliehen lässt.",
                               "Lets out a wail that makes up to 3 enemies within 8 yards flee in fear for $D.",
                               "Pousse une plainte qui fait fuir de peur jusqu'à 3 ennemis à moins de 8 mètres pendant $D.",
                               "Испускает вопль, обращающий в бегство до 3 врагов в радиусе 8 м на $D."),
                              ("Flieht in Angst.", "Fleeing in fear.", "Fuit de peur.", "В страхе бежит."))})),
            "M": talent(177, passive(1324,
                ("Seelenrüstung", "Soul Armor", "Armure d'âme", "Доспех души"),
                ("Erhöht Eure Rüstung um $s0%.", "Increases your armor by $s0%.",
                 "Augmente votre armure de $s0%.", "Увеличивает вашу броню на $s0%."),
                "Acolyte_SoulArmor.htex", SCHOOL_SHADOW, [aura(MOD_RESIST_PCT, 15)])),
            "B2": talent(178, passive(1361,
                ("Greifendes Grauen", "Grasping Dread", "Effroi agrippant", "Цепкий ужас"),
                ("Euer Fluch des Morasts hält das Ziel außerdem 2 Sek. lang an Ort und Stelle fest.",
                 "Your Curse of the Mire also roots the target in place for 2 sec.",
                 "Votre Malédiction du bourbier immobilise aussi la cible sur place pendant 2 s.",
                 "«Проклятие трясины» также обездвиживает цель на 2 сек."),
                "Acolyte_GraspingDread.htex", SCHOOL_SHADOW, [proc(1362)],
                procflags=DONE_SPELL_NONE_NEG, procchance=100, procfamily=0x100),
                extra=[Spell(1362, {
                    "attributes": DEBUFF_ATTRS, "spellSchool": SCHOOL_SHADOW, "duration": 2000,
                    "mechanic": MECHANIC_ROOTED, "icon": ICONS + "Acolyte_GraspingDread.htex",
                    "visualization_id": 155,  # Acolyte - Grasping Dread
                    "effects": [aura(MOD_ROOT, target=T_ENEMY)],
                    **text_fields(("Greifendes Grauen", "Grasping Dread", "Effroi agrippant", "Цепкий ужас"),
                                  ("", "", "", ""),
                                  ("An Ort und Stelle festgehalten.", "Rooted in place.", "Immobilisé sur place.",
                                   "Обездвижен."))})]),
            "C1": talent(179, Spell(1360, {
                "attributes": [0x4000010, 4], "spellSchool": SCHOOL_SHADOW, "icon": ICONS + "Acolyte_TangledTongue.htex",
                "duration": 20000, "cost": 35, "rangetype": 5, "facing": 1, "familyflags": str(0x1000),
                "visualization_id": 154,  # Acolyte - Tangled Tongue
                "stacking_rule": 5, "stacking_category_id": 3,  # Acolyte Curses: one curse per caster and target
                "effects": [aura(MOD_CASTING_SPEED_PCT, 30, target=T_ENEMY)],
                **text_fields(("Verknotete Zunge", "Tangled Tongue", "Langue nouée", "Заплетающийся язык"),
                              ("Verflucht das Ziel und verlängert $D lang seine Zauberzeiten um 30%. Ihr könnt auf jedem Ziel nur einen Eurer Flüche aufrechterhalten.",
                               "Curses the target, increasing its cast times by 30% for $D. You can keep only one of your curses on each target.",
                               "Maudit la cible, augmentant ses temps d'incantation de 30% pendant $D. Vous ne pouvez maintenir qu'une seule de vos malédictions sur chaque cible.",
                               "Проклинает цель, увеличивая время произнесения её заклинаний на 30% на $D. На каждой цели может действовать только одно ваше проклятие."),
                              ("Zauberzeit um 30% verlängert.", "Cast time increased by 30%.",
                               "Temps d'incantation augmenté de 30%.", "Время произнесения заклинаний увеличено на 30%."))})),
            # No stacking category: the healing debuff stays when another curse replaces Frailty.
            "C2": talent(180, passive(1364,
                ("Anhaltendes Grauen", "Lingering Dread", "Effroi persistant", "Затяжной ужас"),
                ("Euer Fluch der Gebrechlichkeit verringert außerdem 30 Sek. lang die Heilung, die das Ziel erhält, um 20%.",
                 "Your Curse of Frailty also reduces the healing the target receives by 20% for 30 sec.",
                 "Votre Malédiction de fragilité réduit aussi de 20% les soins reçus par la cible pendant 30 s.",
                 "«Проклятие немощи» также снижает получаемое целью исцеление на 20% на 30 сек."),
                "Acolyte_LingeringDread.htex", SCHOOL_SHADOW, [proc(1365)],
                procflags=DONE_SPELL_NONE_NEG, procchance=100, procfamily=0x40),
                extra=[Spell(1365, {
                    "attributes": DEBUFF_ATTRS, "spellSchool": SCHOOL_SHADOW, "duration": 30000,
                    "icon": ICONS + "Acolyte_LingeringDread.htex",
                    "visualization_id": 157,  # Acolyte - Lingering Dread
                    "effects": [aura(MOD_HEALING_TAKEN_PCT, -20, target=T_ENEMY)],
                    **text_fields(("Anhaltendes Grauen", "Lingering Dread", "Effroi persistant", "Затяжной ужас"),
                                  ("", "", "", ""),
                                  ("Erhaltene Heilung um 20% verringert.", "Healing received reduced by 20%.",
                                   "Soins reçus réduits de 20%.", "Получаемое исцеление снижено на 20%."))})]),
            "CAP": talent(181, Spell(1328, {
                "attributes": SELF_ACTIVE_ATTRS, "spellSchool": SCHOOL_SHADOW, "positive": 1,
                "icon": ICONS + "Acolyte_EmbraceOfDread.htex", "duration": 20000, "cooldown": "120000",
                "cost": 40,
                "visualization_id": 135,  # Acolyte - Embrace of Dread
                # The acolyte's damage spells by their own bits (Corrupting Touch, Shadowbolt, Drain
                # Essence, Wasting Plague, Rot Field): 0x1 would also catch whatever shares it later.
                "effects": [mod(OP_DAMAGE, ACOLYTE_DAMAGE_MASK, 20, pct=True), aura(DMG_TAKEN_PCT, -10)],
                **text_fields(("Umarmung des Grauens", "Embrace of Dread", "Étreinte de l'effroi", "Объятия ужаса"),
                              ("Ihr werdet $D lang zum Avatar des Grauens: 20% mehr Schattenschaden und 10% weniger erlittener Schaden.",
                               "You become an avatar of dread for $D: 20% more shadow damage and 10% less damage taken.",
                               "Vous devenez un avatar de l'effroi pendant $D : 20% de dégâts d'Ombre en plus et 10% de dégâts subis en moins.",
                               "Вы становитесь воплощением ужаса на $D: урон от тьмы +20%, получаемый урон −10%."),
                              ("Schattenschaden um 20% erhöht, erlittener Schaden um 10% verringert.",
                               "Shadow damage increased by 20%, damage taken reduced by 10%.",
                               "Dégâts d'Ombre augmentés de 20%, dégâts subis réduits de 10%.",
                               "Урон от тьмы увеличен на 20%, получаемый урон снижен на 10%."))})),
        }),
    ],
}

SCOUT = {
    "class_id": 4, "tab_id": 1, "classmask": 8, "icon": "S_Class_Scout.htex",
    "paths": [
        # Duelist. Twin Slash and Throwing Knife are trained at class level 3-4 (trainer data), so
        # their talents sit on the second ring, which the fourth class level opens at the earliest.
        ("TALENT_PATH_COMBAT", ("Duellant", "Duelist", "Duelliste", "Дуэлянт"), 0xFFF0B44C, {
            "A1": talent(194, passive(1404,
                ("Zweiter Atem", "Second Wind", "Second souffle", "Второе дыхание"),
                ("Erhöht Eure Energieregeneration um $s0%.", "Increases your Energy regeneration by $s0%.",
                 "Augmente votre régénération d'énergie de $s0%.", "Увеличивает восстановление энергии на $s0%."),
                "T_Icon_Energy_14.htex", SCHOOL_PHYSICAL, [aura(MOD_POWER_REGEN_PCT, 15, POWER_ENERGY)])),
            "A2": talent(191, passive(1401,
                ("Flinke Hände", "Quick Hands", "Mains agiles", "Ловкие руки"),
                ("Verringert die Energiekosten von Schneller Schnitt um 8.", "Reduces the Energy cost of Quick Cut by 8.",
                 "Réduit de 8 le coût en énergie d'Entaille rapide.", "Снижает затраты энергии на «Быстрый надрез» на 8."),
                "T_Icon_Energy_83.htex", SCHOOL_PHYSICAL, [mod(OP_COST, 0x40, -8)])),
            "A3": talent(195,
                passive(1405, ("Vitalpunkte", "Vital Points", "Points vitaux", "Уязвимые точки"),
                        ("Erhöht den kritischen Schadensbonus Eurer Nahkampftechniken um $s0%.",
                         "Increases the critical strike damage bonus of your melee techniques by $s0%.",
                         "Augmente de $s0% le bonus aux dégâts critiques de vos techniques de mêlée.",
                         "Увеличивает бонус к критическому урону ваших приёмов ближнего боя на $s0%."),
                        "T_Icon_BloodCombat_01.htex", SCHOOL_PHYSICAL, [mod(OP_CRIT_DAMAGE, 0x53, 15, pct=True)],
                        rank=1, baseid=1405),
                passive(1406, ("Vitalpunkte", "Vital Points", "Points vitaux", "Уязвимые точки"),
                        ("Erhöht den kritischen Schadensbonus Eurer Nahkampftechniken um $s0%.",
                         "Increases the critical strike damage bonus of your melee techniques by $s0%.",
                         "Augmente de $s0% le bonus aux dégâts critiques de vos techniques de mêlée.",
                         "Увеличивает бонус к критическому урону ваших приёмов ближнего боя на $s0%."),
                        "T_Icon_BloodCombat_01.htex", SCHOOL_PHYSICAL, [mod(OP_CRIT_DAMAGE, 0x53, 30, pct=True)],
                        rank=2, baseid=1405)),
            "B1": ph(193, placeholder(1403,
                ("Gegenhieb", "Counterstroke", "Contre-coup", "Встречный удар"),
                ("Nachdem Ihr ausgewichen seid, schlagt Ihr mit 150% Waffenschaden zurück und entwaffnet den Angreifer 4 Sek. lang.",
                 "After you dodge, riposte for 150% weapon damage and disarm the attacker for 4 sec.",
                 "Après une esquive, ripostez pour 150% des dégâts de l'arme et désarmez l'attaquant pendant 4 s.",
                 "После уклонения наносит ответный удар (150% урона оружием) и обезоруживает атакующего на 4 сек."),
                "T_Icon_Energy_43.htex", SCHOOL_PHYSICAL)),
            "M": talent(190, passive(1400,
                ("Zwillingszähne", "Twin Fangs", "Crocs jumeaux", "Парные клыки"),
                ("Erhöht den Schaden von Doppelschnitt um $s0%.", "Increases the damage of Twin Slash by $s0%.",
                 "Augmente de $s0% les dégâts de Double entaille.", "Увеличивает урон «Двойного рассечения» на $s0%."),
                "T_Icon_Energy_38.htex", SCHOOL_PHYSICAL, [mod(OP_DAMAGE, 0x10, 15, pct=True)])),
            "B2": talent(192, passive(1402,
                ("Messerjongleur", "Knife Juggler", "Jongleur de lames", "Жонглёр ножами"),
                ("Verringert die Abklingzeit von Wurfmesser um 3 Sek. und erhöht seinen Schaden um 20%.",
                 "Reduces the cooldown of Throwing Knife by 3 sec and increases its damage by 20%.",
                 "Réduit de 3 s le temps de recharge de Couteau de lancer et augmente ses dégâts de 20%.",
                 "Сокращает время восстановления «Метательного ножа» на 3 сек. и увеличивает его урон на 20%."),
                "T_Icon_BloodCombat_28.htex", SCHOOL_PHYSICAL,
                [mod(OP_COOLDOWN, 0x20, -3000), mod(OP_DAMAGE, 0x20, 20, pct=True)])),
            "C1": ph(196, placeholder(1407,
                ("Tanzende Klingen", "Dancing Blades", "Lames dansantes", "Танцующие клинки"),
                ("15 Sek. lang treffen Eure Angriffe zusätzlich einen Gegner in der Nähe.",
                 "For 15 sec your strikes also hit a nearby enemy.",
                 "Pendant 15 s, vos coups touchent aussi un ennemi proche.",
                 "В течение 15 сек. ваши удары поражают также ближайшего врага."),
                "T_Icon_Energy_05.htex", SCHOOL_PHYSICAL)),
            "C2": ph(197, placeholder(1408,
                ("Flackernder Stahl", "Flickering Steel", "Acier vacillant", "Мерцающая сталь"),
                ("Teleportiert Euch zu bis zu 5 Gegnern im Umkreis von 10 Metern und trifft sie in schneller Folge.",
                 "Teleports to and strikes up to 5 enemies within 10 yards in rapid succession.",
                 "Vous téléporte vers jusqu'à 5 ennemis à moins de 10 mètres et les frappe en succession rapide.",
                 "Стремительно перемещается к 5 врагам в радиусе 10 м и поражает их одного за другим."),
                "T_Icon_Energy_80.htex", SCHOOL_PHYSICAL)),
            "CAP": talent(198, Spell(1409, {
                "attributes": SELF_ACTIVE_ATTRS, "spellSchool": SCHOOL_PHYSICAL, "positive": 1,
                "icon": ICONS + "T_Icon_Energy_70.htex", "duration": 15000, "cooldown": "180000",
                "powertype": POWER_ENERGY, "cost": 0, "visualization_id": 111,  # Scout - Fever Pitch
                "effects": [aura(MOD_POWER_REGEN_PCT, 100, POWER_ENERGY)],
                **text_fields(("Fieberrausch", "Fever Pitch", "Fièvre du combat", "Боевая лихорадка"),
                              ("Verdoppelt $D lang Eure Energieregeneration.", "Doubles your Energy regeneration for $D.",
                               "Double votre régénération d'énergie pendant $D.", "Удваивает восстановление энергии на $D."),
                              ("Energieregeneration um $s0% erhöht.", "Energy regeneration increased by $s0%.",
                               "Régénération d'énergie augmentée de $s0%.", "Восстановление энергии увеличено на $s0%."))})),
        }),
        ("TALENT_PATH_ASSASSINATION", ("Hinterhalt", "Ambush", "Embuscade", "Засада"), 0xFF86D65E, {
            "A1": talent(1, patch(81,
                ("Grausame Effizienz", "Cruel Efficiency", "Efficacité cruelle", "Жестокая сноровка"),
                ("Verringert die Energiekosten Eures Verwundenden Stoßes um 10.",
                 "Reduces the Energy cost of your Wounding Strike by 10.",
                 "Réduit de 10 le coût en énergie de votre Frappe vulnérante.",
                 "Снижает затраты энергии на «Ранящий удар» на 10."),
                [mod(OP_COST, 0x2, -10)])),
            "A2": talent(199, passive(1410,
                ("Mörderische Absicht", "Murderous Intent", "Intention meurtrière", "Жажда убийства"),
                ("Erhöht den Schaden von Erbarmungsloser Stoß um $s0%.", "Increases the damage of Ruthless Strike by $s0%.",
                 "Augmente de $s0% les dégâts de Frappe impitoyable.", "Увеличивает урон «Безжалостного удара» на $s0%."),
                "T_Icon_BloodCombat_15.htex", SCHOOL_PHYSICAL, [mod(OP_DAMAGE, 0x1, 15, pct=True)])),
            "A3": talent(200, passive(1411,
                ("Schwachstelle", "Weak Spot", "Point faible", "Слабое место"),
                ("Erhöht die kritische Trefferchance von Erbarmungsloser Stoß und Verwundender Stoß um $s0%.",
                 "Increases the critical strike chance of Ruthless Strike and Wounding Strike by $s0%.",
                 "Augmente de $s0% les chances de coup critique de Frappe impitoyable et de Frappe vulnérante.",
                 "Повышает шанс критического удара «Безжалостного удара» и «Ранящего удара» на $s0%."),
                "T_Icon_BloodCombat_02.htex", SCHOOL_PHYSICAL, [mod(OP_CRIT, 0x3, 8)])),
            "B1": ph(201, placeholder(1412,
                ("Lohn des Schnitters", "Reaper's Due", "Dû du faucheur", "Доля жнеца"),
                ("Kritische Treffer mit Erbarmungsloser Stoß erstatten 15 Energie zurück.",
                 "Critical strikes with Ruthless Strike refund 15 Energy.",
                 "Les coups critiques de Frappe impitoyable rendent 15 points d'énergie.",
                 "Критические удары «Безжалостным ударом» возвращают 15 ед. энергии."),
                "T_Icon_BloodCombat_11.htex", SCHOOL_PHYSICAL)),
            "M": talent(17, patch(169)),
            "B2": talent(202, passive(1414,
                ("Bloßgelegte Schwäche", "Exposed Weakness", "Faiblesse exposée", "Обнажённая слабость"),
                ("Verringert die Abklingzeit von Schwäche markieren um 10 Sek.",
                 "Reduces the cooldown of Mark Weakness by 10 sec.",
                 "Réduit de 10 s le temps de recharge de Marquer la faiblesse.",
                 "Сокращает время восстановления «Метки слабости» на 10 сек."),
                "T_Icon_BloodCombat_09.htex", SCHOOL_PHYSICAL, [mod(OP_COOLDOWN, 0x100, -10000)])),
            "C1": ph(203, placeholder(1415,
                ("Giftige Ernte", "Toxic Harvest", "Récolte toxique", "Ядовитая жатва"),
                ("Verbraucht die Blutung Eures Verwundenden Stoßes und verursacht sofort Naturschaden.",
                 "Consumes your Wounding Strike bleed to deal instant nature damage.",
                 "Consume le saignement de votre Frappe vulnérante pour infliger des dégâts de Nature instantanés.",
                 "Поглощает кровотечение от «Ранящего удара», мгновенно нанося урон от сил природы."),
                "S_Poison_01.htex", SCHOOL_PHYSICAL)),
            "C2": ph(204, placeholder(1416,
                ("Blutschwur", "Blood Oath", "Serment de sang", "Кровная клятва"),
                ("Markiert einen Gegner zum Tode: Ihr verursacht 20 Sek. lang 20% mehr Schaden an ihm.",
                 "Marks an enemy for death: you deal 20% more damage to it for 20 sec.",
                 "Marque un ennemi pour la mort : vous lui infligez 20% de dégâts supplémentaires pendant 20 s.",
                 "Обрекает врага на смерть: вы наносите ему на 20% больше урона в течение 20 сек."),
                "T_Icon_BloodCombat_22.htex", SCHOOL_PHYSICAL)),
            "CAP": talent(205, Spell(1413, {
                "attributes": SELF_ACTIVE_ATTRS, "spellSchool": SCHOOL_PHYSICAL, "positive": 1,
                "icon": ICONS + "T_Icon_BloodCombat_05.htex", "duration": 20000, "cooldown": "90000",
                "powertype": POWER_ENERGY, "cost": 0, "visualization_id": 112,  # Scout - Steady Hand
                "effects": [mod(OP_CRIT, 0x53, 100)],
                "procflags": DONE_MELEE_SPELL, "procchance": 100, "proccharges": 1,
                **text_fields(("Ruhige Hand", "Steady Hand", "Main sûre", "Твёрдая рука"),
                              ("Eure nächste Nahkampftechnik innerhalb von $D trifft garantiert kritisch.",
                               "Your next melee technique within $D is a guaranteed critical strike.",
                               "Votre prochaine technique de mêlée dans les $D est un coup critique assuré.",
                               "Ваш следующий приём ближнего боя в течение $D гарантированно наносит критический урон."),
                              ("Eure nächste Nahkampftechnik trifft kritisch.", "Your next melee technique is a critical strike.",
                               "Votre prochaine technique de mêlée est un coup critique.",
                               "Следующий приём ближнего боя будет критическим."))})),
        }),
        # Trickster: make them miss, then punish. Dodges feed Energy, free Quick Cuts and crits; the
        # capstone turns dodging into hitting back. Needs avoided swings to raise proc events.
        ("TALENT_PATH_SUBTLETY", ("Gaukler", "Trickster", "Filou", "Ловкач"), 0xFFA389FF, {
            "A1": talent(213, passive(1428,
                ("Riposte", "Riposte", "Riposte", "Рипост"),
                ("Nachdem Ihr ausgewichen seid, kostet Euer nächster Schneller Schnitt innerhalb von 8 Sek. keine Energie und verursacht 50% mehr Schaden.",
                 "After you dodge, your next Quick Cut within 8 sec costs no Energy and deals 50% more damage.",
                 "Après une esquive, votre prochaine Entaille rapide dans les 8 s ne coûte pas d'énergie et inflige 50% de dégâts supplémentaires.",
                 "После уклонения ваш следующий «Быстрый надрез» в течение 8 сек. не расходует энергию и наносит на 50% больше урона."),
                "T_Icon_Energy_60.htex", SCHOOL_PHYSICAL, [proc(1429, T_CASTER)],
                procflags=TAKEN_MELEE_AUTO, procchance=100, procexflags=EX_DODGE),
                extra=[Spell(1429, {
                    "attributes": BUFF_ATTRS, "spellSchool": SCHOOL_PHYSICAL, "positive": 1,
                    "icon": ICONS + "T_Icon_Energy_60.htex", "duration": 8000,
                    "visualization_id": 113,  # Scout - Riposte
                    "effects": [mod(OP_COST, 0x40, -100, pct=True), mod(OP_DAMAGE, 0x40, 50, pct=True)],
                    "procflags": DONE_MELEE_SPELL, "procchance": 100, "proccharges": 1, "procfamily": 0x40,
                    **text_fields(("Riposte", "Riposte", "Riposte", "Рипост"), ("", "", "", ""),
                                  ("Euer nächster Schneller Schnitt kostet keine Energie und verursacht 50% mehr Schaden.",
                                   "Your next Quick Cut costs no Energy and deals 50% more damage.",
                                   "Votre prochaine Entaille rapide ne coûte pas d'énergie et inflige 50% de dégâts supplémentaires.",
                                   "Следующий «Быстрый надрез» не расходует энергию и наносит на 50% больше урона."))})]),
            "A2": talent(206, passive(1420,
                ("Aalglatt", "Slippery", "Glissant", "Скользкий"),
                ("Verringert die Abklingzeit von Ausweichschritt um 8 Sek. Ausweichschritt gewährt Euch 20 Energie.",
                 "Reduces the cooldown of Evasive Step by 8 sec. Evasive Step grants you 20 Energy.",
                 "Réduit de 8 s le temps de recharge de Pas évasif. Pas évasif vous rend 20 points d'énergie.",
                 "Сокращает время восстановления «Шага уклонения» на 8 сек. «Шаг уклонения» восстанавливает 20 ед. энергии."),
                "T_Icon_Energy_51.htex", SCHOOL_PHYSICAL, [mod(OP_COOLDOWN, 0x80, -8000), proc(1432, T_CASTER)],
                procflags=DONE_NONE_POS, procchance=100, procfamily=0x80),
                extra=[energize(1432, 20, ("Aalglatt", "Slippery", "Glissant", "Скользкий"), "T_Icon_Energy_51.htex")]),
            "A3": talent(208, passive(1422,
                ("Gewandtheit", "Nimble", "Souplesse", "Проворство"),
                ("Erhöht Eure Chance, Nahkampfangriffen auszuweichen, um $s0%.",
                 "Increases your chance to dodge melee attacks by $s0%.",
                 "Augmente de $s0% vos chances d'esquiver les attaques en mêlée.",
                 "Повышает вероятность уклониться от атак ближнего боя на $s0%."),
                "T_Icon_Unholy_71.htex", SCHOOL_PHYSICAL, [aura(MOD_DODGE, 5)])),
            "B1": talent(207, passive(1421,
                ("Fieser Trick", "Cheap Shot", "Coup bas", "Подлый приём"),
                ("Verringert die Energiekosten von Niederschlagen um 15. Euer Niederschlagen lässt das Ziel 6 Sek. lang 15% mehr Schaden erleiden.",
                 "Reduces the Energy cost of Knockout by 15. Your Knockout makes the target take 15% more damage for 6 sec.",
                 "Réduit de 15 le coût en énergie d'Assommer. Votre Assommer fait subir 15% de dégâts supplémentaires à la cible pendant 6 s.",
                 "Снижает затраты энергии на «Нокаут» на 15. Цель вашего «Нокаута» получает на 15% больше урона в течение 6 сек."),
                "T_Icon_BloodCombat_60.htex", SCHOOL_PHYSICAL, [mod(OP_COST, 0x4, -15), proc(1433)],
                procflags=DONE_NONE_NEG, procchance=100, procfamily=0x4),
                extra=[Spell(1433, {
                    "attributes": DEBUFF_ATTRS, "spellSchool": SCHOOL_PHYSICAL, "duration": 6000,
                    "icon": ICONS + "T_Icon_BloodCombat_60.htex", "visualization_id": 116,  # Scout - Cheap Shot
                    "effects": [aura(DMG_TAKEN_PCT, 15, target=T_ENEMY)],
                    **text_fields(("Fieser Trick", "Cheap Shot", "Coup bas", "Подлый приём"), ("", "", "", ""),
                                  ("Erlittener Schaden um $s0% erhöht.", "Damage taken increased by $s0%.",
                                   "Dégâts subis augmentés de $s0%.", "Получаемый урон увеличен на $s0%."))})]),
            "M": talent(214, passive(1430,
                ("Opportunist", "Opportunist", "Opportuniste", "Оппортунист"),
                ("Jedes Mal, wenn Ihr ausweicht, erhaltet Ihr 10 Energie. Höchstens einmal alle 2 Sek.",
                 "Each time you dodge, you gain 10 Energy. At most once every 2 sec.",
                 "Chaque esquive vous rend 10 points d'énergie. Au plus une fois toutes les 2 s.",
                 "Каждое уклонение восстанавливает 10 ед. энергии. Не чаще раза в 2 сек."),
                "T_Icon_Energy_25.htex", SCHOOL_PHYSICAL, [proc(1431, T_CASTER)],
                procflags=TAKEN_MELEE_AUTO, procchance=100, procexflags=EX_DODGE, proccooldown=2000),
                extra=[energize(1431, 10, ("Opportunist", "Opportunist", "Opportuniste", "Оппортунист"), "T_Icon_Energy_25.htex")]),
            "B2": talent(209, passive(1423,
                ("Dreh das Messer", "Twist the Knife", "Retourner la lame", "Провернуть клинок"),
                ("Erhöht den Schaden von Schneller Schnitt um $s0% und verringert seine Abklingzeit um 2 Sek.",
                 "Increases the damage of Quick Cut by $s0% and reduces its cooldown by 2 sec.",
                 "Augmente de $s0% les dégâts d'Entaille rapide et réduit son temps de recharge de 2 s.",
                 "Увеличивает урон «Быстрого надреза» на $s0% и сокращает время его восстановления на 2 сек."),
                "T_Icon_Shadow_44.htex", SCHOOL_PHYSICAL,
                [mod(OP_DAMAGE, 0x40, 30, pct=True), mod(OP_COOLDOWN, 0x40, -2000)])),
            "C1": ph(210, placeholder(1424,
                ("Nicht heute", "Not Today", "Pas aujourd'hui", "Не сегодня"),
                ("Ein tödlicher Schlag lässt Euch stattdessen mit 10% Gesundheit zurück und verringert 3 Sek. lang den erlittenen Schaden um 80%. Einmal alle 90 Sek.",
                 "A killing blow leaves you at 10% health instead and reduces damage taken by 80% for 3 sec. Once every 90 sec.",
                 "Un coup fatal vous laisse à 10% de vie à la place et réduit les dégâts subis de 80% pendant 3 s. Une fois toutes les 90 s.",
                 "Смертельный удар вместо этого оставляет вам 10% здоровья и снижает получаемый урон на 80% на 3 сек. Раз в 90 сек."),
                "T_Icon_Shadow_87.htex", SCHOOL_PHYSICAL)),
            "C2": talent(211, passive(1425,
                ("Klingengleiten", "Slip the Blade", "Lame fuyante", "Ускользающий клинок"),
                ("Nachdem Ihr ausgewichen seid, trifft Eure nächste Nahkampftechnik innerhalb von 6 Sek. garantiert kritisch. Höchstens einmal alle 10 Sek.",
                 "After you dodge, your next melee technique within 6 sec is a guaranteed critical strike. At most once every 10 sec.",
                 "Après une esquive, votre prochaine technique de mêlée dans les 6 s est un coup critique assuré. Au plus une fois toutes les 10 s.",
                 "После уклонения ваш следующий приём ближнего боя в течение 6 сек. гарантированно наносит критический урон. Не чаще раза в 10 сек."),
                "T_Icon_Energy_62.htex", SCHOOL_PHYSICAL, [proc(1434, T_CASTER)],
                procflags=TAKEN_MELEE_AUTO, procchance=100, procexflags=EX_DODGE, proccooldown=10000),
                extra=[Spell(1434, {
                    "attributes": BUFF_ATTRS, "spellSchool": SCHOOL_PHYSICAL, "positive": 1,
                    "icon": ICONS + "T_Icon_Energy_62.htex", "duration": 6000,
                    "visualization_id": 114,  # Scout - Slip the Blade
                    "effects": [mod(OP_CRIT, 0x53, 100)],
                    "procflags": DONE_MELEE_SPELL, "procchance": 100, "proccharges": 1, "procfamily": 0x53,
                    **text_fields(("Klingengleiten", "Slip the Blade", "Lame fuyante", "Ускользающий клинок"), ("", "", "", ""),
                                  ("Eure nächste Nahkampftechnik trifft kritisch.", "Your next melee technique is a critical strike.",
                                   "Votre prochaine technique de mêlée est un coup critique.",
                                   "Следующий приём ближнего боя будет критическим."))})]),
            "CAP": talent(212, Spell(1426, {
                "attributes": SELF_ACTIVE_ATTRS, "spellSchool": SCHOOL_PHYSICAL, "positive": 1,
                "icon": ICONS + "T_Icon_Energy_30.htex", "duration": 10000, "cooldown": "180000",
                "powertype": POWER_ENERGY, "cost": 0, "visualization_id": 109,  # Scout - Smoke and Mirrors
                "effects": [aura(MOD_DODGE, 50), proc(1435)],
                "procflags": TAKEN_MELEE_AUTO, "procchance": 100, "procexflags": EX_DODGE,
                **text_fields(("Rauch und Spiegel", "Smoke and Mirrors", "Écran de fumée", "Дым и зеркала"),
                              ("Erhöht $D lang Eure Ausweichchance um $s0%. Jedem Angriff, dem Ihr ausweicht, folgt ein Gegenschlag mit 100% Waffenschaden.",
                               "Increases your dodge chance by $s0% for $D. Every attack you dodge is answered with a counterstrike for 100% weapon damage.",
                               "Augmente vos chances d'esquive de $s0% pendant $D. Chaque attaque esquivée est suivie d'une riposte infligeant 100% des dégâts de l'arme.",
                               "Повышает вероятность уклонения на $s0% на $D. На каждую атаку, от которой вы уклонились, вы отвечаете ударом в 100% урона оружием."),
                              ("Ausweichchance um $s0% erhöht. Ausgewichene Angriffe werden erwidert.",
                               "Dodge chance increased by $s0%. Dodged attacks are answered.",
                               "Chances d'esquive augmentées de $s0%. Les attaques esquivées sont rendues.",
                               "Вероятность уклонения повышена на $s0%. Отвечает на атаки, от которых уклонился."))}),
                extra=[Spell(1435, {
                    "attributes": STRIKE_ATTRS, "spellSchool": SCHOOL_PHYSICAL, "icon": ICONS + "T_Icon_Energy_30.htex",
                    "powertype": POWER_ENERGY, "cost": 0, "visualization_id": 117,  # Scout - Counterstrike
                    "effects": [{"type": WEAPON_PERCENT_DAMAGE, "basepoints": 100, "targeta": T_ENEMY}],
                    **text_fields(("Gegenschlag", "Counterstrike", "Riposte", "Ответный удар"), ("", "", "", ""))})]),
        }),
    ],
}


CLASSES = [MAGE, WARRIOR, CLERIC, ACOLYTE, SCOUT]

# Family flag changes so every modifier above hits exactly the spells it names.
FAMILY_FLAGS = {
    23: 0x11, 74: 0x11,      # Shadowbolt: own bit 0x10 (Corrupting Touch shares 0x1)
    73: 0x5, 38: 0x8,        # Fear (0x1: Veil of Shadows cost reduction), Veil of Shadows
    # Veil of Shadows modifies bit 0x1, so every other acolyte shadow spell carries it too.
    1328: 0x1, 302: 0x1, 1345: 0x1, 1352: 0x1,   # Embrace of Dread, Summon/Empower Duskling, Brood Horror
    1330: 0x41, 1333: 0x101, 1335: 0x401,        # Curse of Frailty, Curse of the Mire, Call Gloomlings
    1363: 0x2001, 1360: 0x1001,                  # Wail of the Lost, Tangled Tongue
    168: 0x10, 167: 0x20,    # Twin Slash, Throwing Knife (shared bits with Knockout/Sprint)
    163: 0x40, 166: 0x80,    # Quick Cut, Evasive Step
    169: 0x100,              # Mark Weakness
    # Warrior weapon path techniques: Spear Whirl, Impale, Spear Storm, Earthsplitter.
    1132: 0x4000, 1133: 0x8000, 1138: 0x10000, 1147: 0x20000,
    1152: 0x40000,           # Twin Strike
    # Cleric spells the attribute bonuses name ("your next heal", "your next spell"): Hymn of Dawn, Sanctuary Dome,
    # Resurrection. No other modifier or proc has these bits.
    1203: 0x80000, 1214: 0x100000, 179: 0x200000,
    124: 0x2000,             # Conjure Lesser Manastone, for the Mage's "your next spell with a cast time"
    5: 0x1001,               # Frostburn: own bit 0x1000 (Frost Armor, Frost Nova and Ice Lance share 0x1)
}

# Rank spells of the old trees that no talent uses any more (the first --apply listed them).
# Pinned here because a re-run can no longer see them in the talent data.
RETIRED_RANK_SPELLS = {
    27, 64, 80, 83, 86, 87, 88, 89, 90, 91, 92, 96, 97, 102, 103, 107, 108, 109, 110, 114, 115,
    141, 173, 174, 178, 184, 186, 190, 192, 194, 195, 197, 200, 201, 203, 208, 210, 212, 214,
    218, 219, 221, 223, 225, 227,
    # Acolyte Umbra path (replaced by Summoner, 2026-11-02): its talents, Gloaming Trance (1306,
    # a proc buff, not a rank) and Abyssal Reach (82), plus the placeholders that real talents replaced.
    82, 1300, 1301, 1302, 1303, 1304, 1305, 1306, 1307, 1308, 1309,
    1312, 1315, 1316, 1323, 1325, 1326, 1327,
    # Warrior Blade placeholders Steel Cyclone and Punish the Opening (dropped for the weapon paths).
    1104, 1105,
    # Warrior Warcry leftovers Commanding Presence, Unstoppable and Reaping Sweep (Dual Wield replaced it).
    215, 1121, 1125,
}

# Path label keys -> texts (de, en, fr, ru), filled from CLASSES, plus the frame strings.
UI_STRINGS = {
    "TALENT_COMING_SOON": ("Demnächst verfügbar", "Coming soon", "Bientôt disponible", "Скоро"),
}

# --- Data handling -----------------------------------------------------------------------------

def _require(condition, message):
    """Like assert, but survives ``python -O`` -- these guards gate writing game data."""
    if not condition:
        raise SystemExit(message)


def load_type(schema_dir, proto, message_name):
    with tempfile.TemporaryDirectory(prefix="talents_") as tmp:
        desc = Path(tmp) / "d.pb"
        subprocess.run([str(find_protoc(ROOT)), f"-I{schema_dir}", f"--descriptor_set_out={desc}",
                        "--include_imports", proto], cwd=schema_dir, check=True)
        file_set = descriptor_pb2.FileDescriptorSet.FromString(desc.read_bytes())
    pool = descriptor_pool.DescriptorPool()
    for entry in file_set.file:
        pool.Add(entry)
    return message_factory.GetMessageClass(pool.FindMessageTypeByName(message_name))


EDITOR_TYPES = {
    "spells": ("spells.proto", "mmo.proto.Spells"),
    "talents": ("talents.proto", "mmo.proto.Talents"),
    "talent_tabs": ("talent_tabs.proto", "mmo.proto.TalentTabs"),
}


def editor_path(name):
    return ROOT / f"data/editor/data/{name}.data"


def client_path(name):
    return ROOT / f"data/client/ClientDB/{name}.data"


def load_editor(name):
    proto, message = EDITOR_TYPES[name]
    message_type = load_type(ROOT / "src/shared/proto_data", proto, message)
    return message_type.FromString(editor_path(name).read_bytes())


def all_spell_drafts(cls):
    for _, _, _, slots in cls["paths"]:
        for node in slots.values():
            for rank in node["ranks"]:
                yield rank, node
            for extra in node["extra"]:
                yield extra, node


def apply_spell(dataset_by_id, dataset, draft, classmask):
    target = dataset_by_id.get(draft.id)
    if draft.existing:
        _require(target is not None, f"spell {draft.id} does not exist")
        fields = dict(draft.fields)
        if "effects" in fields:
            # Talent passives are hidden auras; an old aura text would read removed effects.
            target.auratext = ""
            target.ClearField("auratext_loc")
            del target.effects[:]
            for index, effect in enumerate(fields.pop("effects")):
                json_format.ParseDict({"index": index, **effect}, target.effects.add())
        for key in ("name_loc", "description_loc"):
            if key in fields:
                target.ClearField(key)
        json_format.ParseDict(fields, target)
        add_attr_b(target, draft.attr_b)
        return target

    if target is None:
        target = dataset.entry.add()
        dataset_by_id[draft.id] = target
    target.Clear()
    fields = {"id": draft.id, "classmask": classmask, "rank": 0, "baseid": 0, **draft.fields}
    effects = fields.pop("effects", [])
    json_format.ParseDict(fields, target)
    for index, effect in enumerate(effects):
        json_format.ParseDict({"index": index, **effect}, target.effects.add())
    add_attr_b(target, draft.attr_b)
    return target


def add_attr_b(spell, bits):
    if bits:
        while len(spell.attributes) < 2:
            spell.attributes.append(0)
        spell.attributes[1] |= bits


def build(spells, talents, tabs):
    spells_by_id = {spell.id: spell for spell in spells.entry}
    talents_by_id = {entry.id: entry for entry in talents.entry}
    tabs_by_id = {entry.id: entry for entry in tabs.entry}
    old_ranks = {entry.id: list(entry.ranks) for entry in talents.entry}

    # Talents of the five class tabs that the new trees no longer contain are removed.
    class_tabs = {cls["tab_id"] for cls in CLASSES}
    authored_talents = {node["id"] for cls in CLASSES for _, _, _, s in cls["paths"] for node in s.values()}
    removed = [entry.id for entry in talents.entry if entry.tab in class_tabs and entry.id not in authored_talents]

    used_rank_spells = set()
    single_rank_spells = set()
    labels = dict(UI_STRINGS)
    for cls in CLASSES:
        tab = tabs_by_id.get(cls["tab_id"])
        _require(tab is not None, f"talent tab {cls['tab_id']} missing")
        _require(tab.class_id == cls["class_id"], f"tab {tab.id} belongs to class {tab.class_id}")
        tab.icon = ICONS + cls["icon"]
        tab.canvas_width, tab.canvas_height = CANVAS_W, CANVAS_H
        tab.initial_zoom = 0.95
        hub, angles = layout(len(cls["paths"]))
        tab.hub_x, tab.hub_y = hub
        del tab.labels[:]

        for path_index, (label_key, label_texts, color, slots) in enumerate(cls["paths"]):
            _require(set(slots) == set(SLOTS), f"{label_key}: slots {sorted(slots)}")
            angle = angles[path_index]
            label = tab.labels.add()
            label.text = label_key
            label.x, label.y = label_position(angle, hub)
            label.color = color
            labels[label_key] = label_texts

            for slot, node in slots.items():
                radius, offset, required, scale, parent, tier = SLOTS[slot]
                entry = talents_by_id.get(node["id"])
                if entry is None:
                    entry = talents.entry.add()
                    talents_by_id[node["id"]] = entry
                entry.Clear()
                entry.id = node["id"]
                entry.tab = cls["tab_id"]
                entry.row = tier
                entry.column = path_index
                entry.position_x, entry.position_y = polar(radius, angle + offset, hub)
                entry.required_points = required
                entry.node_scale = scale
                entry.placeholder = node["placeholder"]
                entry.accent_color = color
                if parent:
                    prerequisite = entry.prerequisites.add()
                    prerequisite.talent_id = slots[parent]["id"]
                    prerequisite.rank = len(slots[parent]["ranks"])

                ranks = node["ranks"]
                for rank_index, rank in enumerate(ranks):
                    spell = apply_spell(spells_by_id, spells, rank, cls["classmask"])
                    if len(ranks) == 1:
                        # Rank 1 instead when trainer ranks continue the spell (see below).
                        spell.rank, spell.baseid = 0, 0
                        single_rank_spells.add(rank.id)
                    else:
                        spell.rank, spell.baseid = rank_index + 1, ranks[0].id
                    spell.prevspell = ranks[rank_index - 1].id if rank_index > 0 else 0
                    spell.nextspell = ranks[rank_index + 1].id if rank_index + 1 < len(ranks) else 0
                    entry.ranks.append(rank.id)
                    used_rank_spells.add(rank.id)
                for extra in node["extra"]:
                    apply_spell(spells_by_id, spells, extra, 0)

    for spell_id, flags in FAMILY_FLAGS.items():
        _require(spell_id in spells_by_id, f"family flag target {spell_id} missing")
        spells_by_id[spell_id].familyflags = flags

    # Neuter rank spells no talent uses any more (see module docstring).
    neutered = []
    candidates = set(RETIRED_RANK_SPELLS)
    for talent_id, ranks in old_ranks.items():
        if talents_by_id[talent_id].tab in class_tabs or talent_id in removed:
            candidates.update(ranks)
    _require(not (RETIRED_RANK_SPELLS & used_rank_spells), "a retired rank spell is used again")
    for spell_id in sorted(candidates):
        if spell_id in used_rank_spells or spell_id not in spells_by_id:
            continue
        spell = spells_by_id[spell_id]
        if spell.effects or spell.description:
            del spell.effects[:]
            spell.procflags = 0
            spell.procchance = 0
            # Texts would read the removed effects ($s0); the spell is never shown anyway.
            spell.description = ""
            spell.auratext = ""
            spell.ClearField("description_loc")
            spell.ClearField("auratext_loc")
            neutered.append(spell_id)
        # An active retired spell (Umbral Bloom) must not leave a button that spends mana and
        # does nothing: a hidden passive without cost, cooldown or visualization can not be cast.
        # The server also drops Talent spells no current talent uses at load (SetKnownSpells).
        while len(spell.attributes) < 2:
            spell.attributes.append(0)
        spell.attributes[0] |= ATTR_PASSIVE
        spell.attributes[1] |= ATTR_B_HIDDEN_AURA
        for field in ("cost", "cooldown", "visualization_id"):
            spell.ClearField(field)

    # A single-rank talent spell that higher ranks continue (trainer ranks such as Fireball rank 2,
    # whose baseid points at it) is rank 1 of that chain. Retired rank spells do not count: their
    # baseid is left over from an older tree.
    continued = {spell.baseid for spell in spells.entry
                 if spell.baseid not in (0, spell.id) and spell.id not in candidates and spell.id not in used_rank_spells}
    for spell_id in sorted(single_rank_spells & continued):
        spell = spells_by_id[spell_id]
        spell.rank, spell.baseid = 1, spell_id

    for talent_id in removed:
        index = next(i for i, entry in enumerate(talents.entry) if entry.id == talent_id)
        del talents.entry[index]

    return {"removed": removed, "neutered": sorted(neutered), "labels": labels}


def validate(spells, talents, tabs):
    import spell_text_data as std  # tools/spell_text

    by_id = {spell.id: spell for spell in spells.entry}
    _require(len(by_id) == len(spells.entry), "duplicate spell ids")
    talent_ids = [entry.id for entry in talents.entry]
    _require(len(talent_ids) == len(set(talent_ids)), "duplicate talent ids")
    talents_by_id = {entry.id: entry for entry in talents.entry}

    problems = []
    for cls in CLASSES:
        names = set()
        icons = {}
        for _, _, _, slots in cls["paths"]:
            for node in slots.values():
                icon_path = by_id[node["ranks"][0].id].icon
                icons.setdefault(icon_path, []).append(by_id[node["ranks"][0].id].name)
        for icon_path, owners in icons.items():
            if len(owners) > 1:
                problems.append(f"class {cls['class_id']}: {icon_path} used by {owners}")
        for draft, node in all_spell_drafts(cls):
            spell = by_id[draft.id]
            icon = ROOT / "data/client" / spell.icon
            if not icon.is_file():
                problems.append(f"spell {spell.id} {spell.name}: missing icon {spell.icon}")
            for label, text in std.spell_texts(spell):
                for problem in std.placeholder_problems(text, spell, by_id):
                    problems.append(f"spell {spell.id} {spell.name} {label}: {problem}")
            if draft in node["ranks"] and node["ranks"].index(draft) == 0:
                if spell.name in names:
                    problems.append(f"{spell.name} appears twice in class {cls['class_id']}")
                names.add(spell.name)
            if not node["placeholder"] and draft in node["ranks"] and not spell.effects:
                problems.append(f"real talent spell {spell.id} {spell.name} has no effects")
            for effect in spell.effects:
                if effect.aura == PROC_TRIGGER and effect.triggerspell not in by_id:
                    problems.append(f"spell {spell.id} triggers missing spell {effect.triggerspell}")

    for entry in talents.entry:
        for prerequisite in entry.prerequisites:
            parent = talents_by_id.get(prerequisite.talent_id)
            if parent is None or parent.tab != entry.tab:
                problems.append(f"talent {entry.id}: bad prerequisite {prerequisite.talent_id}")
            elif parent.placeholder and not entry.placeholder:
                problems.append(f"talent {entry.id}: real talent behind placeholder {parent.id}")
        for spell_id in entry.ranks:
            if spell_id not in by_id:
                problems.append(f"talent {entry.id}: rank spell {spell_id} missing")

    _require(spells.IsInitialized() and talents.IsInitialized() and tabs.IsInitialized(),
             "a dataset is missing required fields")
    _require(not problems, "\n".join(problems))


def summary(spells):
    by_id = {spell.id: spell for spell in spells.entry}
    lines = []
    for cls in CLASSES:
        real = sum(1 for _, _, _, s in cls["paths"] for n in s.values() if not n["placeholder"])
        lines.append(f"\n## {cls['icon'][8:-5]} ({real} real / {9 * len(cls['paths']) - real} placeholder)")
        for label_key, texts, _, slots in cls["paths"]:
            lines.append(f"\n**{texts[1]}**")
            for slot in SLOTS:
                node = slots[slot]
                spell = by_id[node["ranks"][0].id]
                kind = "placeholder" if node["placeholder"] else f"{len(node['ranks'])} rank(s)"
                text = spell.description.replace("\n", " ")
                lines.append(f"- `{slot}` **{spell.name}** ({kind}): {text}")
    return "\n".join(lines)


def localization_lines(labels):
    """Writes the label and frame strings into every locale's Localization.txt."""
    locales = {"Locale_deDE": 0, "Locale_enUS": 1, "Locale_frFR": 2, "Locale_ruRU": 3}
    for folder, index in locales.items():
        path = ROOT / "data/client/Locales" / folder / "Localization.txt"
        raw = path.read_bytes()
        crlf = b"\r\n" in raw
        text = raw.decode("utf-8").replace("\r\n", "\n")
        lines = text.split("\n")
        anchor = next(i for i, line in enumerate(lines) if '"TALENT_POINTS_LABEL"' in line)
        lines = [line for line in lines if not any(f'"{key}"' in line for key in labels)]
        anchor = next(i for i, line in enumerate(lines) if '"TALENT_POINTS_LABEL"' in line)
        new = [f'\t(key = "{key}", string = "{texts[index]}")' for key, texts in labels.items()]
        lines[anchor + 1:anchor + 1] = new
        text = "\n".join(lines)
        if crlf:
            text = text.replace("\n", "\r\n")
        path.write_bytes(text.encode("utf-8"))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--apply", action="store_true")
    parser.add_argument("--summary", action="store_true")
    args = parser.parse_args()

    sys.path.insert(0, str(ROOT / "tools/spell_text"))
    spells = load_editor("spells")
    talents = load_editor("talents")
    tabs = load_editor("talent_tabs")
    report = build(spells, talents, tabs)
    validate(spells, talents, tabs)

    if args.summary:
        print(summary(spells))
    print(f"removed talents {report['removed']}, neutered rank spells {report['neutered']}")

    if not args.apply:
        print("validated talent trees (dry run)")
        return

    OUT.mkdir(parents=True, exist_ok=True)
    backup = OUT / ("backup_" + datetime.now().strftime("%Y%m%d_%H%M%S"))
    backup.mkdir()
    for name in EDITOR_TYPES:
        shutil.copy2(editor_path(name), backup / f"editor_{name}.data")
        shutil.copy2(client_path(name), backup / f"client_{name}.data")

    for name, dataset in (("spells", spells), ("talents", talents), ("talent_tabs", tabs)):
        blob = dataset.SerializeToString()
        editor_path(name).write_bytes(blob)
        client_path(name).write_bytes(blob)
    localization_lines(report["labels"])

    print(f"wrote talent trees to editor + ClientDB + Localization.txt. Backup: {backup}")


if __name__ == "__main__":
    main()
