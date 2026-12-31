#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the icons of the emotes: every emote a player can use has a picture of its own.

An emote without an icon silently shows the speech bubble, and a wrong path shows nothing at all, so
neither is noticed until a player looks for an emote in the list.

Skips rather than fails when protoc or the data submodules are unavailable.

	python tools/tests/test_emote_icons.py
"""

import importlib
import sys
import unittest
from collections import defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402

ROOT = Path(__file__).resolve().parents[2]
CLIENT_ROOT = ROOT / "data/client"
DEFAULT_KNOWN = 1
# Not known from the start, but meant to be unlocked by players.
DANCE = 3


def setUpModule():
	global EDITOR, CLIENT, USABLE
	try:
		from worldkit.data import load_game_data
		load_game_data()  # generates the protobuf modules
		from worldkit.paths import data_dir
		editor_bytes = (data_dir() / "emotes.data").read_bytes()
		client_bytes = (CLIENT_ROOT / "ClientDB/emotes.data").read_bytes()
	except (FileNotFoundError, OSError, SystemExit) as exc:
		raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
	emotes = importlib.import_module("emotes_pb2").Emotes
	EDITOR = {entry.id: entry for entry in emotes.FromString(editor_bytes).entry}
	CLIENT = {entry.id: entry for entry in emotes.FromString(client_bytes).entry}
	USABLE = [entry for entry in EDITOR.values() if entry.flags & DEFAULT_KNOWN or entry.id == DANCE]


class EmoteIconsTest(unittest.TestCase):
	def test_every_usable_emote_has_an_icon(self):
		self.assertTrue(USABLE)
		self.assertEqual([], [f"{e.id} {e.name}" for e in USABLE if not e.icon])

	def test_icon_files_exist(self):
		self.assertEqual([], [f"{e.id} {e.name}: {e.icon}" for e in EDITOR.values()
			if e.icon and not (CLIENT_ROOT / e.icon).is_file()])

	def test_no_two_emotes_share_an_icon(self):
		users = defaultdict(list)
		for entry in EDITOR.values():
			if entry.icon:
				users[entry.icon.replace("\\", "/").lower()].append(entry.name)
		self.assertEqual({}, {icon: names for icon, names in users.items() if len(names) > 1})

	def test_the_client_shows_the_same_icons(self):
		self.assertEqual({i: e.icon for i, e in EDITOR.items()}, {i: e.icon for i, e in CLIENT.items()})


if __name__ == "__main__":
	unittest.main()
