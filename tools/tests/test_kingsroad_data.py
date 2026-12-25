# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards the content around the Kingsroad Waypost, Briarwatch and the Gale Eyrie
(docs/superpowers/plans/2026-12-24-kingsroad-briarwatch.md):

* The people of the waypost and the village stand out of reach of every enemy. Captain Vane used
  to spawn in the middle of the marauders and died to them all day.
* A road lantern that was lit gives light, one that was not does not.
* Nothing below level 10 leads to a place that is reached by glider only.
* Murrow: sleeps until the timer of the map calls her, is meant for five players, and drops
  exactly one rare per kill.
* The gang at the watchtower stands far enough apart that a fight stays a fight with one or two.
* What a quest asks to bring lies in a chest that holds it, and Briarwatch has traders.
* A trigger which speaks through a named creature names one that is there.
* Briarwatch has training dummies a player can fight, targets that face the weapons master, and
  people who go home at night while others come out.

Skips rather than fails when protoc or the data submodules are unavailable.
"""

import importlib
import json
import math
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402

VANE, WILMOT, SETTLER, ISBEL, MURROW = 62, 227, 228, 230, 232
PIKE, SMITH, COOK = 53, 234, 235
DUMMY, COREN, RECRUIT, NIGHT_WATCH, SETTLER_TWO = 40, 71, 236, 237, 238
DAYTIME, NIGHTTIME, ROUTINE = 347, 348, 349
ENEMIES = {44, 48, 49, 66, 67, 229}   # wolves, cutthroats, hexers, marauders, Lorcan Vetch
GANG = {48, 49, 66}                   # cutthroats, hexers, marauders on the road and around the tower
AGGRO_RANGE = 20.0                # of an equal level enemy
CHEST, OPEN_SHOP = 0, 1
SAFE_DISTANCE = 24.0              # aggro range of an equal level enemy plus room to pull
ROAMING, ROAM_RADIUS = 1, 7.5     # CreatureAIIdleState walks this far around the home position
LANTERN_LIT, LANTERN_DARK, QUEST_OBJECT = 10, 15, 3
GLIDER_LEVEL = 10
# Centre x, z and radius of the places without a way up on foot
GLIDER_PLACES = {"Gale Eyrie": (45.0, 730.0, 95.0), "Falconer's Ledge": (-125.0, 204.0, 14.0)}
SET_SPAWN_STATE, NAMED_CREATURE, RARE = 4, 5, 3


def setUpModule():
	global DATA, LOOT, AREAS, DISPLAYS, VENDORS, GOSSIP
	try:
		from worldkit.data import load_game_data
		DATA = load_game_data()
	except (FileNotFoundError, OSError, SystemExit) as exc:
		raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
	from worldkit.paths import data_dir

	def catalog(module, container, file_name):
		message = getattr(importlib.import_module(module), container)()
		message.ParseFromString((data_dir() / file_name).read_bytes())
		return {entry.id: entry for entry in message.entry}

	LOOT = DATA.unit_loot
	DISPLAYS = catalog("object_display_pb2", "ObjectDisplayData", "object_displays.data")
	GOSSIP = catalog("gossip_menus_pb2", "GossipMenus", "gossip_menus.data")
	VENDORS = catalog("vendors_pb2", "Vendors", "vendors.data")
	AREAS = catalog("area_triggers_pb2", "AreaTriggers", "area_triggers.data")


def spawns(*units):
	return [s for s in DATA.maps[0].unitspawns if s.unitentry in units]


def place_of(x, z):
	return next((name for name, (px, pz, r) in GLIDER_PLACES.items() if math.hypot(x - px, z - pz) < r), None)


class KingsroadDataTest(unittest.TestCase):
	def test_townsfolk_stand_out_of_reach_of_enemies(self):
		townsfolk = (VANE, WILMOT, SETTLER, ISBEL, PIKE, SMITH, COOK, RECRUIT, NIGHT_WATCH, SETTLER_TWO)
		people = spawns(*townsfolk)
		self.assertEqual(set(townsfolk), {s.unitentry for s in people})
		places = [(p.name, x, z) for p in people
			for x, z in [(p.positionx, p.positionz)] + [(w.positionx, w.positionz) for w in p.waypoints]]
		for name, x, z in places:
			for enemy in spawns(*ENEMIES):
				distance = math.hypot(x - enemy.positionx, z - enemy.positionz)
				distance -= ROAM_RADIUS if enemy.movement == ROAMING else 0.0
				self.assertGreaterEqual(distance, SAFE_DISTANCE, f"{name} next to {enemy.name}")

	def test_a_pull_at_the_watchtower_is_not_the_whole_gang(self):
		gang = spawns(*GANG)
		self.assertGreaterEqual(len(gang), 12)
		for member in gang:
			near = [s.name for s in gang if s is not member
				and math.hypot(s.positionx - member.positionx, s.positionz - member.positionz) < AGGRO_RANGE]
			self.assertLessEqual(len(near), 1, f"{member.name} next to {near}")

	def test_what_a_quest_asks_for_lies_in_its_chest(self):
		for quest in (135, 139):
			for need in DATA.quests[quest].requirements:
				chests = [o for o in DATA.objects.values() if o.type == CHEST and o.requiredquest == quest
					and any(d.item == need.itemid for g in LOOT[o.objectlootentry].groups for d in g.definitions)]
				self.assertTrue(need.itemid and chests, f"quest {quest} item {need.itemid}")
				placed = [s for s in DATA.maps[0].objectspawns if s.objectentry in {c.id for c in chests}]
				self.assertGreaterEqual(len(placed), need.itemcount)

	def test_briarwatch_has_traders(self):
		for unit in (PIKE, SMITH, COOK):
			# without a dialogue the shop opens at once and the quests of the trader cannot be reached
			menus = [GOSSIP[i] for i in DATA.units[unit].gossip_menus]
			self.assertTrue(any(m.show_quests and any(o.action_type == OPEN_SHOP for o in m.options) for m in menus))
			shop = VENDORS[DATA.units[unit].vendorentry]
			self.assertTrue(shop.items, DATA.units[unit].name)
			self.assertTrue(all(DATA.items[i.item].buyprice > 0 for i in shop.items), shop.name)

	def test_briarwatch_has_dummies_to_fight(self):
		dummies = [s for s in spawns(DUMMY) if s.name.startswith("Briarwatch")]
		recruits = spawns(RECRUIT)
		free = [d for d in dummies if all(math.hypot(d.positionx - r.positionx, d.positionz - r.positionz) > 2.5
			for r in recruits)]
		self.assertGreaterEqual(len(free), 2, "a player needs a dummy without a recruit at it")
		self.assertLess(len(free), len(dummies), "somebody has to practise")

	def test_archery_targets_face_the_weapons_master(self):
		coren, = spawns(COREN)
		kit = json.loads((Path(__file__).resolve().parents[2] / "data/world/kits/briarwatch_village.json").read_text())
		ox, _, oz = kit["place"][0]["position"]
		targets = [p for p in kit["worldModel"]["props"] if "SM_hc_Target_" in p["mesh"]]
		self.assertTrue(targets)
		for target in targets:
			w, x, y, z = target["rotation"]
			# the painted side is the local -x axis
			face = (-(1 - 2 * (y * y + z * z)), -(2 * (x * z - w * y)))
			dx = coren.positionx - ox - target["position"][0]
			dz = coren.positionz - oz - target["position"][2]
			cosine = (face[0] * dx + face[1] * dz) / math.hypot(*face) / math.hypot(dx, dz)
			self.assertGreater(cosine, 0.95, target["name"])

	def test_briarwatch_day_and_night_swap_the_same_people(self):
		def states(trigger):
			return {a.targetname: a.data[0] for a in DATA.triggers[trigger].actions if a.action == SET_SPAWN_STATE}
		day, night = states(DAYTIME), states(NIGHTTIME)
		self.assertEqual({name: 1 - state for name, state in day.items()}, night)
		self.assertEqual({0, 1}, set(day.values()))
		active = {s.name: int(s.isactive) for s in DATA.maps[0].unitspawns if s.name in day}
		self.assertEqual(day, active)
		self.assertIn(ROUTINE, DATA.maps[0].instance_triggers)

	def test_lanterns_give_light_while_they_burn(self):
		self.assertGreater(DISPLAYS[LANTERN_LIT].light.range, 0.0)
		self.assertFalse(DISPLAYS[LANTERN_DARK].HasField("light"))
		dark = [o for o in DATA.objects.values() if o.type == QUEST_OBJECT and o.displayid == LANTERN_DARK]
		self.assertTrue(all(len(o.data) > 1 and o.data[1] == LANTERN_LIT for o in dark), [o.name for o in dark])
		looks = [(o.displayid, o.data[1]) for o in DATA.objects.values() if o.type == QUEST_OBJECT and len(o.data) > 1]
		self.assertIn((LANTERN_DARK, LANTERN_LIT), looks)    # the player lights the road to Haven
		self.assertIn((LANTERN_LIT, LANTERN_DARK), looks)    # and puts the signals of the marauders out

	def test_low_levels_never_need_a_glider(self):
		up_there = {s.unitentry: s.name for s in DATA.maps[0].unitspawns if place_of(s.positionx, s.positionz)}
		objects = {s.objectentry: s.name for s in DATA.maps[0].objectspawns
			if place_of(s.location.positionx, s.location.positionz)}
		self.assertIn(ISBEL, up_there)
		for quest in DATA.quests.values():
			if quest.minlevel >= GLIDER_LEVEL:
				continue
			needed = {r.creatureid for r in quest.requirements} | {u.id for u in DATA.units.values()
				if quest.id in u.quests or quest.id in u.end_quests}
			self.assertFalse(needed & up_there.keys(), quest.name)
			self.assertFalse({r.objectid for r in quest.requirements} & objects.keys(), quest.name)

	def test_an_updraft_leads_to_every_glider_place(self):
		for name, (x, z, r) in GLIDER_PLACES.items():
			ground = min(s.location.positiony for s in DATA.maps[0].objectspawns
				if place_of(s.location.positionx, s.location.positionz) == name)
			lifts = [a for a in AREAS.values() if a.map == 0 and a.updraft_strength > 0
				and math.hypot(a.x - x, a.z - z) < r + 45.0 and a.y + a.box_y / 2 > ground + 4.0]
			self.assertTrue(lifts, name)

	def test_murrow_waits_for_her_hour(self):
		spawner, = spawns(MURROW)
		self.assertFalse(spawner.isactive or spawner.respawn or spawner.dynamic_respawn)
		callers = [t for t in DATA.triggers.values() for a in t.actions
			if a.action == SET_SPAWN_STATE and a.targetname == spawner.name and a.data[0]]
		self.assertEqual(1, len(callers))
		self.assertIn(callers[0].id, DATA.maps[0].instance_triggers)
		quest, = [q for q in DATA.quests.values() if any(r.creatureid == MURROW for r in q.requirements)]
		self.assertGreaterEqual(quest.suggestedplayers, 5)

	def test_murrow_drops_exactly_one_rare(self):
		groups = [g for entry in DATA.units[MURROW].unitlootentries for g in LOOT[entry].groups]
		rare = [g for g in groups if any(DATA.items[d.item].quality == RARE for d in g.definitions)]
		self.assertEqual(1, len(rare))
		self.assertTrue(all(DATA.items[d.item].quality == RARE and d.dropchance == 0.0 for d in rare[0].definitions))

	def test_triggers_speak_through_creatures_that_exist(self):
		names = {s.name for m in DATA.maps.values() for s in m.unitspawns}
		for trigger in DATA.triggers.values():
			for action in trigger.actions:
				if action.target == NAMED_CREATURE and action.targetname:
					self.assertIn(action.targetname, names, trigger.name)


if __name__ == "__main__":
	unittest.main()
