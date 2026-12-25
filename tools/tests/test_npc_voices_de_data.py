#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the German voices of the NPCs.

* every voice an NPC, a pet or a boss has in English exists in German, so nobody falls silent there;
* a line that is also shown in the chat has the same German text as the voice;
* the recorded files have the format and the level of the rest of the game.

Skips rather than fails when protoc or the data submodules are unavailable.

	python -m unittest tools.tests.test_npc_voices_de_data -v
"""

import array
import re
import sys
import unittest
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(ROOT / "tools" / "sfx_gen" / "recipes"))
import npc_voices_de as recipe  # noqa: E402
import world_fixtures  # noqa: F401,E402

LOCALES = ROOT / "data/client/Locales"
DEDE = 1
SAY, YELL = 1, 2


class NpcVoicesDeDataTest(unittest.TestCase):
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
		cls.sounds = {entry.id: list(entry.files) for entry in tables["sounds"].entry}
		cls.triggers = tables["triggers"].entry

	def test_every_voice_exists_in_german(self):
		voices = [name for files in self.sounds.values() for name in files if name.startswith("Voice/")]
		self.assertGreater(len(voices), 100)
		missing = [name for name in voices if not (LOCALES / "Locale_deDE" / name).is_file()]
		self.assertEqual(missing, [])

	def test_chat_text_is_what_the_voice_says(self):
		spoken = {recipe.path(voice, name): text for key, voice in recipe.VOICES.items() if voice.locale == "deDE" for name, _, text in recipe.LINES[key]}
		checked = set()
		for trigger in self.triggers:
			for action in trigger.actions:
				if action.action not in (SAY, YELL) or not action.data:
					continue
				for name in self.sounds.get(action.data[0], []):
					if name not in spoken:
						continue
					german = next((text.value for text in action.texts_loc if text.locale == DEDE), "")
					# A noise such as *hicks* is written in the chat but acted by the voice.
					self.assertEqual(re.sub(r"\s*\*\w+\*", "", german), spoken[name], trigger.name)
					checked.add(name)
		without_chat = ("HumanMale01", "HumanFemale01", "ClarissaWhiteshield", "EliraHawke")
		self.assertEqual({name for name in spoken if not any(folder in name for folder in without_chat)}, checked)

	def test_recorded_files_have_the_format_of_the_game(self):
		for locale, name in recipe.files():
			path = LOCALES / f"Locale_{locale}" / name
			if path.suffix != ".wav":
				continue
			with self.subTest(file=name), wave.open(str(path)) as clip:
				self.assertEqual((clip.getnchannels(), clip.getsampwidth(), clip.getframerate()), (1, 2, 44100))
				self.assertTrue(0.3 < clip.getnframes() / 44100 < 12.0)
				peak = max(abs(value) for value in array.array("h", clip.readframes(clip.getnframes())))
				self.assertAlmostEqual(peak / 32767, 10 ** (recipe.TARGET_DBFS / 20), delta=0.02)


if __name__ == "__main__":
	unittest.main()
