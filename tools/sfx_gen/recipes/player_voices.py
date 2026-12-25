# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Player character voices added on 2026-12-25: elves in English and German, humans in German.

The English human lines are older and live in :mod:`voice_lines` and :mod:`combat_voice`.

A German file has the same locale relative path as its English twin, below ``Locale_deDE``, so the
game data names every line once and the client picks the language by the locale folder it mounts.
That includes the three human female lines that are still mp3 files in English.

Notes on the recording:

* The user cast every voice by ear. The first round was rejected as too high: the direction
  "[urgent, in combat]" raises any voice of ``eleven_v4`` by about 50 Hz. The German lines are
  therefore directed low and firm; the two English elves were approved with the urgent direction.
* All lines of a voice are read in a few takes with pauses and cut apart at the word times
  (``tools/sfx_gen/cut_takes.py``), so that a bank does not change its timbre between two lines.
* The elves have the same speaker in both languages. Their wordless combat sounds are one recording
  that both locales carry.
"""

from collections import namedtuple

TARGET_DBFS = -4.0
MODEL_ID = "eleven_v4"

Voice = namedtuple("Voice", "voice_id race gender locale lead")

VOICES = {
    # "Elariel X - Epic Queen Ethereal"
    "elf_female_en": Voice("ksryVoNAGZT8GxWCTiVm", "Elf", "Female", "enUS", ""),
    # "Henry - Expressive & Captivating"
    "elf_male_en": Voice("KP6QbSvtyKSTfuh4UzcQ", "Elf", "Male", "enUS", ""),
    "elf_female_de": Voice("ksryVoNAGZT8GxWCTiVm", "Elf", "Female", "deDE", "[low, composed voice] "),
    "elf_male_de": Voice("KP6QbSvtyKSTfuh4UzcQ", "Elf", "Male", "deDE", "[deep voice] "),
    # "Raya - Loud and Reassuring"
    "human_female_de": Voice("3t6439mGAsHvQFPpoPdf", "Human", "Female", "deDE", "[mature, low voice] "),
    # "Wayne Steele", also listed as "Helmut - Distinctive and Authentic"
    "human_male_de": Voice("5KvpaGteYkNayiswuX2h", "Human", "Male", "deDE", "[deep voice] "),
}

# bank -> (direction, lines)
ELF_EN = {
    "OutOfMana": ("urgent, in combat", ["My mana is spent!", "The well within me is dry.", "I have no mana left."]),
    "OutOfRage": ("frustrated, in combat", ["Not enough rage!", "I need more rage!", "My fury sleeps."]),
    "OutOfEnergy": ("weary, in combat", ["Not enough energy!", "I must catch my breath.", "I am weary."]),
    "Cooldown": ("impatient", ["Patience. Not yet.", "It is not ready.", "A moment more."]),
    "OutOfRange": ("calling out, tense", ["Too far! I must draw closer.", "That is beyond my reach.", "The distance is too great."]),
    "CantAttack": ("proud, dismissive", ["I will not raise my hand against that.", "That is no foe of mine.", "I cannot attack that."]),
    "TargetDead": ("cool, matter-of-fact", ["It is already dead.", "Its life has ended.", "Leave the dead in peace."]),
    "WrongFacing": ("urgent, in combat", ["I must face my foe!", "It is behind me!", "I cannot see it!"]),
    "BadTarget": ("cool, dismissive", ["Not upon that.", "That is the wrong target.", "That will not work here."]),
    "CasterDead": ("faint, sorrowful", ["Death holds me still.", "I can do nothing... like this."]),
}

ELF_DE = {
    "OutOfMana": ("firm, displeased", ["Mein Mana ist versiegt.", "Die Quelle in mir ist leer.", "Mir bleibt kein Mana mehr."]),
    "OutOfRage": ("firm, frustrated", ["Nicht genug Wut.", "Ich brauche mehr Wut.", "Mein Zorn schläft noch."]),
    "OutOfEnergy": ("weary, low", ["Nicht genug Energie.", "Ich muss zu Atem kommen.", "Ich bin erschöpft."]),
    "Cooldown": ("cool, impatient", ["Geduld. Noch nicht.", "Es ist noch nicht bereit.", "Einen Augenblick noch."]),
    "OutOfRange": ("tense, low", ["Zu fern. Ich muss näher heran.", "Das liegt außer Reichweite.", "Die Entfernung ist zu groß."]),
    "CantAttack": ("proud, dismissive", ["Dagegen erhebe ich nicht die Hand.", "Das ist nicht mein Feind.", "Das kann ich nicht angreifen."]),
    "TargetDead": ("cool, matter-of-fact", ["Es ist bereits tot.", "Sein Leben ist erloschen.", "Lasst die Toten ruhen."]),
    "WrongFacing": ("tense, low", ["Ich muss mich dem Feind zuwenden.", "Es ist hinter mir.", "Ich kann es nicht sehen."]),
    "BadTarget": ("cool, dismissive", ["Nicht darauf.", "Das ist das falsche Ziel.", "Das wirkt hier nicht."]),
    "CasterDead": ("faint, sorrowful", ["Der Tod hält mich fest.", "So vermag ich nichts."]),
}

HUMAN_DE = {
    "OutOfMana": ("firm, annoyed", ["Nicht genug Mana.", "Ich habe kein Mana mehr.", "Mein Mana ist leer."]),
    "OutOfRage": ("firm, frustrated", ["Nicht genug Wut.", "Meine Wut ist verraucht.", "Ich brauche mehr Wut."]),
    "OutOfEnergy": ("exhausted, low", ["Nicht genug Energie.", "Ich muss kurz durchatmen.", "Ich bin am Ende."]),
    "Cooldown": ("impatient, low", ["Das dauert noch.", "Noch nicht.", "Einen Moment noch."]),
    "OutOfRange": ("frustrated, through gritted teeth", ["Das ist zu weit weg.", "Da komme ich nicht ran.", "Ich muss näher ran."]),
    "CantAttack": ("firm, dismissive", ["Das greife ich nicht an.", "Dagegen kämpfe ich nicht.", "Das ist nicht mein Feind."]),
    "TargetDead": ("dry, matter-of-fact", ["Das ist schon tot.", "Das hat sich erledigt.", "Schon tot."]),
    "WrongFacing": ("tense, low", ["Ich muss mich umdrehen.", "Es ist hinter mir.", "Ich sehe es nicht."]),
    "BadTarget": ("firm, dismissive", ["Nicht darauf.", "Falsches Ziel.", "Das geht hier nicht."]),
    "CasterDead": ("faint, bitter", ["Nicht, solange ich tot bin.", "So kann ich nichts tun."]),
}

LINES = {
    "elf_female_en": ELF_EN, "elf_male_en": ELF_EN,
    "elf_female_de": ELF_DE, "elf_male_de": ELF_DE,
    "human_female_de": HUMAN_DE, "human_male_de": HUMAN_DE,
}

# A wordless sound is asked for as a described vocalisation plus a plain interjection; a phonetic
# spelling alone is read out as a word.
EFFORT = [
    ("Effort_01", "short sharp battle grunt, swinging a sword", "Hah!"),
    ("Effort_02", "strained effort, striking hard", "Hyah!"),
    ("Effort_03", "quick exhale of exertion, fast strike", "Hup!"),
    ("Effort_04", "fierce grunt through clenched teeth", "Hrah!"),
    ("EffortCrit_01", "powerful battle cry, all strength in one blow", "Haaah!"),
    ("EffortCrit_02", "furious roar, mighty strike", "Raaah!"),
]
PAIN = [
    ("Pain_01", "short grunt of pain, hit by a blow", "Ugh!"),
    ("Pain_02", "sharp cry of pain, struck by a blade", "Agh!"),
    ("Pain_03", "winded, knocked back by a heavy blow", "Oof!"),
    ("Pain_04", "hurt, sucking in air through clenched teeth", "Ah!"),
    ("PainCrit_01", "loud scream of pain, badly wounded", "Aaah!"),
    ("PainCrit_02", "agonized cry, deep wound", "Aaargh!"),
    ("PainCrit_03", "choked groan of agony, staggering", "Uuugh!"),
]
WORDED_CRIT = {"elf_female_en": "Fall before me!", "elf_male_en": "Fall before me!",
    "elf_female_de": "Fallt vor mir!", "elf_male_de": "Fallt vor mir!",
    "human_female_de": "Nimm das!", "human_male_de": "Nimm das!"}

# the wordless sounds of a voice are taken from another locale's recording of the same speaker
SHARED_COMBAT = {"elf_female_de": "elf_female_en", "elf_male_de": "elf_male_en"}

# the English files of these human female lines are mp3, and a German file needs the same name
LEGACY_NAMES = {f"HumanFemale_{bank}_01.wav": f"HumanFemale_{bank}.mp3" for bank in ("OutOfMana", "OutOfRange", "Cooldown")}


def path(voice, name):
    """The locale relative path of a clip, as a SoundEntry names it."""
    file_name = f"{voice.race}{voice.gender}_{name}.wav"
    if name.startswith(("Effort", "Pain")):
        file_name = "Combat/" + file_name
    return f"Voice/Player/{voice.race}/{voice.gender}/{LEGACY_NAMES.get(file_name, file_name)}"


def _spoken(key):
    for bank, (direction, lines) in LINES[key].items():
        for number, text in enumerate(lines, 1):
            yield f"{bank}_{number:02}", direction, text


def takes(key):
    """The recordings of a voice: lists of (clip name, direction, text)."""
    lines = list(_spoken(key))
    crit = ("EffortCrit_03", "fierce, striking hard", WORDED_CRIT[key])
    result = [lines[:15], lines[15:] + [crit]]
    if key not in SHARED_COMBAT:
        result += [EFFORT, PAIN]
    return result


def prompt(key, take):
    """The text to generate for one take; a direction is given once and holds until the next one."""
    parts, last = [], None
    for _, direction, text in take:
        parts.append(text if direction == last else f"[{direction}] {text}")
        last = direction
    return VOICES[key].lead + " [pause] ".join(parts)


def files():
    """(locale, locale relative path) of every clip."""
    for key, voice in VOICES.items():
        for name, _, _ in _spoken(key):
            yield voice.locale, path(voice, name)
        for name, _, _ in EFFORT + PAIN + [("EffortCrit_03", "", "")]:
            yield voice.locale, path(voice, name)


if __name__ == "__main__":
    for voice_key in VOICES:
        for index, one_take in enumerate(takes(voice_key), 1):
            print(f"{voice_key} take {index} ({VOICES[voice_key].voice_id})\n{prompt(voice_key, one_take)}\n")
