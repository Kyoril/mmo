#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the Hollow Choir dungeon on map 1: the three bosses of the story, their adds and seals, and the
treasure chests (docs/hollow_choir_bosses.md). Prior Wystan: test_hollow_choir_scriptorium.py.

The trigger engine itself is played by the E2E scenarios hollow_choir_oswin_encounter and
hollow_choir_boss_abilities; this holds what they do not walk through.

Skips rather than fails when protoc or the data submodules are unavailable.

	python tools/tests/test_hollow_choir_encounters_data.py
"""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402

ROOT = Path(__file__).resolve().parents[2]
CLIENT = ROOT / "data" / "client"
# Voice lines are referenced relative to the player's locale.
VOICES = CLIENT / "Locales" / "Locale_enUS"

OSWIN, MERETH, VEYR = 86, 87, 88
RISEN_NOVICE, MOURNING_CHORISTER, HOLLOW_CHORISTER = 89, 90, 91
MELEE_ATTACK = 37
GRAVE_STRIKE, GUTTERING_CANDLE, LAMENT, SILENT_PLACE, DISSONANCE, DIRGE = 251, 253, 255, 258, 260, 262
MOURNING_CHORUS, CHORAL_RESONANCE = 257, 265
TREASURE_CHEST = 47

# trigger_event
ON_SPAWN, ON_AGGRO, ON_KILLED, ON_RESET, ON_HEALTH_BELOW, ON_TIMER, ON_SUMMON_DIED, ON_INSTANCE_CREATED = 0, 2, 3, 8, 11, 22, 23, 29
# trigger_actions
YELL, SET_OBJECT_STATE, SET_SPAWN_STATE, CAST_SPELL, APPLY_AURA_ACTION, REMOVE_AURA, SET_INSTANCE_VAR = 2, 3, 4, 6, 29, 30, 31
# trigger_action_target, trigger_flags
NAMED_OBJECT, NAMED_CREATURE = 4, 5
ABORT_ON_DEATH, ONLY_IN_COMBAT = 1, 2
# spell_effects, aura_type
SCHOOL_DAMAGE, APPLY_AURA, PERSISTENT_AREA_AURA, SUMMON = 2, 6, 24, 25
PERIODIC_TRIGGER_SPELL = 9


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

	CATALOGS = {name: catalog(name + "_pb2", container, name + ".data") for name, container in (
		("maps", "Maps"), ("units", "Units"), ("spells", "Spells"), ("triggers", "Triggers"),
		("objects", "Objects"), ("sounds", "Sounds"), ("unit_loot", "UnitLoot"))}


def triggers(ids):
	return [CATALOGS["triggers"][i] for i in ids]


def unit_triggers(unit, event, *data):
	return [t for t in triggers(CATALOGS["units"][unit].triggers)
		if any(e.type == event and list(e.data)[:len(data)] == list(data) for e in t.newevents)]


def actions(rows, action):
	return [a for t in rows for a in t.actions if a.action == action]


def cast_spells(rows):
	return {a.data[0] for a in actions(rows, CAST_SPELL) + actions(rows, APPLY_AURA_ACTION)}


def instance_writes(rows):
	return {a.data[0]: a.data[1] for a in actions(rows, SET_INSTANCE_VAR)}


class BossTest(unittest.TestCase):
	def test_the_melee_ability_can_be_cast_from_melee(self):
		"""The creature AI takes a boss with mostly long-ranged spells for a caster, and the ability went missing."""
		for boss, ability in ((OSWIN, GRAVE_STRIKE), (MERETH, LAMENT), (VEYR, DIRGE)):
			with self.subTest(boss=CATALOGS["units"][boss].name):
				spells = {s.spellid: s for s in CATALOGS["units"][boss].creaturespells}
				self.assertIn(MELEE_ATTACK, spells)
				self.assertIn(ability, spells)
				self.assertEqual(0, spells[ability].minrange)
				self.assertTrue(0 < spells[ability].maxrange <= 5, spells[ability].maxrange)
				self.assertGreater(spells[ability].mincooldown, 0)
				self.assertEqual([], [i for i, s in spells.items() if s.maxrange > 10])
				self.assertIn(boss, [s.unitentry for s in CATALOGS["maps"][1].unitspawns if s.isactive])

	def test_timed_abilities_run_in_combat_only(self):
		for boss, ability in ((OSWIN, GUTTERING_CANDLE), (MERETH, SILENT_PLACE), (VEYR, DISSONANCE)):
			with self.subTest(boss=CATALOGS["units"][boss].name):
				rows = [t for t in unit_triggers(boss, ON_TIMER) if ability in cast_spells([t])]
				self.assertTrue(rows, f"no timer casts {ability}")
				for trigger in rows:
					self.assertEqual(ABORT_ON_DEATH | ONLY_IN_COMBAT, trigger.flags, trigger.name)

	def test_zones_and_the_dirge_hurt(self):
		for spell_id, kind in ((GUTTERING_CANDLE, PERSISTENT_AREA_AURA), (SILENT_PLACE, PERSISTENT_AREA_AURA),
				(DISSONANCE, PERSISTENT_AREA_AURA), (DIRGE, APPLY_AURA)):
			spell = CATALOGS["spells"][spell_id]
			with self.subTest(spell=spell.name):
				effect, = spell.effects
				self.assertEqual(kind, effect.type)
				if kind == APPLY_AURA:
					self.assertEqual(PERIODIC_TRIGGER_SPELL, effect.aura)
				else:
					self.assertGreater(effect.radius, 0)
				self.assertTrue(0 < effect.amplitude <= spell.duration, "it has to tick before it ends")
				self.assertIn(SCHOOL_DAMAGE, [e.type for e in CATALOGS["spells"][effect.triggerspell].effects])


class AddsTest(unittest.TestCase):
	def assert_summons(self, boss, health, unit, count):
		rows = unit_triggers(boss, ON_HEALTH_BELOW, health)
		summons = [(e.summonunit, e.basepoints) for i in cast_spells(rows) for e in CATALOGS["spells"][i].effects if e.type == SUMMON]
		self.assertEqual([(unit, count)], summons, f"at {health} %")

	def test_mereth_is_shielded_while_her_choristers_live(self):
		for health in (65, 30):
			self.assert_summons(MERETH, health, MOURNING_CHORISTER, 2)
			self.assertIn(MOURNING_CHORUS, cast_spells(unit_triggers(MERETH, ON_HEALTH_BELOW, health)))
		broken, = unit_triggers(MERETH, ON_SUMMON_DIED)
		from triggers_pb2 import TriggerFunction
		condition = broken.condition
		self.assertEqual(("LivingCreatureCount", [MOURNING_CHORISTER], 0),
			(TriggerFunction.Name(condition.leftfunction), list(condition.leftfunctiondata), condition.rightlong))
		for rows in ([broken], unit_triggers(MERETH, ON_RESET)):
			self.assertIn(MOURNING_CHORUS, [a.data[0] for a in actions(rows, REMOVE_AURA)])

	def test_veyr_is_carried_by_his_choir(self):
		for health in (60, 30):
			self.assert_summons(VEYR, health, HOLLOW_CHORISTER, 2)
		for event in (ON_SPAWN, ON_TIMER):
			sung = [a for a in actions(unit_triggers(HOLLOW_CHORISTER, event), APPLY_AURA_ACTION) if a.data[0] == CHORAL_RESONANCE]
			self.assertEqual([(NAMED_CREATURE, "HollowChoir_Veyr")], [(a.target, a.targetname) for a in sung], event)
		self.assertIn("HollowChoir_Veyr", [s.name for s in CATALOGS["maps"][1].unitspawns])

	def test_adds_do_not_outlive_the_fight(self):
		for boss, add in ((OSWIN, RISEN_NOVICE), (MERETH, MOURNING_CHORISTER), (VEYR, HOLLOW_CHORISTER)):
			with self.subTest(add=CATALOGS["units"][add].name):
				leaves, = [t for t in unit_triggers(add, ON_TIMER) if any(a.action == 21 for a in t.actions)]
				variable = leaves.condition.leftfunctiondata[0]
				self.assertEqual(1, leaves.condition.rightlong)
				for event in (ON_KILLED, ON_RESET):
					self.assertEqual(1, instance_writes(unit_triggers(boss, event)).get(variable), event)
				self.assertEqual(0, instance_writes(unit_triggers(boss, ON_AGGRO)).get(variable), "or the next adds leave at once")


class SealAndVoiceTest(unittest.TestCase):
	def test_mereths_death_opens_every_seal_to_the_apse(self):
		seals = [s for s in CATALOGS["maps"][1].objectspawns if s.name.startswith("HollowChoir_G2_")]
		self.assertGreaterEqual(len(seals), 5, "stair, arches and corridor")
		self.assertTrue(all(s.state == 0 for s in seals))
		opened = actions(unit_triggers(MERETH, ON_KILLED), SET_OBJECT_STATE)
		self.assertEqual({(s.name, 1) for s in seals}, {(a.targetname, a.data[0]) for a in opened if a.target == NAMED_OBJECT})

	def test_boss_yells_are_voiced(self):
		for boss in (OSWIN, MERETH, VEYR):
			with self.subTest(boss=CATALOGS["units"][boss].name):
				for event in (ON_AGGRO, ON_HEALTH_BELOW, ON_KILLED):
					yells = actions(unit_triggers(boss, event), YELL)
					self.assertTrue(yells, f"silent on event {event}")
					for yell in yells:
						self.assertTrue(yell.data and yell.data[0] in CATALOGS["sounds"], list(yell.texts))
						files = CATALOGS["sounds"][yell.data[0]].files
						self.assertTrue(files and all((VOICES / f).is_file() for f in files), list(files))

	def test_veyr_answers_mereths_death(self):
		taunt = [a for a in actions(unit_triggers(MERETH, ON_KILLED), YELL) if a.target == NAMED_CREATURE]
		self.assertEqual(["HollowChoir_Veyr"], [a.targetname for a in taunt])


class TreasureChestTest(unittest.TestCase):
	def test_every_chest_is_left_to_chance(self):
		"""A new instance rolls each chest on its own; a spawner which is active by itself skips the roll."""
		chests = {s.name: s for s in CATALOGS["maps"][1].objectspawns if s.objectentry == TREASURE_CHEST}
		self.assertGreaterEqual(len(chests), 3)
		self.assertTrue(all(not s.isactive and s.state == 0 for s in chests.values()), "inactive and closed")
		activated = []
		for trigger in triggers(CATALOGS["maps"][1].instance_triggers):
			if [e.type for e in trigger.newevents] != [ON_INSTANCE_CREATED]:
				continue
			for action in trigger.actions:
				if action.action == SET_SPAWN_STATE and action.targetname in chests:
					self.assertEqual((NAMED_OBJECT, [1]), (action.target, list(action.data)), trigger.name)
					self.assertTrue(0 < trigger.probability < 100, trigger.name)
					activated.append(action.targetname)
		self.assertEqual(sorted(chests), sorted(activated))

	def test_a_chest_is_unlocked_and_holds_something(self):
		chest = CATALOGS["objects"][TREASURE_CHEST]
		self.assertEqual((0, 0), (chest.type, chest.data[0]), "a chest without a lock")
		self.assertTrue(chest.objectlootentries)
		for table in chest.objectlootentries:
			# World objects take their loot modules from the unit loot tables.
			self.assertTrue(any(group.definitions for group in CATALOGS["unit_loot"][table].groups), table)


if __name__ == "__main__":
	unittest.main()
