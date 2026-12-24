#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the level-up visual, which is data only: a player trigger on level up plays a spell visualization.

The server raises player triggers for any event the same way; the E2E scenario sitting_rest_buff plays one.

Skips rather than fails when protoc or the data submodules are unavailable.

	python tools/tests/test_level_up_visual_data.py
"""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402

ROOT = Path(__file__).resolve().parents[2]
CLIENT = ROOT / "data" / "client"

PLAYER_TRIGGER = 8
ON_PLAYER_LEVEL_UP = 25
PLAY_SPELL_VISUAL, OWNER = 37, 1
IMPACT = 4


class LevelUpVisualTest(unittest.TestCase):
	def test_every_level_up_plays_it(self):
		try:
			from worldkit.data import load_game_data
			data = load_game_data()
		except (FileNotFoundError, OSError, SystemExit) as exc:
			raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
		import importlib
		from worldkit.paths import data_dir
		visuals = importlib.import_module("spell_visualizations_pb2").SpellVisualizations()
		visuals.ParseFromString((data_dir() / "spell_visualizations.data").read_bytes())

		# No event data: the trigger is for every level, not for one.
		trigger, = [t for t in data.triggers.values() if t.flags & PLAYER_TRIGGER
			and any(e.type == ON_PLAYER_LEVEL_UP and not e.data for e in t.newevents)]
		action, = [a for a in trigger.actions if a.action == PLAY_SPELL_VISUAL]
		visual_id, event = action.data
		self.assertEqual((OWNER, IMPACT), (action.target, event), "once, on the player who levelled")
		visual = next(v for v in visuals.entry if v.id == visual_id)
		self.assertIn(event, visual.kits_by_event)
		particles = [p for kit in visual.kits_by_event[event].kits for p in kit.particles]
		self.assertTrue(particles and all((CLIENT / p).is_file() for p in particles), particles)


if __name__ == "__main__":
	unittest.main()
