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
HALL_SPOT, ROOM_SPOT = (-6.0, 1.1, 2.0), (-6.0, 1.1, 10.0)
DOOR_SPAWN, LOCK_SPAWN, BOOK_SPAWN = "HollowChoir_Scriptorium_Door", "HollowChoir_Scriptorium_Lock", "HollowChoir_FourthBook"

LOCALES = (1, 2, 3, 4)
WRITTEN_NAME, WRITTEN_NAME_TICK, READING_ALOUD, COPYING = 276, 277, 278, 279
# spell_effects, aura_type, spell_effect_targets, attributes
SCHOOL_DAMAGE, APPLY_AURA, PERSISTENT_AREA_AURA = 2, 6, 24
TARGET_ENEMY, SOURCE_AREA_ENEMY, CASTER = 5, 9, 0
SHADOW, IGNORE_LOS, CANNOT_BE_INTERRUPTED, INTERRUPTIBLE = 5, 1 << 7, 1 << 11, 0x04
# SpellVisualEvent
CASTING, CAST_SUCCEEDED, IMPACT, AURA_IDLE, GROUND_ACTIVE = 2, 3, 4, 8, 10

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
				self.assertTrue(1000 <= entry.respawndelay <= 5000, "usable again after a moment")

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


class ScriptoriumNavigationTest(unittest.TestCase):
	"""The navigation the servers load knows the room and its door."""

	def test_door_is_cut_out(self):
		corners = [[c[0] for c in poly] for page in sorted((ROOT / "data" / "editor" / "nav" / "Test").glob("*.nav"))
			for flags, poly in nav_polys(page)
			if flags & NAV_DOOR and all(ARCH_X[0] - 1 < c[0] < ARCH_X[1] + 1 and abs(c[2] - WALL_Z) < 1.5 for c in poly)]
		self.assertTrue(corners, "no door strip under the archway, rebuild the navigation with -p")

	def test_ways(self):
		from worldkit.nav import NavError, NavQuery, tool_exe
		try:
			tool_exe("nav_query")
		except NavError as error:
			raise unittest.SkipTest(f"needs the nav_query program: {error}")
		lock, book = spawn(LOCK_SPAWN), spawn(BOOK_SPAWN)
		self.assertTrue(lock and book)
		nav = NavQuery(ROOT / "data" / "editor" / "nav", "Test", timeout=90)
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

	def test_copying_is_only_a_sign(self):
		copying = self.spell(COPYING)
		self.assertEqual([(APPLY_AURA, CASTER)], [(e.type, e.targeta) for e in copying.effects])
		self.assertEqual(0, copying.effects[0].basepoints)

	def test_texts(self):
		for spell_id in (WRITTEN_NAME, WRITTEN_NAME_TICK, READING_ALOUD, COPYING):
			with self.subTest(spell=spell_id):
				self.assertEqual([], missing_languages(self.spell(spell_id), "name", "description"))

	def test_every_look_exists(self):
		expected = {WRITTEN_NAME: {GROUND_ACTIVE}, WRITTEN_NAME_TICK: {IMPACT}, READING_ALOUD: {CASTING, CAST_SUCCEEDED}, COPYING: {AURA_IDLE}}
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


if __name__ == "__main__":
	unittest.main(verbosity=2)
