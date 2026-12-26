# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards the tutorial's lessons (GameUI/Tutorial/TutorialLessons.lua) and their texts.

* Lesson ids are unique and storable (1-1023); id 1 is the guided start as a whole.
* Every text a lesson asks for exists in all four locales. Texts about a key have exactly one %s for
  it and a variant without, for players who unbound the key; the key binding exists.
* A hint has at most two sentences, and no text uses dashes for punctuation.
* The class lessons name abilities the class really starts with.

Skips rather than fails when the data submodules are unavailable.
"""

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CLIENT = ROOT / "data/client"
LESSONS = CLIENT / "Interface/GameUI/Tutorial/TutorialLessons.lua"
LOCALES = ("enUS", "deDE", "frFR", "ruRU")
CLASS_COUNT = 5
GENERAL_KEYS = ("TUTORIAL_SKIP", "TUTORIAL_GOT_IT", "TUTORIAL_SKIPPED_MESSAGE", "TUTORIAL_STEP")


def load_locale(locale):
    text = (CLIENT / f"Locales/Locale_{locale}/Localization.txt").read_text(encoding="utf-8")
    return dict(re.findall(r'\(key = "(\w+)", string = "([^"]*)"\)', text))


def parse_lessons(source):
    """Name -> key binding (or None) of every lesson and guided step."""
    source = re.sub(r"--[^\n]*", "", source)
    found = list(re.finditer(r'\bname = "(\w+)"(?! \.\.)', source))
    lessons = {}
    for index, match in enumerate(found):
        end = found[index + 1].start() if index + 1 < len(found) else len(source)
        binding = re.search(r'\bbinding = "(\w+)"', source[match.start():end])
        lessons[match.group(1)] = binding.group(1) if binding else None
    for class_id in range(CLASS_COUNT):
        lessons[f"CLASS_{class_id}"] = None
    return lessons


class TutorialTextsTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not (CLIENT / "Interface/GameUI/GameUI.toc").exists():
            raise unittest.SkipTest("data/client is not checked out")
        cls.source = LESSONS.read_text(encoding="utf-8")
        cls.lessons = parse_lessons(cls.source)
        cls.texts = {locale: load_locale(locale) for locale in LOCALES}
        cls.bindings = set(re.findall(r'<Binding name="(\w+)"', (CLIENT / "Interface/Bindings.xml").read_text(encoding="utf-8")))

    def each_text(self):
        for locale in LOCALES:
            for name, binding in self.lessons.items():
                yield locale, name, binding, self.texts[locale]

    def test_the_lessons_are_found(self):
        self.assertIn("WALK", self.lessons)
        self.assertEqual(self.lessons["AREA"], "TOGGLEWORLDMAP")
        self.assertIsNone(self.lessons["DEATH"])

    def test_ids_are_unique_and_storable(self):
        ids = [int(i) for i in re.findall(r"\bid = (\d+)", self.source)]
        ids += [40 + class_id for class_id in range(CLASS_COUNT)] + [1]
        self.assertEqual(len(ids), len(set(ids)))
        self.assertTrue(all(1 <= i <= 1023 for i in ids))

    def test_every_text_exists_in_every_locale(self):
        for locale, name, binding, texts in self.each_text():
            keys = [f"TUTORIAL_{name}_TITLE", f"TUTORIAL_{name}_TEXT"]
            if binding:
                keys.append(f"TUTORIAL_{name}_TEXT_NOKEY")
            for key in keys:
                with self.subTest(locale=locale, key=key):
                    self.assertTrue(texts.get(key))
        for locale in LOCALES:
            for key in GENERAL_KEYS:
                with self.subTest(locale=locale, key=key):
                    self.assertTrue(self.texts[locale].get(key))

    def test_key_texts_have_one_placeholder(self):
        for locale, name, binding, texts in self.each_text():
            with self.subTest(locale=locale, lesson=name):
                text = texts.get(f"TUTORIAL_{name}_TEXT", "")
                if binding:
                    self.assertIn(binding, self.bindings)
                    self.assertEqual(text.count("%s"), 1)
                    self.assertEqual(text.count("%"), 1)
                    self.assertNotIn("%", texts.get(f"TUTORIAL_{name}_TEXT_NOKEY", ""))
                else:
                    self.assertNotIn("%", text)

    def test_hints_are_short(self):
        for locale in LOCALES:
            for key, text in self.texts[locale].items():
                if key.startswith("TUTORIAL_") and "_TEXT" in key:
                    with self.subTest(locale=locale, key=key):
                        self.assertLessEqual(len(re.findall(r"[.!?](?:\s|$)", text)), 2)
                        self.assertLessEqual(len(text), 230)

    def test_no_dashes(self):
        for locale in LOCALES:
            for key, text in self.texts[locale].items():
                if key.startswith("TUTORIAL_"):
                    with self.subTest(locale=locale, key=key):
                        self.assertNotRegex(text, "[\u2013\u2014]")

    def test_class_lessons_use_the_names_of_the_class_hints(self):
        # test_class_hints.py checks those names against the spell data.
        names = {
            "enUS": ("Frostbolt", "Strike", "Smite", "Shadowbolt", "Wounding Strike"),
            "deDE": ("Frostblitz", "Schlag", "Zerschmettern", "Schattenblitz", "Verwundender Schlag"),
            "frFR": ("Éclair de givre", "Frappe", "Châtiment", "Trait de l'Ombre", "Frappe blessante"),
            "ruRU": ("Ледяная стрела", "Удар", "Кара", "Стрела Тьмы", "Ранящий удар"),
        }
        for locale in LOCALES:
            for class_id in range(CLASS_COUNT):
                with self.subTest(locale=locale, class_id=class_id):
                    name = names[locale][class_id]
                    self.assertIn(name, self.texts[locale][f"CLASS_HINT_{class_id}"])
                    self.assertIn(name, self.texts[locale].get(f"TUTORIAL_CLASS_{class_id}_TEXT", ""))


if __name__ == "__main__":
    unittest.main()
