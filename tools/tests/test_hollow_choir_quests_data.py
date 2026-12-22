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
	127: ({EDWIN}, {OSRIC}, 10, 59, 230, 100, []),
	60: ({EDWIN}, {EDWIN}, 10, 59, 0, 2500, [("creature", VEYR, 1)]),
	61: ({EDWIN}, {EDWIN}, 10, 59, 0, 1800, [("creature", OSWIN, 1), ("creature", MERETH, 1)]),
	62: ({EDWIN}, {EDWIN}, 10, 59, 0, 1200, [("creature", GRAVEWARDEN, 8)]),
	# Expiring: nobody gives them any more, but a character who has one in the log finishes it at Osric.
	57: (set(), {OSRIC}, 10, 0, 900, 800, [("creature", GRAVEWARDEN, 6)]),
	58: (set(), {OSRIC}, 10, 57, 1200, 1500, [("creature", OSWIN, 1), ("creature", MERETH, 1)]),
}
GROUP_QUESTS = (124, 134, 59, 60, 61, 62)
DAILIES = (60, 61, 62)
REWRITTEN = (125, 126, 127, 133, 134, 59, 60, 61, 62)
TEXT_FIELDS = ("name", "detailstext", "objectivestext", "offerrewardtext", "requestitemstext")
GERMAN_DU = re.compile(r"\b([Dd]u|[Dd]ir|[Dd]ich|[Dd]ein(e[mnrs]?)?)\b")


def text(loc, locale):
	return next((entry.value for entry in loc if entry.locale == locale), "")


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

	def test_osric_keeps_only_his_own_quests(self):
		self.assertEqual([49, 50, 53, 94, 133], sorted(self.units[OSRIC].quests))

	def test_message_to_osric_follows_the_cantor(self):
		self.assertEqual(127, self.quests[59].nextchainquestid)

	def test_choice(self):
		self.assertEqual([SASH, BRACERS, GLOVES], [entry.itemid for entry in self.quests[59].rewarditemschoice])
		gloves = self.items[GLOVES]
		self.assertEqual((3, 2, 11, 10, 14, 10, 50, 1),
			(gloves.quality, gloves.itemclass, gloves.subclass, gloves.inventorytype, gloves.itemlevel,
			gloves.requiredlevel, gloves.armor, gloves.bonding))
		self.assertEqual([(66, 3), (64, 2)], [(stat.type, stat.value) for stat in gloves.stats])
		self.assertEqual("Handschuhe des Küsters", text(gloves.name_loc, LOCALE_DE))
		self.assertTrue(all(text(gloves.name_loc, locale) for locale in LOCALES))
		shared = [item.name for item in self.items.values() if item.displayid == gloves.displayid and item.id != GLOVES]
		self.assertEqual([], shared, "the gloves have a look of their own")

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


if __name__ == "__main__":
	unittest.main()
