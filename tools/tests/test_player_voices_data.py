#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the voices of the player characters: humans and elves, both genders, English and German.

* every line of a playable race exists as a file in both languages, so nobody is silent after an error;
* an elf never speaks with a human voice, neither in the error lines nor in combat;
* the new files have the format and the level of the rest of the game.

Skips rather than fails when protoc or the data submodules are unavailable.

	python -m unittest tools.tests.test_player_voices_data -v
"""

import array
import sys
import unittest
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(ROOT / "tools" / "sfx_gen" / "recipes"))
import player_voices as recipe  # noqa: E402
import world_fixtures  # noqa: F401,E402

HUMAN, ELF = 0, 3
# race -> gender -> model
MODELS = {HUMAN: {"female": 7, "male": 8}, ELF: {"female": 101, "male": 102}}
FOLDER = {HUMAN: "Human", ELF: "Elf"}
COMBAT_FIELDS = ("attack_voice_sound", "attack_crit_voice_sound", "hit_voice_sound", "crit_hit_voice_sound")
LOCALES = ROOT / "data/client/Locales"


class PlayerVoicesDataTest(unittest.TestCase):
	@classmethod
	def setUpClass(cls):
		sys.path.insert(0, str(ROOT / "tools" / "attributes"))
		try:
			import data_io
			tables = dict(data_io.read_all())
		except (ImportError, FileNotFoundError, OSError, SystemExit) as exc:
			raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
		finally:
			sys.path.pop(0)
		if not tables.get("sounds"):
			raise unittest.SkipTest("data submodules not checked out")
		for name in ("sounds", "races", "model_data"):
			setattr(cls, name, {entry.id: entry for entry in tables[name].entry})

	def voice_files(self, race, gender):
		"""Every file the character can say, by the error or the combat event that asks for it."""
		voice = getattr(self.races[race], gender + "_voice")
		combat = self.model_data[MODELS[race][gender]].combat_sounds
		wanted = {("cast", key): value for key, value in voice.cast_error_sounds.items()}
		wanted.update({("power", key): value for key, value in voice.no_power_sounds.items()})
		wanted.update({("swing", key): value for key, value in voice.attack_error_sounds.items()})
		wanted.update({field: getattr(combat, field) for field in COMBAT_FIELDS})
		return {event: list(self.sounds[sound].files) for event, sound in wanted.items()}

	def test_every_line_exists_in_both_languages(self):
		for race, genders in MODELS.items():
			for gender in genders:
				for event, files in self.voice_files(race, gender).items():
					self.assertTrue(files, (race, gender, event))
					for locale in ("enUS", "deDE"):
						for name in files:
							self.assertTrue((LOCALES / f"Locale_{locale}" / name).is_file(), f"{locale}: {name}")

	def test_everybody_speaks_with_the_own_voice(self):
		for race, genders in MODELS.items():
			for gender in genders:
				files = self.voice_files(race, gender)
				self.assertEqual(files.keys(), self.voice_files(HUMAN, "male").keys())
				for name in sum(files.values(), []):
					self.assertTrue(name.startswith(f"Voice/Player/{FOLDER[race]}/{gender.capitalize()}/"), name)

	def test_new_files_have_the_format_of_the_game(self):
		for locale, name in recipe.files():
			path = LOCALES / f"Locale_{locale}" / name
			if path.suffix != ".wav":
				continue
			with self.subTest(file=f"{locale}/{name}"), wave.open(str(path)) as clip:
				self.assertEqual((clip.getnchannels(), clip.getsampwidth(), clip.getframerate()), (1, 2, 44100))
				self.assertTrue(0.1 < clip.getnframes() / 44100 < 4.0)
				peak = max(abs(value) for value in array.array("h", clip.readframes(clip.getnframes())))
				self.assertAlmostEqual(peak / 32767, 10 ** (recipe.TARGET_DBFS / 20), delta=0.02)


if __name__ == "__main__":
	unittest.main()
