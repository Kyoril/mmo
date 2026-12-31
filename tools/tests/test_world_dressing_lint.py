#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Tests for the prop placement checks.

	python tools/tests/test_world_dressing_lint.py
"""

import sys
import contextlib
import dataclasses
import io
import json
import tempfile
import types
import unittest
from pathlib import Path
from unittest import mock

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures as fx  # noqa: E402

from worldkit.assets import build_catalog  # noqa: E402
from worldkit.constants import CELL_SIZE, PIXEL_SIZE  # noqa: E402
from worldkit.geometry import quat_from_yaw_tilt  # noqa: E402
from worldkit.prop_lint import OverlapIndex, PlacedProp, PropContext, _inside_quad, lint_props, lint_world_props, props_from_entities  # noqa: E402
from worldkit.query import WorldQuery  # noqa: E402
from worldkit.snapshot import build_snapshot  # noqa: E402
from worldkit.spawns import SpawnRecord, spawn_key  # noqa: E402
from worldkit.tags import TagRules  # noqa: E402
from worldkit.terrain_kinds import TerrainKinds  # noqa: E402

RULES = TagRules([
	{"match": "models/test/cube*", "tags": ["crate"], "max_slope": 15, "sink": 0.05},
	{"match": "models/test/rock*", "tags": ["rock"], "max_slope": 90, "sink": 0.4, "align_to_slope": True, "may_overlap": ["rock"]},
	{"match": "models/test/pier*", "tags": ["pier"], "sink": 0.05},
	{"match": "models/test/boat*", "tags": ["boat"], "sink": 0.05},
])


def lint_world(repo: Path):
	"""Page 32_32: flat at 0 with a 45 degree ramp for x >= 300, water in tile (6, 6), a hole in tile (8, 0),
	a painted road strip x 100..110, and an existing cube at (150, 150)."""
	outer = np.zeros((129, 129), np.float32)
	outer[:, 72:] = (np.arange(57, dtype=np.float32) * CELL_SIZE)[None, :]
	inner = ((outer[:-1, :-1] + outer[:-1, 1:] + outer[1:, :-1] + outer[1:, 1:]) * 0.25).astype(np.float32)
	layers = np.full((1009, 1009), 0x000000FF, np.uint32)
	layers[:, int(100 / PIXEL_SIZE):int(110 / PIXEL_SIZE)] = 0x0000FF00
	fx.make_world(repo, "L", {(32, 32): dict(outer=outer, inner=inner, layers=layers, materials=["Models/Terrain/B.hmi"] * 256,
										  holes={8: 0xFFFFFFFFFFFFFFFF}, water={102: (1, 0xFFFFFFFFFFFFFFFF)},
										  water_heights=np.full((129, 129), 2.0, np.float32))},
				  entities=[dict(asset="Models/Test/Cube.hmsh", position=(150.0, 0.0, 150.0), unique_id=5)])
	models = repo / "data" / "client" / "Models" / "Test"
	models.mkdir(parents=True)
	(models / "Cube.hmsh").write_bytes(fx.cube_hmsh())
	(models / "Rock.hmsh").write_bytes(fx.cube_hmsh(collision=False))
	(models / "Pier.hmsh").write_bytes(fx.cube_hmsh())
	(models / "Boat.hmsh").write_bytes(fx.cube_hmsh())


def spawn(x, z):
	return SpawnRecord(spawn_key("unit", 0, 1, "S", x, z), 0, "unit", 1, 0, 0, "S", x, 0.0, z, True, 0, 30000, ())


def prop(x, z, y=0.0, asset="Models/Test/Cube.hmsh", collides=True, yaw=0.0, key="new"):
	return PlacedProp(key, asset, "wobj", (x, y, z), quat_from_yaw_tilt(yaw), 1.0, collides)


class PropLintTests(unittest.TestCase):
	@classmethod
	def setUpClass(cls):
		cls._tmp = tempfile.TemporaryDirectory()
		repo = Path(cls._tmp.name)
		lint_world(repo)
		snapshot = build_snapshot("L", repo=repo)
		cls.query = WorldQuery(snapshot, kinds=TerrainKinds({"Models/Terrain/B.hmi": ["grass", "road", "rock", "dirt"]}))
		cls.catalog = build_catalog(repo)
		cls.existing = props_from_entities(snapshot.entities)

	@classmethod
	def tearDownClass(cls):
		cls._tmp.cleanup()

	def context(self, poi=None, roads=(), spawns=()):
		return PropContext(self.query, self.catalog, RULES, self.existing, list(spawns), poi, list(roads))

	def rules(self, props, **kwargs):
		return {(v.rule, v.severity) for v in lint_props(props, self.context(**kwargs))}

	def test_clean(self):
		self.assertEqual(self.rules([prop(50.0, 50.0)]), set())

	def test_floating_and_buried(self):
		self.assertIn(("prop_floating", "error"), self.rules([prop(50.0, 50.0, y=1.0)]))
		self.assertIn(("prop_buried", "error"), self.rules([prop(50.0, 50.0, y=-1.0)]))

	def test_a_root_belongs_below_the_ground(self):
		rooted = TagRules([{"match": "models/test/cube*", "max_slope": 15, "sink": 0.05, "root": 1.0}])
		context = PropContext(self.query, self.catalog, rooted, self.existing, [], None, [])
		def found(y):
			return {v.rule for v in lint_props([prop(50.0, 50.0, y=y)], context)}
		self.assertEqual(found(-1.0), set())
		self.assertEqual(found(-2.0), {"prop_buried"})
		self.assertEqual(found(1.0), {"prop_floating"})

	def test_slope_allows_aligned_rocks(self):
		self.assertIn(("prop_slope", "error"), self.rules([prop(320.0, 50.0, y=self.query.height_at(320.0, 50.0))]))
		rock = prop(320.0, 80.0, asset="Models/Test/Rock.hmsh", y=self.query.height_at(320.0, 80.0))
		self.assertNotIn(("prop_slope", "error"), self.rules([rock]))

	def test_overlap(self):
		self.assertIn(("prop_overlap", "error"), self.rules([prop(150.5, 150.0)]))
		rocks = [prop(60.0, 60.0, asset="Models/Test/Rock.hmsh", key="a"), prop(60.5, 60.0, asset="Models/Test/Rock.hmsh", key="b")]
		self.assertNotIn(("prop_overlap", "error"), self.rules(rocks))

	def test_overlap_uses_the_rotated_footprint(self):
		# The existing cube covers x 149..151; a neighbour 2.2 m away clears it unrotated (gap 0.2 m) but its
		# 45 degree diamond reaches 1.41 m towards it and pokes in.
		self.assertNotIn(("prop_overlap", "error"), self.rules([prop(152.2, 150.0)]))
		self.assertIn(("prop_overlap", "error"), self.rules([prop(152.2, 150.0, yaw=45.0)]))

	def test_roads(self):
		self.assertIn(("prop_on_road", "error"), self.rules([prop(105.0, 300.0)]))
		self.assertIn(("prop_on_road", "warning"), self.rules([prop(105.0, 300.0, collides=False)]))
		self.assertIn(("prop_on_road", "error"), self.rules([prop(50.0, 401.5)], roads=[[[0.0, 400.0], [90.0, 400.0]]]))

	def test_water_hole_edge(self):
		self.assertIn(("prop_in_water", "error"), self.rules([prop(216.0, 216.0)]))
		self.assertIn(("prop_over_hole", "error"), self.rules([prop(283.0, 16.0)]))
		self.assertIn(("prop_terrain_edge", "error"), self.rules([prop(2.0, 250.0)]))

	def on_water(self, asset):
		"""A prop of `asset` whose base rests on the water surface (ground 0, water at 2) in tile (6, 6)."""
		bottom = self.catalog[asset].bounds_min[1]
		return prop(216.0, 216.0, y=2.0 - bottom, asset=asset)

	def test_piers_and_boats_rest_on_the_water_surface(self):
		for asset in ("Models/Test/Pier.hmsh", "Models/Test/Boat.hmsh"):
			found = self.rules([self.on_water(asset)])
			self.assertNotIn(("prop_floating", "error"), found, asset)
			self.assertNotIn(("prop_in_water", "error"), found, asset)

	def test_other_props_on_the_water_surface_are_still_in_water(self):
		self.assertIn(("prop_in_water", "error"), self.rules([self.on_water("Models/Test/Cube.hmsh")]))

	def test_water_surface_is_flat_within_a_cell(self):
		self.assertAlmostEqual(self.query.water_surface_at(216.0, 216.0), 2.0, places=3)
		self.assertAlmostEqual(self.query.water_surface_at(203.0, 229.0), 2.0, places=3)
		self.assertIsNone(self.query.water_surface_at(50.0, 50.0))

	def pier_at_bank(self):
		"""A pier floating on the water whose landward corners reach the dry bank at x < 199."""
		bottom = self.catalog["Models/Test/Pier.hmsh"].bounds_min[1]
		return prop(200.2, 216.0, y=2.0 - bottom, asset="Models/Test/Pier.hmsh")

	def test_pier_over_water_may_meet_a_road(self):
		found = self.rules([self.pier_at_bank()], roads=[[[197.0, 210.0], [197.0, 222.0]]])
		self.assertNotIn(("prop_on_road", "error"), found)

	def test_pier_on_dry_land_still_keeps_off_roads(self):
		self.assertIn(("prop_on_road", "error"), self.rules([prop(105.0, 300.0, asset="Models/Test/Pier.hmsh")]))

	def test_pier_over_water_ignores_the_bank_slope(self):
		with mock.patch.object(self.query, "slope_at", return_value=30.0):
			self.assertNotIn(("prop_slope", "error"), self.rules([self.pier_at_bank()]))

	def test_piers_on_dry_land_are_judged_by_the_ground(self):
		self.assertIn(("prop_floating", "error"), self.rules([prop(50.0, 50.0, y=1.0, asset="Models/Test/Pier.hmsh")]))

	def test_spawn_poi_grid_unknown(self):
		self.assertIn(("prop_on_spawn", "warning"), self.rules([prop(60.0, 70.0)], spawns=[spawn(60.0, 70.0)]))
		poi = {"id": "p", "center": [50.0, 50.0], "radius": 20.0}
		self.assertIn(("prop_outside_poi", "warning"), self.rules([prop(50.0, 90.0)], poi=poi))
		grid = [prop(160.0 + i * 14.0, 200.0 + j * 14.0, key=f"g{i}{j}") for i in range(3) for j in range(3)]
		self.assertIn(("prop_grid_pattern", "warning"), self.rules(grid))
		self.assertIn(("prop_unknown_asset", "error"), self.rules([prop(50.0, 50.0, asset="Models/Nope.hmsh")]))

	def test_the_first_covered_spawn_of_many_is_named(self):
		away = [spawn(50.0 + i, 90.0) for i in range(5)]
		asleep = dataclasses.replace(spawn(150.2, 30.0), name="asleep", active=False)
		first, second = (dataclasses.replace(spawn(150.3, 30.0), name=n) for n in ("first", "second"))
		found = [v for v in lint_props([prop(150, 30)], self.context(spawns=[*away, asleep, first, second])) if v.rule == "prop_on_spawn"]
		self.assertEqual(1, len(found))
		self.assertIn("first", found[0].message)

	def test_the_nearest_of_several_roads_counts(self):
		roads = [[[10.0, 10.0]], [[200.0, 10.0], [200.0, 200.0]], [[148.0, 10.0], [148.0, 25.0], [148.0, 60.0]]]
		self.assertIn("prop_on_road", {rule for rule, _ in self.rules([prop(150, 30)], roads=roads)})
		self.assertNotIn("prop_on_road", {rule for rule, _ in self.rules([prop(150, 30)], roads=roads[:2])})

	def test_on_spawn_edges(self):
		self.assertIn(("prop_on_spawn", "warning"), self.rules([prop(60.0, 70.0)], spawns=[spawn(60.9, 70.0)]))
		self.assertNotIn(("prop_on_spawn", "warning"), self.rules([prop(60.0, 70.0)], spawns=[spawn(61.2, 70.0)]))
		self.assertNotIn(("prop_on_spawn", "warning"), self.rules([prop(60.0, 70.0)], spawns=[spawn(300.0, 400.0)]))

	def test_degenerate_quad_contains_nothing(self):
		flat = np.array([[5.0, 5.0], [5.0, 5.0], [5.0, 5.0], [5.0, 5.0]])
		self.assertFalse(_inside_quad((5.0, 5.0), flat))
		line = np.array([[0.0, 0.0], [2.0, 0.0], [2.0, 0.0], [0.0, 0.0]])
		self.assertFalse(_inside_quad((1.0, 0.0), line))
		square = np.array([[0.0, 0.0], [2.0, 0.0], [2.0, 2.0], [0.0, 2.0]])
		self.assertTrue(_inside_quad((1.0, 1.0), square))
		self.assertFalse(_inside_quad((3.0, 1.0), square))

	def test_tags_resolved_once_per_asset(self):
		props = [prop(40.0 + i * 30.0, 40.0, key=f"c{i}") for i in range(4)]
		props += [prop(40.0 + i * 30.0, 100.0, asset="Models/Test/Rock.hmsh", key=f"r{i}") for i in range(3)]
		real = TagRules.for_asset
		with mock.patch.object(TagRules, "for_asset", autospec=True, side_effect=real) as counter:
			lint_props(props, self.context())
		assets = {p.asset for p in props} | {p.asset for p in self.existing}
		self.assertGreater(counter.call_count, 0)
		self.assertLessEqual(counter.call_count, len(assets))

	def test_world_lint_judges_wobj_collision_from_the_asset(self):
		def entity(uid, asset):
			return types.SimpleNamespace(unique_id=uid, asset=asset, position=(105.0, 0.0, 300.0), rotation=(1.0, 0.0, 0.0, 0.0),
										 scale=(1.0, 1.0, 1.0))

		def road_findings(asset, rules=RULES):
			existing = props_from_entities([entity(1, asset)])
			context = PropContext(self.query, self.catalog, rules, existing, [], None, [])
			return {(v.rule, v.severity) for v in lint_world_props(context)}

		self.assertIn(("prop_on_road", "error"), road_findings("Models/Test/Cube.hmsh"))
		self.assertIn(("prop_on_road", "warning"), road_findings("Models/Test/Rock.hmsh"))  # no collision mesh: only a smell
		self.assertNotIn(("prop_on_road", "error"), road_findings("Models/Test/Rock.hmsh"))
		forced = TagRules([{"match": "models/test/rock*", "tags": ["rock"], "max_slope": 90, "sink": 0.4, "collides_override": True}])
		self.assertIn(("prop_on_road", "error"), road_findings("Models/Test/Rock.hmsh", forced))

	def test_world_lint_covers_existing_props(self):
		violations = lint_world_props(self.context())
		self.assertEqual([v for v in violations if v.severity == "error"], [])


@fx.requires_live_data
class OverlapIndexTests(unittest.TestCase):
	"""The grid must find every prop a full scan would consider, in the same order."""

	def test_near_matches_a_full_scan_in_order(self):
		import random
		rng = random.Random(7)
		catalog = {"small": types.SimpleNamespace(radius=1.5, error=None),
			"huge": types.SimpleNamespace(radius=60.0, error=None),
			"broken": types.SimpleNamespace(radius=1.0, error="unreadable")}
		others = [PlacedProp("p{}".format(i), rng.choice(["small", "small", "small", "huge", "broken", "missing"]), "wobj",
			(rng.uniform(-200, 200), 0.0, rng.uniform(-200, 200)), (1.0, 0.0, 0.0, 0.0), rng.uniform(0.5, 2.0))
			for i in range(400)]
		index = OverlapIndex(others, catalog)
		for prop in others[:120]:
			info = catalog.get(prop.asset)
			if info is None or info.error:
				continue
			radius = info.radius * prop.scale
			expected = [other for other in others if catalog.get(other.asset) is not None and not catalog[other.asset].error
				and ((other.x - prop.x) ** 2 + (other.z - prop.z) ** 2) ** 0.5 <= radius + catalog[other.asset].radius * other.scale]
			near = index.near(prop.x, prop.z, radius)
			self.assertEqual([other.key for other in near if other in expected], [other.key for other in expected])
			self.assertEqual(near, sorted(near, key=others.index))


@fx.requires_live_data
class PropLintCliTests(unittest.TestCase):
	"""The shipped world's findings change with the user's content, so these only check the CLI's structure."""

	@classmethod
	def setUpClass(cls):
		sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "world"))
		import prop_lint  # noqa: E402
		cls.prop_lint = prop_lint
		# Linting all 360 000 props of the shipped world takes over a minute. The report's structure
		# shows on a sample, which is linted once; every CLI run below reports on that result.
		cls.collected = prop_lint.collect(0, every=20)

	def main(self, argv):
		with contextlib.redirect_stdout(io.StringIO()), 				mock.patch.object(self.prop_lint, "collect", lambda map_id: self.collected):
			return self.prop_lint.main(argv)

	def test_shipped_world_run_is_structurally_sound(self):
		with tempfile.TemporaryDirectory() as tmp:
			report = Path(tmp) / "report.json"
			code = self.main(["--map", "0", "--json", str(report)])
			self.assertIn(code, (0, 1))
			doc = json.loads(report.read_text(encoding="utf-8"))
		self.assertEqual({"known", "new_errors", "new_warnings"}, set(doc))
		self.assertEqual(code == 1, bool(doc["new_errors"]))

	def test_baseline_round_trip(self):
		with tempfile.TemporaryDirectory() as tmp:
			baseline = Path(tmp) / "baseline.json"
			args = ["--map", "0", "--baseline", str(baseline)]
			self.assertEqual(self.main([*args, "--update-baseline"]), 0)
			self.assertTrue(baseline.is_file())
			self.assertEqual(self.main(args), 0)  # everything found is now known
			self.assertIn("props", json.loads(baseline.read_text(encoding="utf-8")))

	def test_empty_baseline_reports_nothing_as_known(self):
		with tempfile.TemporaryDirectory() as tmp:
			baseline = Path(tmp) / "empty.json"
			baseline.write_text('{"version": 1}', encoding="utf-8")
			report = Path(tmp) / "report.json"
			code = self.main(["--map", "0", "--baseline", str(baseline), "--json", str(report)])
			doc = json.loads(report.read_text(encoding="utf-8"))
		self.assertEqual(code == 1, bool(doc["new_errors"]))
		self.assertEqual(doc["known"], 0)


if __name__ == "__main__":
	unittest.main()
