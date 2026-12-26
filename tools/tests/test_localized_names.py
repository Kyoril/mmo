# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards that translated texts call spells, creatures, items and places by the name these have in that
language (tools/localization/name_check.py), first the live data, then the rules on small examples.

The live check skips rather than fails when protoc or the data submodules are unavailable.
"""

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/localization"))

try:
	import google.protobuf  # noqa: F401
except ImportError:
	raise unittest.SkipTest("protobuf not installed")

import name_check  # noqa: E402
from name_check import Checker, Text  # noqa: E402


def problems(*texts, ordinary=(), mentions=()):
	"""The rules that a set of texts breaks, by their name in brackets."""
	checker = Checker(list(texts), {"ordinary_words": list(ordinary), "mentions": list(mentions)})
	return [problem[1:problem.index("]")] for problem in checker.problems()]


STRIKE = Text("spells", 1, "name", "Ruthless Strike", {"deDE": "Rücksichtsloser Schlag"})
BUFF = Text("spells", 2, "name", "Cold Blood", {"deDE": "Kaltblütigkeit"})
SMITH = Text("units", 7, "name", "Thalric Stonehammer", {"deDE": "Thalric Steinhammer"})


class LocalizedNamesTest(unittest.TestCase):
	def test_live_data_uses_the_translated_names(self):
		try:
			texts = name_check.load_texts()
		except (name_check.gamedata_schema.DecoderUnavailable, OSError) as error:
			raise unittest.SkipTest(f"data or protoc unavailable: {error}")
		found = Checker(texts, name_check.load_exceptions()).problems()
		self.assertEqual(found, [], "\n" + "\n".join(found[:40]) + "\nRules: tools/localization/name_check.py")

	def test_a_spell_text_names_another_spell_by_placeholder(self):
		def text(english, german):
			return Text("spells", 2, "description", english, {"deDE": german})
		self.assertEqual(problems(STRIKE, BUFF, text("Your $1n hits harder.", "„$1n“ trifft härter.")), [])
		self.assertEqual(problems(STRIKE, BUFF, text("Your Ruthless Strike hits harder.", "Schonungsloser Schlag trifft härter.")), ["literal"])
		self.assertEqual(problems(STRIKE, BUFF, text("Your $1n hits harder.", "Schonungsloser Schlag trifft härter.")), ["tokens"])

	def test_a_quest_uses_the_translated_name_also_declined(self):
		def quest(german):
			return Text("quests", 5, "objectivestext", "Return to Thalric Stonehammer.", {"deDE": german})
		self.assertEqual(problems(SMITH, quest("Kehrt zu Thalric Steinhammer zurück.")), [])
		self.assertEqual(problems(SMITH, quest("Ihr habt Thalric Steinhammers Dank.")), [])
		self.assertEqual(problems(SMITH, quest("Kehrt zu Thalric Stonehammer zurück.")), ["mention"])

	def test_a_part_of_a_name_counts_too(self):
		quest = Text("quests", 5, "detailstext", "Tell Stonehammer I sent you.", {"deDE": "Sagt Stonehammer, ich schicke Euch."})
		self.assertEqual(problems(SMITH, quest), ["person"])

	def test_interface_strings_about_classes_are_checked_too(self):
		hint = Text("ui", "CLASS_HINT_4", "string", "Use Ruthless Strike.", {"deDE": "Nutzt Schonungsloser Schlag."})
		self.assertEqual(problems(STRIKE, hint), ["mention"])

	def test_the_same_name_has_one_translation(self):
		self.assertEqual(problems(STRIKE, Text("spells", 3, "name", "Ruthless Strike", {"deDE": "Schonungsloser Schlag"})), ["same-name"])

	def test_german_addresses_the_player_formally(self):
		def quest(german):
			return Text("quests", 5, "detailstext", "You did well. Take your blade.", {"deDE": german})
		self.assertEqual(problems(quest("Gut gemacht. Nehmt Eure Klinge. Dies dient der Direktion.")), [])
		self.assertEqual(problems(quest("Du warst gut. Nehmt die Klinge.")), ["address"])
		self.assertEqual(problems(quest("Gut gemacht. Nimm deine Klinge.")), ["address"])

	def test_exceptions_apply_and_are_reported_when_unused(self):
		quest = Text("quests", 5, "objectivestext", "Return to Thalric Stonehammer.", {"deDE": "Kehrt zu Meister Thalric zurück."})
		row = {"text": "quests:5 objectivestext", "name": "Thalric Stonehammer", "locale": "deDE", "reason": "test"}
		self.assertEqual(problems(SMITH, quest, mentions=[row]), [])
		self.assertEqual(problems(SMITH, mentions=[row]), ["exception"])


if __name__ == "__main__":
	unittest.main()
