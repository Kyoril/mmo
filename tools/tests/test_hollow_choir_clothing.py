#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the clothes of the ordinary undead of the Hollow Choir, the abbey ruin and the Barrowfront.

Models 36 and 37 are the undead body without clothes. Whoever wears one of them stands naked next to Prior
Wystan and the other bosses, so every undead unit needs a model row of its own with an outfit.

Skips rather than fails when protoc or the data submodules are unavailable.

	python tools/tests/test_hollow_choir_clothing.py
"""

import importlib
import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402

ROOT = Path(__file__).resolve().parents[2]
EDITOR_DATA, CLIENT = ROOT / "data" / "editor" / "data", ROOT / "data" / "client"

BARE_MALE, BARE_FEMALE = 36, 37
MALE, FEMALE = {BARE_MALE}, {BARE_FEMALE}
# unit: the bodies it may have
UNDEAD = {
	58: MALE | FEMALE,  # Risen Laborer (Barrowfront)
	82: MALE,  # Wax-Sealed Husk
	83: MALE,  # Choirbound Acolyte
	89: MALE,  # Risen Novice
	90: FEMALE,  # Mourning Chorister
	91: MALE,  # Hollow Chorister
	92: MALE,  # Gravewarden
	93: FEMALE,  # Mourning Cantor
	94: MALE,  # Candlebearer
	95: MALE,  # Restless Novice
	223: MALE,  # Abbey Sentinel
	224: FEMALE,  # Ashen Chorister
}
BOSSES = (86, 87, 88, 225)
CANDLEBEARER, ARMED = 94, (58, 92, 223, 224)
TUNICS = ("Grave_Vestment", "Bandit_Jerkin", "Chest_Battlemage_01", "Chest_Sentinel_01")
# Item displays are authored against the player model with the same mesh.
PLAYER_MODEL = {"Models/Character/Human/Male/HumanMale.hmsh": 8, "Models/Character/Human/Female/HumanFemale_V2.hmsh": 7}


def setUpModule():
	global UNITS, MODELS, DISPLAYS, PARTS
	try:
		from worldkit.data import load_game_data
		from worldkit.formats.hmsh import parse_hmsh
		load_game_data()
		UNITS = catalog("units", "Units")
		MODELS = catalog("model_data", "ModelDatas")
		DISPLAYS = catalog("item_displays", "ItemDisplayData", "item_display")
		PARTS = {model: {s.name for s in parse_hmsh(CLIENT / mesh).submeshes} for mesh, model in PLAYER_MODEL.items()}
	except (FileNotFoundError, OSError, SystemExit) as exc:
		raise unittest.SkipTest(f"data or protoc unavailable: {exc}")


def catalog(name, container, module=None):
	message = getattr(importlib.import_module(f"{module or name}_pb2"), container)
	return {entry.id: entry for entry in message.FromString((EDITOR_DATA / f"{name}.data").read_bytes()).entry}


def body(model):
	"""The player model whose item display variants the model wears: the one with the same mesh."""
	mesh = re.search(rb"Models/[ -~]+?\.hmsh", (CLIENT / model.filename).read_bytes()).group().decode()
	return PLAYER_MODEL[mesh]


def models_of(unit):
	return [MODELS[i] for i in sorted({UNITS[unit].maleModel, UNITS[unit].femaleModel})]


def variants(model):
	for display in model.item_displays:
		for variant in DISPLAYS[display].variants:
			if variant.model in (0, body(model)):
				yield display, variant


def look(model):
	"""{part: material} the outfit leaves on the body, the materials laid over the legs, and the things carried."""
	parts, bare, legs, carried = {}, {"Naked_Body", "Naked_Legs"}, [], []
	for _, variant in variants(model):
		hidden = set(variant.hidden_by_name) | ({"Naked_Body"} if "body_chest" in variant.hidden_by_tag else set())
		bare -= hidden
		for name in hidden:
			parts.pop(name, None)
		for name in variant.shown_by_name:
			if name in PARTS[body(model)]:
				parts[name] = ""
		for name, material in variant.material_overrides.items():
			if name in parts:
				parts[name] = material
		legs += [layer.material for layer in variant.material_layers if (layer.sub_entity, layer.layer) == ("Naked_Legs", "Legs")]
		if variant.mesh:
			carried.append(variant.mesh)
	return parts, bare, legs, carried


def main_colours(model):
	"""((tunic, its material), material of the skirt or else of the trousers)"""
	parts, _, legs, _ = look(model)
	tunic = next(((name, parts[name]) for name in TUNICS if name in parts), None)
	return tunic, parts.get("Grave_Skirt", legs[-1] if legs else None)


class HollowChoirClothingTest(unittest.TestCase):
	def for_each_model(self, check, units=UNDEAD):
		for unit in units:
			for model in models_of(unit):
				with self.subTest(unit=UNITS[unit].name, model=model.id):
					check(model)

	def test_no_creature_wears_the_bare_undead_body(self):
		naked = [u.name for u in UNITS.values() if {u.maleModel, u.femaleModel} & {BARE_MALE, BARE_FEMALE}]
		self.assertEqual([], naked)

	def test_clothes_cover_body_and_legs(self):
		def check(model):
			_, bare, legs, _ = look(model)
			self.assertNotIn("Naked_Body", bare)
			self.assertTrue(legs or "Naked_Legs" not in bare, "bare legs")
		self.for_each_model(check)

	def test_every_piece_fits_the_body_that_wears_it(self):
		def check(model):
			self.assertTrue(model.item_displays)
			worn = {display for display, variant in variants(model)
				if variant.mesh or variant.material_layers or set(variant.shown_by_name) & PARTS[body(model)]}
			self.assertEqual(sorted(model.item_displays), sorted(worn))
		self.for_each_model(check)

	def test_materials_and_meshes_exist(self):
		def check(model):
			for _, variant in variants(model):
				files = [*variant.material_overrides.values(), *(layer.material for layer in variant.material_layers)]
				for file in files + ([variant.mesh] if variant.mesh else []):
					self.assertTrue((CLIENT / file).is_file(), file)
		self.for_each_model(check)

	def test_each_of_them_and_the_bosses_have_their_own_colours(self):
		"""Tunic and skirt or trousers are what one sees first: no two may share both."""
		seen = {}
		for unit in (*UNDEAD, *BOSSES):
			with self.subTest(unit=UNITS[unit].name):
				colours = {main_colours(model) for model in models_of(unit)}
				self.assertEqual(1, len(colours), "man and woman dress alike")
				colours, = colours
				self.assertNotIn(colours, seen, f"dressed like {seen.get(colours)}")
				seen[colours] = UNITS[unit].name

	def test_they_keep_body_and_voice(self):
		for unit, bodies in UNDEAD.items():
			kept = set()
			for model in models_of(unit):
				for bare in (BARE_MALE, BARE_FEMALE):
					if stripped(model) == stripped(MODELS[bare]):
						kept.add(bare)
			with self.subTest(unit=UNITS[unit].name):
				self.assertEqual(bodies, kept)
				self.assertEqual(len(bodies), len(models_of(unit)))

	def test_the_candlebearer_bears_candles(self):
		model, = models_of(CANDLEBEARER)
		self.assertIn("Grave_Oswin_Mantle", look(model)[0])

	def test_guards_and_workers_carry_what_they_need(self):
		self.for_each_model(lambda model: self.assertTrue(look(model)[3], "empty hands"), ARMED)

	def test_client_and_server_share_the_rows(self):
		for name in ("model_data.data", "item_displays.data"):
			with self.subTest(file=name):
				self.assertEqual((EDITOR_DATA / name).read_bytes(), (CLIENT / "ClientDB" / name).read_bytes())


def stripped(model):
	row = type(model)()
	row.CopyFrom(model)
	row.id, row.name = 0, ""
	del row.item_displays[:]
	return row


if __name__ == "__main__":
	unittest.main()
