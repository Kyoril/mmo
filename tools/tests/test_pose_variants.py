#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards "Change Pose": everybody has other poses to choose from while standing, sitting and lying, and every one
of them has its clips on both human rigs. Without a clip the emote does nothing, and nobody is told why.

Skips rather than fails when protoc or the data submodules are unavailable.

	python tools/tests/test_pose_variants.py
"""

import importlib
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402
from test_walk_clips import RIGS, clip_durations  # noqa: E402

CLIENT_ROOT = Path(__file__).resolve().parents[2] / "data/client"
DEFAULT_KNOWN = 1
POSE_VARIANT = 3
STAND_STATES = {0: "standing", 1: "sitting", 2: "lying"}


def setUpModule():
	global EDITOR_BYTES, VARIANTS
	try:
		from worldkit.data import load_game_data
		load_game_data()  # generates the protobuf modules
		from worldkit.paths import data_dir
		EDITOR_BYTES = (data_dir() / "emotes.data").read_bytes()
	except (FileNotFoundError, OSError, SystemExit) as exc:
		raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
	emotes = importlib.import_module("emotes_pb2").Emotes.FromString(EDITOR_BYTES).entry
	VARIANTS = [e for e in emotes if e.emotetype == POSE_VARIANT]


class PoseVariantsTest(unittest.TestCase):
	def test_everybody_can_choose_in_every_stand_state(self):
		for state, name in STAND_STATES.items():
			with self.subTest(state=name):
				known = [e for e in VARIANTS if e.standstate == state and e.flags & DEFAULT_KNOWN]
				self.assertGreaterEqual(len(known), 3)
				orders = [e.variantorder for e in known]
				self.assertEqual(len(orders), len(set(orders)), "two poses share a place in the order")

	def test_both_human_rigs_have_the_clips(self):
		for rig in RIGS:
			clips = clip_durations(CLIENT_ROOT / rig)
			for emote in VARIANTS:
				for clip in (emote.animation, emote.animationstart, emote.animationend):
					with self.subTest(rig=rig, emote=emote.name, clip=clip):
						self.assertTrue(not clip or clip in clips)

	def test_no_pose_is_without_a_clip(self):
		self.assertEqual([], [e.name for e in VARIANTS if not e.animation])

	def test_the_client_has_the_same_emotes(self):
		self.assertEqual(EDITOR_BYTES, (CLIENT_ROOT / "ClientDB/emotes.data").read_bytes())


if __name__ == "__main__":
	unittest.main()
