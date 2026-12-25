#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""The sounds the user interface asks for exist in the sound catalog, and the catalog holds no others.

The client ignores a name without an entry, so a typo in a SoundSet or in PlayUISound would only show as silence.
See docs/ui-sounds.md.

	python tools/tests/test_ui_sounds.py
"""

import importlib
import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402

ROOT = Path(__file__).resolve().parents[2]
CLIENT = ROOT / "data" / "client"
INTERFACE = CLIENT / "Interface"

PREFIX = "UI_"
CATEGORY_INTERFACE = 3

# Asked for by C++: the default set of buttons and combo boxes, and the cursor (ClientUiRuntime::Initialize).
CODE_NAMES = {"BUTTON_HOVER", "BUTTON_HOVEREND", "BUTTON_CLICK", "ITEM_PICKUP", "ITEM_DROP", "SPELL_PICKUP", "SPELL_DROP"}


def interface_files(pattern):
	return sorted(INTERFACE.rglob(pattern))


def names_of_sets():
	"""The sounds of every SoundSet in the XML: hover and click for buttons, show and hide for windows."""
	names = {}
	for path in interface_files("*.xml"):
		text = path.read_text(encoding="utf-8")
		for match in re.finditer(r'<Property\s+name="SoundSet"\s+value="(\w+)"', text):
			sound_set = match.group(1).upper()
			if sound_set == "NONE":
				continue
			frame = text[text.rindex("<Frame", 0, match.start()):match.start()]
			events = ("HOVER", "CLICK") if re.search(r'type="(Button|ComboBox)"', frame) else ("SHOW", "HIDE")
			for event in events:
				names[f"{sound_set}_{event}"] = path.name
	return names


def names_of_scripts():
	"""Every name in a PlayUISound call."""
	names = {}
	for path in interface_files("*.lua") + interface_files("*.xml"):
		for call in re.findall(r"PlayUISound\((.*?)\);?\s*\n", path.read_text(encoding="utf-8")):
			for name in re.findall(r'"(\w+)"', call):
				names[name] = path.name
	return names


@unittest.skipUnless(INTERFACE.is_dir(), "data submodules not checked out")
class UiSoundsTest(unittest.TestCase):
	@classmethod
	def setUpClass(cls):
		try:
			from worldkit.data import load_game_data
			load_game_data()
		except (FileNotFoundError, OSError, SystemExit) as exc:
			raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
		sounds = importlib.import_module("sounds_pb2").Sounds()
		sounds.ParseFromString((CLIENT / "ClientDB" / "sounds.data").read_bytes())
		cls.entries = {e.name[len(PREFIX):]: e for e in sounds.entry if e.name.startswith(PREFIX)}

	def test_every_sound_exists_and_is_used(self):
		used = {**dict.fromkeys(CODE_NAMES, "C++"), **names_of_sets(), **names_of_scripts()}
		self.assertGreater(len(used), len(CODE_NAMES))
		self.assertEqual({}, {n: where for n, where in used.items() if n not in self.entries}, "sounds without a catalog entry")
		self.assertEqual([], sorted(set(self.entries) - set(used)), "catalog entries nothing plays")

	def test_the_volume_slider_of_the_interface_applies(self):
		for name, entry in self.entries.items():
			with self.subTest(name):
				self.assertEqual(CATEGORY_INTERFACE, entry.category)
				self.assertFalse(entry.is_3d or entry.looped)
				self.assertTrue(entry.files)
				for file in entry.files:
					self.assertTrue((CLIENT / file).is_file(), file)

	def test_scripts_play_no_file_by_its_path(self):
		# That way there is no volume, no variation, and the sound rules of the interface do not apply.
		direct = [p.name for p in interface_files("*.lua") if re.search(r"^[^-\n]*\bPlaySound\(", p.read_text(encoding="utf-8"), re.M)]
		self.assertEqual([], direct)


if __name__ == "__main__":
	unittest.main()
