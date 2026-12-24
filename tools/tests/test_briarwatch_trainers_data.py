#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the class trainers of the Briarwatch camp (u70-u74), the Barrowfront camp (u75-u79) and Haven
(u111-u115), and the clothes of the people of Alestia who used to stand around in their skin.

Checked against the editor data:

* everybody wears an outfit of their own that covers body, legs and feet, and a hair style that exists;
* players of the trainer's class can train, reset their talents and read on, everybody else gets a
  menu of their own, and no sub page is a dead end;
* a Briarwatch trainer greets approaching players of the own class only, now and then, one greeting at a time,
  never in combat, and turns back to the spawn facing after the longest line has been spoken;
* every line exists in every language, and the greetings as a voice file too.

Skips rather than fails when protoc or the data submodules are unavailable.

	python -m unittest tools.tests.test_briarwatch_trainers_data -v
"""

import importlib
import sys
import unittest
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(ROOT / "tools" / "sfx_gen" / "recipes"))
import briarwatch_trainers as recipe  # noqa: E402
import world_fixtures  # noqa: F401,E402

# unit -> (class condition, folder of the voice files)
TRAINERS = {70: (2, "SerahWren"), 71: (1, "CorenAshfield"), 72: (3, "AlmiraDeene"), 73: (4, "VeslinMarr"),
	74: (11, "JorenSlate")}
# unit -> class condition, everybody who teaches the same way
CLASS_CONDITIONS = {**{unit: condition for unit, (condition, _) in TRAINERS.items()},
	75: 2, 76: 1, 77: 3, 78: 4, 79: 11, 111: 1, 112: 2, 113: 3, 114: 4, 115: 11}
# the bodies the item displays name: human woman and human man
WOMAN, MAN = 7, 8
HUMAN_MODEL = {70: WOMAN, 71: MAN, 72: WOMAN, 73: MAN, 74: MAN,
	52: WOMAN, 53: MAN, 68: WOMAN,
	64: MAN, 65: WOMAN, 69: MAN, 75: WOMAN, 76: MAN, 77: WOMAN, 78: WOMAN, 79: MAN,
	111: MAN, 112: WOMAN, 113: WOMAN, 114: MAN, 115: WOMAN,
	9: WOMAN, 12: WOMAN, 22: MAN, 25: MAN, 38: WOMAN, 42: MAN, 57: MAN, 60: MAN, 62: MAN, 63: WOMAN, 80: WOMAN,
	121: WOMAN, 129: MAN, 141: MAN, 145: MAN, 215: MAN}
# units that come as men and women, each with a look of the own body
MIXED_UNITS = (130, 140, 146, 210)
# the values of "Hair Style" (option 1) in HumanFemale.char and HumanMale.char; an unknown one leaves the head bald
HAIR_STYLES = {WOMAN: {1, 2, 6, 8, 11, 12, 13}, MAN: {1, 2, 5, 6, 7}}
LOCALES = {1: "deDE", 2: "enUS", 3: "frFR", 4: "ruRU"}
OPTION_TRAINER, OPTION_MENU, OPTION_TRIGGER = 2, 3, 4
EVENT_GOSSIP_ACTION, EVENT_PLAYER_APPROACH = 17, 30
SAY, DELAY, RANDOM_TRIGGER, PLAY_EMOTE, TURN = 1, 7, 39, 43, 44
TOWARDS_PLAYER, SPAWN_FACING = 0, 1
FLAG_ABORT_ON_OWNER_DEATH, FLAG_ONLY_ONE_INSTANCE = 1, 4
FUNCTION_IS_IN_COMBAT, FUNCTION_PLAYER_CONDITION, CONDITION_AND = 5, 16, 4
RESET_TALENTS_SPELL = 199


class BriarwatchTrainersDataTest(unittest.TestCase):
	@classmethod
	def setUpClass(cls):
		sys.path.insert(0, str(ROOT / "tools" / "attributes"))
		try:
			import data_io
			tables = dict(data_io.read_all())
		except (ImportError, FileNotFoundError, OSError, SystemExit) as exc:
			raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
		finally:
			sys.path.pop(0)
		if not tables.get("units"):
			raise unittest.SkipTest("data submodules not checked out")
		for name in ("units", "model_data", "gossip_menus", "triggers", "sounds", "emotes"):
			setattr(cls, name, {entry.id: entry for entry in tables[name].entry})

	def assert_localized(self, message, field):
		texts = {entry.locale: entry.value for entry in getattr(message, field + "_loc")}
		self.assertTrue(all(texts.get(locale) for locale in LOCALES), texts)

	def greeting(self, unit_id):
		greetings = [self.triggers[t] for t in self.units[unit_id].triggers
			if any(e.type == EVENT_PLAYER_APPROACH for e in self.triggers[t].newevents)]
		self.assertEqual(1, len(greetings))
		return greetings[0]

	def test_people_are_dressed_and_told_apart(self):
		displays_module = importlib.import_module("item_display_pb2")
		table = {entry.id: entry for entry in displays_module.ItemDisplayData.FromString(
			(ROOT / "data/editor/data/item_displays.data").read_bytes()).entry}
		looks = []
		for unit_id, body in HUMAN_MODEL.items():
			unit = self.units[unit_id]
			self.assertEqual(unit.maleModel, unit.femaleModel, unit.name)
			looks.append((unit, unit.maleModel, body))
		for unit_id in MIXED_UNITS:
			unit = self.units[unit_id]
			self.assertTrue(unit.random_gender, unit.name)
			looks += [(unit, unit.maleModel, MAN), (unit, unit.femaleModel, WOMAN)]
		outfits = set()
		for unit, model_id, body in looks:
			model = self.model_data[model_id]
			self.assertEqual(body == WOMAN, "HumanFemale" in model.filename, unit.name)
			displays = tuple(model.item_displays)
			self.assertTrue(displays, unit.name)
			self.assertIn(model.customizationProperties[1], HAIR_STYLES[body], unit.name)
			# Body, legs and feet are covered: the bare part is hidden or wears the cloth itself
			covered = set()
			for display in displays:
				for variant in table[display].variants:
					if variant.model in (0, body):
						covered.update(variant.hidden_by_name, variant.material_overrides, (layer.sub_entity for layer in variant.material_layers))
			self.assertLessEqual({"Naked_Body", "Naked_Legs"}, covered, unit.name)
			self.assertTrue({"Naked_Feet", "Naked_Boots"} & covered, unit.name)
			outfits.add(displays)
		self.assertEqual(len(HUMAN_MODEL) + len(MIXED_UNITS), len(outfits))
		# The chandler at his stall and the one on the quay are the same man
		self.assertEqual(self.units[144].maleModel, self.units[145].maleModel)

	def test_dialogue(self):
		for unit_id, condition in CLASS_CONDITIONS.items():
			with self.subTest(unit=self.units[unit_id].name):
				own, other = (self.gossip_menus[m] for m in self.units[unit_id].gossip_menus)
				# The first menu whose condition holds is shown, so the open one has to come last
				self.assertEqual((condition, 0), (own.conditionId, other.conditionId))
				self.assertTrue(own.show_quests and other.show_quests)
				self.assertTrue(any(o.action_type == OPTION_TRAINER and o.conditionId == condition for o in own.options))

				resets = [o.id for o in own.options if o.action_type == OPTION_TRIGGER]
				self.assertEqual(1, len(resets))
				self.assertTrue(any(list(e.data) == [own.id, resets[0]] and e.type == EVENT_GOSSIP_ACTION
					and any(a.data and a.data[0] == RESET_TALENTS_SPELL for a in self.triggers[t].actions)
					for t in self.units[unit_id].triggers for e in self.triggers[t].newevents))

				pages, queue = {}, [own.id, other.id]
				while queue:
					menu = self.gossip_menus[queue.pop()]
					if menu.id in pages:
						continue
					pages[menu.id] = menu
					self.assert_localized(menu, "text")
					self.assertTrue(menu.options)
					for option in menu.options:
						self.assert_localized(option, "text")
						if option.action_type == OPTION_MENU:
							queue.append(option.action_param)
				self.assertGreaterEqual(len(pages), 4)

	def test_greeting(self):
		for unit_id, (condition, folder) in TRAINERS.items():
			with self.subTest(unit=self.units[unit_id].name):
				trigger = self.greeting(unit_id)
				self.assertEqual(FLAG_ABORT_ON_OWNER_DEATH | FLAG_ONLY_ONE_INSTANCE, trigger.flags)
				self.assertTrue(0 < trigger.probability <= 50)

				check = trigger.condition
				self.assertEqual(CONDITION_AND, check.type)
				self.assertEqual((FUNCTION_PLAYER_CONDITION, [condition], 1),
					(check.leftcondition.leftfunction, list(check.leftcondition.leftfunctiondata), check.leftcondition.rightlong))
				self.assertEqual((FUNCTION_IS_IN_COMBAT, 0), (check.rightcondition.leftfunction, check.rightcondition.rightlong))

				actions = [a for a in trigger.actions if a.action != DELAY]
				self.assertEqual([TURN, PLAY_EMOTE, RANDOM_TRIGGER, TURN, TURN], [a.action for a in actions])
				self.assertEqual([TOWARDS_PLAYER, SPAWN_FACING, SPAWN_FACING],
					[a.data[0] for a in actions if a.action == TURN])
				self.assertEqual("Wave", self.emotes[actions[1].data[0]].name)

				order = list(trigger.actions)
				speech = next(i for i, a in enumerate(order) if a.action == RANDOM_TRIGGER)
				self.assertEqual((DELAY, TURN), (order[speech + 1].action, order[speech + 2].action))
				self.assertEqual(2, len(order[speech].data))
				for number, line_id in enumerate(order[speech].data, 1):
					line = self.triggers[line_id]
					self.assertEqual(100, line.probability)
					say, = line.actions
					self.assertEqual(SAY, say.action)
					spoken = recipe.LINES[(folder, number)]
					self.assertEqual(spoken["enUS"], say.texts[0])
					self.assertEqual({k: spoken[v] for k, v in LOCALES.items()}, {t.locale: t.value for t in say.texts_loc})

					sound_file, = self.sounds[say.data[0]].files
					self.assertEqual(recipe.sound_file(folder, number), sound_file)
					for locale in LOCALES.values():
						path = ROOT / recipe.target_path(locale, folder, number)
						self.assertTrue(path.is_file(), path)
						with wave.open(str(path)) as clip:
							seconds = clip.getnframes() / clip.getframerate()
						self.assertLess(1000 * seconds, order[speech + 1].data[0], path)


if __name__ == "__main__":
	unittest.main()
