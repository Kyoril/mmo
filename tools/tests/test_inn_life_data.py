#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the guests of the three inns: who sits, sits on the chair and not on the ground, conversations have a
partner who can answer, and every step of a dialogue leads somewhere.

A pose without its clip, a renamed spawn and a menu option that points nowhere all stay silent in the game.

Skips rather than fails when protoc or the data submodules are unavailable.

	python tools/tests/test_inn_life_data.py
"""

import importlib
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402
from test_walk_clips import RIGS, clip_durations  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
INNS = ("Oakenshire Inn - ", "Crossroads Inn - ", "Haven Inn - ")
SIT, POSE_VARIANT = 1, 3
SAY, RANDOM_TRIGGER, NAMED_CREATURE = 1, 39, 5
OPEN_MENU = 3
# Harbin, Rosalind Tull, Marta Coldwell: the hosts have their part in the story
HOSTS = (27, 103, 126)


def load(module, cls, name):
	from worldkit.paths import data_dir
	message = getattr(importlib.import_module(module + "_pb2"), cls)()
	message.ParseFromString((data_dir() / (name + ".data")).read_bytes())
	return {entry.id: entry for entry in message.entry}


def setUpModule():
	global DATA, EMOTES, MENUS, SPAWNS, GUESTS
	try:
		from worldkit.data import load_game_data
		DATA = load_game_data()
		EMOTES = load("emotes", "Emotes", "emotes")
		MENUS = load("gossip_menus", "GossipMenus", "gossip_menus")
	except (FileNotFoundError, OSError, SystemExit) as exc:
		raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
	SPAWNS = {s.name for s in DATA.maps[0].unitspawns}
	GUESTS = [s for s in DATA.maps[0].unitspawns if s.name.startswith(INNS)]


class InnLifeTest(unittest.TestCase):
	def test_every_inn_has_guests(self):
		for inn in INNS:
			self.assertGreaterEqual(sum(s.name.startswith(inn) for s in GUESTS), 3, inn)

	def test_who_sits_uses_a_chair(self):
		seated = [s for s in GUESTS if s.standstate == SIT or any(w.standstate == SIT for w in s.waypoints)]
		self.assertTrue(seated)
		clips = [clip_durations(ROOT / "data/client" / rig) for rig in RIGS]
		for spawn in seated:
			with self.subTest(spawn=spawn.name):
				pose = EMOTES[spawn.defaultemote]
				self.assertEqual((POSE_VARIANT, SIT), (pose.emotetype, pose.standstate))
				for clip in clips:
					self.assertIn(pose.animation, clip)
				# Without a facing the guest would sit down beside the chair, looking where it came from.
				self.assertTrue(all(w.HasField("rotation") and w.waittime for w in spawn.waypoints if w.standstate == SIT))

	def test_conversations_have_a_partner(self):
		lines = [DATA.triggers[i] for s in GUESTS for t in DATA.units[s.unitentry].triggers
			for a in DATA.triggers[t].actions if a.action == RANDOM_TRIGGER for i in a.data]
		self.assertTrue(lines)
		for line in lines:
			for action in line.actions:
				if action.action == SAY and action.target == NAMED_CREATURE:
					self.assertIn(action.targetname, SPAWNS, line.name)

	def test_every_dialogue_step_leads_somewhere(self):
		todo = [m for u in {s.unitentry for s in GUESTS} | set(HOSTS) for m in DATA.units[u].gossip_menus]
		seen = set()
		while todo:
			menu = todo.pop()
			if menu in seen:
				continue
			seen.add(menu)
			self.assertIn(menu, MENUS)
			self.assertLessEqual({1, 2}, {t.locale for t in MENUS[menu].text_loc}, MENUS[menu].name)
			todo += [o.action_param for o in MENUS[menu].options if o.action_type == OPEN_MENU]
		self.assertGreater(len(seen), len(HOSTS))


if __name__ == "__main__":
	unittest.main()
