#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the locked scriptorium of the Hollow Choir and its optional boss, Prior Wystan.

The room lies behind the south wall of the entrance hall (map 1): one archway, four windows. A lock beside the
archway opens the door, a book on a lectern calls the boss. See docs/hollow_choir_bosses.md.

Skips rather than fails when protoc or the data submodules are unavailable.

	python tools/tests/test_hollow_choir_scriptorium.py
"""

import math
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402

ROOT = Path(__file__).resolve().parents[2]
CLIENT = ROOT / "data" / "client"
INTERIOR_ENTITY = CLIENT / "Worlds" / "Test" / "Test" / "Entities" / "8224" / "5140959699598044752.wobj"

DOOR, QUEST_OBJECT = 1, 3
NOT_INTERACTABLE = 4

# World coordinates on map 1: the wall between hall (z < 6) and scriptorium (z > 6).
WALL_Z, WALL_FACE_HALL = 6.0, 5.5
FLOOR = 1.0
ARCH_X, ARCH_TOP = (-7.4, -4.6), 5.5
WINDOWS = (-18.0, -12.0, 0.0, 6.0)
WINDOW_HALF_WIDTH, WINDOW_Y = 0.85, (2.9, 8.5)
ROOM = ((-25.0, 11.0), (6.0, 30.0))
PIER_Z = 29.5  # face of the pier behind the lectern
HALL_SPOT, ROOM_SPOT = (-6.0, 1.1, 2.0), (-6.0, 1.1, 10.0)
DOOR_SPAWN, LOCK_SPAWN, BOOK_SPAWN = "HollowChoir_Scriptorium_Door", "HollowChoir_Scriptorium_Lock", "HollowChoir_FourthBook"

LOCALES = (1, 2, 3, 4)
WRITTEN_NAME, WRITTEN_NAME_TICK, READING_ALOUD, COPYING, LAST_STROKE = 276, 277, 278, 279, 280
# spell_effects, aura_type, spell_effect_targets, attributes
SCHOOL_DAMAGE, APPLY_AURA, PERSISTENT_AREA_AURA = 2, 6, 24
TARGET_ENEMY, SOURCE_AREA_ENEMY, CASTER = 5, 9, 0
SHADOW, IGNORE_LOS, CANNOT_BE_INTERRUPTED, INTERRUPTIBLE = 5, 1 << 7, 1 << 11, 0x04
# SpellVisualEvent
CASTING, CAST_SUCCEEDED, IMPACT, AURA_IDLE, GROUND_ACTIVE = 2, 3, 4, 8, 10

PRIOR, SCRIBE, VEYR = 225, 226, 88
WYSTAN_SPAWN = "HollowChoir_Wystan"
QUEST_KEY = 130
ENCOUNTER_VEYR, ENCOUNTER_WYSTAN = 3, 4
SCRIBES_LEAVE, PAGE, LOCK_OPEN, PAGE_TURNED = 2004, 2014, 2015, 2016
MELEE_ATTACK = 37
# trigger_event
ON_SPAWN, ON_AGGRO, ON_KILLED, ON_RESET, ON_INTERACTION, ON_HEALTH_BELOW, ON_TIMER, ON_INSTANCE_CREATED = 0, 2, 3, 8, 10, 11, 22, 29
# trigger_actions
SAY, YELL, SET_OBJECT_STATE, SET_SPAWN_STATE, TRIGGER, DELAY = 1, 2, 3, 4, 0, 7
DESPAWN, SET_ENCOUNTER, SUMMON, APPLY_AURA_ACTION, SET_INSTANCE_VAR, BROADCAST, RANDOM_TRIGGER = 21, 24, 25, 29, 31, 32, 39
REMOVE_AURA = 30
# trigger_action_target
OWNER, NAMED_OBJECT, NAMED_CREATURE, RANDOM_PLAYER, RANDOM_PLAYER_NOT_VICTIM = 1, 4, 5, 7, 11
ABORT_ON_DEATH, ONLY_IN_COMBAT = 1, 2
DONE, IN_PROGRESS, NOT_STARTED = 2, 1, 0
MOD_ROOT, MOD_STUN = 25, 27

# Poly flag the nav builder bakes under a door (nav::DoorPolyFlag)
NAV_DOOR = 1 << 5


def setUpModule():
	global CATALOGS
	try:
		from worldkit.data import load_game_data
		load_game_data()
	except (FileNotFoundError, OSError, SystemExit) as exc:
		raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
	import importlib
	from worldkit.paths import data_dir

	def catalog(module, container, file_name):
		message = getattr(importlib.import_module(module), container)()
		message.ParseFromString((data_dir() / file_name).read_bytes())
		return {entry.id: entry for entry in message.entry}

	CATALOGS = {
		"maps": catalog("maps_pb2", "Maps", "maps.data"),
		"objects": catalog("objects_pb2", "Objects", "objects.data"),
		"displays": catalog("object_display_pb2", "ObjectDisplayData", "object_displays.data"),
		"spells": catalog("spells_pb2", "Spells", "spells.data"),
		"visuals": catalog("spell_visualizations_pb2", "SpellVisualizations", "spell_visualizations.data"),
		"sounds": catalog("sounds_pb2", "Sounds", "sounds.data"),
		"triggers": catalog("triggers_pb2", "Triggers", "triggers.data"),
		"units": catalog("units_pb2", "Units", "units.data"),
		"models": catalog("model_data_pb2", "ModelDatas", "model_data.data"),
		"items": catalog("items_pb2", "Items", "items.data"),
		"loot": catalog("unit_loot_pb2", "UnitLoot", "unit_loot.data"),
		"item_displays": catalog("item_display_pb2", "ItemDisplayData", "item_displays.data"),
		"quests": catalog("quests_pb2", "Quests", "quests.data"),
		"conditions": catalog("conditions_pb2", "Conditions", "conditions.data"),
	}


def missing_languages(row, *fields):
	"""Fields a player reads that lack text in one of the four languages."""
	gaps = []
	for field in fields:
		texts = {entry.locale: entry.value.strip() for entry in getattr(row, field + "_loc")}
		gaps += [(field, locale) for locale in LOCALES if not texts.get(locale)]
	return gaps


def spawn(name):
	return next((s for s in CATALOGS["maps"][1].objectspawns if s.name == name), None)


def mesh_points(path):
	import numpy as np
	from worldkit.formats.hmsh import parse_hmsh
	return np.concatenate([sub.positions for sub in parse_hmsh(CLIENT / path).submeshes]).astype(float)


def rotate(points, w, x, y, z):
	import numpy as np
	return points @ np.array([
		[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
		[2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
		[2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]).T


def object_points(entry):
	"""World points of a spawned object: scale, a fixed quarter turn, spawn rotation, position (nav::MakeDoorTransform)."""
	import numpy as np
	template = CATALOGS["objects"][entry.objectentry]
	points = mesh_points(CATALOGS["displays"][template.displayid].filename) * (template.scale or 1.0)
	at = entry.location
	points = rotate(points, math.sqrt(0.5), 0.0, math.sqrt(0.5), 0.0)
	points = rotate(points, at.rotationw, at.rotationx, at.rotationy, at.rotationz)
	return points + np.array([at.positionx, at.positiony, at.positionz])


def interior_meshes(prefix):
	"""World points of every mesh in the interior whose file name starts with the prefix."""
	import numpy as np
	from worldkit.formats.hwmo import parse_hwmo
	from worldkit.formats.wobj import parse_wobj
	entity = parse_wobj(INTERIOR_ENTITY)
	for ref in parse_hwmo(CLIENT / entity.asset).mesh_refs:
		if Path(ref.mesh).name.startswith(prefix):
			points = rotate(mesh_points(ref.mesh) * np.array(ref.scale), *ref.rotation) + np.array(ref.position)
			yield rotate(points, *entity.rotation) + np.array(entity.position)


def nav_polys(path):
	"""(flags, corners) of every poly in a navigation page; the pages hold plain Detour tiles."""
	data = path.read_bytes()
	start = data.find(b"VAND")
	while start >= 0:
		head = struct.unpack_from("<15I", data, start)
		poly_count, vertex_count = head[6], head[7]
		vertices = [struct.unpack_from("<3f", data, start + 100 + 12 * i) for i in range(vertex_count)]
		for i in range(poly_count):
			poly = struct.unpack_from("<I6H6HHBB", data, start + 100 + 12 * vertex_count + 32 * i)
			yield poly[13], [vertices[v] for v in poly[1:1 + poly[14]]]
		start = data.find(b"VAND", start + 4)


def open_nav(world):
	"""The navigation of a map, or a skip where its program was not built (the servers' own builds leave the tools out)."""
	from worldkit.nav import NavError, NavQuery, tool_exe
	try:
		tool_exe("nav_query")
	except NavError as error:
		raise unittest.SkipTest(f"needs the nav_query program: {error}")
	return NavQuery(ROOT / "data" / "editor" / "nav", world, timeout=90)


class RoomTest(unittest.TestCase):
	"""The room is closed, can be looked into, and lock and book can be used."""

	def test_windows_are_barred(self):
		bars = [points for points in interior_meshes("Bars_") if abs(points[:, 2].mean() - WALL_Z) < 0.9]
		for x in WINDOWS:
			with self.subTest(window=x):
				fitting = [points for points in bars
					if points[:, 0].min() < x - WINDOW_HALF_WIDTH and points[:, 0].max() > x + WINDOW_HALF_WIDTH
					and points[:, 1].min() < WINDOW_Y[0] and points[:, 1].max() > WINDOW_Y[1]]
				self.assertEqual(1, len(fitting))

	def test_door_fills_the_arch(self):
		door = spawn(DOOR_SPAWN)
		self.assertIsNotNone(door)
		points = object_points(door)
		low, high = points.min(axis=0), points.max(axis=0)
		self.assertLess(low[0], ARCH_X[0])
		self.assertGreater(high[0], ARCH_X[1])
		self.assertLess(low[1], FLOOR + 0.1)
		self.assertGreater(high[1], ARCH_TOP)
		self.assertTrue(WALL_Z - 1.0 < low[2] and high[2] < WALL_Z + 1.0, f"in the wall, not {low[2]:.2f} to {high[2]:.2f}")

	def test_door_only_moves_by_trigger(self):
		door = spawn(DOOR_SPAWN)
		self.assertIsNotNone(door)
		template = CATALOGS["objects"][door.objectentry]
		self.assertEqual((DOOR, True, 0, False), (template.type, bool(template.flags & NOT_INTERACTABLE), door.state, door.respawn))
		self.assertEqual([3, 0, 0], list(template.data), "never closes on its own")

	def test_lock_and_book_stay_after_use(self):
		for name in (LOCK_SPAWN, BOOK_SPAWN):
			with self.subTest(spawn=name):
				entry = spawn(name)
				self.assertIsNotNone(entry)
				template = CATALOGS["objects"][entry.objectentry]
				self.assertEqual((QUEST_OBJECT, 0, 0), (template.type, template.requiredquest, template.flags & NOT_INTERACTABLE))
				self.assertEqual(template.displayid, template.data[1], "a used object without a used look disappears")
				self.assertTrue(entry.isactive)
				self.assertEqual(1000, entry.respawndelay, "somebody who uses it right after another gets an answer, too")

	def test_lock_hangs_in_the_hall_beside_the_door(self):
		entry = spawn(LOCK_SPAWN)
		self.assertIsNotNone(entry)
		points = object_points(entry)
		self.assertLess(points[:, 2].min(), WALL_FACE_HALL - 0.1, "stands out of the wall towards the hall")
		self.assertTrue(WALL_FACE_HALL <= points[:, 2].max() < WALL_Z, "fixed to the wall")
		distance = max(ARCH_X[0] - entry.location.positionx, entry.location.positionx - ARCH_X[1])
		self.assertTrue(0.3 < distance < 2.5, f"{distance:.1f} m from the opening")
		self.assertTrue(FLOOR + 0.8 < points[:, 1].mean() < FLOOR + 2.0, "at chest height")

	def test_book_lies_at_the_far_end(self):
		entry = spawn(BOOK_SPAWN)
		self.assertIsNotNone(entry)
		self.assertGreater(entry.location.positionz, 20.0)
		self.assertTrue(ROOM[0][0] < entry.location.positionx < ROOM[0][1] and entry.location.positionz < ROOM[1][1])

	def test_nobody_fits_behind_the_lectern(self):
		"""The stand blocks the view: with a fighter on either side of it, Wystan would give up after a few seconds."""
		stand, = [points for points in interior_meshes("SM_BookStand") if points[:, 2].min() > 20.0]
		self.assertLess(PIER_Z - stand[:, 2].max(), 0.3)
		self.assertLess(stand[:, 2].max(), PIER_Z)


class ScriptoriumNavigationTest(unittest.TestCase):
	"""The navigation the servers load knows the room and its door."""

	def test_door_is_cut_out(self):
		corners = [[c[0] for c in poly] for page in sorted((ROOT / "data" / "editor" / "nav" / "Test").glob("*.nav"))
			for flags, poly in nav_polys(page)
			if flags & NAV_DOOR and all(ARCH_X[0] - 1 < c[0] < ARCH_X[1] + 1 and abs(c[2] - WALL_Z) < 1.5 for c in poly)]
		self.assertTrue(corners, "no door strip under the archway, rebuild the navigation with -p")

	def test_ways(self):
		lock, book = spawn(LOCK_SPAWN), spawn(BOOK_SPAWN)
		self.assertTrue(lock and book)
		nav = open_nav("Test")
		try:
			length = nav.path(HALL_SPOT, ROOM_SPOT)
			self.assertIsNotNone(length, "no way through the archway")
			self.assertLess(length, 9.0)
			for entry in (lock, book):
				at = (entry.location.positionx, FLOOR + 0.1, entry.location.positionz)
				self.assertIsNotNone(nav.on_mesh(at, 2.0), f"{entry.name} cannot be reached")
		finally:
			nav.close()


class SpellTest(unittest.TestCase):
	"""What Wystan and his scribes cast."""

	def spell(self, spell_id):
		self.assertIn(spell_id, CATALOGS["spells"])
		return CATALOGS["spells"][spell_id]

	def test_written_name_warns_before_it_hurts(self):
		zone = self.spell(WRITTEN_NAME)
		effect, = zone.effects
		self.assertEqual((PERSISTENT_AREA_AURA, TARGET_ENEMY, 3.5, WRITTEN_NAME_TICK),
			(effect.type, effect.targeta, effect.radius, effect.triggerspell))
		self.assertEqual(2000, effect.amplitude, "the first tick comes 2 s after the mark")
		self.assertEqual(12000, zone.duration - effect.amplitude, "the ink lies for 12 s")
		self.assertTrue(zone.attributes[1] & IGNORE_LOS)

	def test_written_name_tick(self):
		tick = self.spell(WRITTEN_NAME_TICK)
		effect, = tick.effects
		self.assertEqual((SCHOOL_DAMAGE, TARGET_ENEMY, 30, 8, SHADOW),
			(effect.type, effect.targeta, effect.basepoints, effect.diesides, tick.spellSchool))
		self.assertTrue(tick.attributes[1] & IGNORE_LOS, "the page lies where the player was, often behind a pillar")

	def test_reading_aloud_can_be_interrupted(self):
		reading = self.spell(READING_ALOUD)
		effect, = reading.effects
		self.assertEqual((3000, INTERRUPTIBLE, SCHOOL_DAMAGE, SOURCE_AREA_ENEMY, 52, 12, 40.0),
			(reading.casttime, reading.interruptflags, effect.type, effect.targeta, effect.basepoints, effect.diesides, effect.radius))
		self.assertFalse(reading.attributes[1] & CANNOT_BE_INTERRUPTED)

	def test_copying_holds_the_scribe_at_the_desk(self):
		"""The stun is what keeps a scribe from walking and striking; the creature AI knows no other peaceful state."""
		copying = self.spell(COPYING)
		self.assertEqual([(APPLY_AURA, CASTER, MOD_STUN)], [(e.type, e.targeta, e.aura) for e in copying.effects])

	def test_last_stroke_holds_wystan_until_the_door_is_shut(self):
		stroke = self.spell(LAST_STROKE)
		self.assertEqual([(APPLY_AURA, CASTER, MOD_ROOT)], [(e.type, e.targeta, e.aura) for e in stroke.effects])
		self.assertTrue(5250 <= stroke.duration <= 6000, "a little longer than the door takes, which shuts after 5 s")

	def test_texts(self):
		for spell_id in (WRITTEN_NAME, WRITTEN_NAME_TICK, READING_ALOUD, COPYING, LAST_STROKE):
			with self.subTest(spell=spell_id):
				self.assertEqual([], missing_languages(self.spell(spell_id), "name", "description"))

	def test_every_look_exists(self):
		expected = {WRITTEN_NAME: {GROUND_ACTIVE}, WRITTEN_NAME_TICK: {IMPACT}, READING_ALOUD: {CASTING, CAST_SUCCEEDED}, COPYING: {AURA_IDLE}, LAST_STROKE: {AURA_IDLE}}
		for spell_id, events in expected.items():
			with self.subTest(spell=spell_id):
				self.assertIn(self.spell(spell_id).visualization_id, CATALOGS["visuals"])
				look = CATALOGS["visuals"][self.spell(spell_id).visualization_id]
				self.assertLessEqual(events, set(look.kits_by_event))
				for event in events:
					self.assertTrue(any(kit.particles for kit in look.kits_by_event[event].kits), f"event {event} shows nothing")
				for kits in look.kits_by_event.values():
					for kit in kits.kits:
						self.assertEqual([], [p for p in kit.particles if not (CLIENT / p).is_file()])
						self.assertEqual([], [i for i in kit.sound_ids if i not in CATALOGS["sounds"]])
						self.assertEqual([], [f for i in kit.sound_ids for f in CATALOGS["sounds"][i].files if not (CLIENT / f).is_file()])
						self.assertEqual(0, kit.delay_ms if spell_id == WRITTEN_NAME else 0, "ground zones play their kits at once")


def and_parts(condition):
	"""The single comparisons of a condition: {(function, argument): (operator, value)}."""
	from triggers_pb2 import AndCondition, TriggerComparisonOperator, TriggerFunction
	if condition.type == AndCondition:
		return {**and_parts(condition.leftcondition), **and_parts(condition.rightcondition)}
	argument = condition.leftfunctiondata[0] if condition.leftfunctiondata else None
	return {(TriggerFunction.Name(condition.leftfunction), argument): (TriggerComparisonOperator.Name(condition.operator), condition.rightlong)}


class EncounterTest(unittest.TestCase):
	"""Lock, page, Prior Wystan and his scribes."""

	def rows(self, ids):
		self.assertTrue(ids, "no triggers")
		return [CATALOGS["triggers"][i] for i in ids]

	def unit_triggers(self, unit, event=None, *data):
		self.assertIn(unit, CATALOGS["units"])
		return [t for t in self.rows(CATALOGS["units"][unit].triggers)
			if event is None or any(e.type == event and list(e.data)[:len(data)] == list(data) for e in t.newevents)]

	def object_triggers(self, spawn_name):
		return self.rows(CATALOGS["objects"][spawn(spawn_name).objectentry].triggers)

	def roll(self):
		return next(t for t in self.rows(CATALOGS["maps"][1].instance_triggers) if any(a.action == RANDOM_TRIGGER for a in t.actions))

	def everything(self):
		"""All triggers of the scriptorium, those started by other triggers included."""
		found = {t.id: t for t in [self.roll(), *self.object_triggers(LOCK_SPAWN), *self.object_triggers(BOOK_SPAWN),
			*self.unit_triggers(PRIOR), *self.unit_triggers(SCRIBE)]}
		todo = list(found.values())
		while todo:
			for action in todo.pop().actions:
				for started in list(action.data) if action.action in (TRIGGER, RANDOM_TRIGGER) else []:
					if started not in found:
						found[started] = CATALOGS["triggers"][started]
						todo.append(found[started])
		return list(found.values())

	@staticmethod
	def acts(trigger, action):
		return [a for a in trigger.actions if a.action == action]

	def writes(self, trigger):
		return {a.data[0]: a.data[1] for a in self.acts(trigger, SET_INSTANCE_VAR)}

	def test_every_line_in_four_languages(self):
		lines = [(t.name, a) for t in self.everything() for a in t.actions if len(a.texts)]
		self.assertGreaterEqual(len(lines), 12)
		for name, action in lines:
			texts = {entry.locale: entry.value for entry in action.texts_loc}
			self.assertEqual(set(LOCALES), {k for k, v in texts.items() if v.strip()}, name)
			self.assertEqual(action.texts[0], texts[2], name)

	def test_no_condition_after_own_write(self):
		"""A condition is checked again after every delay: a trigger that wrote its own variable by then would stop."""
		for trigger in self.everything():
			if self.acts(trigger, DELAY) and trigger.HasField("condition"):
				read = {argument for (function, argument) in and_parts(trigger.condition) if function == "InstanceVariable"}
				self.assertFalse(read & set(self.writes(trigger)), trigger.name)

	def test_names_and_objects_exist(self):
		map_ = CATALOGS["maps"][1]
		creatures, objects = {s.name for s in map_.unitspawns}, {s.name for s in map_.objectspawns}
		for trigger in self.everything():
			for action in trigger.actions:
				if action.target == NAMED_CREATURE:
					self.assertIn(action.targetname, creatures, trigger.name)
				if action.target == NAMED_OBJECT:
					self.assertIn(action.targetname, objects, trigger.name)
				if action.action == APPLY_AURA_ACTION:
					self.assertIn(action.data[0], CATALOGS["spells"], trigger.name)

	def test_lock(self):
		closed = {("InstanceVariable", LOCK_OPEN): ("Equal", 0)}
		key, no_key = {("QuestStatus", QUEST_KEY): ("Equal", 0)}, {("QuestStatus", QUEST_KEY): ("NotEqual", 0)}
		silent, singing = {("EncounterState", ENCOUNTER_VEYR): ("Equal", DONE)}, {("EncounterState", ENCOUNTER_VEYR): ("NotEqual", DONE)}
		rows = self.object_triggers(LOCK_SPAWN)
		self.assertTrue(all([e.type for e in t.newevents] == [ON_INTERACTION] for t in rows))
		by_condition = {frozenset(and_parts(t.condition).items()): t for t in rows}
		opens = by_condition.pop(frozenset({**closed, **key, **silent}.items()))
		self.assertEqual({LOCK_OPEN: 1}, self.writes(opens))
		self.assertEqual([(NAMED_OBJECT, DOOR_SPAWN, 1)], [(a.target, a.targetname, a.data[0]) for a in self.acts(opens, SET_OBJECT_STATE)])
		opened = {("InstanceVariable", LOCK_OPEN): ("Equal", 1)}
		inside, quiet = {("EncounterState", ENCOUNTER_WYSTAN): ("Equal", IN_PROGRESS)}, {("EncounterState", ENCOUNTER_WYSTAN): ("NotEqual", IN_PROGRESS)}
		for condition in ({**closed, **no_key}, {**closed, **key, **singing}, {**opened, **inside}, {**opened, **quiet}):
			refuses = by_condition.pop(frozenset(condition.items()))
			self.assertEqual([BROADCAST], [a.action for a in refuses.actions])
			if opened.items() <= condition.items():
				self.assertLess(rows.index(refuses), rows.index(opens), "checked before the lock opens, or one use gets two answers")
		self.assertEqual({}, by_condition)
		self.assertIn(QUEST_KEY, CATALOGS["quests"])

	def test_roll_picks_one_of_three_pages(self):
		roll = self.roll()
		self.assertEqual(([ON_INSTANCE_CREATED], 100), ([e.type for e in roll.newevents], roll.probability))
		action, = roll.actions
		self.assertEqual([{PAGE: 1}, {PAGE: 2}, {PAGE: 3}], [self.writes(CATALOGS["triggers"][i]) for i in action.data])

	def test_each_page_calls_wystan_once(self):
		rows, lines = self.object_triggers(BOOK_SPAWN), set()
		self.assertEqual(3, len(rows))
		for page, trigger in enumerate(rows, 1):
			self.assertEqual({("InstanceVariable", PAGE_TURNED): ("Equal", 0), ("InstanceVariable", PAGE): ("Equal", page)}, and_parts(trigger.condition))
			self.assertEqual({PAGE_TURNED: 1}, self.writes(trigger))
			lines.add(self.acts(trigger, BROADCAST)[0].texts[0])
			comes = CATALOGS["triggers"][self.acts(trigger, TRIGGER)[0].data[0]]
			first, then = list(comes.actions)[:2]
			self.assertEqual((DELAY, 3000), (first.action, first.data[0]))
			self.assertEqual((SET_SPAWN_STATE, NAMED_CREATURE, WYSTAN_SPAWN, [1]), (then.action, then.target, then.targetname, list(then.data)))
		self.assertEqual(3, len(lines), "each page reads differently")

	def test_each_page_adds_its_ability(self):
		expected = {1: (253, RANDOM_PLAYER), 2: (258, RANDOM_PLAYER_NOT_VICTIM), 3: (260, RANDOM_PLAYER)}
		found = {}
		for trigger in self.unit_triggers(PRIOR, ON_TIMER, 18000, 22000):
			(_, argument), (_, page) = next(iter(and_parts(trigger.condition).items()))
			self.assertEqual((PAGE, ABORT_ON_DEATH | ONLY_IN_COMBAT), (argument, trigger.flags))
			action, = trigger.actions
			found[page] = (action.data[0], action.target)
		self.assertEqual(expected, found)

	def test_written_name_is_faster_beside_a_scribe(self):
		alone, = self.unit_triggers(PRIOR, ON_TIMER, 13000, 15000)
		helped, = self.unit_triggers(PRIOR, ON_TIMER, 6500, 7500)
		self.assertEqual({("LivingCreatureCount", SCRIBE): ("Equal", 0)}, and_parts(alone.condition))
		self.assertEqual({("LivingCreatureCount", SCRIBE): ("Greater", 0)}, and_parts(helped.condition))
		for trigger in (alone, helped):
			self.assertEqual([(APPLY_AURA_ACTION, RANDOM_PLAYER, WRITTEN_NAME)], [(a.action, a.target, a.data[0]) for a in trigger.actions])

	def test_scribes_come_twice_to_different_desks(self):
		places = []
		for health in (65, 30):
			trigger, = self.unit_triggers(PRIOR, ON_HEALTH_BELOW, health)
			summons = self.acts(trigger, SUMMON)
			self.assertEqual([SCRIBE] * 2, [a.data[0] for a in summons])
			self.assertTrue(all(a.data[5] == 0 for a in summons), "they do not attack")
			places += [tuple(a.data[1:4]) for a in summons]
		self.assertEqual(4, len(set(places)))
		desks = [points for points in interior_meshes("Table_01") if points[:, 2].min() > WALL_Z]
		for x, y, z in places:
			self.assertEqual(FLOOR, y)
			reach = min(max(points[:, 0].min() - x, 0) + max(points[:, 2].min() - z, 0, z - points[:, 2].max()) for points in desks if points[:, 0].min() > x)
			self.assertLess(reach, 0.5, f"({x}, {z}) stands at no desk")

	def test_scribes_wear_their_priors_cloth(self):
		worn = {unit: set(CATALOGS["models"][CATALOGS["units"][unit].maleModel].item_displays) for unit in (PRIOR, SCRIBE)}
		self.assertTrue(worn[SCRIBE])
		self.assertLess(worn[SCRIBE], worn[PRIOR])

	def test_scribes_write_and_leave(self):
		scribe = CATALOGS["units"][SCRIBE]
		self.assertEqual([], [s.spellid for s in scribe.creaturespells])
		self.assertEqual((0, 0, 0), (scribe.minlevelxp, scribe.maxlevelxp, len(scribe.unitlootentries)))
		# Called into a running fight a creature skips its spawn event: it is in combat before the event is raised.
		writing, = self.unit_triggers(SCRIBE, ON_AGGRO)
		self.assertEqual([writing], self.unit_triggers(SCRIBE, ON_SPAWN))
		self.assertEqual([(APPLY_AURA_ACTION, OWNER, COPYING)], [(a.action, a.target, a.data[0]) for a in writing.actions])
		leaving, = self.unit_triggers(SCRIBE, ON_TIMER, 3000)
		self.assertEqual({("InstanceVariable", SCRIBES_LEAVE): ("Equal", 1)}, and_parts(leaving.condition))
		self.assertEqual([DESPAWN], [a.action for a in leaving.actions])

	def test_door_shuts_only_during_the_fight(self):
		def door(event):
			return [(t, a.data[0]) for t in self.unit_triggers(PRIOR, event) for a in self.acts(t, SET_OBJECT_STATE) if a.targetname == DOOR_SPAWN]
		(shuts, state), = door(ON_AGGRO)
		self.assertEqual((0, ABORT_ON_DEATH | ONLY_IN_COMBAT), (state, shuts.flags))
		self.assertEqual((DELAY, 5000), (shuts.actions[0].action, shuts.actions[0].data[0]))
		self.assertEqual([1], [state for _, state in door(ON_KILLED)])
		self.assertEqual([1], [state for _, state in door(ON_RESET)])

	def test_wystan_stays_at_the_lectern_until_the_door_is_shut(self):
		"""Pulled from the doorway, he would otherwise stand in the hall before the door shuts, away from his scribes."""
		held = [a for t in self.unit_triggers(PRIOR, ON_AGGRO) for a in self.acts(t, APPLY_AURA_ACTION) if list(a.data) == [LAST_STROKE]]
		self.assertEqual([OWNER], [a.target for a in held])
		trigger, = [t for t in self.unit_triggers(PRIOR, ON_AGGRO) if held[0] in t.actions]
		before = trigger.actions[:list(trigger.actions).index(held[0])]
		self.assertEqual([], [a for a in before if a.action == DELAY], "at once")

	def test_wystan_is_let_go_when_the_fight_ends_early(self):
		"""Held on his way back to the lectern, he would never arrive there and never answer anybody again."""
		released = [t for t in self.unit_triggers(PRIOR, ON_RESET) for a in self.acts(t, REMOVE_AURA) if (a.target, list(a.data)) == (OWNER, [LAST_STROKE])]
		self.assertEqual(1, len(released))
		self.assertEqual(REMOVE_AURA, released[0].actions[0].action, "before anything else")

	def test_encounter_and_scribes_follow_the_fight(self):
		self.assertIn(ENCOUNTER_WYSTAN, [e.id for e in CATALOGS["maps"][1].encounters])
		for event, state, leave in ((ON_AGGRO, IN_PROGRESS, 0), (ON_KILLED, DONE, 1), (ON_RESET, NOT_STARTED, 1)):
			rows = self.unit_triggers(PRIOR, event)
			self.assertEqual([[ENCOUNTER_WYSTAN, state]], [list(a.data) for t in rows for a in self.acts(t, SET_ENCOUNTER)])
			self.assertEqual([leave], [self.writes(t)[SCRIBES_LEAVE] for t in rows if SCRIBES_LEAVE in self.writes(t)])

	def test_a_quick_second_pull_does_not_keep_the_adds(self):
		"""The adds ask every few seconds whether the fight is over. A new one must leave each of them time to ask."""
		for boss, add, leave in ((86, 89, 2001), (87, 90, 2002), (88, 91, 2003), (PRIOR, SCRIBE, SCRIBES_LEAVE)):
			with self.subTest(boss=boss):
				cleanup, = [t for t in self.unit_triggers(add, ON_TIMER) if self.acts(t, DESPAWN)]
				interval, = [e.data[0] for e in cleanup.newevents if e.type == ON_TIMER]
				start, = [t for t in self.unit_triggers(boss, ON_AGGRO) if leave in self.writes(t)]
				actions = list(start.actions)
				clears, = [i for i, a in enumerate(actions) if a.action == SET_INSTANCE_VAR and a.data[0] == leave]
				self.assertGreater(sum(a.data[0] for a in actions[:clears] if a.action == DELAY), interval)
				self.assertEqual(ABORT_ON_DEATH | ONLY_IN_COMBAT, start.flags, "a fight that ends first leaves the signal alone")
				encounter, = [i for i, a in enumerate(actions) if a.action == SET_ENCOUNTER]
				self.assertEqual([], [a for a in actions[:encounter] if a.action == DELAY], "the encounter starts at once")

	def test_each_attempt_has_its_own_line(self):
		"""He sees the group the moment he appears, so the first fight opens with the page and only later ones with the group."""
		def spoken(event):
			return [(a.texts[0], and_parts(t.condition) if t.HasField("condition") else {}) for t in self.unit_triggers(PRIOR, event) for a in self.acts(t, YELL)]
		(first, first_condition), = spoken(ON_SPAWN)
		(later, later_condition), = spoken(ON_AGGRO)
		self.assertTrue(first.startswith("You turned the page"))
		self.assertTrue(later.startswith("You are already in here"))
		self.assertEqual(({}, {("InstanceVariable", PAGE_TURNED): ("Equal", 2)}), (first_condition, later_condition))
		reset, = self.unit_triggers(PRIOR, ON_RESET)
		self.assertEqual(2, self.writes(reset)[PAGE_TURNED])

	def test_wystan_waits_for_the_page(self):
		entry = next((s for s in CATALOGS["maps"][1].unitspawns if s.name == WYSTAN_SPAWN), None)
		self.assertIsNotNone(entry)
		self.assertEqual((PRIOR, False, False), (entry.unitentry, entry.isactive, entry.respawn))
		book = spawn(BOOK_SPAWN).location
		self.assertLess(math.dist((entry.positionx, entry.positionz), (book.positionx, book.positionz)), 3.0, "at the lectern")
		stand, = [points for points in interior_meshes("SM_BookStand") if points[:, 2].min() > 20.0]
		beside = entry.positionx < stand[:, 0].min() - 0.4 or entry.positionx > stand[:, 0].max() + 0.4
		self.assertTrue(beside, "the stand would block his view into the room")

	def test_wystan(self):
		prior, veyr = CATALOGS["units"][PRIOR], CATALOGS["units"][VEYR]
		self.assertEqual((14, 14, veyr.factionTemplate, veyr.unitClassId), (prior.minlevel, prior.maxlevel, prior.factionTemplate, prior.unitClassId))
		self.assertTrue(veyr.eliteStatMultiplier < prior.eliteStatMultiplier < veyr.eliteStatMultiplier * 1.25)
		reading = next(s for s in prior.creaturespells if s.spellid == READING_ALOUD)
		self.assertTrue(18000 <= reading.mincooldown <= reading.maxcooldown <= 22000)
		self.assertIn(MELEE_ATTACK, [s.spellid for s in prior.creaturespells])
		self.assertNotEqual(veyr.maleModel, prior.maleModel)
		for unit in (PRIOR, SCRIBE):
			self.assertEqual([], missing_languages(CATALOGS["units"][unit], "name"))
		self.assertEqual([], missing_languages(prior, "subname"))


MIGHT, FINESSE, FORTITUDE, FERVOR, INSTINCT = 69, 70, 71, 72, 73
RARE, EPIC, ON_PICKUP = 3, 4, 1
# id: (name, class, subclass, inventory slot, quality, stats)
WYSTAN_ITEMS = {
	282: ("Vellum-Stitched Jerkin", 2, 11, 5, RARE, {MIGHT: 2, FINESSE: 2, FORTITUDE: 2, FERVOR: 1}),
	283: ("Bookbinder's Leggings", 2, 11, 7, RARE, {MIGHT: 1, FINESSE: 3, INSTINCT: 2}),
	284: ("Inkstained Gloves", 2, 10, 10, RARE, {MIGHT: 2, FERVOR: 3}),
	285: ("Lockwarden's Gauntlets", 2, 12, 10, RARE, {MIGHT: 2, FORTITUDE: 2, FERVOR: 1, INSTINCT: 1}),
	286: ("Ring of the Last Line", 2, 20, 11, RARE, {MIGHT: 1, FERVOR: 4}),
	287: ("Prior's Pageknife", 1, 1, 21, RARE, {MIGHT: 2, FINESSE: 2, FORTITUDE: 1}),
	288: ("Mantle of the Unread Name", 2, 10, 16, EPIC, {MIGHT: 2, FINESSE: 2, FORTITUDE: 3, FERVOR: 2, INSTINCT: 1}),
}


class LootTest(unittest.TestCase):
	def setUp(self):
		self.items = CATALOGS["items"]
		table, = CATALOGS["units"][PRIOR].unitlootentries
		self.table = CATALOGS["loot"][table]

	def test_every_kill_yields_exactly_one_rare(self):
		"""The rule of docs/loot_design.md: one group holds all rares of the boss at equal chance and nothing else."""
		rare, extras = self.table.groups
		self.assertEqual({(i, 0) for i in range(282, 288)}, {(d.item, d.dropchance) for d in rare.definitions})
		self.assertEqual([], [d.item for d in extras.definitions if self.items[d.item].quality == RARE])
		self.assertEqual([6], [d.dropchance for d in extras.definitions if d.item == 288])
		self.assertTrue(all(d.isactive and d.mincount == 1 for g in (rare, extras) for d in g.definitions))
		self.assertGreaterEqual(self.table.minmoney, CATALOGS["loot"][29].minmoney)
		self.assertGreater(self.table.maxmoney, self.table.minmoney)

	def test_items_serve_their_wearer(self):
		for i, (name, item_class, subclass, slot, quality, stats) in WYSTAN_ITEMS.items():
			with self.subTest(item=name):
				item = self.items[i]
				self.assertEqual((name, item_class, subclass, slot, quality), (item.name, item.itemclass, item.subclass, item.inventorytype, item.quality))
				self.assertEqual(stats, {s.type: s.value for s in item.stats})
				self.assertEqual((16, 10, ON_PICKUP), (item.itemlevel, item.requiredlevel, item.bonding))
				self.assertGreater(item.sellprice, 0)
				self.assertEqual([], missing_languages(item, "name"))
				self.assertEqual(slot == 11, item.durability == 0)

	def test_items_are_as_strong_as_their_level(self):
		"""Armour and damage follow the other rares of the dungeon: never weaker than a green, never above the next slot."""
		armor = {i: self.items[i].armor for i in WYSTAN_ITEMS}
		self.assertTrue(80 < armor[282] < 129 and 65 < armor[283] < armor[282])
		self.assertTrue(20 < armor[284] < 33 and 84 < armor[285] < 129)
		knife = self.items[287]
		self.assertAlmostEqual(8.2, (knife.damage.mindmg + knife.damage.maxdmg) / 2 / knife.delay * 1000, delta=.35)

	def test_bag_icons_are_their_own(self):
		"""None of the new things looks like another item in the bags."""
		used = {}
		for item in self.items.values():
			if item.displayid in CATALOGS["item_displays"]:
				used.setdefault(CATALOGS["item_displays"][item.displayid].icon.lower(), set()).add(item.id)
		for i in range(281, 291):
			with self.subTest(item=i):
				icon = CATALOGS["item_displays"][self.items[i].displayid].icon
				self.assertTrue((CLIENT / icon).is_file(), icon)
				self.assertEqual({i}, used[icon.lower()])


EDWIN, CALLORAN = 221, 25
DAILY, AUTO_REWARDED = 0x40, 0x20
QUEST_CHECK, QUEST_INCOMPLETE = 3, 3
EMOTE, TRIGGERING_UNIT = 23, 6
MIDDLE_STONE, KEY_RING, GRAVE_WAX, BARROW_IRON = 56, 281, 289, 290
QUEST_FIELDS = ("name", "detailstext", "objectivestext", "requestitemstext", "offerrewardtext")
# id: (giver, ender, previous, xp and class xp, copper, group size, flags, objectives)
FOURTH_BOOK = {
	128: (EDWIN, EDWIN, 59, 1200, 1200, 5, 0, [("creature", 86, 1), ("creature", 87, 1), ("creature", 88, 1)]),
	129: (EDWIN, CALLORAN, 128, 800, 400, 0, 0, [("item", GRAVE_WAX, 10), ("item", BARROW_IRON, 5)]),
	130: (CALLORAN, EDWIN, 129, 600, 300, 0, 0, [("object", MIDDLE_STONE, 1)]),
	131: (EDWIN, EDWIN, 130, 1800, 3500, 5, 0, [("creature", PRIOR, 1)]),
	132: (EDWIN, EDWIN, 131, 0, 2800, 5, DAILY, [("creature", PRIOR, 1)]),
}
# The six standing stones on the barrow ridge trail lie around this spot (x, z on map 0).
STONE_RING = (-82.0, 1076.0)


class QuestTest(unittest.TestCase):
	def setUp(self):
		self.quests = {i: CATALOGS["quests"].get(i) for i in FOURTH_BOOK}
		self.assertNotIn(None, self.quests.values())

	def test_chain(self):
		for i, (giver, ender, previous, xp, copper, players, flags, objectives) in FOURTH_BOOK.items():
			with self.subTest(quest=i):
				quest, units = self.quests[i], CATALOGS["units"].values()
				self.assertEqual(([giver], [ender]), ([u.id for u in units if i in u.quests], [u.id for u in units if i in u.end_quests]))
				self.assertEqual((10, 10, previous, xp, xp, copper, players),
					(quest.minlevel, quest.questlevel, quest.prevquestid, quest.rewardxp, quest.rewardclassxp, quest.rewardmoney, quest.suggestedplayers))
				self.assertEqual(flags, quest.flags & (DAILY | AUTO_REWARDED))
				self.assertEqual(objectives, [("creature", r.creatureid, r.creaturecount) if r.creatureid else ("object", r.objectid, r.objectcount)
					if r.objectid else ("item", r.itemid, r.itemcount) for r in quest.requirements])

	def test_texts(self):
		for i, quest in self.quests.items():
			with self.subTest(quest=i):
				self.assertEqual([], missing_languages(quest, *QUEST_FIELDS))
				german = " ".join(e.value for field in QUEST_FIELDS for e in getattr(quest, field + "_loc") if e.locale == 1)
				self.assertNotRegex(german, r"\b([Dd]u|[Dd]ir|[Dd]ich|[Dd]ein(e[mnrs]?)?)\b")

	def test_key_ring_is_a_keepsake(self):
		self.assertEqual([(KEY_RING, 1)], [(r.itemid, r.count) for r in self.quests[130].rewarditems])
		self.assertEqual([], [i for i, q in self.quests.items() if i != 130 and (q.rewarditems or q.rewarditemschoice)])
		ring = CATALOGS["items"][KEY_RING]
		self.assertEqual((RARE, ON_PICKUP, 0, 1), (ring.quality, ring.bonding, ring.sellprice, ring.maxcount))

	def test_wax_and_iron_drop_for_the_quest_only(self):
		for item, count, sources, most_kills in ((GRAVE_WAX, 10, {222, 223, 224}, 25), (BARROW_IRON, 5, {58, 59}, 15)):
			with self.subTest(item=CATALOGS["items"][item].name):
				tables = {t.id: d for t in CATALOGS["loot"].values() for g in t.groups for d in g.definitions if d.item == item}
				self.assertEqual(sources, {u.id for u in CATALOGS["units"].values() if tables.keys() & set(u.unitlootentries)})
				for drop in tables.values():
					self.assertTrue(drop.isactive and drop.mincount == 1)
					self.assertLessEqual(count / (drop.dropchance / 100), most_kills)
					condition = CATALOGS["conditions"][drop.condition]
					self.assertEqual((QUEST_CHECK, 129, QUEST_INCOMPLETE), (condition.conditionType, condition.param1, condition.param2))
				self.assertGreaterEqual(CATALOGS["items"][item].quality, 1)

	def test_middle_stone_stands_in_the_ring(self):
		"""It rings for whoever carries the key and stays where it is, without hiding the hearthstone of quest 118."""
		spots = [s.location for s in CATALOGS["maps"][0].objectspawns if s.objectentry == MIDDLE_STONE and s.isactive]
		self.assertEqual(1, len(spots))
		stone = CATALOGS["objects"][MIDDLE_STONE]
		self.assertEqual((QUEST_OBJECT, 130, stone.displayid), (stone.type, stone.requiredquest, stone.data[1]))
		self.assertEqual([], missing_languages(stone, "name"))
		self.assertLess(math.dist(STONE_RING, (spots[0].positionx, spots[0].positionz)), 3.5)
		hearth, = [s.location for s in CATALOGS["maps"][0].objectspawns if s.objectentry == 46]
		self.assertGreater(math.dist((hearth.positionx, hearth.positionz), (spots[0].positionx, spots[0].positionz)), 1.8)
		entry = next(s for s in CATALOGS["maps"][0].objectspawns if s.objectentry == MIDDLE_STONE)
		points = object_points(entry)
		self.assertGreater(points[:, 1].max() - spots[0].positiony, 1.8, "taller than a player")
		self.assertTrue(1000 <= entry.respawndelay <= 15000)

	def test_middle_stone_answers(self):
		trigger, = [CATALOGS["triggers"][i] for i in CATALOGS["objects"][MIDDLE_STONE].triggers]
		self.assertEqual([ON_INTERACTION], [e.type for e in trigger.newevents])
		action, = trigger.actions
		self.assertEqual((EMOTE, TRIGGERING_UNIT), (action.action, action.target))
		self.assertEqual(sorted(LOCALES), sorted(e.locale for e in action.texts_loc if e.value))
		self.assertTrue(all((CLIENT / f).is_file() for f in CATALOGS["sounds"][action.data[0]].files))

	def test_middle_stone_can_be_reached(self):
		location = next(s.location for s in CATALOGS["maps"][0].objectspawns if s.objectentry == MIDDLE_STONE)
		with open_nav("Development") as nav:
			ways = [nav.path((-101.7, 10.9, 1060.4), (location.positionx + math.cos(a) * 2.5, location.positiony, location.positionz + math.sin(a) * 2.5))
				for a in (0, math.pi / 2, math.pi, 3 * math.pi / 2)]
		self.assertGreaterEqual(sum(way is not None and way < 45 for way in ways), 3, ways)


if __name__ == "__main__":
	unittest.main(verbosity=2)
