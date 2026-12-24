#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the levelling path from level 1 to 10 and the escort "Out of the Barrowfield" (quest 56).

The path is walked on paper in the order a player would take it: every quest can be taken and handed in,
its targets exist, and quest experience plus the experience of the required kills reaches level 10.
Class-unlock chains are left out on purpose: reaching level 10 must not need them. Like a real player's
minimum, it counts no kills made on the way or while collecting.

The experience formulas mirror GamePlayerS::RewardQuest and CreatureAIDeathState (src/shared/game/experience.h).

Skips rather than fails when protoc or the data submodules are unavailable.

	python tools/tests/test_quest_path_data.py
"""

import math
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402

# Haven and farm, Briarwatch, Kingsroad Waypost, Mirewater camp, Barrowfront camp.
PATH = (1, 2, 3, 9, 5, 10, 24, 25, 26, 6, 66, 28, 54, 19, 27, 29, 139, 41, 30, 135, 136, 137, 138, 43, 44, 45, 55, 46, 47, 48, 49, 50, 51, 52, 53)
WARRIOR, HUMAN_MASK = 1, 1 << 31
AUTO_REWARDED, EXPLORATION = 0x20, 0x100

SILENT_BARROWFIELD, ESCORT, ARRIVAL_AREA = 48, 56, 7
ON_KILLED, ON_QUEST_ACCEPT = 3, 18
SET_SPAWN_STATE = 4
EXPLORATION_CREDIT, FAIL_QUEST, SET_FOLLOW_TARGET = 33, 34, 35


def setUpModule():
	global DATA, CLASSES, AREAS
	try:
		from worldkit.data import load_game_data
		DATA = load_game_data()
	except (FileNotFoundError, OSError, SystemExit) as exc:
		raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
	import importlib
	from worldkit.paths import data_dir

	def catalog(module, container, file_name):
		message = getattr(importlib.import_module(module), container)()
		message.ParseFromString((data_dir() / file_name).read_bytes())
		return {entry.id: entry for entry in message.entry}

	CLASSES = catalog("classes_pb2", "Classes", "classes.data")
	AREAS = catalog("area_triggers_pb2", "AreaTriggers", "area_triggers.data")


def spawned_units():
	"""Units which stand in the world by themselves or once a trigger switches their spawner on."""
	switched_on = {a.targetname for t in DATA.triggers.values() for a in t.actions if a.action == SET_SPAWN_STATE and a.data[0]}
	return {entry for s in DATA.maps[0].unitspawns if s.isactive or s.name in switched_on
		for entry in [e.unitentry for e in s.unitentries] or [s.unitentry]}


def spawned_objects():
	return {s.objectentry for s in DATA.maps[0].objectspawns if s.isactive}


def obtainable_items():
	"""Items a creature or an object standing in the world can drop."""
	tables = [t for u in spawned_units() for t in DATA.units[u].unitlootentries]
	for object_id in spawned_objects():
		entry = DATA.objects[object_id]
		tables += list(entry.objectlootentries) or [entry.objectlootentry]
	return {d.item for t in tables if t in DATA.unit_loot for g in DATA.unit_loot[t].groups for d in g.definitions if d.isactive}


def quest_xp(quest, level):
	over = level - quest.questlevel
	factor = 1.0 if over <= 5 else {6: 0.8, 7: 0.6, 8: 0.4, 9: 0.2}.get(over, 0.1)
	return int(quest.rewardxp * factor)


def kill_xp(unit, level):
	cutoff = 0 if level <= 5 else level - 5 - level // 10
	if unit.minlevel <= cutoff:
		return 0
	xp = float(unit.minlevelxp)
	if level > unit.minlevel:
		xp *= 1.0 + 0.05 * min(level - unit.minlevel, 4)
	elif level < unit.minlevel:
		zero_difference = 5 if unit.minlevel < 8 else 6 if unit.minlevel < 10 else 7
		xp *= 1.0 - (unit.minlevel - level) / zero_difference
	return int(xp)


class LevellingPathTest(unittest.TestCase):
	def test_every_quest_can_be_done(self):
		units, objects, items = spawned_units(), spawned_objects(), obtainable_items()
		done = set()
		for quest_id in PATH:
			quest = DATA.quests[quest_id]
			with self.subTest(quest=quest_id, name=quest.name):
				self.assertTrue(quest.prevquestid == 0 or quest.prevquestid in done, f"needs {quest.prevquestid} first")
				self.assertTrue(quest.requiredclasses == 0 or quest.requiredclasses & (1 << (WARRIOR - 1)))
				self.assertTrue(quest.requiredraces == 0 or quest.requiredraces & HUMAN_MASK)
				self.assertTrue({u.id for u in DATA.units.values() if quest_id in u.quests} & units, "no giver in the world")
				self.assertTrue({u.id for u in DATA.units.values() if quest_id in u.end_quests} & units, "no ender in the world")
				for need in quest.requirements:
					if need.creatureid:
						self.assertIn(need.creatureid, units, "nothing to kill")
					if need.objectid:
						self.assertIn(need.objectid, objects, "nothing to use")
					if need.itemid and need.itemid != quest.srcitemid:
						self.assertIn(need.itemid, items, f"nothing drops {DATA.items[need.itemid].name}")
			done.add(quest_id)

	def test_reaches_level_ten(self):
		per_level = list(CLASSES[WARRIOR].xpToNextLevel)
		level, xp = 1, 0

		def gain(amount):
			nonlocal level, xp
			xp += amount
			while level < 10 and xp >= per_level[level - 1]:
				xp -= per_level[level - 1]
				level += 1

		for quest_id in PATH:
			quest = DATA.quests[quest_id]
			self.assertGreaterEqual(level, quest.minlevel, f"quest {quest_id} {quest.name} is not offered yet")
			for need in quest.requirements:
				for _ in range(need.creaturecount if need.creatureid else 0):
					gain(kill_xp(DATA.units[need.creatureid], level))
			gain(quest_xp(quest, level))
		self.assertEqual(10, level, f"the path ends at level {level} with {xp} experience")


class EscortTest(unittest.TestCase):
	def rows(self, event):
		giver, = [u for u in DATA.units.values() if ESCORT in u.quests]
		return [DATA.triggers[i] for i in giver.triggers if any(e.type == event for e in DATA.triggers[i].newevents)]

	def test_offered_after_the_barrowfield_and_handed_in_by_hand(self):
		quest = DATA.quests[ESCORT]
		self.assertEqual(SILENT_BARROWFIELD, quest.prevquestid)
		self.assertTrue(quest.flags & EXPLORATION, "or it is complete on accept")
		self.assertFalse(quest.flags & AUTO_REWARDED)
		self.assertGreater(quest.rewardxp, 0)
		enders = {u.id for u in DATA.units.values() if ESCORT in u.end_quests}
		self.assertTrue(enders & spawned_units())

	def test_arrival_at_the_camp_completes_it(self):
		area = AREAS[ARRIVAL_AREA]
		self.assertEqual(0, area.map)
		actions = DATA.triggers[area.on_enter_trigger].actions
		self.assertIn((EXPLORATION_CREDIT, [ESCORT]), [(a.action, list(a.data)) for a in actions])
		# The camp is where quest 48 sends the player.
		host, = [u.id for u in DATA.units.values() if SILENT_BARROWFIELD in u.end_quests]
		self.assertTrue(any(math.dist((s.positionx, s.positionz), (area.x, area.z)) < 40
			for s in DATA.maps[0].unitspawns if s.unitentry == host), "the arrival area is not at the camp")

	def test_the_escortee_follows_and_can_be_lost(self):
		self.assertIn(SET_FOLLOW_TARGET, [a.action for t in self.rows(ON_QUEST_ACCEPT) for a in t.actions])
		self.assertIn((FAIL_QUEST, [ESCORT]), [(a.action, list(a.data)) for t in self.rows(ON_KILLED) for a in t.actions])


if __name__ == "__main__":
	unittest.main()
