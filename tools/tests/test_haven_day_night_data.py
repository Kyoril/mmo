#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards Haven's day and night routine: who is in town at which hour and what the night folk call out.

The routine is a map trigger on every full hour (and when a player enters), which runs the Daytime,
Nighttime and Dusk triggers, each gated on the hour of day. This reads their conditions and applies their
spawn actions for every hour. That the hour reaches a map trigger at all is played by the E2E scenario
town_hourly_bells.

Skips rather than fails when protoc or the data submodules are unavailable.

	python tools/tests/test_haven_day_night_data.py
"""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402

ROOT = Path(__file__).resolve().parents[2]
# Voice lines are referenced relative to the player's locale.
VOICES = ROOT / "data" / "client" / "Locales" / "Locale_enUS"

HERALD, CITIZEN, WATCHMAN, LAMPLIGHTER, PATRON = 106, 109, 107, 108, 110
CALLORAN, BANKER, WARRIOR_TRAINER = 25, 104, 111
ROUTINE = "Haven - Day/Night Routine"
NOON, DUSK, NIGHT, DAWN = 12, 20, 22, 7

ON_SPAWN, ON_PLAYER_ENTER, ON_HOUR = 0, 20, 27
TRIGGER, SAY, YELL, SET_SPAWN_STATE = 0, 1, 2, 4
NAMED_CREATURE = 5


def setUpModule():
	global DATA, SOUNDS
	try:
		from worldkit.data import load_game_data
		DATA = load_game_data()
	except (FileNotFoundError, OSError, SystemExit) as exc:
		raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
	import importlib
	from worldkit.paths import data_dir
	message = importlib.import_module("sounds_pb2").Sounds()
	message.ParseFromString((data_dir() / "sounds.data").read_bytes())
	SOUNDS = {entry.id: entry for entry in message.entry}


def holds(condition, hour):
	"""Evaluates a condition made of comparisons on the hour of day."""
	from triggers_pb2 import AndCondition, OrCondition, TriggerComparisonOperator, TriggerFunction
	if condition.type in (AndCondition, OrCondition):
		parts = (holds(condition.leftcondition, hour), holds(condition.rightcondition, hour))
		return all(parts) if condition.type == AndCondition else any(parts)
	assert TriggerFunction.Name(condition.leftfunction) == "HourOfDay"
	compare = {"Equal": "__eq__", "NotEqual": "__ne__", "Greater": "__gt__", "GreaterEqual": "__ge__", "Less": "__lt__",
		"LessEqual": "__le__"}[TriggerComparisonOperator.Name(condition.operator)]
	return getattr(hour, compare)(condition.rightlong)


def routine():
	return next(DATA.triggers[i] for i in DATA.maps[0].instance_triggers if DATA.triggers[i].name == ROUTINE)


def gated():
	return [DATA.triggers[i] for action in routine().actions if action.action == TRIGGER for i in action.data]


def in_town(unit_id, hour):
	"""How many of the unit's spawn points are up at this hour once the routine has run."""
	state = {s.name: s.isactive for s in DATA.maps[0].unitspawns if s.unitentry == unit_id}
	for trigger in gated():
		if not holds(trigger.condition, hour):
			continue
		for action in trigger.actions:
			if action.action == SET_SPAWN_STATE and action.targetname in state:
				# data: <active>[,<despawn>]
				state[action.targetname] = bool(action.data[0])
	return sum(state.values()), len(state)


class HavenDayNightTest(unittest.TestCase):
	def test_routine_runs_every_hour_and_for_an_arriving_player(self):
		self.assertEqual({(ON_HOUR, ()), (ON_PLAYER_ENTER, ())}, {(e.type, tuple(e.data)) for e in routine().newevents})

	def test_who_is_in_town(self):
		# unit: present at noon, dusk, night, dawn
		expected = {
			HERALD: (True, True, False, True),
			CITIZEN: (True, True, False, True),
			LAMPLIGHTER: (False, True, False, False),
			WATCHMAN: (False, False, True, False),
			PATRON: (False, False, True, False),
			CALLORAN: (True, True, True, True),
			BANKER: (True, True, True, True),
			WARRIOR_TRAINER: (True, True, True, True),
		}
		for unit_id, wanted in expected.items():
			for hour, present in zip((NOON, DUSK, NIGHT, DAWN), wanted):
				with self.subTest(unit=DATA.units[unit_id].name, hour=hour):
					up, points = in_town(unit_id, hour)
					self.assertTrue(points)
					self.assertEqual(points if present else 0, up)

	def test_leaving_despawns(self):
		"""Without the despawn flag an inactive spawner keeps the npc it already has."""
		for trigger in gated():
			for action in trigger.actions:
				if action.action == SET_SPAWN_STATE and not action.data[0]:
					self.assertEqual([0, 1], list(action.data), f"{trigger.name}: {action.targetname}")

	def assert_voiced(self, action):
		self.assertTrue(action.data and action.data[0] in SOUNDS, list(action.texts))
		self.assertTrue(all((VOICES / f).is_file() for f in SOUNDS[action.data[0]].files), list(SOUNDS[action.data[0]].files))

	def test_watchman_calls_the_hours_of_his_watch(self):
		watch = next(s.name for s in DATA.maps[0].unitspawns if s.unitentry == WATCHMAN)
		calls = {}
		for trigger in (DATA.triggers[i] for i in DATA.maps[0].instance_triggers):
			for action in trigger.actions:
				if action.action == YELL and action.target == NAMED_CREATURE and action.targetname == watch:
					event, = trigger.newevents
					self.assertEqual(ON_HOUR, event.type, trigger.name)
					calls[event.data[0] % 24] = action
		self.assertIn(NIGHT, calls)
		self.assertGreaterEqual(len(calls), 3)
		for hour, call in calls.items():
			with self.subTest(hour=hour):
				self.assertEqual(1, in_town(WATCHMAN, hour)[0], "calls while he is away")
				self.assert_voiced(call)

	def test_lamplighter_calls_the_lamps_when_he_comes_out(self):
		out = [DATA.triggers[i] for i in DATA.units[LAMPLIGHTER].triggers
			if any(e.type == ON_SPAWN for e in DATA.triggers[i].newevents)]
		lines = [a for t in out for action in t.actions if action.action == TRIGGER for i in action.data
			for a in DATA.triggers[i].actions if a.action == SAY]
		self.assertTrue(lines)
		for line in lines:
			self.assert_voiced(line)


if __name__ == "__main__":
	unittest.main()
