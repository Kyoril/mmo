#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the spelling of the files the game data names.

Windows finds "HumanMale_01.wav" when the file is called "Humanmale_01.wav", Linux does not, so such a
name passes every check here and turns the nightly red. The names are compared with the ones git tracks,
because that is what a Linux checkout gets.

Skips rather than fails when protoc or the data submodules are unavailable.

	python -m unittest tools.tests.test_data_file_case -v
"""

import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402

CLIENT = ROOT / "data" / "client"
# Localized files are named relative to the folder of their language.
PREFIXES = ("", "Locales/Locale_enUS/", "Locales/Locale_deDE/")


def strings(message):
	"""Every string of a protobuf message, those of nested messages included."""
	for field, value in message.ListFields():
		single = isinstance(value, (str, bytes, int, float)) or hasattr(value, "ListFields")
		for item in [value] if single else value:
			if isinstance(item, str):
				yield item
			elif hasattr(item, "ListFields"):
				yield from strings(item)


def misspelled(names, tracked):
	"""(name, tracked file) for every name that matches a tracked file only when case is ignored."""
	exact = set(tracked)
	folded = {path.lower(): path for path in tracked}
	found = set()
	for name in names:
		for prefix in PREFIXES:
			path = prefix + name.replace("\\", "/")
			if path not in exact and path.lower() in folded:
				found.add((path, folded[path.lower()]))
	return sorted(found)


class MisspelledTest(unittest.TestCase):
	def test_only_a_difference_in_case_is_reported(self):
		tracked = ["Models/Tree.hmsh", "Locales/Locale_enUS/Voice/Humanmale_01.wav", "Locales/Locale_deDE/Voice/HumanMale_01.wav"]
		names = ["Models/Tree.hmsh", "Models\\Tree.hmsh", "Models/Missing.hmsh", "Voice/HumanMale_01.wav"]
		self.assertEqual(misspelled(names, tracked),
			[("Locales/Locale_enUS/Voice/HumanMale_01.wav", "Locales/Locale_enUS/Voice/Humanmale_01.wav")])


class DataFileCaseTest(unittest.TestCase):
	def test_the_game_data_spells_its_files_like_git(self):
		if not (CLIENT / "Locales").is_dir():
			self.skipTest("data submodules not checked out")
		sys.path.insert(0, str(ROOT / "tools" / "attributes"))
		try:
			import data_io
			tables = dict(data_io.read_all())
		except (ImportError, FileNotFoundError, OSError, SystemExit) as exc:
			self.skipTest(f"data or protoc unavailable: {exc}")
		finally:
			sys.path.pop(0)
		tracked = subprocess.run(["git", "-C", str(CLIENT), "ls-files", "-z"], capture_output=True, check=True).stdout.decode("utf-8").split("\0")
		names = {name for table in tables.values() for name in strings(table) if "/" in name or "\\" in name}
		self.assertGreater(len(names), 1000, "the strings of the game data were not found")
		self.assertEqual(misspelled(names, tracked), [])


if __name__ == "__main__":
	unittest.main()
