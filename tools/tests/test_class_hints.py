# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards the class hints of the character creation (CLASS_HINT_<class id>): every playable class has one
in every locale, and the abilities and costs it names are the ones the class really starts with.
Also guards the class and race names (CLASS_<NAME>, RACE_<NAME>): the client falls back to the English
name of the game data when a locale lacks the key, so a missing one shows up in no log.

Skips rather than fails when protoc or the data submodules are unavailable.
"""

import importlib
import re
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-item-designer/scripts"))

DATA = ROOT / "data/editor/data"
LOCALES = {"enUS": 0, "deDE": 1, "frFR": 3, "ruRU": 4}

# The abilities each hint names, by their base (English) name.
HINTED = {
    0: ("Frostbolt", "Frost Armor"),
    1: ("Strike", "Charge"),
    2: ("Smite", "Healing Light"),
    3: ("Shadowbolt",),
    4: ("Wounding Strike", "Ruthless Strike"),
}


def load_hints(locale):
    text = (ROOT / f"data/client/Locales/Locale_{locale}/Localization.txt").read_text(encoding="utf-8")
    return {int(i): value for i, value in re.findall(r'\(key = "CLASS_HINT_(\d+)", string = "([^"]*)"\)', text)}


def load_strings(locale):
    text = (ROOT / f"data/client/Locales/Locale_{locale}/Localization.txt").read_text(encoding="utf-8")
    return dict(re.findall(r'\(key = "([^"]+)", string = "([^"]*)"\)', text))


def name_key(prefix, name):
    """The key the client builds, see src/shared/game_client/class_name_localizer.cpp."""
    return prefix + re.sub("[ -]", "_", name).upper()


def localized_name(spell, locale):
    for entry in spell.name_loc:
        if entry.locale == LOCALES[locale] and entry.value:
            return entry.value
    return spell.name


class ClassHintsTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            from proto_runtime import load_modules
            load_modules(ROOT)
            cls.classes = importlib.import_module("classes_pb2").Classes()
            cls.classes.ParseFromString((DATA / "classes.data").read_bytes())
            cls.races = importlib.import_module("races_pb2").Races()
            cls.races.ParseFromString((DATA / "races.data").read_bytes())
            spells = importlib.import_module("spells_pb2").Spells()
            spells.ParseFromString((DATA / "spells.data").read_bytes())
            cls.spells = {spell.id: spell for spell in spells.entry}
            cls.hints = {locale: load_hints(locale) for locale in LOCALES}
        except (FileNotFoundError, OSError, SystemExit, ImportError, subprocess.CalledProcessError) as exc:
            raise unittest.SkipTest(f"data or protoc unavailable: {exc}")

    def starting_spell(self, entry, name):
        for learned in entry.spells:
            spell = self.spells.get(learned.spell)
            if learned.level <= 1 and spell is not None and spell.name == name:
                return spell
        self.fail(f"{entry.name} does not start with {name}")

    def test_every_class_has_a_hint_in_every_locale(self):
        for entry in self.classes.entry:
            for locale in LOCALES:
                with self.subTest(character_class=entry.name, locale=locale):
                    self.assertTrue(self.hints[locale].get(entry.id))

    def test_every_class_and_race_name_is_in_every_locale(self):
        keys = [name_key("CLASS_", entry.name) for entry in self.classes.entry]
        keys += [name_key("RACE_", entry.name) for entry in self.races.entry]
        self.assertTrue(keys)
        for locale in LOCALES:
            strings = load_strings(locale)
            for key in keys:
                with self.subTest(key=key, locale=locale):
                    self.assertTrue(strings.get(key))

    def test_named_abilities_and_costs_match_the_data(self):
        for entry in self.classes.entry:
            for name in HINTED.get(entry.id, ()):
                spell = self.starting_spell(entry, name)
                for locale in LOCALES:
                    with self.subTest(ability=name, locale=locale):
                        hint = self.hints[locale][entry.id]
                        self.assertIn(localized_name(spell, locale), hint)
                        if spell.cost > 0:
                            self.assertRegex(hint, rf"(?<!\d){spell.cost}(?!\d)")


if __name__ == "__main__":
    unittest.main()
