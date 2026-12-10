#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the quests of the valley's south way (110-120), the level 5-7 road through the woods,
past the backwater and across Old Tam's ferry (docs/valley-south-path.md,
docs/superpowers/specs/2026-12-08-falwyn-valley-concept-design.md).

Checked against the editor data:

* every quest has a giver (or a starting item) and an ender, both spawned on map 0;
* every quest rewards character XP and class XP, and nothing it rewards or asks for is grey;
* every text exists in every locale (deDE in the Ihr form, enGB);
* at most half of the quests are a plain "kill X" or "collect X";
* the way stands on its own: no quest needs one of the north way;
* quest XP plus the kills the quests ask for carry a character from level 5 to level 7, and not
  past level 8;
* the last quest sends the player to the ferry and Old Tam.

Skips rather than fails when protoc or the data submodules are unavailable.

	python -m unittest tools.tests.test_valley_south_data -v
"""

import importlib
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402

QUESTS = range(110, 121)
LOCALES = (1, 2)                                    # deDE, enGB (base text is English)
QUALITY_POOR = 0
FLAG_AUTO_REWARDED = 0x20
# Quests of the north way (King's Road, Briarwatch camp, Mirewater) and the bridge entry to the
# west bank: the south way must not depend on any of them.
NORTH_WAY = set(range(25, 31)) | {39, 41} | set(range(42, 48)) | {54, 55, 78, 79}
OLD_TAM = 139
BERRIN, ESCORT_QUEST, LANTERN = 203, 112, 43
CORPSE_DECAY_MS = 180000                            # creature_ai_death_state.cpp, looted corpse
EVENT_ON_TIMER, FUNCTION_QUEST_STATUS = 22, 14
ACTION_MOVE_TO, ACTION_CLEAR_FOLLOW = 8, 36
CONDITION_INTEGER, CONDITION_AND, CONDITION_OR = 1, 4, 5
NO_PLAYER, REWARDED, COMPLETE, UNAVAILABLE, INCOMPLETE, AVAILABLE, FAILED = -1, 0, 1, 2, 3, 4, 5
START_LEVEL, END_LEVEL = 5, 7
# Quest texts players read; each must carry every locale.
TEXT_FIELDS = ("name", "detailstext", "objectivestext", "offerrewardtext", "requestitemstext")


def quest_status_condition_holds(condition, quest_id, status):
	"""Evaluates a trigger condition built from QuestStatus(quest_id) comparisons, And and Or."""
	if condition.type == CONDITION_AND:
		return (quest_status_condition_holds(condition.leftcondition, quest_id, status)
			and quest_status_condition_holds(condition.rightcondition, quest_id, status))
	if condition.type == CONDITION_OR:
		return (quest_status_condition_holds(condition.leftcondition, quest_id, status)
			or quest_status_condition_holds(condition.rightcondition, quest_id, status))
	assert condition.type == CONDITION_INTEGER and condition.leftfunction == FUNCTION_QUEST_STATUS, condition
	assert list(condition.leftfunctiondata) == [quest_id], condition
	right = condition.rightlong
	return {0: status == right, 1: status != right, 2: status > right, 3: status >= right,
		4: status < right, 5: status <= right}[condition.operator]


def localized(message, field):
	return {entry.locale: entry.value for entry in getattr(message, field + "_loc")}


class ValleySouthDataTest(unittest.TestCase):
	@classmethod
	def setUpClass(cls):
		try:
			from worldkit.data import load_game_data
			cls.data = load_game_data()
		except (FileNotFoundError, OSError, SystemExit) as exc:
			raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
		from worldkit.paths import data_dir
		classes = importlib.import_module("classes_pb2").Classes()
		classes.ParseFromString((data_dir() / "classes.data").read_bytes())
		cls.classes = list(classes.entry)
		cls.map0 = cls.data.maps[0]
		cls.spawned_units = {spawn.unitentry for spawn in cls.map0.unitspawns}
		cls.spawned_objects = {spawn.objectentry for spawn in cls.map0.objectspawns}

	def quest(self, quest_id):
		self.assertIn(quest_id, self.data.quests, f"quest {quest_id} is missing")
		return self.data.quests[quest_id]

	def givers(self, quest_id):
		units = [uid for uid, unit in self.data.units.items() if quest_id in unit.quests]
		objects = [oid for oid, obj in self.data.objects.items() if quest_id in obj.quests]
		return units, objects

	def enders(self, quest_id):
		units = [uid for uid, unit in self.data.units.items() if quest_id in unit.end_quests]
		objects = [oid for oid, obj in self.data.objects.items() if quest_id in obj.end_quests]
		return units, objects

	# ---- reachability -----------------------------------------------------------------------

	def test_every_quest_has_a_giver_and_an_ender_on_map_0(self):
		starting_items = {item.questentry for item in self.data.items.values() if item.questentry}
		for quest_id in QUESTS:
			with self.subTest(quest=quest_id):
				self.quest(quest_id)
				giver_units, giver_objects = self.givers(quest_id)
				self.assertTrue(giver_units or giver_objects or quest_id in starting_items, "no giver and no starting item")
				ender_units, ender_objects = self.enders(quest_id)
				self.assertTrue(ender_units or ender_objects, "no one ends the quest")
				self.assertFalse(self.quest(quest_id).flags & FLAG_AUTO_REWARDED, "AutoRewarded skips the turn-in")
				for unit_id in giver_units + ender_units:
					self.assertIn(unit_id, self.spawned_units, f"unit {unit_id} is not spawned on map 0")
				for object_id in giver_objects + ender_objects:
					self.assertIn(object_id, self.spawned_objects, f"object {object_id} is not spawned on map 0")

	def test_no_quest_needs_the_north_way(self):
		for quest_id in QUESTS:
			with self.subTest(quest=quest_id):
				self.assertNotIn(self.quest(quest_id).prevquestid, NORTH_WAY)

	def test_the_last_quest_ends_at_old_tam(self):
		last = max(QUESTS)
		ender_units, _ = self.enders(last)
		self.assertEqual(ender_units, [OLD_TAM])

	# ---- rewards ----------------------------------------------------------------------------

	def test_every_quest_rewards_character_and_class_xp(self):
		for quest_id in QUESTS:
			with self.subTest(quest=quest_id):
				quest = self.quest(quest_id)
				self.assertGreater(quest.rewardxp, 0)
				self.assertGreater(quest.rewardclassxp, 0)

	def test_nothing_rewarded_or_asked_for_is_grey(self):
		for quest_id in QUESTS:
			quest = self.quest(quest_id)
			item_ids = [r.itemid for r in quest.rewarditems] + [r.itemid for r in quest.rewarditemschoice]
			item_ids += [r.itemid for r in quest.requirements if r.itemid]
			if quest.srcitemid:
				item_ids.append(quest.srcitemid)
			for item_id in item_ids:
				with self.subTest(quest=quest_id, item=item_id):
					self.assertIn(item_id, self.data.items)
					self.assertNotEqual(self.data.items[item_id].quality, QUALITY_POOR)

	def test_xp_carries_a_character_from_level_5_to_7(self):
		curve = list(self.classes[0].xpToNextLevel)
		for entry in self.classes:
			self.assertEqual(list(entry.xpToNextLevel), curve, "every class should share the curve")
		needed = sum(curve[level - 1] for level in range(START_LEVEL, END_LEVEL))
		ceiling = needed + curve[END_LEVEL - 1]     # still short of level 8
		quest_xp = sum(self.quest(quest_id).rewardxp for quest_id in QUESTS)
		kill_xp = 0.0
		for quest_id in QUESTS:
			for requirement in self.quest(quest_id).requirements:
				if requirement.creatureid and requirement.creatureid in self.data.units:
					unit = self.data.units[requirement.creatureid]
					kill_xp += requirement.creaturecount * (unit.minlevelxp + unit.maxlevelxp) / 2.0
		total = quest_xp + kill_xp
		self.assertGreaterEqual(total, needed, f"{total:.0f} xp does not reach level {END_LEVEL} ({needed} needed)")
		self.assertLess(total, ceiling, f"{total:.0f} xp reaches level {END_LEVEL + 1}")

	# ---- variety and texts ------------------------------------------------------------------

	def is_plain_kill_or_collect(self, quest):
		"""A quest whose objectives are only kills, or only items, with nothing else to do: no
		object to use, no quest item to use, no event an object starts."""
		requirements = list(quest.requirements)
		if not requirements or quest.srcitemid:
			return False
		if any(r.objectid for r in requirements):
			return False
		if any(obj.requiredquest == quest.id and obj.triggers for obj in self.data.objects.values()):
			return False
		kills = all(r.creatureid and not r.itemid for r in requirements)
		items = all(r.itemid and not r.creatureid for r in requirements)
		return kills or items

	def test_at_most_half_are_plain_kill_or_collect(self):
		plain = [quest_id for quest_id in QUESTS if self.is_plain_kill_or_collect(self.quest(quest_id))]
		self.assertLessEqual(len(plain) * 2, len(QUESTS), f"plain kill/collect quests: {plain}")

	def test_every_text_is_localized(self):
		for quest_id in QUESTS:
			quest = self.quest(quest_id)
			for field in TEXT_FIELDS:
				base = getattr(quest, field)
				if not base:
					continue
				texts = localized(quest, field)
				for locale in LOCALES:
					with self.subTest(quest=quest_id, field=field, locale=locale):
						self.assertTrue(texts.get(locale, "").strip(), "missing translation")
			for requirement in quest.requirements:
				if requirement.text:
					texts = localized(requirement, "text")
					for locale in LOCALES:
						with self.subTest(quest=quest_id, requirement=requirement.text, locale=locale):
							self.assertTrue(texts.get(locale, "").strip(), "missing translation")

	def test_german_uses_ihr_not_du(self):
		informal = (" du ", " dich ", " dir ", " dein", "Du ", "Dich ", "Dir ", "Dein")
		for quest_id in QUESTS:
			quest = self.quest(quest_id)
			for field in TEXT_FIELDS:
				german = " " + localized(quest, field).get(1, "") + " "
				for word in informal:
					with self.subTest(quest=quest_id, field=field, word=word.strip()):
						self.assertNotIn(word, german)


	# ---- the escort and the lantern recover for the next player -------------------------------

	def test_an_abandoned_escort_sends_berrin_home(self):
		watchdogs = [self.data.triggers[t] for t in self.data.units[BERRIN].triggers
			if t in self.data.triggers and any(e.type == EVENT_ON_TIMER for e in self.data.triggers[t].newevents)]
		self.assertTrue(watchdogs, "Berrin needs an OnTimer trigger that notices an abandoned escort")
		watchdog = watchdogs[0]
		# QuestStatus is the escorted player's status, or -1 while Berrin follows nobody
		fires = {status: quest_status_condition_holds(watchdog.condition, ESCORT_QUEST, status)
			for status in (NO_PLAYER, REWARDED, COMPLETE, UNAVAILABLE, INCOMPLETE, AVAILABLE, FAILED)}
		self.assertEqual(fires, {NO_PLAYER: False, REWARDED: False, COMPLETE: False, INCOMPLETE: False,
			UNAVAILABLE: True, AVAILABLE: True, FAILED: True}, "give up exactly when q112 left the log")
		actions = [action.action for action in watchdog.actions]
		self.assertIn(ACTION_CLEAR_FOLLOW, actions)
		self.assertIn(ACTION_MOVE_TO, actions)

	def test_the_lantern_waits_for_the_last_crakes_corpse(self):
		lanterns = [spawn for spawn in self.map0.objectspawns if spawn.objectentry == LANTERN]
		self.assertEqual(len(lanterns), 1)
		# Crake spawns only once his last corpse is gone; a lantern lit before that brings no Crake.
		self.assertGreater(int(lanterns[0].respawndelay), CORPSE_DECAY_MS)


class WestBankFromTheFerryTest(unittest.TestCase):
	"""The south way's second entry to the west bank: Old Tam sends a ferry arrival on to the
	Wainbrooks, and the Haven Road (q79-q92) stands open to someone who never took the bridge
	quest q78."""

	@classmethod
	def setUpClass(cls):
		ValleySouthDataTest.setUpClass.__func__(cls)

	quest = ValleySouthDataTest.quest
	givers = ValleySouthDataTest.givers
	enders = ValleySouthDataTest.enders

	def entry_quests(self):
		return [quest_id for quest_id in self.data.quests
			if OLD_TAM in self.givers(quest_id)[0] and set(self.enders(quest_id)[0]) & WAINBROOKS]

	def test_old_tam_sends_the_south_way_on_to_the_wainbrooks(self):
		entries = self.entry_quests()
		self.assertTrue(entries, "no quest from Old Tam ends at the Wainbrooks")
		for quest_id in entries:
			quest = self.quest(quest_id)
			with self.subTest(quest=quest_id):
				self.assertEqual(quest.prevquestid, LAST_SOUTH_QUEST, "it follows the eel delivery")
				self.assertGreater(quest.rewardxp, 0)
				self.assertGreater(quest.rewardclassxp, 0)
				for field in TEXT_FIELDS:
					if getattr(quest, field):
						texts = localized(quest, field)
						for locale in LOCALES:
							self.assertTrue(texts.get(locale, "").strip(), f"{field} misses locale {locale}")

	def reachable_without_the_bridge(self):
		"""Quests a character can accept who walked the south way and never took q78."""
		starting_items = {item.questentry for item in self.data.items.values() if item.questentry}
		spawned = {spawn.unitentry for spawn in self.data.maps[0].unitspawns}
		predecessors = {}
		for quest in self.data.quests.values():
			if quest.nextquestid:
				predecessors.setdefault(quest.nextquestid, set()).add(quest.id)
		reachable = set()
		changed = True
		while changed:
			changed = False
			for quest_id, quest in self.data.quests.items():
				if quest_id in reachable or quest_id in NORTH_WAY:
					continue
				has_giver = quest_id in starting_items or set(self.givers(quest_id)[0]) & spawned
				prev_done = not quest.prevquestid or quest.prevquestid in reachable
				back_done = quest_id not in predecessors or predecessors[quest_id] & reachable
				if has_giver and prev_done and back_done:
					reachable.add(quest_id)
					changed = True
		return reachable

	def test_the_haven_road_opens_without_the_bridge_quest(self):
		reachable = self.reachable_without_the_bridge()
		for quest_id in HAVEN_ROAD:
			if quest_id in STAYS_AT_THE_INN:
				continue
			with self.subTest(quest=quest_id):
				self.assertIn(quest_id, reachable)
		for quest_id in self.entry_quests():
			self.assertIn(quest_id, reachable, f"entry quest {quest_id} cannot be taken")

	def test_lamps_turn_in_at_the_wainbrooks_from_either_side(self):
		enders = self.enders(LAMPS)[0]
		farm = [spawn for spawn in self.data.maps[0].unitspawns
			if spawn.unitentry in enders and spawn.name.startswith("Wainbrook Farm")]
		self.assertTrue(farm, f"q{LAMPS} is not handed in at Wainbrook Farm")
		self.assertFalse(self.quest(LAMPS).prevquestid, f"q{LAMPS} must not need a quest of either way")


WAINBROOKS = {132, 133}                             # Farmer Odell, Goodwife Hesper
LAST_SOUTH_QUEST = 120
HAVEN_ROAD = range(79, 93)
STAYS_AT_THE_INN = {79, 81}                         # follow q78 at the Crossroads Inn by design
LAMPS = 80


if __name__ == "__main__":
	unittest.main()
