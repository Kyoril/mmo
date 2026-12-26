#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Tests for tools/data_diff: readable differences of the game data and the git drivers."""

import os
import subprocess
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(REPO_ROOT, "tools", "data_diff"))

try:
	import google.protobuf  # noqa: F401
except ImportError:
	raise unittest.SkipTest("protobuf not installed")

import gamedata  # noqa: E402
import gamedata_diff  # noqa: E402
import gamedata_schema  # noqa: E402
from gamedata_facts import World  # noqa: E402

try:
	DECODER = gamedata_schema.open_decoder()
except gamedata_schema.DecoderUnavailable:
	DECODER = None


def container(stem, *rows):
	"""A decoded data file from dicts; nested messages are dicts, repeated ones lists of dicts."""
	message = DECODER._message_class(stem)()
	def fill(target, values):
		for key, value in values.items():
			if isinstance(value, dict):
				fill(getattr(target, key), value)
			elif isinstance(value, list) and value and isinstance(value[0], dict):
				for item in value:
					fill(getattr(target, key).add(), item)
			elif isinstance(value, list):
				getattr(target, key).extend(value)
			else:
				setattr(target, key, value)
	for row in rows:
		fill(message.entry.add(), row)
	return message


def world(**files):
	return World(files.get, gamedata_schema.Enums())


def spell(**values):
	return dict({"id": 1, "name": "Fireball", "rank": 1, "casttime": 2500, "cooldown": 0}, **values)


class Schema(unittest.TestCase):
	def test_parse_enum(self):
		source = "namespace a { enum Type { X }; }\nnamespace b\n{\n enum Type : uint8 { // No, not this\n One, /* c, d */ Ten = 0x0a, NextOne, Count_, Invalid_ = Count_ }; }"
		self.assertEqual(gamedata_schema.parse_enum(source, "b"), {0: "One", 10: "Ten", 11: "NextOne"})

	def test_the_real_headers_are_understood(self):
		enums = gamedata_schema.Enums()
		self.assertEqual(enums.name("effect", 2), "School Damage")
		self.assertEqual(enums.name("aura", 11), "Mod Stat")
		self.assertEqual(enums.name("power", 1), "Rage")
		self.assertEqual(enums.name("quality", 3), "Rare")
		self.assertEqual(enums.name("aura", 60000), "#60000")

	def test_data_stem_of_the_copies_git_makes(self):
		known = {"items", "loot", "item_loot"}
		self.assertEqual(gamedata_schema.data_stem("data/items.data", known), "items")
		self.assertEqual(gamedata_schema.data_stem("/tmp/git-blob-x1/item_loot.data", known), "item_loot")
		self.assertEqual(gamedata_schema.data_stem("C:/T/aB3xY9_item_loot.data", known), "item_loot")
		self.assertIsNone(gamedata_schema.data_stem("x/other.data", known))


@unittest.skipUnless(DECODER, "no protobuf compiler")
class Differences(unittest.TestCase):
	def text(self, old, new, stem="spells", **options):
		return gamedata_diff.render(gamedata_diff.compare(old, new, {stem}), **options)

	def test_values_are_named_and_converted(self):
		old = world(spells=container("spells", spell()))
		new = world(spells=container("spells", spell(casttime=3000, cooldown=8000)))
		text = self.text(old, new)
		self.assertIn("Fireball (Rank 1)", text)
		self.assertIn("Cast time: 2.5 s -> 3 s", text)
		self.assertIn("Cooldown: none -> 8 s", text)

	def test_a_tooltip_names_spells_like_the_client(self):
		old = world(spells=container("spells", spell(description="Fireball burns.")))
		self.assertNotIn("ooltip", self.text(old, world(spells=container("spells", spell(description="$n burns.")))))
		self.assertIn("ooltip", self.text(old, world(spells=container("spells", spell(description="$n hurts.")))))

	def test_only_the_changed_part_of_an_effect(self):
		effect = {"index": 0, "type": 2, "basepoints": 9, "basedice": 1, "diesides": 6, "powerbonusfactor": 0.4}
		old = world(spells=container("spells", spell(effects=[effect])))
		new = world(spells=container("spells", spell(effects=[dict(effect, basepoints=14)])))
		self.assertIn("Effect School Damage: 10 to 15 -> 15 to 20", self.text(old, new))

	def test_each_side_uses_its_own_names(self):
		def side(attribute, value):
			return world(attributes=container("attributes", {"id": 3, "name": attribute}),
				items=container("items", {"id": 5, "name": "Ring", "stats": [{"type": 67, "value": value}]}))
		self.assertIn("Stats: +2 Stamina -> +4 Fervor", self.text(side("Stamina", 2), side("Fervor", 4), "items"))
		# A rename alone is no change of the item.
		self.assertEqual(self.text(side("Stamina", 2), side("Fervor", 2), "items"), "")

	def test_a_shared_change_is_one_line(self):
		names = ["Bolt", "Nova", "Ward", "Blast"]
		def side(cooldown):
			return world(spells=container("spells", *(spell(id=i + 1, name=name, rank=0, cooldown=cooldown) for i, name in enumerate(names))))
		text = self.text(side(8000), side(6000), max_names=3)
		self.assertIn("- Cooldown: 8 s -> 6 s (4 entries): Bolt, Nova, Ward (+1 more)", text)
		self.assertEqual(text.count("Cooldown"), 1)

	def test_whose_spell_it_is_also_for_higher_ranks(self):
		classes = container("classes")
		row = classes.entry.add(id=0, name="Mage")
		row.spells.add(level=1, spell=1)
		def side(cost):
			return world(classes=classes, spells=container("spells", spell(baseid=1), spell(id=2, rank=2, baseid=1, cost=cost)))
		self.assertIn("Fireball (Rank 2) [Mage]: Cost: 10 Mana -> 20 Mana", self.text(side(10), side(20)))

	def test_added_removed_and_internal(self):
		old = world(spells=container("spells", spell(), spell(id=2, name="Rend", rank=0)))
		new = world(spells=container("spells", spell(familyflags=8), spell(id=3, name="Howl", rank=0)))
		text = self.text(old, new)
		self.assertIn("- New: Howl - Cast time: 2.5 s", text)
		self.assertIn("- Removed: Rend", text)
		self.assertIn("Only internal fields changed (1 entries): Fireball (Rank 1)", text)
		self.assertNotIn("internal", self.text(old, new, internal=False))

	def test_loot_rows_and_ids_that_do_not_exist(self):
		def side(chance, *more):
			rows = [{"item": 5, "dropchance": chance}] + [{"item": item, "dropchance": 0.0} for item in more]
			return world(items=container("items", {"id": 5, "name": "Ring"}), unit_loot=container("unit_loot", {"id": 1, "name": "Wolf", "groups": [{"definitions": rows}]}))
		self.assertIn("Wolf: Drops: added #99 (equal share); Ring 5 % -> 7.5 %", self.text(side(5.0), side(7.5, 99), "unit_loot"))

	def test_a_file_on_one_side_only(self):
		self.assertIn("New: Fireball", self.text(world(), world(spells=container("spells", spell()))))
		self.assertIn("Removed: Fireball", self.text(world(spells=container("spells", spell())), world()))

	def test_every_catalog_translates_an_almost_empty_entry(self):
		from gamedata_facts import CATALOGS, facts_of
		for stem in CATALOGS:
			with self.subTest(stem):
				message_class = DECODER._message_class(stem)
				self.assertIsNotNone(message_class)
				facts_of(world(), stem, message_class().entry.add(id=1))

	def test_budget_is_kept_and_says_what_is_missing(self):
		old = world(spells=container("spells", *(spell(id=i, name="S{}".format(i), rank=0) for i in range(1, 200))))
		new = world(spells=container("spells", *(spell(id=i, name="S{}".format(i), rank=0, casttime=i) for i in range(1, 200))))
		text = self.text(old, new, budget=2000)
		self.assertLessEqual(len(text), 2000)
		self.assertRegex(text, r"\(\d+ more changes are not listed here\)$")
		self.assertIn("S1:", text)


@unittest.skipUnless(DECODER, "no protobuf compiler")
class GitDrivers(unittest.TestCase):
	def setUp(self):
		folder = tempfile.TemporaryDirectory()
		self.addCleanup(folder.cleanup)
		self.root = os.path.join(folder.name, "a checkout")
		self.repo = os.path.join(self.root, "data", "editor")
		os.makedirs(os.path.join(self.repo, "data"))
		os.makedirs(os.path.join(self.root, "data", "client"))
		self.git("init", "-q", "-b", "master")
		self.git("config", "user.name", "Test")
		self.git("config", "user.email", "test@example.com")
		self.git("config", "commit.gpgsign", "false")
		self.git("config", "core.autocrlf", "false")
		with open(os.path.join(self.repo, ".git", "info", "attributes"), "w", encoding="utf-8") as handle:
			handle.write("*.wav binary\n")
		self.setup()

	def git(self, *args, check=True):
		result = subprocess.run(["git", "-C", self.repo] + list(args), capture_output=True, text=True, encoding="utf-8")
		if check and result.returncode != 0:
			self.fail("git {}: {}{}".format(args, result.stdout, result.stderr))
		return result

	def setup(self, *extra):
		result = subprocess.run([sys.executable, "-B", os.path.join(REPO_ROOT, "tools", "data_diff", "gamedata.py"), "--root", self.root, "setup", *extra],
			capture_output=True, text=True, encoding="utf-8")
		self.assertEqual(result.returncode, 0, result.stderr)
		return result.stdout

	def attributes(self):
		with open(os.path.join(self.repo, ".git", "info", "attributes"), encoding="utf-8") as handle:
			return handle.read()

	def commit(self, *rows):
		with open(os.path.join(self.repo, "data", "spells.data"), "wb") as handle:
			handle.write(container("spells", *rows).SerializeToString())
		self.git("add", ".")
		self.git("commit", "-q", "-m", "x")

	def read(self):
		with open(os.path.join(self.repo, "data", "spells.data"), "rb") as handle:
			return DECODER.decode("spells", handle.read())

	def diverge(self, ours, theirs):
		self.commit(spell(), spell(id=2, name="Rend"))
		self.git("checkout", "-q", "-b", "other")
		self.commit(*theirs)
		self.git("checkout", "-q", "master")
		self.commit(*ours)
		return self.git("merge", "other", "-m", "merge", check=False)

	def test_setup_is_repeatable_removable_and_leaves_foreign_lines(self):
		first = self.attributes()
		self.assertIn("*.wav binary\n", first)
		self.assertIn("*.data diff=mmo-data merge=mmo-data\n", first)
		self.assertIn("data/client: not checked out", self.setup())
		self.assertEqual(self.attributes(), first)
		self.setup("--remove")
		self.assertEqual(self.attributes(), "*.wav binary\n")
		self.assertEqual(self.git("config", "--get-regexp", "mmo-data", check=False).stdout, "")

	def test_git_diff_shows_text(self):
		self.commit(spell())
		self.commit(spell(casttime=3000))
		text = self.git("diff", "HEAD~1", "HEAD").stdout
		self.assertIn("-  casttime: 2500", text)
		self.assertIn("+  casttime: 3000", text)

	def test_merge_of_different_entries_and_fields(self):
		result = self.diverge([spell(casttime=3000), spell(id=2, name="Rend")], [spell(cost=7), spell(id=2, name="Rend", cost=9)])
		self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
		rows = self.read().entry
		self.assertEqual([(row.casttime, row.cost) for row in rows], [(3000, 7), (2500, 9)])

	def test_conflict_names_the_field_and_keeps_ours(self):
		result = self.diverge([spell(casttime=3000), spell(id=2, name="Rend")], [spell(casttime=2000), spell(id=2, name="Rend")])
		self.assertEqual(result.returncode, 1)
		self.assertIn("casttime", result.stdout + result.stderr)
		self.assertIn("UU data/spells.data", self.git("status", "--porcelain").stdout)
		self.assertEqual(self.read().entry[0].casttime, 3000)

	def test_diff_command_between_commits_and_the_working_tree(self):
		self.commit(spell())
		with open(os.path.join(self.repo, "data", "spells.data"), "wb") as handle:
			handle.write(container("spells", spell(casttime=3000)).SerializeToString())
		self.assertEqual(gamedata.changed_stems(self.repo, "HEAD", gamedata.WORKTREE), {"spells"})
		new = gamedata.world_at(DECODER, gamedata_schema.Enums(), self.repo, gamedata.WORKTREE)
		self.assertEqual(new.entries("spells")[1].casttime, 3000)


if __name__ == "__main__":
	unittest.main()
