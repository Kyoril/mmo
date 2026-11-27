#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the Skywright questline (95-100): the glider quests in and around Haven
(docs/skywright-quests.md).

Checks the editor data: the NPCs and where they stand, the quest items and the keepsake, the
quest-gated objects, the folio loot, the chain and its rewards (every quest gives class XP), the
marker and updraft area triggers and the gossip hand-overs. Mirrored tables must stay byte-identical
to the client's ClientDB copies.

Skips rather than fails when protoc or the data submodules are unavailable.

	python tools/tests/test_skywright_quests_data.py
"""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402

REPO = Path(__file__).resolve().parents[2]
LOCALE_DE, LOCALE_EN = 1, 2

ELOWEN, SAILMAKER = 151, 152
MARKER_UNITS = (153, 154, 155)
STAVE, SAILCLOTH, FOLIO, KEEPSAKE, PROTOTYPE = 182, 183, 184, 185, 181
STAVE_PILE, FLAG = 24, 25
FOLIO_LOOT = 37
SMUGGLER, BOSUN = 140, 141
Q_WINGS, Q_ASH, Q_FOLIO, Q_FLIGHT, Q_WARM, Q_SPARE = 95, 96, 97, 98, 99, 100
DASH = 1437
MARKERS = (14, 15, 16)
UPDRAFT_FLIGHT, UPDRAFT_KEEP = 17, 18

# docs/skywright-quests.md, placement table (signed off by the user)
SPAWNS = {
	ELOWEN: (-662.0, 890.0),
	SAILMAKER: (-705.0, 895.0),
}
STAVE_SPOTS = [(-533, 650), (-509, 705), (-534, 698), (-551, 680), (-558, 656), (-534, 614)]
FLAG_SPOT = (-689.0, 24.1, 1070.0)


def text(loc, locale):
	return next((entry.value for entry in loc if entry.locale == locale), "")


class SkywrightDataTest(unittest.TestCase):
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
		cls.loot = catalog("unit_loot_pb2", "UnitLoot", "unit_loot.data")
		cls.conditions = catalog("conditions_pb2", "Conditions", "conditions.data")
		cls.maps = catalog("maps_pb2", "Maps", "maps.data")
		cls.quests = catalog("quests_pb2", "Quests", "quests.data")
		cls.triggers = catalog("triggers_pb2", "Triggers", "triggers.data")
		cls.area_triggers = catalog("area_triggers_pb2", "AreaTriggers", "area_triggers.data")
		cls.gossip = catalog("gossip_menus_pb2", "GossipMenus", "gossip_menus.data")
		cls.data_dir = data_dir()
		if ELOWEN not in cls.units:
			raise unittest.SkipTest("the Skywright content is not in this data checkout")

	# --- Task 2: NPCs, items, objects, loot ---------------------------------------------------

	def test_npcs_stand_once_on_map_0_where_planned(self):
		spawns = self.maps[0].unitspawns
		for entry, (x, z) in SPAWNS.items():
			found = [s for s in spawns if s.unitentry == entry]
			self.assertEqual(len(found), 1, f"unit {entry} should be spawned exactly once")
			self.assertAlmostEqual(found[0].positionx, x, delta=0.5)
			self.assertAlmostEqual(found[0].positionz, z, delta=0.5)
		for entry in MARKER_UNITS:
			self.assertIn(entry, self.units, f"marker credit unit {entry} missing")
			self.assertFalse([s for s in spawns if s.unitentry == entry], "marker credit units are never spawned")

	def test_items_have_names_and_are_never_grey(self):
		for item_id in (STAVE, SAILCLOTH, FOLIO, KEEPSAKE):
			item = self.items[item_id]
			self.assertGreaterEqual(item.quality, 1, f"item {item_id} must not be grey")
			self.assertTrue(text(item.name_loc, LOCALE_DE), f"item {item_id} needs a German name")
			self.assertTrue(text(item.name_loc, LOCALE_EN), f"item {item_id} needs an English name")
		self.assertGreaterEqual(self.items[KEEPSAKE].quality, 2)
		self.assertEqual(self.items[PROTOTYPE].maxcount, 1, "only one prototype at a time")

	def test_quest_objects_are_gated_and_spawned(self):
		self.assertEqual(self.objects[STAVE_PILE].type, 3)
		self.assertEqual(self.objects[STAVE_PILE].requiredquest, Q_ASH)
		self.assertEqual(self.objects[FLAG].type, 3)
		self.assertEqual(self.objects[FLAG].requiredquest, Q_WARM)
		piles = [s for s in self.maps[0].objectspawns if s.objectentry == STAVE_PILE]
		self.assertEqual(len(piles), len(STAVE_SPOTS))
		for x, z in STAVE_SPOTS:
			self.assertTrue(any(abs(s.location.positionx - x) < 1 and abs(s.location.positionz - z) < 1 for s in piles),
				f"no ash stave pile at ({x}, {z})")
		flags = [s for s in self.maps[0].objectspawns if s.objectentry == FLAG]
		self.assertEqual(len(flags), 1)
		self.assertAlmostEqual(flags[0].location.positiony, FLAG_SPOT[1], delta=0.3)

	def test_folio_drops_only_on_the_quest(self):
		# The smugglers drop it sometimes, the bosun always.
		for unit, loot_id, chance in ((SMUGGLER, FOLIO_LOOT, 40), (BOSUN, FOLIO_LOOT + 1, 100)):
			self.assertIn(loot_id, self.units[unit].unitlootentries)
			definitions = [d for group in self.loot[loot_id].groups for d in group.definitions]
			self.assertEqual([d.item for d in definitions], [FOLIO])
			self.assertEqual(definitions[0].dropchance, chance)
			condition = self.conditions[definitions[0].condition]
			self.assertEqual((condition.param1, condition.param2), (Q_FOLIO, 3))

	# --- Task 3: quests, triggers, area triggers, gossip ---------------------------------------

	def test_chain_and_levels(self):
		self.assertNotIn(Q_WINGS, [q.prevquestid for q in self.quests.values() if q.id != Q_WINGS and q.id < Q_WINGS])
		# The spare prototype only appears after First Flight, so it never competes with it.
		for quest_id, prev in ((Q_ASH, Q_WINGS), (Q_FOLIO, Q_ASH), (Q_FLIGHT, Q_FOLIO), (Q_WARM, Q_FLIGHT), (Q_SPARE, Q_FLIGHT)):
			self.assertEqual(self.quests[quest_id].prevquestid, prev, f"quest {quest_id} should follow {prev}")
		for quest_id in (Q_WINGS, Q_ASH, Q_FOLIO, Q_FLIGHT, Q_WARM):
			self.assertEqual(self.quests[quest_id].minlevel, 10)
			self.assertEqual(self.quests[quest_id].questlevel, 10)

	def test_every_quest_gives_class_xp(self):
		for quest_id in (Q_WINGS, Q_ASH, Q_FOLIO, Q_FLIGHT, Q_WARM, Q_SPARE):
			quest = self.quests[quest_id]
			self.assertGreater(quest.rewardclassxp, 0, f"quest {quest_id} needs rewardclassxp")
			self.assertEqual(quest.rewardclassxp, quest.rewardxp, f"quest {quest_id}: class XP like character XP")
		self.assertEqual(self.quests[Q_SPARE].rewardxp, 1, "the repeatable spare must not be an XP loop")

	def test_givers_and_enders(self):
		self.assertIn(Q_WINGS, self.units[98].quests)
		self.assertEqual(sorted(self.units[ELOWEN].quests), [Q_ASH, Q_FOLIO, Q_FLIGHT, Q_WARM, Q_SPARE])
		self.assertEqual(sorted(self.units[ELOWEN].end_quests), [Q_WINGS, Q_ASH, Q_FOLIO, Q_FLIGHT, Q_WARM, Q_SPARE])

	def test_rewards(self):
		self.assertEqual(self.quests[Q_FOLIO].rewardspell, DASH)
		self.assertEqual([r.itemid for r in self.quests[Q_FOLIO].rewarditems], [PROTOTYPE])
		self.assertEqual([r.itemid for r in self.quests[Q_WARM].rewarditems], [KEEPSAKE])
		self.assertEqual([r.itemid for r in self.quests[Q_SPARE].rewarditems], [PROTOTYPE])
		self.assertTrue(self.quests[Q_SPARE].flags & 0x200, "the spare prototype quest is repeatable")
		for quest in self.quests.values():
			if quest.id not in (Q_FOLIO, Q_SPARE):
				self.assertNotIn(PROTOTYPE, [r.itemid for r in quest.rewarditems])

	def test_objectives(self):
		ash = self.quests[Q_ASH]
		self.assertTrue(ash.flags & 0x100, "the sailcloth hand-over is an exploration credit")
		self.assertIn((STAVE_PILE, 6), [(r.objectid, r.objectcount) for r in ash.requirements])
		self.assertIn((FOLIO, 1), [(r.itemid, r.itemcount) for r in self.quests[Q_FOLIO].requirements])
		self.assertEqual([(r.creatureid, r.creaturecount) for r in self.quests[Q_FLIGHT].requirements],
			[(unit, 1) for unit in MARKER_UNITS])
		# Without an authored text the quest log would read "<unit> slain: 0/1".
		for requirement in self.quests[Q_FLIGHT].requirements:
			self.assertTrue(text(requirement.text_loc, LOCALE_DE) and text(requirement.text_loc, LOCALE_EN),
				"every ribbon objective needs its own text")
		self.assertIn((FLAG, 1), [(r.objectid, r.objectcount) for r in self.quests[Q_WARM].requirements])

	def test_markers_credit_only_during_first_flight(self):
		for area_id, unit in zip(MARKERS, MARKER_UNITS):
			area = self.area_triggers[area_id]
			self.assertEqual(area.map, 0)
			self.assertFalse(area.updraft_strength)
			trigger = self.triggers[area.on_enter_trigger]
			self.assertIn((16, unit), [(a.action, a.data[0]) for a in trigger.actions if a.data])
			self.assertEqual((trigger.condition.leftfunctiondata[0], trigger.condition.rightlong), (Q_FLIGHT, 3))
			# Over the island's west shore (ground 0.4) or the harbour water (surface -0.6): no jump
			# from the ground or out of the water reaches the bottom of a ribbon.
			self.assertGreaterEqual(area.y - area.box_y / 2, 2.5, f"marker {area_id} must be out of reach on foot")
			# The ribbons are invisible: wide enough across the flight for a slightly off heading.
			self.assertGreaterEqual(area.box_z, 20.0, f"marker {area_id} should be at least 20 m wide")
		# Drawn for players on First Flight until the matching objective has its credit.
		for index, area_id in enumerate(MARKERS):
			area = self.area_triggers[area_id]
			self.assertEqual((area.quest_marker_quest, area.quest_marker_objective), (Q_FLIGHT, index))

	def test_updrafts(self):
		for area_id in (UPDRAFT_FLIGHT, UPDRAFT_KEEP):
			area = self.area_triggers[area_id]
			self.assertEqual(area.map, 0)
			self.assertGreater(area.updraft_strength, 0)
			self.assertFalse(area.on_enter_trigger)
		keep = self.area_triggers[UPDRAFT_KEEP]
		self.assertGreaterEqual(keep.y + keep.box_y / 2, FLAG_SPOT[1] + 3, "the Keep column must reach above the roof")

	def test_sailmaker_hands_over_the_sailcloth(self):
		menus = self.units[SAILMAKER].gossip_menus
		self.assertEqual(len(menus), 1)
		menu = self.gossip[menus[0]]
		option = next(o for o in menu.options if o.action_type == 4)
		self.assertEqual(self.conditions[option.conditionId].param1, Q_ASH)
		trigger = next(self.triggers[t] for t in self.units[SAILMAKER].triggers
			if any(e.type == 17 and list(e.data) == [menu.id, option.id] for e in self.triggers[t].newevents))
		self.assertIn((33, Q_ASH), [(a.action, a.data[0]) for a in trigger.actions if a.data])

	def test_texts_are_translated_in_the_ihr_form(self):
		import re
		informal = re.compile(r"\b(du|dich|dir|dein|deine|deinen|deinem|deiner)\b", re.IGNORECASE)
		for quest_id in (Q_WINGS, Q_ASH, Q_FOLIO, Q_FLIGHT, Q_WARM, Q_SPARE):
			quest = self.quests[quest_id]
			for field in ("name_loc", "detailstext_loc", "objectivestext_loc", "offerrewardtext_loc"):
				german = text(getattr(quest, field), LOCALE_DE)
				self.assertTrue(german, f"quest {quest_id} {field} needs German")
				self.assertTrue(text(getattr(quest, field), LOCALE_EN), f"quest {quest_id} {field} needs English")
				self.assertIsNone(informal.search(german), f"quest {quest_id} {field} uses du: {german[:80]}")

	def test_mirrored_tables_match_the_client(self):
		client = REPO / "data" / "client" / "ClientDB"
		for name in ("maps", "area_triggers", "object_displays", "item_displays"):
			self.assertEqual((self.data_dir / f"{name}.data").read_bytes(), (client / f"{name}.data").read_bytes(),
				f"ClientDB/{name}.data differs from the editor copy")


if __name__ == "__main__":
	unittest.main()
