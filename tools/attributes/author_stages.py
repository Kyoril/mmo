# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Writes the bonuses of the attribute stages: thresholds, the universal stage 1 spells and the 25 class bonuses with
a stage 2 and a stage 3 (docs/superpowers/specs/2026-12-22-attribute-rework-design.md, "Stages").

    py tools/attributes/author_stages.py            # show what would change
    py tools/attributes/author_stages.py --apply    # write editor data + ClientDB

Idempotent. The tables below are the source of the bonus spells: change them here and in the design, then apply again.
Texts take every number from the spell, either as a placeholder of the client ($s0, $D) or, where the client has
none (chances, internal cooldowns, cast times), from the same table entry the spell is built from. Names of
abilities are written as a placeholder too ($48n), so a text names an ability the way the spellbook does.

A stage spell is a hidden passive that carries its auras itself. The server takes away only the auras of the stage
spell, so everything a bonus triggers has to run out on its own.
"""

import argparse
import sys
from dataclasses import dataclass

from data_io import CLIENT_DB, EDITOR, load_modules, read
from rework_attributes import entry_changes
from stat_model import ACOLYTE, CLERIC, MAGE, SCOUT, WARRIOR

THRESHOLDS = (5, 10, 15)
MIGHT, FINESSE, FORTITUDE, FERVOR, INSTINCT = range(5, 10)
ATTRIBUTES = (MIGHT, FINESSE, FORTITUDE, FERVOR, INSTINCT)
STAGES = (2, 3)

# Spell ids. Stage 1: 2100 + attribute. Class bonuses: a block of ten per class, two per attribute.
STAGE_ONE_BASE, PASSIVE_BASE, EFFECT_BASE = 2100, 2110, 2160
FIRST_SPELL, LAST_SPELL = 2100, 2209

ICONS = "Interface/Icons/Spells/T_Icon_"
# Order of the texts below, and their locale ids. enGB repeats the plain (enUS) field
LOCALES = {"deDE": 1, "enGB": 2, "frFR": 3, "ruRU": 4}
DE, EN, FR, RU = range(4)

# game/spell.h: attributes. Hidden passives neither show up in the buff bar nor need a line of sight
PASSIVE_ATTRS = [0x80000050, 0x82]
# One effect per target whoever caused it (0x8), triggered (0x80)
EFFECT_ATTRS = [0x18, 0x80]
STACKING_ATTRS = [0x18, 0x4080]
INSTANT_ATTRS = [0x90, 0x80]

# game/spell.h: effects, targets, spell modifiers, powers, schools
APPLY_AURA, ENERGIZE, HEAL_PCT, ENERGIZE_PCT = 6, 27, 47, 62
CASTER, TARGET_ENEMY, TARGET_ALLY, INSTIGATOR = 0, 5, 14, 18
OP_DAMAGE, OP_CAST_TIME, OP_COST = 0, 9, 11
MANA, RAGE, ENERGY = range(3)
PHYSICAL, HOLY, FROST, SHADOW, ARCANE = 0, 1, 4, 5, 6
# game/aura.h
PROC_TRIGGER = 12
ATTACK_SPEED, SPEED, ADD_FLAT, ADD_PCT, DAMAGE_DONE, DAMAGE_TAKEN = 3, 14, 18, 19, 23, 24
ARMOR_PCT, POWER_REGEN, HEALING_DONE, CRIT_DAMAGE, MAX_HEALTH, RAGE_GENERATION = 30, 39, 50, 51, 52, 53
PERIODIC_DAMAGE_DONE = 54

# game_unit_s.h: proc events. Damage and heal effects raise their own; every other spell raises CAST_* once per target
KILL, DONE_SWING, TAKEN_SWING, DONE_TECHNIQUE, TAKEN_TECHNIQUE = 0x2, 0x4, 0x8, 0x10, 0x20
CAST_FRIENDLY, CAST_HOSTILE, DONE_HEAL, DONE_SPELL_DAMAGE, DONE_TICK = 0x400, 0x1000, 0x4000, 0x10000, 0x40000
# Their results
CRIT, DODGE, PARRY, BLOCK = 0x2, 0x20, 0x40, 0x80

# Family flags of the abilities the bonuses name (they are only unique within a class)
CHARGE, BATTLECRY = 0x4, 0x200
WEAPON_TECHNIQUES = 0x1061  # Honed Steel: Strike, Execute, Crippling Strike, Cleave
# Mage: Frostbolt 0x2, Frost Nova 0x4, Fireball 0x8, Fire Blast 0x10, Fire Barrage 0x20, Arcane Pulse 0x200, Ice Lance
# 0x400, Frostburn 0x1000. Not 0x1, which Frost Armor has too
FROST_NOVA = 0x4
MAGE_DAMAGE = 0x163E
# Frostbolt, Fireball, Sleep 0x40, Frostburn, Conjure Lesser Manastone 0x2000: all with a cast time. Fire Barrage is a
# channel
MAGE_CASTS = 0x304A
HEALING_LIGHT, SMITE_HOLY_FIRE, RENEWING_LIGHT, DAWNBREAK = 0x1, 0x4, 0x8, 0x80
HYMN_OF_DAWN, SANCTUARY_DOME, RESURRECTION = 0x80000, 0x100000, 0x200000
CLERIC_HEALS = HEALING_LIGHT | RENEWING_LIGHT | HYMN_OF_DAWN
# Everything a Cleric pays mana for, so not the auras. 0x2: Divine Vitality
CLERIC_PAID = CLERIC_HEALS | 0x2 | SMITE_HOLY_FIRE | DAWNBREAK | SANCTUARY_DOME | RESURRECTION
CORRUPTING_TOUCH, SHADOWBOLT, DRAIN_ESSENCE = 0x2, 0x10, 0x80
THROWING_KNIFE, QUICK_CUT, EVASIVE_STEP = 0x20, 0x40, 0x80
MELEE_TECHNIQUES = 0x53  # Vital Points: Ruthless Strike, Wounding Strike, Twin Slash, Quick Cut


@dataclass
class Bonus:
    """A class bonus. Pairs are (stage 2, stage 3)."""
    name: tuple
    icon: str
    school: int
    events: int
    # The one effect of the triggered spell, without its value
    effect: dict
    values: tuple
    description: tuple
    results: int = 0
    family: int = 0
    chance: tuple = (100, 100)
    cooldown: int = 0
    duration: tuple = (0, 0)
    aura_text: tuple = ()
    stacks: int = 0
    # "Your next ...": how many casts the modifier applies to. They use up the effect
    charges: tuple = (0, 0)
    # Texts of stage 3 if they differ in more than the numbers
    stage_3_description: tuple = ()
    stage_3_aura_text: tuple = ()
    # Who gets the effect
    target: int = CASTER


def aura(aura_type, misc=0):
    return {"type": APPLY_AURA, "aura": aura_type, "miscvaluea": misc}


def modifier(operation, family, flat=False):
    return {"type": APPLY_AURA, "aura": ADD_FLAT if flat else ADD_PCT, "miscvaluea": operation, "affectmask": family}


def instant(effect_type, misc=0):
    return {"type": effect_type, "miscvaluea": misc}


@dataclass
class Universal:
    """The stage 1 bonus of an attribute."""
    name: tuple
    icon: str
    # (aura, misc value, percent)
    effects: tuple
    description: tuple


UNIVERSAL = {
    MIGHT: Universal(
        ("Überwältigende Macht", "Overwhelming Might", "Puissance écrasante", "Сокрушительная мощь"), "Gold_92",
        ((DAMAGE_DONE, 0, 3), (HEALING_DONE, 0, 3)),
        ("Erhöht Euren Schaden und Eure Heilung um $s0%.",
         "Increases your damage and healing done by $s0%.",
         "Augmente de $s0% les dégâts et les soins que vous prodiguez.",
         "Увеличивает наносимый вами урон и ваше исцеление на $s0%.")),
    FINESSE: Universal(
        ("Tödliche Präzision", "Deadly Precision", "Précision mortelle", "Смертельная точность"), "Energy_52",
        ((CRIT_DAMAGE, 0, 10),),
        ("Erhöht den Schaden und die Heilung Eurer kritischen Treffer um $s0 Prozentpunkte.",
         "Increases the damage and healing of your critical hits by $s0 percentage points.",
         "Augmente de $s0 points de pourcentage les dégâts et les soins de vos coups critiques.",
         "Увеличивает урон и исцеление ваших критических ударов на $s0 процентных пунктов.")),
    FORTITUDE: Universal(
        ("Robuste Natur", "Hardy Constitution", "Constitution robuste", "Крепкое сложение"), "Gold_16",
        ((MAX_HEALTH, 0, 5),),
        ("Erhöht Eure maximale Gesundheit um $s0%.",
         "Increases your maximum health by $s0%.",
         "Augmente votre maximum de points de vie de $s0%.",
         "Увеличивает ваш максимальный запас здоровья на $s0%.")),
    FERVOR: Universal(
        ("Inneres Feuer", "Inner Fire", "Feu intérieur", "Внутренний огонь"), "BloodCombat_77",
        ((POWER_REGEN, MANA, 5), (RAGE_GENERATION, 0, 5), (POWER_REGEN, ENERGY, 5)),
        ("Erhöht Eure Manaregeneration, Wuterzeugung und Energieregeneration um $s0%.",
         "Increases your mana regeneration, rage generation and energy regeneration by $s0%.",
         "Augmente de $s0% votre régénération de mana, votre génération de rage et votre régénération d'énergie.",
         "Увеличивает восстановление маны, накопление ярости и восстановление энергии на $s0%.")),
    INSTINCT: Universal(
        ("Sechster Sinn", "Sixth Sense", "Sixième sens", "Шестое чувство"), "Gold_63",
        ((DAMAGE_TAKEN, 0, -3),),
        ("Verringert den Schaden, den Ihr erleidet, um $s0%.",
         "Reduces the damage you take by $s0%.",
         "Réduit de $s0% les dégâts que vous subissez.",
         "Уменьшает получаемый вами урон на $s0%.")),
}

# In the texts {s} and {D} are value and duration of the triggered spell, {chance} and {cooldown} those of the bonus,
# {seconds} is the value; {cooldown} and {seconds} come with their unit, in the words the client uses for {D}
# (FORMAT_DURATION_SECONDS). {ability <id>} becomes $<id>n, the name of a spell. German and Russian put it in quotation marks, because
# it is not declined
BONUSES = {
    WARRIOR: {
        MIGHT: Bonus(
            ("Durchschlag", "Carry Through", "Élan destructeur", "Сокрушительный разбег"), "Gold_50", PHYSICAL,
            DONE_TECHNIQUE, modifier(OP_DAMAGE, WEAPON_TECHNIQUES), (20, 40),
            ("Nach „{ability 48}“ verursacht Eure nächste Waffentechnik innerhalb von {D} {s}% mehr Schaden.",
             "After {ability 48}, your next weapon technique within {D} deals {s}% more damage.",
             "Après {ability 48}, votre prochaine technique d'arme dans les {D} inflige {s}% de dégâts supplémentaires.",
             "После применения «{ability 48}» ваш следующий приём с оружием в течение {D} наносит на {s}% больше урона."),
            family=CHARGE, duration=(8000, 8000),
            aura_text=("Eure nächste Waffentechnik verursacht $s0% mehr Schaden.",
                       "Your next weapon technique deals $s0% more damage.",
                       "Votre prochaine technique d'arme inflige $s0% de dégâts supplémentaires.",
                       "Ваш следующий приём с оружием наносит на $s0% больше урона."),
            charges=(1, 1)),
        FINESSE: Bonus(
            ("Kampfrausch", "Taste of Battle", "Goût du combat", "Вкус битвы"), "BloodCombat_17", PHYSICAL,
            DONE_SWING | DONE_TECHNIQUE, instant(ENERGIZE, RAGE), (5, 10),
            ("Eure kritischen Waffentreffer gewähren Euch {s} Wut. Höchstens einmal alle {cooldown}.",
             "Your critical weapon hits grant you {s} rage. At most once every {cooldown}.",
             "Vos coups critiques avec une arme vous rendent {s} points de rage. Au plus une fois toutes les {cooldown}.",
             "Ваши критические удары оружием дают вам {s} ед. ярости. Не чаще раза в {cooldown}."),
            results=CRIT, cooldown=3000),
        FORTITUDE: Bonus(
            ("Belebender Ruf", "Rousing Cry", "Cri revigorant", "Бодрящий клич"), "BloodCombat_114", PHYSICAL,
            CAST_FRIENDLY, instant(HEAL_PCT), (8, 16),
            ("„{ability 9}“ stellt {s}% Eurer maximalen Gesundheit wieder her. Höchstens einmal alle {cooldown}.",
             "{ability 9} restores {s}% of your maximum health. At most once every {cooldown}.",
             "{ability 9} vous rend {s}% de votre maximum de points de vie. Au plus une fois toutes les {cooldown}.",
             "«{ability 9}» восстанавливает {s}% вашего максимального запаса здоровья. Не чаще раза в {cooldown}."),
            family=BATTLECRY, cooldown=60000),
        FERVOR: Bonus(
            ("Zornesbeute", "Spoils of Rage", "Butin de rage", "Трофей ярости"), "BloodCombat_64", PHYSICAL,
            KILL, instant(ENERGIZE, RAGE), (8, 16),
            ("Wenn Ihr einen Feind tötet, erhaltet Ihr {s} Wut.",
             "Killing an enemy grants you {s} rage.",
             "Tuer un ennemi vous rend {s} points de rage.",
             "Убийство врага даёт вам {s} ед. ярости.")),
        INSTINCT: Bonus(
            ("Fester Stand", "Set Stance", "Posture affermie", "Твёрдая стойка"), "Energy_07", PHYSICAL,
            TAKEN_SWING, aura(ARMOR_PCT), (10, 20),
            ("Nachdem Ihr einem Angriff ausgewichen seid oder ihn pariert oder geblockt habt, ist Eure Rüstung {D} lang um {s}% erhöht.",
             "After you dodge, parry or block an attack, your armor is increased by {s}% for {D}.",
             "Après avoir esquivé, paré ou bloqué une attaque, votre armure est augmentée de {s}% pendant {D}.",
             "После уклонения, парирования или блокирования атаки ваша броня увеличивается на {s}% на {D}."),
            results=DODGE | PARRY | BLOCK, duration=(6000, 6000),
            aura_text=("Rüstung um $s0% erhöht.", "Armor increased by $s0%.", "Armure augmentée de $s0%.",
                       "Броня увеличена на $s0%.")),
    },
    MAGE: {
        MIGHT: Bonus(
            ("Restenergie", "Residual Power", "Énergie résiduelle", "Остаточная энергия"), "Arcane_62", ARCANE,
            KILL, modifier(OP_DAMAGE, MAGE_DAMAGE), (12, 24),
            ("Nachdem Ihr einen Feind getötet habt, verursacht Euer nächster Schadenszauber innerhalb von {D} {s}% mehr Schaden.",
             "After you kill an enemy, your next damaging spell within {D} deals {s}% more damage.",
             "Après avoir tué un ennemi, votre prochain sort offensif dans les {D} inflige {s}% de dégâts supplémentaires.",
             "После убийства врага ваше следующее атакующее заклинание в течение {D} наносит на {s}% больше урона."),
            duration=(10000, 10000),
            aura_text=("Euer nächster Schadenszauber verursacht $s0% mehr Schaden.",
                       "Your next damaging spell deals $s0% more damage.",
                       "Votre prochain sort offensif inflige $s0% de dégâts supplémentaires.",
                       "Ваше следующее атакующее заклинание наносит на $s0% больше урона."),
            charges=(1, 1)),
        FINESSE: Bonus(
            ("Zauberkadenz", "Spell Cadence", "Cadence des sorts", "Ритм заклинаний"), "Arcane_89", ARCANE,
            DONE_SPELL_DAMAGE, modifier(OP_CAST_TIME, MAGE_CASTS, flat=True), (-300, -300),
            ("Nach einem kritischen Treffer mit einem Zauber wird Euer nächster Zauber mit Zauberzeit innerhalb von {D} um {seconds} schneller gewirkt.",
             "After a critical hit with a spell, your next spell with a cast time within {D} is cast {seconds} faster.",
             "Après un coup critique avec un sort, votre prochain sort avec un temps d'incantation dans les {D} est lancé {seconds} plus vite.",
             "После критического удара заклинанием ваше следующее заклинание с временем применения в течение {D} применяется на {seconds} быстрее."),
            results=CRIT, family=MAGE_DAMAGE, duration=(10000, 10000),
            aura_text=("Euer nächster Zauber mit Zauberzeit wird {seconds} schneller gewirkt.",
                       "Your next spell with a cast time is cast {seconds} faster.",
                       "Votre prochain sort avec un temps d'incantation est lancé {seconds} plus vite.",
                       "Ваше следующее заклинание с временем применения применяется на {seconds} быстрее."),
            charges=(1, 2),
            stage_3_description=(
                "Nach einem kritischen Treffer mit einem Zauber werden Eure nächsten beiden Zauber mit Zauberzeit innerhalb von {D} jeweils {seconds} schneller gewirkt.",
                "After a critical hit with a spell, your next two spells with a cast time within {D} are each cast {seconds} faster.",
                "Après un coup critique avec un sort, vos deux prochains sorts avec un temps d'incantation dans les {D} sont chacun lancés {seconds} plus vite.",
                "После критического удара заклинанием каждое из двух ваших следующих заклинаний с временем применения в течение {D} применяется на {seconds} быстрее."),
            stage_3_aura_text=(
                "Bis zu zwei Zauber mit Zauberzeit werden {seconds} schneller gewirkt.",
                "Up to two spells with a cast time are cast {seconds} faster.",
                "Jusqu'à deux sorts avec un temps d'incantation sont lancés {seconds} plus vite.",
                "До двух заклинаний с временем применения применяются на {seconds} быстрее.")),
        FORTITUDE: Bonus(
            ("Reifhülle", "Rime Shell", "Coque de givre", "Ледяная скорлупа"), "Frost_97", FROST,
            DONE_SPELL_DAMAGE, aura(DAMAGE_TAKEN), (-10, -20),
            ("Wenn „{ability 68}“ einen Feind trifft, erleidet Ihr {D} lang {s}% weniger Schaden.",
             "When {ability 68} hits an enemy, you take {s}% less damage for {D}.",
             "Quand {ability 68} touche un ennemi, vous subissez {s}% de dégâts en moins pendant {D}.",
             "Когда «{ability 68}» поражает врага, вы получаете на {s}% меньше урона в течение {D}."),
            family=FROST_NOVA, duration=(8000, 8000),
            aura_text=("Erlittener Schaden um $s0% verringert.", "Damage taken reduced by $s0%.",
                       "Dégâts subis réduits de $s0%.", "Получаемый урон уменьшен на $s0%.")),
        FERVOR: Bonus(
            ("Ätherernte", "Aether Harvest", "Moisson d'éther", "Жатва эфира"), "Arcane_29", ARCANE,
            KILL, aura(POWER_REGEN, MANA), (50, 50),
            ("Nachdem Ihr einen Feind getötet habt, ist Eure Manaregeneration {D} lang um {s}% erhöht, auch während Ihr zaubert.",
             "After you kill an enemy, your mana regeneration is increased by {s}% for {D}, even while casting.",
             "Après avoir tué un ennemi, votre régénération de mana est augmentée de {s}% pendant {D}, même en incantant.",
             "После убийства врага восстановление маны увеличивается на {s}% на {D}, даже во время применения заклинаний."),
            duration=(6000, 12000),
            aura_text=("Manaregeneration um $s0% erhöht.", "Mana regeneration increased by $s0%.",
                       "Régénération de mana augmentée de $s0%.", "Восстановление маны увеличено на $s0%.")),
        INSTINCT: Bonus(
            ("Flackerschritt", "Flicker Step", "Pas vacillant", "Мерцающий шаг"), "Arcane_76", ARCANE,
            TAKEN_SWING | TAKEN_TECHNIQUE, aura(SPEED), (20, 40),
            ("Wenn Ihr im Nahkampf getroffen werdet, bewegt Ihr Euch {D} lang {s}% schneller. Höchstens einmal alle {cooldown}.",
             "When you are hit in melee, you move {s}% faster for {D}. At most once every {cooldown}.",
             "Quand vous êtes touché en mêlée, vous vous déplacez {s}% plus vite pendant {D}. Au plus une fois toutes les {cooldown}.",
             "Получив удар в ближнем бою, вы передвигаетесь на {s}% быстрее в течение {D}. Не чаще раза в {cooldown}."),
            cooldown=15000, duration=(3000, 3000),
            aura_text=("Bewegungstempo um $s0% erhöht.", "Movement speed increased by $s0%.",
                       "Vitesse de déplacement augmentée de $s0%.", "Скорость передвижения увеличена на $s0%.")),
    },
    CLERIC: {
        MIGHT: Bonus(
            ("Rechtschaffenes Echo", "Righteous Echo", "Écho vertueux", "Праведное эхо"), "Gold_85", HOLY,
            DONE_SPELL_DAMAGE, modifier(OP_DAMAGE, CLERIC_HEALS), (10, 20),
            ("Nach „{ability 57}“ oder „{ability 58}“ ist Euer nächster Heilzauber innerhalb von {D} um {s}% stärker.",
             "After {ability 57} or {ability 58}, your next healing spell within {D} is {s}% stronger.",
             "Après {ability 57} ou {ability 58}, votre prochain sort de soins dans les {D} est {s}% plus puissant.",
             "После применения «{ability 57}» или «{ability 58}» ваше следующее исцеляющее заклинание в течение {D} на {s}% сильнее."),
            family=SMITE_HOLY_FIRE, duration=(10000, 10000),
            aura_text=("Euer nächster Heilzauber ist um $s0% stärker.", "Your next healing spell is $s0% stronger.",
                       "Votre prochain sort de soins est $s0% plus puissant.",
                       "Ваше следующее исцеляющее заклинание на $s0% сильнее."),
            charges=(1, 1)),
        FINESSE: Bonus(
            ("Strömende Gnade", "Flowing Grace", "Grâce fluide", "Струящаяся благодать"), "Gold_15", HOLY,
            DONE_SPELL_DAMAGE | DONE_HEAL, instant(ENERGIZE_PCT, MANA), (2, 4),
            ("Eure kritischen Treffer mit Zaubern und Heilungen stellen {s}% Eures maximalen Manas wieder her. Höchstens einmal alle {cooldown}.",
             "Your critical hits with spells and heals restore {s}% of your maximum mana. At most once every {cooldown}.",
             "Vos coups critiques avec des sorts et des soins vous rendent {s}% de votre maximum de mana. Au plus une fois toutes les {cooldown}.",
             "Критические удары ваших заклинаний и исцелений восстанавливают {s}% вашего максимального запаса маны. Не чаще раза в {cooldown}."),
            results=CRIT, family=HEALING_LIGHT | HYMN_OF_DAWN | SMITE_HOLY_FIRE | DAWNBREAK, cooldown=3000),
        FORTITUDE: Bonus(
            ("Sanfter Schutz", "Gentle Ward", "Protection douce", "Мягкая защита"), "Gold_08", HOLY,
            DONE_HEAL, aura(DAMAGE_TAKEN), (-3, -6),
            ("Das Ziel von „{ability 12}“ erleidet {D} lang {s}% weniger Schaden.",
             "The target of your {ability 12} takes {s}% less damage for {D}.",
             "La cible de {ability 12} subit {s}% de dégâts en moins pendant {D}.",
             "Цель заклинания «{ability 12}» получает на {s}% меньше урона в течение {D}."),
            family=HEALING_LIGHT, duration=(6000, 6000), target=TARGET_ALLY,
            aura_text=("Erlittener Schaden um $s0% verringert.", "Damage taken reduced by $s0%.",
                       "Dégâts subis réduits de $s0%.", "Получаемый урон уменьшен на $s0%.")),
        FERVOR: Bonus(
            ("Erhörtes Gebet", "Answered Prayer", "Prière exaucée", "Услышанная молитва"), "Gold_52", HOLY,
            DONE_HEAL, modifier(OP_COST, CLERIC_PAID), (-100, -100),
            ("Mit einer Chance von {chance}% bewirkt „{ability 12}“, dass Euer nächster Zauber innerhalb von {D} kein Mana kostet.",
             "{ability 12} has a {chance}% chance to make your next spell within {D} cost no mana.",
             "{ability 12} a {chance}% de chances de rendre votre prochain sort dans les {D} gratuit en mana.",
             "«{ability 12}» с вероятностью {chance}% делает ваше следующее заклинание в течение {D} бесплатным."),
            family=HEALING_LIGHT, chance=(5, 10), duration=(10000, 10000),
            aura_text=("Euer nächster Zauber kostet kein Mana.", "Your next spell costs no mana.",
                       "Votre prochain sort ne coûte pas de mana.", "Ваше следующее заклинание не расходует ману."),
            charges=(1, 1)),
        INSTINCT: Bonus(
            ("Hastiges Gebet", "Hurried Prayer", "Prière hâtive", "Торопливая молитва"), "Gold_105", HOLY,
            TAKEN_SWING | TAKEN_TECHNIQUE, modifier(OP_CAST_TIME, HEALING_LIGHT, flat=True), (-500, -1000),
            ("Wenn Ihr im Nahkampf getroffen werdet, wird „{ability 12}“ innerhalb von {D} einmal um {seconds} schneller gewirkt. Höchstens einmal alle {cooldown}.",
             "When you are hit in melee, your next {ability 12} within {D} is cast {seconds} faster. At most once every {cooldown}.",
             "Quand vous êtes touché en mêlée, le prochain sort {ability 12} dans les {D} est lancé {seconds} plus vite. Au plus une fois toutes les {cooldown}.",
             "Когда вас бьют в ближнем бою, следующее заклинание «{ability 12}» в течение {D} применяется на {seconds} быстрее. Не чаще раза в {cooldown}."),
            cooldown=10000, duration=(8000, 8000),
            aura_text=("Die nächste Anwendung von „{ability 12}“ wird {seconds} schneller gewirkt.",
                       "Your next {ability 12} is cast {seconds} faster.",
                       "Le prochain sort {ability 12} est lancé {seconds} plus vite.",
                       "Следующее заклинание «{ability 12}» применяется на {seconds} быстрее."),
            charges=(1, 1)),
    },
    ACOLYTE: {
        MIGHT: Bonus(
            ("Aufziehende Dunkelheit", "Gathering Dark", "Ténèbres croissantes", "Наползающая тьма"), "Shadow_79", SHADOW,
            DONE_TICK, modifier(OP_DAMAGE, SHADOWBOLT), (2, 4),
            ("Jedes Mal, wenn „{ability 24}“ Schaden verursacht, verursacht die nächste Anwendung von „{ability 74}“ {s}% mehr Schaden. Bis zu {stacks}-mal stapelbar. Hält {D} an.",
             "Each damage tick of {ability 24} increases the damage of your next {ability 74} by {s}%, stacking up to {stacks} times. Lasts {D}.",
             "Chaque dégât périodique de {ability 24} augmente de {s}% les dégâts du prochain {ability 74}, cumulable jusqu'à {stacks} fois. Dure {D}.",
             "Каждый периодический урон «{ability 24}» увеличивает урон следующего «{ability 74}» на {s}%, эффект складывается до {stacks} раз. Длится {D}."),
            family=CORRUPTING_TOUCH, duration=(10000, 10000), stacks=5,
            aura_text=("Die nächste Anwendung von „{ability 74}“ verursacht pro Stapel $s0% mehr Schaden.",
                       "Your next {ability 74} deals $s0% more damage per stack.",
                       "Le prochain {ability 74} inflige $s0% de dégâts supplémentaires par cumul.",
                       "Следующий «{ability 74}» наносит на $s0% больше урона за каждый заряд."),
            charges=(1, 1)),
        FINESSE: Bonus(
            ("Schwärender Schatten", "Festering Shadow", "Ombre purulente", "Гноящаяся тень"), "Shadow_21", SHADOW,
            DONE_SPELL_DAMAGE, aura(PERIODIC_DAMAGE_DONE), (5, 10),
            ("Kritische Treffer mit „{ability 74}“ erhöhen Euren regelmäßigen Schaden {D} lang um {s}%.",
             "Critical hits with {ability 74} increase your periodic damage by {s}% for {D}.",
             "Les coups critiques de {ability 74} augmentent vos dégâts périodiques de {s}% pendant {D}.",
             "Критические удары «{ability 74}» увеличивают ваш периодический урон на {s}% на {D}."),
            results=CRIT, family=SHADOWBOLT, duration=(10000, 10000),
            aura_text=("Regelmäßiger Schaden um $s0% erhöht.", "Periodic damage increased by $s0%.",
                       "Dégâts périodiques augmentés de $s0%.", "Периодический урон увеличен на $s0%.")),
        FORTITUDE: Bonus(
            ("Seelenmahl", "Feast of Souls", "Festin d'âmes", "Пир душ"), "Shadow_16", SHADOW,
            KILL, instant(HEAL_PCT), (5, 10),
            ("Wenn Ihr einen Feind tötet, werdet Ihr um {s}% Eurer maximalen Gesundheit geheilt.",
             "Killing an enemy heals you for {s}% of your maximum health.",
             "Tuer un ennemi vous rend {s}% de votre maximum de points de vie.",
             "Убийство врага восстанавливает {s}% вашего максимального запаса здоровья.")),
        FERVOR: Bonus(
            ("Essenzleiter", "Essence Conduit", "Conduit d'essence", "Проводник сущности"), "Shadow_27", SHADOW,
            DONE_SPELL_DAMAGE, instant(ENERGIZE_PCT, MANA), (1, 2),
            ("Jedes Mal, wenn „{ability 1331}“ Schaden verursacht, besteht eine Chance von {chance}%, dass Ihr {s}% Eures maximalen Manas erhaltet.",
             "Each time {ability 1331} deals damage, you have a {chance}% chance to gain {s}% of your maximum mana.",
             "Chaque fois que {ability 1331} inflige des dégâts, vous avez {chance}% de chances de récupérer {s}% de votre maximum de mana.",
             "Каждый раз, когда «{ability 1331}» наносит урон, вы с вероятностью {chance}% получаете {s}% вашего максимального запаса маны."),
            family=DRAIN_ESSENCE, chance=(45, 45)),
        INSTINCT: Bonus(
            ("Entkräftender Schleier", "Enfeebling Shroud", "Linceul affaiblissant", "Ослабляющий саван"), "Shadow_54", SHADOW,
            TAKEN_SWING | TAKEN_TECHNIQUE, aura(DAMAGE_DONE), (-5, -10),
            ("Feinde, die Euch im Nahkampf treffen, verursachen {D} lang {s}% weniger Schaden.",
             "Enemies that hit you in melee deal {s}% less damage for {D}.",
             "Les ennemis qui vous touchent en mêlée infligent {s}% de dégâts en moins pendant {D}.",
             "Враги, попавшие по вам в ближнем бою, наносят на {s}% меньше урона в течение {D}."),
            duration=(6000, 6000), target=TARGET_ENEMY,
            aura_text=("Verursachter Schaden um $s0% verringert.", "Damage dealt reduced by $s0%.",
                       "Dégâts infligés réduits de $s0%.", "Наносимый урон уменьшен на $s0%.")),
    },
    SCOUT: {
        MIGHT: Bonus(
            ("Auftaktwurf", "Opening Throw", "Lancer d'ouverture", "Первый бросок"), "Unholy_70", PHYSICAL,
            DONE_SPELL_DAMAGE, modifier(OP_DAMAGE, MELEE_TECHNIQUES), (15, 30),
            ("Nach „{ability 167}“ verursacht Eure nächste Nahkampftechnik innerhalb von {D} {s}% mehr Schaden.",
             "After {ability 167}, your next melee technique within {D} deals {s}% more damage.",
             "Après {ability 167}, votre prochaine technique de mêlée dans les {D} inflige {s}% de dégâts supplémentaires.",
             "После применения «{ability 167}» ваш следующий приём ближнего боя в течение {D} наносит на {s}% больше урона."),
            family=THROWING_KNIFE, duration=(6000, 6000),
            aura_text=("Eure nächste Nahkampftechnik verursacht $s0% mehr Schaden.",
                       "Your next melee technique deals $s0% more damage.",
                       "Votre prochaine technique de mêlée inflige $s0% de dégâts supplémentaires.",
                       "Ваш следующий приём ближнего боя наносит на $s0% больше урона."),
            charges=(1, 1)),
        FINESSE: Bonus(
            ("Beschleunigende Schnitte", "Quickening Cuts", "Entailles accélérées", "Ускоряющие порезы"), "Unholy_79", PHYSICAL,
            DONE_SWING | DONE_TECHNIQUE, aura(ATTACK_SPEED), (4, 8),
            ("Eure kritischen Nahkampftreffer erhöhen Euer Angriffstempo {D} lang um {s}%.",
             "Your critical melee hits increase your attack speed by {s}% for {D}.",
             "Vos coups critiques en mêlée augmentent votre vitesse d'attaque de {s}% pendant {D}.",
             "Ваши критические удары в ближнем бою увеличивают скорость атаки на {s}% на {D}."),
            results=CRIT, duration=(6000, 6000),
            aura_text=("Angriffstempo um $s0% erhöht.", "Attack speed increased by $s0%.",
                       "Vitesse d'attaque augmentée de $s0%.", "Скорость атаки увеличена на $s0%.")),
        FORTITUDE: Bonus(
            ("Durchatmen", "Catch Your Breath", "Reprendre son souffle", "Перевести дыхание"), "Unholy_08", PHYSICAL,
            CAST_FRIENDLY, instant(HEAL_PCT), (5, 10),
            ("„{ability 166}“ heilt Euch um {s}% Eurer maximalen Gesundheit.",
             "{ability 166} heals you for {s}% of your maximum health.",
             "{ability 166} vous rend {s}% de votre maximum de points de vie.",
             "«{ability 166}» восстанавливает {s}% вашего максимального запаса здоровья."),
            family=EVASIVE_STEP),
        FERVOR: Bonus(
            ("Fließende Bewegung", "Fluid Motion", "Mouvement fluide", "Плавное движение"), "Energy_20", PHYSICAL,
            DONE_TECHNIQUE, instant(ENERGIZE, ENERGY), (20, 20),
            ("„{ability 163}“ hat eine Chance von {chance}%, Euch {s} Energie zurückzugeben.",
             "{ability 163} has a {chance}% chance to refund {s} energy.",
             "{ability 163} a {chance}% de chances de vous rendre {s} points d'énergie.",
             "«{ability 163}» с вероятностью {chance}% возвращает вам {s} ед. энергии."),
            family=QUICK_CUT, chance=(15, 30)),
        INSTINCT: Bonus(
            ("Windschatten", "Slipstream", "Dans le sillage", "Попутный поток"), "Energy_69", PHYSICAL,
            TAKEN_SWING, aura(SPEED), (15, 30),
            ("Nachdem Ihr ausgewichen seid, bewegt Ihr Euch {D} lang {s}% schneller.",
             "After you dodge, you move {s}% faster for {D}.",
             "Après une esquive, vous vous déplacez {s}% plus vite pendant {D}.",
             "После уклонения вы передвигаетесь на {s}% быстрее в течение {D}."),
            results=DODGE, duration=(4000, 4000),
            aura_text=("Bewegungstempo um $s0% erhöht.", "Movement speed increased by $s0%.",
                       "Vitesse de déplacement augmentée de $s0%.", "Скорость передвижения увеличена на $s0%.")),
    },
}


def stage_one_id(attribute):
    return STAGE_ONE_BASE + attribute - MIGHT


def block_offset(class_id, attribute, stage):
    return class_id * 10 + (attribute - MIGHT) * 2 + stage - 2


def passive_id(class_id, attribute, stage):
    return PASSIVE_BASE + block_offset(class_id, attribute, stage)


def effect_id(class_id, attribute, stage):
    return EFFECT_BASE + block_offset(class_id, attribute, stage)


class Texts:
    """Fills the braces of the texts above."""

    def __init__(self, spells):
        self.spells = spells

    def ability(self, spell_id):
        if spell_id not in self.spells:
            raise SystemExit(f"a text names spell {spell_id}, which does not exist")
        return f"${spell_id}n"

    def fill(self, text, locale, values):
        for name, value in values.items():
            text = text.replace("{" + name + "}", value)
        while "{ability " in text:
            start = text.index("{ability ")
            end = text.index("}", start)
            text = text[:start] + self.ability(int(text[start + len("{ability "):end])) + text[end + 1:]
        if "{" in text:
            raise SystemExit(f"unknown placeholder in {text!r}")
        return text

    def localized(self, texts, values):
        return tuple(self.fill(text, locale, {name: value[locale] if isinstance(value, tuple) else value
                                              for name, value in values.items()})
                     for locale, text in enumerate(texts))


def seconds(milliseconds):
    """"0.3 seconds" as (DE, EN, FR, RU), in the words of the client's durations"""
    amount = milliseconds / 1000
    english = f"{amount:g}"
    local = english.replace(".", ",")
    return (local + (" Sekunde" if amount == 1 else " Sekunden"), english + (" second" if amount == 1 else " seconds"),
            local + (" seconde" if amount < 2 else " secondes"), local + " сек")


def set_localized(spell, name, texts):
    setattr(spell, name, texts[EN])
    for locale_id, text in zip(LOCALES.values(), texts):
        getattr(spell, name + "_loc").add(locale=locale_id, value=text)


def new_spell(table, spell_id, name, icon, school, attributes):
    spell = table.entry.add(id=spell_id, icon=f"{ICONS}{icon}.htex", spellSchool=school, attributes=attributes)
    set_localized(spell, "name", name)
    return spell


def author_universal(table, attribute, bonus):
    spell = new_spell(table, stage_one_id(attribute), bonus.name, bonus.icon, PHYSICAL, PASSIVE_ATTRS)
    set_localized(spell, "description", bonus.description)
    for index, (aura_type, misc, percent) in enumerate(bonus.effects):
        spell.effects.add(index=index, type=APPLY_AURA, aura=aura_type, miscvaluea=misc, basepoints=percent, targeta=CASTER)


def author_bonus(table, texts, class_id, attribute, stage, bonus):
    pick = stage - 2
    stage_3 = stage == 3
    triggered_id = effect_id(class_id, attribute, stage)
    value, duration = bonus.values[pick], bonus.duration[pick]
    values = {"s": f"${triggered_id}s0", "D": f"${triggered_id}D", "chance": str(bonus.chance[pick]),
              "cooldown": seconds(bonus.cooldown), "seconds": seconds(abs(value)), "stacks": str(bonus.stacks)}

    passive = new_spell(table, passive_id(class_id, attribute, stage), bonus.name, bonus.icon, bonus.school, PASSIVE_ATTRS)
    set_localized(passive, "description", texts.localized(stage_3 and bonus.stage_3_description or bonus.description, values))
    passive.procflags = bonus.events
    passive.procchance = bonus.chance[pick]
    passive.procexflags = bonus.results
    passive.procfamily = bonus.family
    passive.proccooldown = bonus.cooldown
    passive.effects.add(index=0, type=APPLY_AURA, aura=PROC_TRIGGER, triggerspell=triggered_id, targeta=CASTER,
                        targetb=CASTER if bonus.target == CASTER else INSTIGATOR)

    attributes = INSTANT_ATTRS if not duration else STACKING_ATTRS if bonus.stacks else EFFECT_ATTRS
    triggered = new_spell(table, triggered_id, bonus.name, bonus.icon, bonus.school, attributes)
    triggered.positive = 0 if bonus.target == TARGET_ENEMY else 1
    triggered.effects.add(index=0, basepoints=value, targeta=bonus.target, **bonus.effect)
    if duration:
        triggered.duration = duration
        # The same base spell without ranks: whichever stage triggers replaces what the other one left behind
        triggered.baseid = effect_id(class_id, attribute, STAGES[0])
        set_localized(triggered, "auratext", texts.localized(stage_3 and bonus.stage_3_aura_text or bonus.aura_text, values))
    if bonus.stacks:
        triggered.stackamount = bonus.stacks
        triggered.stack_reset_policy = 1
    if bonus.charges[pick]:
        triggered.proccharges = bonus.charges[pick]


def build_spells(m):
    spells = read(m["spells"], "Spells", "spells.data")
    ours = [index for index, entry in enumerate(spells.entry) if FIRST_SPELL <= entry.id <= LAST_SPELL]
    kept = [entry for entry in spells.entry if not FIRST_SPELL <= entry.id <= LAST_SPELL]
    texts = Texts({entry.id: entry for entry in kept})

    # In the order of the ids, where they stood before: spells added later stay behind them
    authored = m["spells"].Spells()
    for attribute in ATTRIBUTES:
        author_universal(authored, attribute, UNIVERSAL[attribute])
    for class_id, bonuses in BONUSES.items():
        for attribute in ATTRIBUTES:
            for stage in STAGES:
                author_bonus(authored, texts, class_id, attribute, stage, bonuses[attribute])

    result = m["spells"].Spells()
    first = ours[0] if ours else len(kept)
    result.entry.extend(kept[:first])
    result.entry.extend(sorted(authored.entry, key=lambda entry: entry.id))
    result.entry.extend(kept[first:])
    return result


def build_attributes(m):
    attributes = read(m["attributes"], "Attributes", "attributes.data")
    for entry in attributes.entry:
        entry.stageThresholds[:] = THRESHOLDS
        entry.stageSpell = stage_one_id(entry.id)
    return attributes


def build_classes(m):
    classes = read(m["classes"], "Classes", "classes.data")
    for entry in classes.entry:
        del entry.attributeStages[:]
        for attribute in ATTRIBUTES:
            for stage in STAGES:
                entry.attributeStages.add(attribute=attribute, stage=stage, spell=passive_id(entry.id, attribute, stage))
    return classes


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--apply", action="store_true", help="write the bonuses")
    args = parser.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")

    m = load_modules()
    tables = [
        ("attributes.data", read(m["attributes"], "Attributes", "attributes.data"), build_attributes(m), "attribute"),
        ("classes.data", read(m["classes"], "Classes", "classes.data"), build_classes(m), "class"),
        ("spells.data", read(m["spells"], "Spells", "spells.data"), build_spells(m), "spell"),
    ]

    log = []
    outputs = []
    for file_name, old, new, label in tables:
        data = new.SerializeToString()
        lines = entry_changes(old, new, label)
        if lines:
            log += lines
            outputs.append((EDITOR / file_name, data))
        # ClientDB receives byte copies of the shared tables, exactly like mmo_edit's ExportToClient
        client = CLIENT_DB / file_name
        if client.read_bytes() != data:
            log.append(f"{file_name}: update the client copy")
            outputs.append((client, data))

    print("\n".join(log) if log else "Nothing to change.")
    if args.apply:
        for path, data in outputs:
            path.write_bytes(data)
            print(f"wrote {path}")


if __name__ == "__main__":
    main()
