#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the land around Falwyn Forest (docs/superpowers/specs/falwyn-ring/plan.json).

Players reach every place there on the ground: no road may become too steep or run through deep water, the ground
must not tear at the edge of a page, and the places that later content needs have to stay level and free of trees.
The landmarks and the places where people work stand at the roads and partly above them, so a traveller has to get past
every one of them.

Skips rather than fails when the data submodules are unavailable.

	python tools/tests/test_falwyn_ring_data.py
"""

import importlib
import json
import re
import sys
import unittest
from contextlib import nullcontext
from functools import lru_cache
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / ".agents/skills/mmo-npc-designer/scripts"))
import world_fixtures  # noqa: F401,E402

import numpy as np  # noqa: E402

from test_terrain_pages_data import LOD_SIDE, read_lod_heights  # noqa: E402
from worldkit.formats.hfol import load_hfol  # noqa: E402
from worldkit.formats.hmsh import parse_hmsh  # noqa: E402
from worldkit.formats.tile import parse_tile  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
WORLD = ROOT / "data" / "client" / "Worlds" / "Development" / "Development"
CONTROLS = ROOT / "data" / "client" / "Editor" / "Pcg" / "Worlds" / "Development"
PLAN = json.loads((ROOT / "docs" / "superpowers" / "specs" / "falwyn-ring" / "plan.json").read_text(encoding="utf-8"))
PREFIX = "Ring road / "
RING_ZONES = range(31, 36)
YARD = "Platz "  # trodden ground under a place where people work; it is painted like a path but leads nowhere
LANDMARKS = sorted(file for kind in ("wonder", "life") for file in (ROOT / "data" / "world" / "props").glob(f"falwyn_ring_{kind}_*.json"))
OLD_WAYS = ((-1.0, -428.0), (-525.0, 404.0), (-209.0, 1470.0), (-1262.0, 1290.0), (-557.0, 1640.0))  # paths of the old land, and the south gate of Haven
PAGE = 1600.0 / 3.0
CELL = PAGE / 128.0
STEP = 2.0
TREES = ("/Spruce_", "/Oak_", "/Poplar_", "/Willow_", "/Alder_", "/Birch_", "/Pine_", "/Tree_")


@lru_cache(maxsize=None)
def page(x, z):
	return parse_tile(WORLD / "Terrain" / f"{x}_{z}.tile")


def sample(x, z, field="outer"):
	"""Height of the ground (or of the water) at a point, between the four corners of its cell."""
	column, row = x / PAGE + 32.0, z / PAGE + 32.0
	tile = page(int(np.floor(column)), int(np.floor(row)))
	u, v = (column % 1.0) * 128.0, (row % 1.0) * 128.0
	i, j = min(int(u), 127), min(int(v), 127)
	corners = getattr(tile, field)[j:j + 2, i:i + 2]
	return float((np.array((1 - (v - j), v - j)) @ corners) @ np.array((1 - (u - i), u - i)))


def path_weight(x, z):
	"""Share of trodden earth in the ground at a point; the first layer is grass."""
	column, row = x / PAGE + 32.0, z / PAGE + 32.0
	layers = page(int(np.floor(column)), int(np.floor(row))).layers
	last = layers.shape[0] - 1
	texel = int(layers[round((row % 1.0) * last), round((column % 1.0) * last)])
	return sum((texel >> shift) & 255 for shift in (8, 16, 24)) / 255.0


@lru_cache(maxsize=None)
def page_plants(x, z):
	file = WORLD / "Foliage" / f"{x << 8 | z}.hfol"
	return load_hfol(file).instances if file.exists() else []


def plants_near(x, z, radius):
	pages = {(int(np.floor((x + dx) / PAGE)) + 32, int(np.floor((z + dz) / PAGE)) + 32) for dx in (-radius, radius) for dz in (-radius, radius)}
	return [p for key in pages for p in page_plants(*key) if np.hypot(p.position[0] - x, p.position[2] - z) < radius]


def load_light():
	"""Zones and light profiles by id."""
	try:
		from proto_runtime import compile_proto_modules
		compile_proto_modules(ROOT)
		zones, profiles = importlib.import_module("zones_pb2").Zones(), importlib.import_module("environment_profiles_pb2").EnvironmentProfiles()
	except (FileNotFoundError, OSError, SystemExit) as exc:
		raise unittest.SkipTest(f"protoc unavailable: {exc}")
	zones.ParseFromString((ROOT / "data/editor/data/zones.data").read_bytes())
	profiles.ParseFromString((ROOT / "data/editor/data/environment_profiles.data").read_bytes())
	return {zone.id: zone for zone in zones.entry}, {profile.id: profile for profile in profiles.entry}


def is_water(x, z):
	column, row = x / PAGE + 32.0, z / PAGE + 32.0
	cells = page(int(np.floor(column)), int(np.floor(row))).water_cells()
	return bool(cells[min(int((row % 1.0) * 128.0), 127), min(int((column % 1.0) * 128.0), 127)])


def course(points):
	"""The editor's curve through the points of a control, every STEP metres."""
	p = np.array(points, float)
	p = np.vstack([2 * p[0] - p[1], p, 2 * p[-1] - p[-2]])
	t = np.linspace(0, 1, 40, endpoint=False)[:, None]
	line = np.vstack([
		.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t ** 2 + (3 * b - a - 3 * c + d) * t ** 3)
		for a, b, c, d in zip(p, p[1:], p[2:], p[3:])] + [p[-2:-1]])
	length = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(line, axis=0).T))])
	at = np.arange(0, length[-1], STEP)
	return np.stack([np.interp(at, length, line[:, 0]), np.interp(at, length, line[:, 1])], axis=1)


def steepest(heights, skip):
	"""The steepest grade over 8 m, leaving out stretches that touch a skipped sample, and where it is."""
	n = int(8 / STEP)
	if len(heights) <= n:
		return 0.0, 0
	grade = np.abs(heights[n:] - heights[:-n]) / 8.0
	touched = np.array([skip[i:i + n + 1].any() for i in range(len(grade))])
	grade = np.where(touched, 0.0, grade)
	return float(grade.max()), int(grade.argmax())


def ring_courses():
	"""name -> line of every road and path of the ring, as it is painted."""
	found = {}
	for file in CONTROLS.glob("*.hpcgc"):
		control = json.loads(file.read_text(encoding="utf-8"))
		if control["name"].startswith(PREFIX):
			found[control["name"][len(PREFIX):]] = course([(q["x"], q["z"]) for q in control["spline"]["points"]])
	return found


def close_to(line, spots, extra=0.0):
	near = np.zeros(len(line), bool)
	for spot in spots:
		near |= np.hypot(*(line - np.array(spot["at"])).T) < spot["radius"] + extra
	return near


@lru_cache(maxsize=None)
def model_points(mesh):
	return np.concatenate([part.positions for part in parse_hmsh(ROOT / "data" / "client" / mesh).submeshes])


def placed_points(prop, origin):
	"""The vertices of a prop in the world; 'rotation' (w, x, y, z) wins over 'yaw', as in the editor's job."""
	half = np.radians(prop.get("yaw", 0.0)) / 2
	w, *axis = prop.get("rotation", (np.cos(half), 0.0, np.sin(half), 0.0))
	points = model_points(prop["mesh"]) * prop.get("scale", 1.0)
	turn = np.cross(axis, points)
	return points + 2 * (w * turn + np.cross(axis, turn)) + prop["position"] + origin


class SteepestTests(unittest.TestCase):
	def test_a_broken_road_is_noticed(self):
		heights = np.linspace(0, 4, 100)
		self.assertLess(steepest(heights, np.zeros(100, bool))[0], .05)
		heights[50:] += 2.0
		self.assertGreater(steepest(heights, np.zeros(100, bool))[0], .25)
		skip = np.zeros(100, bool)
		skip[46:54] = True
		self.assertLess(steepest(heights, skip)[0], .05)


@unittest.skipUnless((WORLD / "Terrain").is_dir(), "data submodules not checked out")
class FalwynRingTests(unittest.TestCase):
	@classmethod
	def setUpClass(cls):
		if not CONTROLS.is_dir():
			raise unittest.SkipTest("the data submodule is not checked out")
		cls.courses = ring_courses()
		assert cls.courses, f"no road of the ring in {CONTROLS}"

	def test_every_planned_way_is_built(self):
		planned = {way["name"] for way in PLAN["roads"] + PLAN["paths"]}
		self.assertEqual(set(), planned - {name.split(" / ")[0] for name in self.courses})

	def test_roads_and_paths_keep_their_grade(self):
		roads = {way["name"] for way in PLAN["roads"]}
		for name, line in self.courses.items():
			limit = .15 if name.split(" / ")[0] in roads else .25
			heights = np.array([sample(*p) for p in line])
			bridges, old = close_to(line, PLAN["bridges"], 8.0), close_to(line, PLAN["old_ground"])
			for stretch, skipped, most in (("new ground", bridges | old, limit), ("old ground", bridges | ~old, .25)):
				grade, at = steepest(heights, skipped)
				with self.subTest(way=name, stretch=stretch):
					self.assertLessEqual(grade, most, f"too steep at {line[at].round()}")

	def test_no_road_or_path_under_water(self):
		for name, line in self.courses.items():
			dry = ~(close_to(line, PLAN["fords"]) | close_to(line, PLAN["bridges"]))
			wet = [tuple(p.round()) for p in line[dry] if is_water(*p) and sample(*p, "water_heights") > sample(*p) + .05]
			with self.subTest(way=name):
				self.assertEqual([], wet[:5], "lies under water")

	def test_fords_can_be_waded(self):
		for ford in PLAN["fords"]:
			# A path is not painted under water: its two ends face each other across the ford.
			parts = [line for name, line in self.courses.items() if name.split(" / ")[0] == ford["way"] and close_to(line, [ford]).any()]
			ends = [line[np.hypot(*(line - np.array(ford["at"])).T).argmin()] for line in parts]
			crossing = np.vstack([line[close_to(line, [ford])] for line in parts] + [np.linspace(ends[0], ends[-1], 12)])
			wet = [sample(*p, "water_heights") - sample(*p) for p in crossing if is_water(*p)]
			with self.subTest(ford=ford["way"]):
				self.assertTrue(wet, "no water at the ford")
				self.assertLess(max(wet), .8, "too deep to wade")

	def test_ground_does_not_tear_between_pages(self):
		for x in range(26, 37):
			for z in range(27, 37):
				for name, other, step in (("east", page(x + 1, z).outer[:, 0], page(x, z).outer[:, -1]), ("south", page(x, z + 1).outer[0], page(x, z).outer[-1])):
					with self.subTest(page=f"{x}_{z}", side=name):
						self.assertLess(float(np.abs(other - step).max()), .01)

	def test_the_distant_land_shows_the_ground_and_waters_of_today(self):
		"""The bake of the distant land (--bake-terrain-lod) goes by file times and skips a page that git has just written: touch its tile first."""
		stale = []
		for x in range(26, 38):
			for z in range(27, 38):
				tile = page(x, z)
				wet = np.pad(tile.water_cells() & np.repeat(np.repeat(tile.water_type != 2, 8, 0), 8, 1), 1)  # inland waters lift the distant ground
				touched = wet[:-1, :-1] | wet[1:, :-1] | wet[:-1, 1:] | wet[1:, 1:]
				ground = np.where(touched, np.maximum(tile.outer, tile.water_heights), tile.outer)[::4, ::4]
				distant = np.array(read_lod_heights(WORLD / "Terrain" / f"{x}_{z}.tlod")).reshape(LOD_SIDE, LOD_SIDE)
				step = np.where((ground < .5) & (distant < .5), 0, np.abs(ground - distant))  # beside the sea the distant ground is lifted
				if step.max() > .1:
					stale.append((f"{x}_{z}", round(float(step.max()), 1)))
		self.assertEqual([], stale, "distant land older than its page")

	def test_landmarks_leave_the_roads_open(self):
		for file in LANDMARKS:
			job = json.loads(file.read_text(encoding="utf-8"))
			origin = np.array(job["place"][0]["position"])
			points = np.concatenate([placed_points(prop, origin) for prop in job["worldModel"]["props"] if prop["mesh"].endswith(".hmsh")])
			for way, line in self.courses.items():
				if way.startswith(YARD):
					continue
				line = line[np.all((line > points.min(axis=0)[[0, 2]] - 3) & (line < points.max(axis=0)[[0, 2]] + 3), axis=1)]
				blocked = []
				for p in line:
					above = points[np.hypot(points[:, 0] - p[0], points[:, 2] - p[1]) < 1.8, 1] - sample(*p)
					if ((above > .5) & (above < 3.5)).any():
						blocked.append(tuple(p.round()))
				with self.subTest(landmark=file.stem, way=way):
					self.assertEqual([], blocked[:3], "no way past it")

	def test_the_mushroom_troops_stand_on_the_ground(self):
		"""Their stems end a little below the ground. Whoever shapes the ground anew has to seat them again."""
		for file in LANDMARKS:
			job = json.loads(file.read_text(encoding="utf-8"))
			origin = np.array(job["place"][0]["position"])
			for prop in job["worldModel"]["props"]:
				if "/Umbrella_" not in prop["mesh"] or not prop["mesh"].endswith(".hmsh"):
					continue
				feet = placed_points(prop, origin)[model_points(prop["mesh"])[:, 1] < -.3]
				gap = max(y - sample(x, z) for x, y, z in feet[::max(1, len(feet) // 200)])
				x, y, z = np.array(prop["position"]) + origin
				with self.subTest(group=job["worldModel"]["name"], prop=prop["name"], at=(round(x), round(z))):
					self.assertLess(gap, .05, "a stem hangs above the ground")
					self.assertLess(sample(x, z) - y, .8, "sunk into the ground")

	def test_roads_lead_onto_their_bridges(self):
		"""The land at a bridge belongs to the river, so neither the road nor its clearing comes up to the deck by itself."""
		gaps = []
		for file in sorted((ROOT / "data" / "world" / "props").glob("falwyn_ring_*_bridge_*.json")):
			half = int(file.stem.rsplit("_", 1)[1]) / 2.0
			for bridge in json.loads(file.read_text(encoding="utf-8"))["place"]:
				w, _, y, _ = bridge["rotation"]
				middle, along = np.array(bridge["position"])[[0, 2]], np.array((2.0 * w * y, 1.0 - 2.0 * y * y))
				for side in (along, -along):
					across = np.array((-side[1], side[0]))  # the road may turn away right behind the deck
					points = [middle + side * (half + distance) for distance in np.arange(0.5, 8.0, 0.5)]
					bare = sum(max(path_weight(*(point + across * o)) for o in np.arange(-reach, reach + 0.1, 0.5)) < 0.35
						for point, reach in zip(points, np.arange(0.5, 8.0, 0.5)))
					plants = {p.mesh.rsplit("/", 1)[1] for point in points for p in plants_near(*point, 2.0) if any(t in p.mesh for t in (*TREES, "Sedge_"))}
					if bare > 3 or plants:
						gaps.append(f"{bridge['name']} at {(middle + side * half).round().tolist()}: {bare / 2} m without road, plants {sorted(plants)}")
		self.assertEqual(gaps, [])

	def test_the_bridge_to_the_mages_tower_reaches_both_shores(self):
		"""The island of the tower has to be reachable on foot. The bridge before this one ended 12 m short of it."""
		kit = json.loads((ROOT / "data" / "world" / "props" / "tower_lake_bridge_long.json").read_text(encoding="utf-8"))
		x, deck, start = kit["place"][0]["position"]  # it is turned by half a circle: its parts run along +z
		end = start - min(part["position"][2] for part in kit["worldModel"]["props"]) + 7.0
		for name, z in (("shore", start - .5), ("island", end + .5)):
			with self.subTest(side=name):
				self.assertLess(abs(sample(x, z) - deck), .4, "a step at the end of the deck")

	def test_roads_and_paths_can_be_followed_without_a_gap(self):
		"""Land beside water and around old paths belongs to other graphs, so a road does not come through there by itself."""
		for name, line in self.courses.items():
			if name.startswith(YARD):
				continue
			parts = [line]
			for ford in PLAN["fords"]:
				if name.split(" / ")[0] == ford["way"] and close_to(line, [ford]).any():
					end = line[np.hypot(*(line - np.array(ford["at"])).T).argmin()]
					parts.append(np.linspace(end, ford["at"], 2 + int(np.hypot(*(end - np.array(ford["at"]))) / STEP)))
			for part in parts:
				ahead = np.diff(part, axis=0)
				across = np.stack([-ahead[:, 1], ahead[:, 0]], axis=1) / np.hypot(*ahead.T)[:, None]
				gap = 0
				for point, side in zip(part, across):
					seen = max(path_weight(*(point + side * o)) for o in range(-3, 4)) > .3 or is_water(*point)
					gap = 0 if seen else gap + 1
					with self.subTest(way=name, at=tuple(point.round())) if gap == 4 else nullcontext():
						self.assertLess(gap, 4, f"no road to be seen for {3 * STEP:.0f} m")

	def test_no_tree_stands_on_a_road_or_path(self):
		"""The clearing beside a road ends at the area of another graph, and hand-planted trees of the old land do not know the road."""
		for name, line in self.courses.items():
			near = {(int(np.floor(x / PAGE)) + 32, int(np.floor(z / PAGE)) + 32) for x, z in np.vstack([line - 2, line + 2])}
			trees = np.array([i.position for spot in near for i in page_plants(*spot) if any(t in i.mesh for t in TREES)]).reshape(-1, 3)[:, [0, 2]]
			blocked = [tuple(t.round()) for t in trees if np.abs(line - t).sum(axis=1).min() < 3 and np.hypot(*(line - t).T).min() < 1.6]
			giants = np.array([i.position for spot in near for i in page_plants(*spot) if "/Giant_" in i.mesh]).reshape(-1, 3)[:, [0, 2]]
			blocked += [tuple(t.round()) for t in giants if np.hypot(*(line - t).T).min() < 5]  # their roots reach that far
			with self.subTest(way=name):
				self.assertEqual([], blocked[:3])

	def test_no_wood_stands_twice_at_the_same_spot(self):
		"""Happens when an old plant file is put back beside a newer run of its generator: every plant is drawn twice."""
		for x in range(26, 37):
			for z in range(27, 37):
				spots = [(i.mesh, round(i.position[0], 2), round(i.position[2], 2)) for i in page_plants(x, z)]
				with self.subTest(page=f"{x}_{z}"):
					self.assertLess(len(spots) - len(set(spots)), 100)  # a few on the border of two generators are fine

	def test_the_grounds_find_their_grass_and_textures(self):
		"""A ground names its grass models itself. When one is missing the client only logs an error and the land stays bald."""
		grounds = sorted((ROOT / "data/client/Models/Terrain").glob("Ring_*.hmi"))
		self.assertGreater(len(grounds), 5)
		for ground in grounds:
			named = set(re.findall(rb"(?:Models|Textures)/[\x20-\x7e]+?\.(?:hmsh|htex|hmat)", ground.read_bytes()))
			with self.subTest(ground=ground.name):
				self.assertEqual([], [name.decode() for name in named if not (ROOT / "data/client" / name.decode()).is_file()])

	def test_no_way_ends_in_the_open(self):
		"""A way leads to another way, to a place, to a yard where people work, to an old path or out of the ring."""
		ways = {}
		for name, line in self.courses.items():
			ways.setdefault(name.split(" / ")[0], []).append(line)
		yards = np.vstack([line for name, lines in ways.items() if name.startswith(YARD) for line in lines])
		for way in PLAN["roads"] + PLAN["paths"]:
			others = np.vstack([line for name, lines in ways.items() if name != way["name"] and not name.startswith(YARD) for line in lines])
			ends = np.array([end for line in ways[way["name"]] for end in (line[0], line[-1])])
			for planned in (way["course"][0], way["course"][-1]):
				end = ends[np.hypot(*(ends - np.array(planned)).T).argmin()]
				reached = {
					"way": np.hypot(*(others - end).T).min() < 10,
					"yard": np.hypot(*(yards - end).T).min() < 22,
					"place": any(np.hypot(*(end - np.array(plot["at"]))) < plot["radius"] + 6 for plot in PLAN["plots"].values()),
					"old path": any(np.hypot(*(end - np.array(old))) < 10 for old in OLD_WAYS),
					"border": abs(end[0]) > 2640 or abs(end[1]) > 2130,
				}
				with self.subTest(way=way["name"], end=tuple(end.round())):
					self.assertTrue(any(reached.values()), "ends in the open")

	def test_every_place_has_a_level_clearing(self):
		trees = {}
		for name, plot in PLAN["plots"].items():
			if "built" in plot:  # the place stands, with trees of its own; its world model is named there
				self.assertTrue(list((ROOT / "data/client/Models/FalwynRing").glob(f"*/{plot['built']}.hwmo")), plot["built"])
				continue
			(x, z), radius = plot["at"], plot["radius"]
			ring = [(x + r * np.cos(a), z + r * np.sin(a)) for r in np.arange(0, radius * .8, CELL) for a in np.linspace(0, 2 * np.pi, 16, endpoint=False)]
			ring = [p for p in ring if not any(is_water(p[0] + dx, p[1] + dz) for dx in (-12, 0, 12) for dz in (-12, 0, 12))]  # banks of a brook through the place
			slope = [np.degrees(np.arctan(np.hypot(sample(a + 4, b) - sample(a - 4, b), sample(a, b + 4) - sample(a, b - 4)) / 8)) for a, b in ring]
			with self.subTest(place=name, what="slope"):
				self.assertLess(np.percentile(slope, 90), 6.0)
			for column in {int(np.floor((x + s) / PAGE)) + 32 for s in (-radius, radius)}:
				for row in {int(np.floor((z + s) / PAGE)) + 32 for s in (-radius, radius)}:
					if (column, row) not in trees:
						trees[column, row] = np.array([i.position for i in page_plants(column, row) if any(t in i.mesh for t in TREES)]).reshape(-1, 3)
					inside = np.hypot(trees[column, row][:, 0] - x, trees[column, row][:, 2] - z) < radius * .9
					with self.subTest(place=name, what="trees"):
						self.assertEqual(0, int(inside.sum()))

	def test_waters_look_the_same_across_tiles_and_pages(self):
		"""A brook crosses pages and passes under roads. Its bed and its surface must not change along a straight line there."""
		bare, torn = [], []
		for file in sorted((WORLD / "Terrain").glob("*.tile")):
			column, row = map(int, file.stem.split("_"))
			if not (26 <= column <= 37 and 27 <= row <= 37):
				continue
			tile = page(column, row)
			wet = (tile.water_cells() & (tile.water_heights[:-1, :-1] > tile.outer[:-1, :-1]))
			for z, x in np.argwhere(wet.reshape(16, 8, 16, 8).sum((1, 3)) >= 8):
				if tile.materials[z * 16 + x].endswith("/Oakenshire_Trail.hmi"):  # has no texture for a river bed
					bare.append((round((column - 32 + (x + .5) / 16) * PAGE), round((row - 32 + (z + .5) / 16) * PAGE)))
			for right, down in ((1, 0), (0, 1)):
				if not (WORLD / "Terrain" / f"{column + right}_{row + down}.tile").exists():
					continue
				other = page(column + right, row + down)
				river, beyond = (np.repeat(np.repeat(t.water_type == 1, 8, 0), 8, 1) & t.water_cells() for t in (tile, other))
				crossing = river[:, -1] & beyond[:, 0] if right else river[-1] & beyond[0]
				if crossing.any() and tile.water_material != other.water_material:
					torn.append((file.stem, tile.water_material, f"{column + right}_{row + down}", other.water_material))
		self.assertEqual([], bare, "ground under water without the texture of a river bed, see docs/pcg-rivers.md")
		self.assertEqual([], torn, "the surface of a river changes at the border of a page")

	def test_light_changes_slowly_from_place_to_place(self):
		"""The places lie close together. Pictures are taken with a blend time of 0, which must not get into the data."""
		zones, profiles = load_light()
		used = {zone.environment_profile for zone in zones.values() if zone.id in RING_ZONES or zone.parentzone in RING_ZONES}
		self.assertGreaterEqual(len(used), 5)
		self.assertEqual([], [profiles[i].name for i in sorted(used) if profiles[i].transition_seconds < 10.0])



if __name__ == "__main__":
	unittest.main()
