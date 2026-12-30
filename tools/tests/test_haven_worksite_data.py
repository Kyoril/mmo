#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the building site at Haven's north wall and the settlement before the south gate: the people are there in
their working hours only, and the motions they work with exist on both human rigs and leave the wrists whole.

A builder whose clip is missing just stands there, and a renamed spawn stays on the scaffold all night; the
game reports neither.

Skips rather than fails when protoc or the data submodules are unavailable.

	python tools/tests/test_haven_worksite_data.py
"""

import importlib
import math
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402
from test_haven_day_night_data import SET_SPAWN_STATE, TRIGGER, holds  # noqa: E402
from test_walk_clips import RIGS, clip_durations  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
# prefix of the spawns, first and last working hour, who stays all night
PLACES = (("Haven Worksite - ", 7, 19, set()), ("Haven South Gate - ", 7, 20, {"Haven South Gate - Hesper Dunn"}))
PLAY_SPELL_VISUAL = 37
# Degrees a hand may turn about its forearm. Other clips of the rigs stay below 85, the broken wrists had 115 and more.
MAX_WRIST_TWIST = 95


def setUpModule():
	global DATA, VISUALS
	try:
		from worldkit.data import load_game_data
		from worldkit.paths import data_dir
		DATA = load_game_data()
	except (FileNotFoundError, OSError, SystemExit) as exc:
		raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
	message = importlib.import_module("spell_visualizations_pb2").SpellVisualizations()
	message.ParseFromString((data_dir() / "spell_visualizations.data").read_bytes())
	VISUALS = {entry.id: entry for entry in message.entry}


def people(prefix):
	return [s for s in DATA.maps[0].unitspawns if s.name.startswith(prefix)]


def quat_mul(a, b):
	w, x, y, z = a
	return (w * b[0] - x * b[1] - y * b[2] - z * b[3], w * b[1] + x * b[0] + y * b[3] - z * b[2],
		w * b[2] - x * b[3] + y * b[0] + z * b[1], w * b[3] + x * b[2] - y * b[1] + z * b[0])


def wrist_twists(path, clips):
	"""(clip, bone) -> largest turn of the hand about the axis of the forearm in degrees, against the binding pose."""
	data = path.read_bytes()
	hands, tracks = {}, {}
	pos = 0
	while pos < len(data):
		magic = data[pos:pos + 4]
		size, = struct.unpack_from("<I", data, pos + 4)
		start = pos + 8
		pos = start + size
		if magic not in (b"ENOB", b"MINA"):
			continue
		at = start + 1 + data[start]
		name = data[start + 1:at].decode()
		if magic == b"ENOB":
			if name in ("hand_l", "hand_r"):
				handle, *bind = struct.unpack_from("<H7f", data, at)
				hands[handle] = (name, bind[:3], bind[3:])
		elif name in clips:
			at += 8  # duration, base key time
			at += 1 + data[at] + 4  # base clip, playback speed
			count, = struct.unpack_from("<H", data, at)
			at += 2
			for _ in range(count):
				handle, keys = struct.unpack_from("<HH", data, at)
				at += 4
				tracks[name, handle] = [struct.unpack_from("<4f", data, at + i * 44 + 16) for i in range(keys)]
				at += keys * 44
	result = {}
	for (clip, handle), keys in tracks.items():
		if handle in hands:
			name, axis, (w, x, y, z) = hands[handle]
			turns = (quat_mul(quat_mul((w, x, y, z), key), (w, -x, -y, -z)) for key in keys)
			result[clip, name] = max(2 * math.degrees(math.atan2(
				abs(sum(a * b for a, b in zip(turn[1:], axis))) / math.hypot(*axis), abs(turn[0]))) for turn in turns)
	return result


class HavenWorksiteTest(unittest.TestCase):
	def test_everybody_works_by_day_and_goes_home_at_night(self):
		for prefix, start, end, stay in PLACES:
			routine = next(DATA.triggers[i] for i in DATA.maps[0].instance_triggers
				if DATA.triggers[i].name == prefix + "Day/Night Routine")
			gated = [DATA.triggers[i] for a in routine.actions if a.action == TRIGGER for i in a.data]
			names = {s.name for s in people(prefix)} - stay
			self.assertTrue(names)
			for hour in range(24):
				state = {a.targetname: list(a.data) for t in gated if holds(t.condition, hour)
					for a in t.actions if a.action == SET_SPAWN_STATE}
				with self.subTest(place=prefix, hour=hour):
					self.assertEqual(names, set(state))
					# Without the despawn flag an inactive spawner keeps the npc it already has.
					self.assertEqual({(1,) if start <= hour < end else (0, 1)}, {tuple(d) for d in state.values()})

	def work_clips(self):
		visuals = {a.data[0] for place in PLACES for s in people(place[0]) for i in s.additional_trigger_ids
			for a in DATA.triggers[i].actions if a.action == PLAY_SPELL_VISUAL}
		self.assertTrue(visuals)
		clips = {k.animation_name for v in visuals for kits in VISUALS[v].kits_by_event.values() for k in kits.kits
			if k.animation_name}
		self.assertTrue(clips)
		return clips

	def test_the_motions_of_the_work_exist_on_both_rigs(self):
		clips = self.work_clips()
		for rig in RIGS:
			with self.subTest(rig=rig):
				self.assertLessEqual(clips, set(clip_durations(ROOT / "data/client" / rig)))

	def test_nobody_breaks_a_wrist_at_work(self):
		clips = self.work_clips()
		for rig in RIGS:
			twists = wrist_twists(ROOT / "data/client" / rig, clips)
			self.assertEqual({(clip, hand) for clip in clips for hand in ("hand_l", "hand_r")}, set(twists))
			for (clip, hand), degrees in twists.items():
				with self.subTest(rig=rig, clip=clip, hand=hand):
					self.assertLess(degrees, MAX_WRIST_TWIST)


if __name__ == "__main__":
	unittest.main()
