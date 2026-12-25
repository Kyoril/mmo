# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Give the elves their own voice in the game data (sounds, races and model_data).

The German lines need no data: a German file has the path of its English twin, see player_voices.

    python tools/sfx_gen/recipes/author_player_voices.py            # says what would change
    python tools/sfx_gen/recipes/author_player_voices.py --apply    # writes editor data and ClientDB

Running it again changes nothing.
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT / "tools/attributes"), str(Path(__file__).resolve().parent)]
import data_io  # noqa: E402
import player_voices as recipe  # noqa: E402

ELF_RACE = 3
# gender -> (first sound id, model, recipe voice)
GENDERS = {"Female": (653, 101, "elf_female_en"), "Male": (667, 102, "elf_male_en")}
ERROR_BANKS = list(recipe.ELF_EN)
# bank -> field of ModelDataEntry.combat_sounds
COMBAT_BANKS = {"Effort": "attack_voice_sound", "EffortCrit": "attack_crit_voice_sound",
    "Pain": "hit_voice_sound", "PainCrit": "crit_hit_voice_sound"}
COMBAT_NAMES = [name for name, _, _ in recipe.EFFORT + recipe.PAIN] + ["EffortCrit_03"]

# error -> bank; the numbers are spell_cast_result, power_type and attack_swing_event
CAST_ERRORS = {3: "BadTarget", 4: "CasterDead", 10: "Cooldown", 11: "OutOfMana", 14: "OutOfRange", 19: "WrongFacing"}
NO_POWER = {0: "OutOfMana", 1: "OutOfRage", 2: "OutOfEnergy"}
SWING_ERRORS = {1: "OutOfRange", 2: "CantAttack", 3: "WrongFacing", 4: "TargetDead"}


def sound_id(gender, bank):
    return GENDERS[gender][0] + (ERROR_BANKS + list(COMBAT_BANKS)).index(bank)


def bank_files(gender, bank):
    voice = recipe.VOICES[GENDERS[gender][2]]
    if bank in COMBAT_BANKS:
        names = sorted(name for name in COMBAT_NAMES if name.rsplit("_", 1)[0] == bank)
    else:
        names = [f"{bank}_{number:02}" for number in range(1, len(recipe.ELF_EN[bank][1]) + 1)]
    return [recipe.path(voice, name) for name in names]


def author(sounds, races, models):
    by_id = {entry.id: entry for entry in sounds.entry}
    # A copy of the human bank keeps volume and hearing distance the same.
    template = {False: by_id[8], True: by_id[74]}
    race = next(entry for entry in races.entry if entry.id == ELF_RACE)
    for gender, (_, model_id, _) in GENDERS.items():
        for bank in ERROR_BANKS + list(COMBAT_BANKS):
            name = f"Elf {gender} - {'Combat' if bank in COMBAT_BANKS else 'Voice'} - {bank}"
            number = sound_id(gender, bank)
            entry = by_id.get(number)
            if entry is None:
                entry = sounds.entry.add()
            elif entry.name != name:
                raise SystemExit(f"sound {number} is already '{entry.name}'")
            entry.CopyFrom(template[bank in COMBAT_BANKS])
            entry.id, entry.name = number, name
            entry.files[:] = bank_files(gender, bank)
        voice = getattr(race, gender.lower() + "_voice")
        for field, errors in (("cast_error_sounds", CAST_ERRORS), ("no_power_sounds", NO_POWER), ("attack_error_sounds", SWING_ERRORS)):
            for error, bank in errors.items():
                getattr(voice, field)[error] = sound_id(gender, bank)
        model = next(entry for entry in models.entry if entry.id == model_id)
        for bank, field in COMBAT_BANKS.items():
            setattr(model.combat_sounds, field, sound_id(gender, bank))


def main():
    names = ("sounds", "races", "model_data")
    tables = {name: table for name, table in data_io.read_all() if name in names}
    before = {name: tables[name].SerializeToString(deterministic=True) for name in names}
    author(*(tables[name] for name in names))
    for name in names:
        data = tables[name].SerializeToString(deterministic=True)
        print(f"{name}: {'nothing to change' if data == before[name] else 'changed'}")
        if data != before[name] and "--apply" in sys.argv:
            (data_io.EDITOR / f"{name}.data").write_bytes(data)
            (data_io.CLIENT_DB / f"{name}.data").write_bytes(data)


if __name__ == "__main__":
    main()
