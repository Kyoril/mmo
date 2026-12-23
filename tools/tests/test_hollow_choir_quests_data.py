#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the Hollow Choir quest line at the abbey ruin (docs/world/bible.md, section 3.9).

Edwin Ashcombe at the west arch gives and ends the whole line. Checks the editor data: who gives and
ends which quest, prerequisites, objectives and rewards, texts in every locale, the reward item, the
grave lamps, the undead on the grounds and the abbey bell.

Skips rather than fails when protoc or the data submodules are unavailable.

	python tools/tests/test_hollow_choir_quests_data.py
"""

import math
import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402

LOCALE_DE, LOCALE_EN = 1, 2
LOCALES = (1, 2, 3, 4)
DAILY, AUTO_REWARDED = 0x40, 0x20

EDWIN, OSRIC, ROOK = 221, 64, 47
REMAINS, SENTINEL, CHORISTER = 222, 223, 224
OSWIN, MERETH, VEYR, GRAVEWARDEN = 86, 87, 88, 92
SASH, BRACERS, GLOVES = 153, 154, 277

# x, z on map 0
PORTAL, EDWIN_SPOT = (139.7, 344.9), (104.1, 341.25)
REGISTERS = (48, 49, 50)
LAMPS = {52: (56.0, 370.5), 53: (93.0, 368.0), 54: (126.2, 329.0), 55: (147.5, 359.5)}
LANTERN, LANTERN_LIT = 15, 10
SENTINEL_SPOTS = [(163.5, 380.0), (190.0, 361.0)]
NEW_REMAINS = [(50.0, 361.0), (177.0, 306.0), (80.0, 368.0), (122.5, 365.0), (139.5, 332.5), (154.0, 331.2),
	(169.0, 362.0), (78.0, 348.0)]
# A level 9 character has to work at registers and lamps without an elite noticing (20 m + 1 m per level above).
ELITE_DISTANCE = 25.0

# id: (givers, enders, minlevel, prevquestid, xp, copper, requirements)
QUESTS = {
	122: ({ROOK}, {EDWIN}, 9, 0, 230, 60, []),
	133: ({OSRIC}, {EDWIN}, 10, 53, 230, 60, []),
	123: ({EDWIN}, {EDWIN}, 9, 0, 650, 210, [("object", 48, 1), ("object", 49, 1), ("object", 50, 1)]),
	125: ({EDWIN}, {EDWIN}, 9, 123, 700, 230, [("creature", REMAINS, 8)]),
	126: ({EDWIN}, {EDWIN}, 9, 123, 650, 210, [("object", lamp, 1) for lamp in (52, 53, 54, 55)]),
	124: ({EDWIN}, {EDWIN}, 10, 123, 950, 720, [("creature", OSWIN, 1)]),
	134: ({EDWIN}, {EDWIN}, 10, 123, 1000, 1000, [("creature", MERETH, 1)]),
	59: ({EDWIN}, {EDWIN}, 10, 123, 1500, 3000, [("creature", VEYR, 1)]),
	# Also needs 59, see test_message_to_osric_needs_the_tune.
	127: ({EDWIN}, {OSRIC}, 10, 133, 230, 100, []),
	60: ({EDWIN}, {EDWIN}, 10, 59, 0, 2500, [("creature", VEYR, 1)]),
	61: ({EDWIN}, {EDWIN}, 10, 59, 0, 1800, [("creature", OSWIN, 1), ("creature", MERETH, 1)]),
	62: ({EDWIN}, {EDWIN}, 10, 59, 0, 1200, [("creature", GRAVEWARDEN, 8)]),
	# Expiring: nobody gives them any more, but a character who has one in the log finishes it at Osric.
	57: (set(), {OSRIC}, 10, 0, 900, 800, [("creature", GRAVEWARDEN, 6)]),
	58: (set(), {OSRIC}, 10, 57, 1200, 1500, [("creature", OSWIN, 1), ("creature", MERETH, 1)]),
}
# The abbey bell: sound 263 in the west front's tower. Every evening it strikes a minute late and once too often.
LATE_BELLS = {222: 20, 223: 21, 224: 22, 225: 23, 226: 24}
ONCE_FOR_VEYR = 227
ONLY_ONE_INSTANCE = 4
ON_HOUR, ON_QUEST_REWARD = 27, 28
SAY, DELAY, SET_STAND_STATE, PLAY_SOUND = 1, 7, 12, 38
TARGET_NONE, TARGET_OWNER = 0, 1


def bell(strokes):
	return (PLAY_SOUND, TARGET_NONE, [263, 140, 49, 345, 230, strokes, 3500])


GROUP_QUESTS = (124, 134, 59, 60, 61, 62)
DAILIES = (60, 61, 62)
REWRITTEN = (125, 126, 127, 133, 134, 59, 60, 61, 62)
TEXT_FIELDS = ("name", "detailstext", "objectivestext", "offerrewardtext", "requestitemstext")
GERMAN_DU = re.compile(r"\b([Dd]u|[Dd]ir|[Dd]ich|[Dd]ein(e[mnrs]?)?)\b")


def text(loc, locale):
	return next((entry.value for entry in loc if entry.locale == locale), "")


def ground(spawn):
	return (spawn.positionx, spawn.positionz)


def requirements(quest):
	result = []
	for entry in quest.requirements:
		if entry.creatureid:
			result.append(("creature", entry.creatureid, entry.creaturecount))
		elif entry.objectid:
			result.append(("object", entry.objectid, entry.objectcount))
		else:
			result.append(("item", entry.itemid, entry.itemcount))
	return result


class HollowChoirDataTest(unittest.TestCase):
	@classmethod
	def setUpClass(cls):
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

		cls.units = catalog("units_pb2", "Units", "units.data")
		cls.items = catalog("items_pb2", "Items", "items.data")
		cls.objects = catalog("objects_pb2", "Objects", "objects.data")
		cls.maps = catalog("maps_pb2", "Maps", "maps.data")
		cls.quests = catalog("quests_pb2", "Quests", "quests.data")
		cls.triggers = catalog("triggers_pb2", "Triggers", "triggers.data")
		cls.displays = catalog("item_display_pb2", "ItemDisplayData", "item_displays.data")

	def test_wiring(self):
		for quest_id, (givers, enders, minlevel, prev, xp, copper, objectives) in QUESTS.items():
			with self.subTest(quest=quest_id):
				self.assertIn(quest_id, self.quests)
				quest = self.quests[quest_id]
				self.assertEqual(givers, {u.id for u in self.units.values() if quest_id in u.quests}, "givers")
				self.assertEqual(enders, {u.id for u in self.units.values() if quest_id in u.end_quests}, "enders")
				self.assertEqual([], [o.id for o in self.objects.values() if quest_id in o.quests or quest_id in o.end_quests])
				self.assertEqual((minlevel, prev, xp, xp, copper),
					(quest.minlevel, quest.prevquestid, quest.rewardxp, quest.rewardclassxp, quest.rewardmoney))
				self.assertEqual(objectives, requirements(quest))

	def test_flags_and_group_size(self):
		for quest_id in QUESTS:
			with self.subTest(quest=quest_id):
				quest = self.quests[quest_id]
				self.assertEqual(quest_id in DAILIES, bool(quest.flags & DAILY))
				self.assertFalse(quest.flags & AUTO_REWARDED, "turn-in always happens at an npc")
				if quest_id in GROUP_QUESTS:
					self.assertEqual(5, quest.suggestedplayers)

	def test_map_shows_where_to_look(self):
		"""Quests with work in the open mark it on the map; the marked circle holds the targets and little else."""
		spawns = self.maps[0]
		for quest_id, wanted in ((123, {48, 49, 50}), (125, {REMAINS}), (126, set(LAMPS)), (129, {58, 59}), (130, {56})):
			with self.subTest(quest=quest_id):
				quest = self.quests[quest_id]
				if quest_id in (125, 129):
					spots = [(s.positionx, s.positionz) for s in spawns.unitspawns if s.unitentry in wanted]
				else:
					spots = [(s.location.positionx, s.location.positionz) for s in spawns.objectspawns if s.objectentry in wanted]
				self.assertTrue(spots and quest.HasField("pointmapid") and quest.pointmapid == 0)
				farthest = max(math.dist((quest.pointx, quest.pointy), spot) for spot in spots)
				self.assertTrue(farthest <= quest.pointopt <= farthest + 15, f"{farthest:.0f} m to the farthest target, circle {quest.pointopt}")

	def test_osric_keeps_only_his_own_quests(self):
		self.assertEqual([49, 50, 53, 94, 133], sorted(self.units[OSRIC].quests))

	def test_message_to_osric_needs_the_tune(self):
		"""127 takes Osric's sheet back to him: only for who brought it (133), once the Cantor is silent (59)."""
		self.assertEqual(127, self.quests[59].nextchainquestid)
		self.assertEqual([59], [quest.id for quest in self.quests.values() if quest.nextquestid == 127])

	def test_everybody_is_in_the_world(self):
		"""A quest is only worth its wiring when giver, ender and targets are spawned."""
		creatures = {s.unitentry for map_id in (0, 1) for s in self.maps[map_id].unitspawns if s.isactive}
		for quest_id, (givers, enders, _, _, _, _, objectives) in QUESTS.items():
			with self.subTest(quest=quest_id):
				self.assertTrue(givers | enders <= creatures, "giver or ender missing")
				for kind, target, _ in objectives:
					if kind == "creature":
						self.assertIn(target, creatures)
					else:
						self.assertTrue(self.object_spots(target), f"object {target} is not spawned")

	def test_registers_can_be_read_by_who_has_the_quest(self):
		for object_id in REGISTERS:
			register = self.objects[object_id]
			self.assertEqual((3, 123, 0), (register.type, register.requiredquest, register.flags & 4), register.name)

	def test_choice(self):
		self.assertEqual([SASH, BRACERS, GLOVES], [entry.itemid for entry in self.quests[59].rewarditemschoice])
		gloves = self.items[GLOVES]
		self.assertEqual((3, 2, 11, 10, 14, 10, 50, 1),
			(gloves.quality, gloves.itemclass, gloves.subclass, gloves.inventorytype, gloves.itemlevel,
			gloves.requiredlevel, gloves.armor, gloves.bonding))
		# Might 2, Finesse 1, Fortitude 2
		self.assertEqual([(69, 2), (70, 1), (71, 2)], [(stat.type, stat.value) for stat in gloves.stats])
		self.assertEqual("Handschuhe des Küsters", text(gloves.name_loc, LOCALE_DE))
		self.assertTrue(all(text(gloves.name_loc, locale) for locale in LOCALES))
		shared = [item.name for item in self.items.values() if item.displayid == gloves.displayid and item.id != GLOVES]
		self.assertEqual([], shared, "the gloves have a look of their own")

		def skins(display_id):
			return {layer.material for variant in self.displays[display_id].variants for layer in variant.material_layers}

		worn = {item.name: skins(item.displayid) for item in self.items.values()
			if item.id != GLOVES and item.displayid in self.displays}
		own = skins(gloves.displayid)
		self.assertTrue(own)
		self.assertEqual([], [name for name, materials in worn.items() if materials & own], "worn by another item")

	def test_dungeon_names_are_translated(self):
		"""The quests name them in the player's language, so the creatures have to answer to it."""
		for unit_id in range(86, 96):
			unit = self.units[unit_id]
			with self.subTest(unit=unit.name):
				self.assertTrue(all(text(unit.name_loc, locale) for locale in LOCALES))
				self.assertEqual(unit.name, text(unit.name_loc, LOCALE_EN))
				if unit.subname:
					self.assertTrue(all(text(unit.subname_loc, locale) for locale in LOCALES))
		for unit_id, name in ((OSWIN, "Bruder Oswin"), (MERETH, "Schwester Mereth"), (VEYR, "Kantor Veyr")):
			self.assertEqual(name, text(self.units[unit_id].name_loc, LOCALE_DE))

	def test_texts_agree_with_the_world(self):
		self.assertIn("Grabredner", text(self.quests[133].detailstext_loc, LOCALE_DE), "as in quests 52 and 53")
		# The gate lies south of the abbey, so only a north wind carries the weeping there.
		wind = [text(self.quests[134].requestitemstext_loc, locale) for locale in LOCALES]
		for word, value in zip(("Nordwind", "north wind", "vent du nord", "северном ветре"), wind):
			self.assertIn(word, value)

	def test_texts(self):
		for quest_id in REWRITTEN:
			quest = self.quests[quest_id]
			for field in TEXT_FIELDS:
				with self.subTest(quest=quest_id, field=field):
					base, loc = getattr(quest, field), getattr(quest, field + "_loc")
					self.assertTrue(base)
					self.assertEqual(sorted(LOCALES), sorted(entry.locale for entry in loc))
					self.assertTrue(all(text(loc, locale) for locale in LOCALES))
					self.assertEqual(base, text(loc, LOCALE_EN))
					self.assertIsNone(GERMAN_DU.search(text(loc, LOCALE_DE)), "German addresses the player with Ihr")

	def spawns(self, *entries):
		return [spawn for spawn in self.maps[0].unitspawns if spawn.unitentry in entries and spawn.isactive]

	def object_spots(self, object_id):
		return [(s.location.positionx, s.location.positionz) for s in self.maps[0].objectspawns
			if s.objectentry == object_id and s.isactive]

	def test_lamps_light_up_for_a_while(self):
		for object_id, spot in LAMPS.items():
			with self.subTest(lamp=object_id):
				lamp = self.objects[object_id]
				self.assertEqual((3, LANTERN, [0, LANTERN_LIT], 126),
					(lamp.type, lamp.displayid, list(lamp.data), lamp.requiredquest))
				self.assertTrue(all(text(lamp.name_loc, locale) for locale in LOCALES))
				spawns = [s for s in self.maps[0].objectspawns if s.objectentry == object_id]
				self.assertEqual(1, len(spawns))
				self.assertTrue(spawns[0].isactive and spawns[0].respawn)
				self.assertEqual(15000, spawns[0].respawndelay, "the used lamp goes out again for the next player")
				self.assertLess(math.dist(spot, self.object_spots(object_id)[0]), 1.5)

	def test_elites_keep_their_distance(self):
		work = [EDWIN_SPOT] + [self.object_spots(i)[0] for i in (*REGISTERS, *LAMPS)]
		elites = self.spawns(SENTINEL, CHORISTER)
		self.assertEqual(3, len(elites))
		for spawn in elites:
			for spot in [ground(spawn)] + [(w.positionx, w.positionz) for w in spawn.waypoints]:
				with self.subTest(elite=spawn.name, spot=spot):
					self.assertGreaterEqual(min(math.dist(spot, place) for place in work), ELITE_DISTANCE)
		placed = sorted(ground(spawn) for spawn in self.spawns(SENTINEL))
		self.assertTrue(all(math.dist(a, b) < 1.5 for a, b in zip(placed, SENTINEL_SPOTS)), placed)

	def test_remains(self):
		remains = self.spawns(REMAINS)
		self.assertEqual(14, len(remains))
		self.assertEqual(14, len({spawn.name for spawn in remains}))
		for spawn in remains:
			with self.subTest(spawn=spawn.name):
				self.assertRegex(spawn.name, r"^.+ - Oathbound Remains \d\d$")
				self.assertGreaterEqual(math.dist(ground(spawn), EDWIN_SPOT), 25.0)
				self.assertGreaterEqual(math.dist(ground(spawn), PORTAL), 12.0)
		for spot in NEW_REMAINS:
			with self.subTest(spot=spot):
				distances = sorted(math.dist(spot, ground(spawn)) for spawn in remains)
				self.assertLess(distances[0], 1.5)
				self.assertGreaterEqual(distances[1], 12.0)

	def test_a_lamp_is_watched_by_one_at_most(self):
		for lamp, spot in LAMPS.items():
			with self.subTest(lamp=lamp):
				near = [spawn.name for spawn in self.spawns(REMAINS) if math.dist(spot, ground(spawn)) < 15.0]
				self.assertLessEqual(len(near), 1, near)

	def test_standing_remains_face_the_door(self):
		"""Edwin says so in q125."""
		standing = [spawn for spawn in self.spawns(REMAINS) if not spawn.waypoints]
		self.assertEqual(12, len(standing))
		for spawn in standing:
			with self.subTest(spawn=spawn.name):
				to_door = math.atan2(-(PORTAL[1] - spawn.positionz), PORTAL[0] - spawn.positionx)
				self.assertAlmostEqual(0.0, math.remainder(spawn.rotation - to_door, math.tau), delta=0.1)

	def actions(self, trigger):
		return [(action.action, action.target, list(action.data)) for action in trigger.actions]

	def test_bell(self):
		for trigger_id, hour in LATE_BELLS.items():
			with self.subTest(hour=hour):
				self.assertIn(trigger_id, self.triggers)
				trigger = self.triggers[trigger_id]
				self.assertEqual(f"Hollow Choir - Late Bell {hour}", trigger.name)
				self.assertEqual([(ON_HOUR, [hour])], [(event.type, list(event.data)) for event in trigger.newevents])
				self.assertEqual([(DELAY, TARGET_NONE, [60000]), bell(hour - 12 + 1)], self.actions(trigger))
				self.assertEqual(1, list(self.maps[0].instance_triggers).count(trigger_id))

	def test_edwin_after_veyr(self):
		self.assertEqual([ONCE_FOR_VEYR], list(self.units[EDWIN].triggers))
		trigger = self.triggers[ONCE_FOR_VEYR]
		self.assertEqual([(ON_QUEST_REWARD, [59])], [(event.type, list(event.data)) for event in trigger.newevents])
		# A group turns in together, but the bell strikes once: the trigger keeps running for a minute and does not
		# start a second time meanwhile. The last action only ends the wait, a trailing delay would be skipped.
		self.assertTrue(trigger.flags & ONLY_ONE_INSTANCE)
		self.assertEqual([(DELAY, TARGET_NONE, [2000]), bell(1), (DELAY, TARGET_NONE, [4000]), (SAY, TARGET_OWNER, []),
			(DELAY, TARGET_NONE, [60000]), (SET_STAND_STATE, TARGET_OWNER, [0])], self.actions(trigger))
		say = trigger.actions[3]
		self.assertEqual(["Once. That was for him."], list(say.texts))
		self.assertEqual(say.texts[0], text(say.texts_loc, LOCALE_EN))
		self.assertEqual("Einmal. Das war für ihn.", text(say.texts_loc, LOCALE_DE))
		self.assertTrue(all(text(say.texts_loc, locale) for locale in LOCALES))


if __name__ == "__main__":
	unittest.main()
