#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""The grounds of the Hollow Choir abbey: rock walls, pilgrim gate, ponds, churchyard and nave.

Design: docs/superpowers/specs/2026-12-22-hollow-choir-quests-and-grounds-design.md, section 9.
"""

from __future__ import annotations

import json
import math
import sys
import unittest
from functools import lru_cache
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "world"))

from worldkit.cli_query import open_map  # noqa: E402
from worldkit.formats.chunks import iter_chunks  # noqa: E402
from worldkit.formats.hfol import load_hfol  # noqa: E402
from worldkit.formats.hmsh import parse_hmsh  # noqa: E402
from worldkit.formats.hwmo import parse_hwmo  # noqa: E402
from worldkit.formats.wobj import parse_wobj  # noqa: E402
from worldkit.geometry import quat_to_matrix  # noqa: E402

CLIENT = ROOT / "data" / "client"
WORLD = CLIENT / "Worlds" / "Development" / "Development"
WALLS = {"west": 7312084455190362117, "gate": 7312084455190362118, "ascent": 7312084455190362119, "north": 7312084455190362120,
         "court": 7312084455190362125, "yard": 7312084455190362126, "apse": 7312084455190362127}

SITES = {"pilgrim_gate": 7312084455190362121, "ponds": 7312084455190362122, "churchyard": 7312084455190362123,
         "nave": 7312084455190362124}
CHURCH = 5206186936459625784
PLANTS = ("Bush", "Grass", "Vine", "Shrub", "Leaf", "Weed", "Flower", "Marshtail")

# The free aisle of the nave from the wall of the portal room to the altar, (x, z), and the height of its floor.
AISLE = [(160.5, 344.5), (175.0, 346.8), (183.0, 348.6), (191.0, 346.8), (197.5, 344.8)]
NAVE_FLOOR = 31.6

# The painted path from the fork at the west gate to the arch of the abbey, (x, z).
WAY = [(60.0, 498.0), (60.0, 494.4), (60.0, 488.9), (58.6, 482.5), (57.7, 475.3), (58.4, 468.0), (57.7, 461.6),
       (55.0, 454.4), (51.4, 448.0), (47.7, 439.8), (45.9, 432.5), (47.7, 427.0), (48.4, 420.7), (47.7, 415.3),
       (45.5, 406.2), (43.2, 398.5), (41.5, 396.9), (42.5, 392.4), (45.5, 387.8), (47.4, 384.2), (48.7, 376.9),
       (49.8, 370.5), (51.0, 366.0), (54.2, 362.4), (58.3, 359.8), (63.3, 355.1), (67.8, 349.2), (72.4, 346.5),
       (77.4, 345.8), (78.4, 349.0), (78.2, 361.0), (78.6, 368.5), (82.8, 371.9), (86.0, 370.5), (89.6, 364.2),
       (92.4, 357.8), (96.0, 351.0), (99.6, 346.5), (107.8, 344.2), (112.0, 344.0)]

# Where a player stands in the courtyard and on the way through the churchyard to the nave, (x, z). The narrow lawn north
# of the church is left out: it ends at a drop into the valley, not below a wall.
COURT = [(115.0, 345.0), (125.0, 335.0), (125.0, 355.0), (135.0, 352.0), (120.0, 365.0)]
YARD = [(145.0, 362.0), (155.0, 366.0), (165.0, 367.0), (175.0, 366.0), (185.0, 364.0), (195.0, 362.0), (205.0, 360.0),
        (215.0, 352.0), (216.0, 343.0)]


def setUpModule():
    # Only a missing submodule skips; a single missing file is still a failure.
    if not WORLD.is_dir():
        raise unittest.SkipTest("the data/client submodule is not checked out")


@lru_cache(None)
def terrain():
    return open_map(0)[2]


@lru_cache(None)
def props():
    """Every single prop and plant around the abbey: (mesh name, position, rotation, scale)."""
    found = []
    for path in WORLD.glob("Entities/*/*.wobj"):
        try:
            entity = parse_wobj(path)
        except Exception:
            continue
        found.append((entity.asset.split("/")[-1], entity.position, entity.rotation, entity.scale))
    for path in WORLD.glob("Foliage/*.hfol"):
        found += [(i.mesh.split("/")[-1], i.position, i.rotation, i.scale) for i in load_hfol(path).instances]
    return [p for p in found if -40 < p[1][0] < 220 and 270 < p[1][2] < 520]


def near(x, z, radius, *names):
    return [p for p in props() if any(n in p[0] for n in names) and math.hypot(p[1][0] - x, p[1][2] - z) <= radius]


def distance_to_way(points, way=None):
    """Distance in the ground plane from each (x, z) to the way."""
    points = np.asarray(points, float)
    way = way or WAY
    best = np.full(len(points), 1e9)
    for a, b in zip(way, way[1:]):
        a, b = np.array(a), np.array(b)
        t = np.clip(((points - a) @ (b - a)) / ((b - a) @ (b - a)), 0, 1)
        best = np.minimum(best, np.linalg.norm(points - (a + t[:, None] * (b - a)), axis=1))
    return best


def job(wall):
    return json.loads((ROOT / "data" / "world" / "kits" / f"abbey_cliffs_{wall}.json").read_text(encoding="utf-8"))


def site_job(site):
    return json.loads((ROOT / "data" / "world" / "kits" / f"abbey_{site}.json").read_text(encoding="utf-8"))


def lamp_spots():
    """Where the four grave lamps of quest 126 stand, (x, z)."""
    from worldkit.data import load_game_data
    from worldkit.paths import data_dir
    load_game_data()
    import maps_pb2
    maps = maps_pb2.Maps()
    maps.ParseFromString((data_dir() / "maps.data").read_bytes())
    world = next(m for m in maps.entry if m.id == 0)
    return [np.array([o.location.positionx, o.location.positionz]) for o in world.objectspawns if o.objectentry in (52, 53, 54, 55)]


@lru_cache(None)
def mesh_points(mesh):
    return np.concatenate([s.positions for s in parse_hmsh(CLIENT / mesh).submeshes])


def placed(unique_id):
    found = list(WORLD.glob(f"Entities/*/{unique_id}.wobj"))
    return parse_wobj(found[0]) if len(found) == 1 else None


@lru_cache(None)
def parts(unique_id):
    """The single meshes of a placed world model in the world: (mesh path, position, rotation matrix, scale)."""
    entity = placed(unique_id)
    if entity is None:
        return []
    turn, origin = quat_to_matrix(entity.rotation), np.array(entity.position)

    def walk(model, turn, origin, scale):
        for ref in parse_hwmo(CLIENT / model).mesh_refs:
            at, its = turn @ (np.array(ref.position) * scale) + origin, turn @ quat_to_matrix(ref.rotation)
            if ref.mesh.endswith(".hwmo"):
                yield from walk(ref.mesh, its, at, scale * np.array(ref.scale))
            else:
                yield ref.mesh, at, its, scale * np.array(ref.scale)
    return list(walk(entity.asset, turn, origin, np.ones(3)))


def named(found, *names):
    return [p for p in found if any(n in p[0].split("/")[-1] for n in names)]


def solid(found):
    return [p for p in found if not any(n in p[0].split("/")[-1] for n in PLANTS)]


def world_points(part):
    mesh, at, turn, scale = part
    return (mesh_points(mesh) * scale) @ turn.T + at


def foot(part):
    """Middle of the lowest metre of a part, (x, z)."""
    points = world_points(part)
    low = points[points[:, 1] < points[:, 1].min() + 1.0]
    return (low[:, [0, 2]].min(0) + low[:, [0, 2]].max(0)) / 2


def ground_below(points):
    return np.array([terrain().height_at(x, z) for x, z in points[:, [0, 2]]])


def grave_spots():
    kit = json.loads((ROOT / "data" / "world" / "kits" / "hollow_choir_west_front.json").read_text(encoding="utf-8"))
    entity = placed(CHURCH)
    turn, origin = quat_to_matrix(entity.rotation), np.array(entity.position)
    spots = [(turn @ np.array(p["position"], float) + origin)[[0, 2]] for p in kit["props"] if "SM_hc_Grave" in p["mesh"]]
    spots += [p[1][[0, 2]] for p in named(parts(CHURCH), "SM_hc_Grave")]
    spots += [np.array([p[1][0], p[1][2]]) for p in props() if "SM_hc_Grave" in p[0]]
    for unique_id in SITES.values():
        spots += [p[1][[0, 2]] for p in named(parts(unique_id), "SM_hc_Grave")]
    return spots


class RockWallsTest(unittest.TestCase):
    def test_walls_stand(self):
        for wall, unique_id in WALLS.items():
            with self.subTest(wall=wall):
                data = job(wall)
                self.assertTrue((CLIENT / data["worldModel"]["path"]).is_file())
                placed = list(WORLD.glob(f"Entities/*/{unique_id}.wobj"))
                self.assertEqual(len(placed), 1)
                entity = parse_wobj(placed[0])
                self.assertEqual(entity.asset, data["worldModel"]["path"])
                self.assertEqual([round(v, 2) for v in entity.position], data["place"][0]["position"])
                for name in {p[k] for p in data["worldModel"]["props"] for k in ("mesh", "material") if k in p}:
                    self.assertTrue((CLIENT / name).is_file(), name)

    def test_one_rock_family(self):
        for wall in WALLS:
            for prop in job(wall)["worldModel"]["props"]:
                if "/Cliffs/" in prop["mesh"] or "/Stones/" in prop["mesh"]:
                    self.assertIn("Models/HollowChoir/Materials/Abbey", prop.get("material", ""), prop["name"])

    def test_no_boulders_on_walls(self):
        def steepest(x, z):
            return max(terrain().slope_at(x + dx, z + dz) for dx in (-2, 0, 2) for dz in (-2, 0, 2))
        left = [p[1] for p in props() if p[0] == "SM_stone_06.hmsh" and 55 < p[1][0] < 130 and 290 < p[1][2] < 460
                and (steepest(p[1][0], p[1][2]) > 38 or max(p[3]) > 2)]
        self.assertEqual(left, [])

    def test_way_is_free(self):
        for wall in WALLS:
            data = job(wall)
            origin = np.array(data["place"][0]["position"])
            for prop in data["worldModel"]["props"]:
                if "/Cliffs/" not in prop["mesh"] and "/Stones/" not in prop["mesh"]:
                    continue
                centre = np.array(prop["position"]) + origin
                if distance_to_way([centre[[0, 2]]])[0] > 28:
                    continue
                points = (mesh_points(prop["mesh"]) * prop["scale"]) @ quat_to_matrix(prop["rotation"]).T + prop["position"] + origin
                close = points[distance_to_way(points[:, [0, 2]]) < 2.0]
                standing = [p for p in close if 0.15 < p[1] - terrain().height_at(p[0], p[2]) < 3.0]
                self.assertEqual(len(standing), 0, f"{wall}: {prop['name']} stands in the way")


class BareSlopeTest(unittest.TestCase):
    """No bare terrain wall in view of the way, the courtyard or the churchyard.

    Seen over the ground and the rocks; trees and buildings do not count as cover, so the areas are upper bounds.
    Slopes further away than FAR and the lone peak above HIGH are mountains of the landscape, not walls of this place."""

    STEP = 1.0
    STEEP = 40.0
    FAR = 60.0
    HIGH = 52.0
    ALLOWED = 150.0  # square metres per place, in small gaps between the rocks

    @classmethod
    def setUpClass(cls):
        cls.x, cls.z = np.arange(30, 236, cls.STEP), np.arange(282, 450, cls.STEP)
        cls.ground = np.array([[terrain().height_at(x, z) for z in cls.z] for x in cls.x])
        cls.top = cls.ground.copy()
        for wall in WALLS.values():
            for part in named(parts(wall), "SM_Cliff", "SM_RockLarge"):
                cls.raise_top(world_points(part)[cls.triangles(part[0])])

    @staticmethod
    @lru_cache(None)
    def triangles(mesh):
        found, first = [], 0
        for sub in parse_hmsh(CLIENT / mesh).submeshes:
            found.append(np.asarray(sub.indices).reshape(-1, 3).astype(int) + first)
            first += len(sub.positions)
        return np.concatenate(found)

    @classmethod
    def raise_top(cls, corners):
        """Lifts the surface to the triangles, sampled closer than the grid."""
        longest = max(np.linalg.norm(corners[:, 1] - corners[:, 0], axis=1).max(), np.linalg.norm(corners[:, 2] - corners[:, 0], axis=1).max())
        steps = int(np.clip(math.ceil(longest / (cls.STEP * 0.7)), 2, 14))
        for a in range(steps + 1):
            for b in range(steps + 1 - a):
                points = corners[:, 0] * (1 - (a + b) / steps) + corners[:, 1] * (a / steps) + corners[:, 2] * (b / steps)
                i, j = np.round((points[:, 0] - cls.x[0]) / cls.STEP).astype(int), np.round((points[:, 2] - cls.z[0]) / cls.STEP).astype(int)
                on = (i >= 0) & (i < len(cls.x)) & (j >= 0) & (j < len(cls.z))
                np.maximum.at(cls.top, (i[on], j[on]), points[on, 1])

    def bare(self, eyes):
        """Square metres of bare steep ground that is in view from the eyes, and where its cells lie."""
        dx, dz = np.gradient(self.ground, self.STEP)
        slope = np.degrees(np.arctan(np.hypot(dx, dz)))
        i, j = np.nonzero((slope > self.STEEP) & (self.ground < self.HIGH) & (self.top < self.ground + 0.15))
        x, z, y = self.x[i], self.z[j], self.ground[i, j] + 0.4
        seen = np.zeros(len(i), bool)
        for eye_x, eye_z in eyes:
            eye_y = float(terrain().height_at(eye_x, eye_z)) + 2.2
            facing = -dx[i, j] * (eye_x - x) - dz[i, j] * (eye_z - z) + (eye_y - y) > 0
            open_view = ~seen & facing & (np.hypot(x - eye_x, z - eye_z) < self.FAR)
            for t in np.linspace(0.02, 0.96, 60):
                at_x = np.round((eye_x + (x - eye_x) * t - self.x[0]) / self.STEP).astype(int)
                at_z = np.round((eye_z + (z - eye_z) * t - self.z[0]) / self.STEP).astype(int)
                inside = (at_x >= 0) & (at_x < len(self.x)) & (at_z >= 0) & (at_z < len(self.z))
                blocked = np.zeros(len(i), bool)
                blocked[inside] = self.top[at_x[inside], at_z[inside]] > (eye_y + (y - eye_y) * t)[inside]
                open_view &= ~blocked
            seen |= open_view
        return float(np.sum(self.STEP ** 2 / np.cos(np.radians(slope[i, j][seen])))), x[seen], z[seen]

    def check(self, eyes):
        area, x, z = self.bare(eyes)
        self.assertLessEqual(area, self.ALLOWED, f"{area:.0f} m2, x {x.min():.0f}..{x.max():.0f}, z {z.min():.0f}..{z.max():.0f}" if len(x) else "")

    def test_way(self):
        self.check([point for a, b in zip(WAY, WAY[1:]) for point in (a, ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2))])

    def test_court(self):
        self.check(COURT)

    def test_churchyard(self):
        self.check(YARD)


class PilgrimGateTest(unittest.TestCase):
    def test_pilgrim_gate(self):
        gate = parts(SITES["pilgrim_gate"])
        pillars = [foot(p) for p in named(gate, "Column_Ruined", "Archway_Ruined")]
        self.assertEqual(len(pillars), 2)
        left, right = sorted(pillars, key=lambda p: p[0])
        self.assertTrue(5 <= np.linalg.norm(right - left) <= 8, np.linalg.norm(right - left))
        (x0, z0), (x1, z1) = WAY[1], WAY[0]
        middle = x0 + (x1 - x0) * (left[1] - z0) / (z1 - z0)
        self.assertTrue(left[0] < middle < right[0])
        lanterns = [p[1][[0, 2]] for p in named(gate, "WoodLantern")]
        lights = [np.array(v["position"]) + placed(SITES["pilgrim_gate"]).position
                  for v in site_job("pilgrim_gate")["worldModel"]["lights"]]
        for pillar in pillars:
            self.assertLessEqual(np.linalg.norm(pillar - (59, 498)), 15)
            near_by = [at for at in lanterns if np.linalg.norm(at - pillar) <= 3]
            self.assertTrue(near_by, "no lantern at a pillar")
            self.assertTrue(any(np.linalg.norm(v[[0, 2]] - at) < 1.6 for v in lights for at in near_by), "lantern is dark")
        self.assertGreaterEqual(len(named(gate, "SM_hc_Grave")), 3)
        self.assertTrue(named(gate, "Cornice", "Arch_Half"), "no rest of the lintel")

    def test_middle_is_free(self):
        self.assertTrue(parts(SITES["pilgrim_gate"]))
        for part in solid(parts(SITES["pilgrim_gate"])):
            points = world_points(part)
            points = points[distance_to_way(points[:, [0, 2]]) < 2.5]
            if len(points):
                height = points[:, 1] - ground_below(points)
                self.assertFalse(np.any((height > 0.15) & (height < 3.0)), f"{part[0]} stands in the way")


class PondsTest(unittest.TestCase):
    def test_no_desert_ferns(self):
        ferns = [p[1] for p in props() if p[0] in ("SM_Fern1.hmsh", "SM_Fern3.hmsh") and 30 < p[1][0] < 200 and 290 < p[1][2] < 510]
        self.assertEqual(ferns, [])

    def test_lamps_have_graves(self):
        lamps = lamp_spots()
        self.assertEqual(len(lamps), 4)
        graves = grave_spots()
        for lamp in lamps:
            self.assertLessEqual(min(np.linalg.norm(lamp - g) for g in graves), 2.5, lamp)

    def test_shore(self):
        ponds = parts(SITES["ponds"])

        def water_near(x, z, reach):
            return any(terrain().water_depth_at(x + reach * math.cos(a) * r, z + reach * math.sin(a) * r) > 0
                       for a in np.linspace(0, 2 * math.pi, 12, endpoint=False) for r in (0, 0.5, 1))
        rushes = named(ponds, "Marshtail")
        self.assertGreaterEqual(len(rushes), 25)
        for part in rushes:
            self.assertTrue(water_near(part[1][0], part[1][2], 3.0), part[1])
        wood = named(ponds, "SM_log", "SM_branch", "SM_stump", "SM_dry_tree", "OakFallen")
        self.assertGreaterEqual(sum(water_near(p[1][0], p[1][2], 6.0) for p in wood), 4)


class ChurchyardTest(unittest.TestCase):
    def test_churchyard(self):
        yard = parts(SITES["churchyard"])
        graves = [p for p in named(yard, "SM_hc_Grave") if 130 < p[1][0] < 170 and 310 < p[1][2] < 378]
        standing = [p for p in graves if p[2][1, 1] > 0.7]
        self.assertGreaterEqual(len(standing), 24)
        self.assertTrue(any(p[1][2] < 335 for p in graves) and any(p[1][2] > 356 for p in graves), "only one side of the nave")
        for part in graves:
            face = part[2] @ np.array([1.0, 0.0, 0.0])
            if part[2][1, 1] > 0.7:
                self.assertLessEqual(math.degrees(math.atan2(abs(face[2]), face[0])), 15, part[1])
            points = world_points(part)[:, [0, 2]]
            in_nave = (points[:, 0] > 138.8) & (points[:, 0] < 213) & (points[:, 1] > 334.7) & (points[:, 1] < 355.4)
            in_cloister = (points[:, 0] > 171.8) & (points[:, 0] < 197.6) & (points[:, 1] > 310.8) & (points[:, 1] < 336)
            self.assertFalse(np.any(in_nave | in_cloister), part[1])
        self.assertTrue(named(yard, "Wall_Ruined", "Damaged_Wall", "Damaged_Railing"), "no sunken wall")

    def test_dead_trees_are_landmarks(self):
        kit = json.loads((ROOT / "data" / "world" / "kits" / "hollow_choir_west_front.json").read_text(encoding="utf-8"))
        entity = placed(CHURCH)
        spots = [(quat_to_matrix(entity.rotation) @ np.array(p["position"], float) + entity.position, p["scale"])
                 for p in kit["props"] if "SM_Knotwood" in p["mesh"]]
        big = [at for at, scale in spots if scale >= 1.4 and 130 < at[0] < 170 and 310 < at[2] < 378]
        self.assertGreaterEqual(len(big), 2)
        round_trees = [p[1] for p in props() if p[0] == "Tree_01.hmsh" and 130 < p[1][0] < 200 and 310 < p[1][2] < 390]
        self.assertEqual(round_trees, [])


class NaveTest(unittest.TestCase):
    def test_nave_aisle(self):
        nave = parts(SITES["nave"])
        inside = [p for p in nave if 158 < p[1][0] < 211.5 and 336 < p[1][2] < 354]
        fallen = [p for p in named(inside, "Column") if abs(p[2][1, 1]) < 0.4 or "Damaged_Column_0" in p[0]]
        self.assertGreaterEqual(len(fallen), 2)
        self.assertGreaterEqual(len(named(inside, "Bench")), 4)
        self.assertGreaterEqual(len(named(inside, "Bricks")), 4)
        church = [p for p in parts(CHURCH) if 159 < p[1][0] < 209 and 338 < p[1][2] < 352 and p[1][1] < 34 and "Floor" not in p[0]]
        for part in solid(inside) + church:
            points = world_points(part)
            points = points[distance_to_way(points[:, [0, 2]], AISLE) < 2.5]
            height = points[:, 1] - NAVE_FLOOR
            self.assertFalse(np.any((height > 0.2) & (height < 2.5)), f"{part[0]} {part[1]} stands in the aisle")


class NavigationTest(unittest.TestCase):
    """The navigation the servers load leads everywhere the abbey grounds want people to go."""

    @classmethod
    def setUpClass(cls):
        from worldkit.nav import NavError, NavQuery, tool_exe
        try:
            tool_exe("nav_query")
        except NavError as error:
            raise unittest.SkipTest(f"needs the nav_query program: {error}")
        # A busy machine needs longer to load the map; a skip would hide that nothing was checked
        cls.nav = NavQuery(ROOT / "data" / "editor" / "nav", "Development", timeout=90)

    @classmethod
    def tearDownClass(cls):
        cls.nav.close()

    def length(self, start, end):
        points = [p if len(p) == 3 else (p[0], float(terrain().height_at(*p)), p[1]) for p in (start, end)]
        return self.nav.path(*points)

    def test_way_up(self):
        length = self.length((57.0, 485.0), (97.5, 345.0))
        self.assertIsNotNone(length, "no way from the pilgrims' gate to the arch")
        self.assertLess(length, 211.0, "the way up was 200.9 m before the rocks came")

    def test_lamps(self):
        for x, z in lamp_spots():
            self.assertIsNotNone(self.length((97.5, 345.0), (x, z)), f"no way to the lamp at {x:.0f}, {z:.0f}")

    def test_way_into_the_nave(self):
        for x, z in AISLE:
            self.assertIsNotNone(self.length((112.0, 344.0), (x, NAVE_FLOOR + 0.1, z)), f"no way to {x}, {z} in the nave")


class HollowTest(unittest.TestCase):
    """The hollow west of the abbey hill and the view back through the arch."""

    def test_grove_kinds(self):
        graph = json.loads((CLIENT / "Editor/Pcg/Biomes/FalwynForest/Graphs/AbbeyWoodland.hpcgg").read_text(encoding="utf-8"))
        meshes = {entry.split("|")[0] for node in graph["nodes"] if node["type"] == "SpawnMeshes"
                  for entry in node["settings"]["meshes"]["value"].split(";")}
        for mesh in meshes:
            self.assertTrue((CLIENT / mesh).is_file(), mesh)
        trees = {m for m in meshes if "/Trees/" in m and "Bush" not in m and "shrub" not in m}
        self.assertGreaterEqual(len(trees), 6)
        self.assertFalse([m for m in meshes if "/Dreamscape/" in m], "their leaves are neon green beside the abbey's woods")

    def test_view_back_is_open(self):
        in_view = [p[1] for p in props() if "ree" in p[0] and "Bush" not in p[0] and "shrub" not in p[0]
                   and -36 < p[1][0] < 62 and abs(p[1][2] - 345) < 6]
        self.assertEqual(in_view, [])


class CostTest(unittest.TestCase):
    """What the sites cost to draw. The client merges a world model per 64 m cell around its origin, one draw per
    material and cell in every pass (WorldModelClusterSize and WorldModelDetailRadius in world_model_merge.h)."""

    CELL = 64.0
    DETAIL_RADIUS = 1.5

    @staticmethod
    @lru_cache(maxsize=None)
    def mesh(path):
        data = parse_hmsh(CLIENT / path)
        radius = max(float(np.linalg.norm(sub.positions, axis=1).max()) for sub in data.submeshes)
        return [sub.material for sub in data.submeshes], radius, sum(len(sub.indices) // 3 for sub in data.submeshes)

    def test_few_draw_groups(self):
        total = 0
        for name, data in [(wall, job(wall)) for wall in WALLS] + [(site, site_job(site)) for site in SITES]:
            groups = set()
            for prop in data["worldModel"]["props"]:
                materials, radius, _ = self.mesh(prop["mesh"])
                detail = radius * max(prop["scale"]) <= self.DETAIL_RADIUS
                cell = (math.floor(prop["position"][0] / self.CELL), math.floor(prop["position"][2] / self.CELL))
                groups.update((cell, material, detail) for material in ([prop["material"]] if prop.get("material") else materials))
            self.assertLessEqual(len(groups), 25, f"{name}: a cell border of the merged geometry runs through the site")
            total += len(groups)
        self.assertLessEqual(total, 142)

    def test_small_stones_are_light(self):
        total = 0
        for wall in WALLS:
            for prop in job(wall)["worldModel"]["props"]:
                if "/Cliffs/" not in prop["mesh"] and "/Stones/" not in prop["mesh"]:
                    continue
                _, radius, triangles = self.mesh(prop["mesh"])
                total += triangles
                if radius * max(prop["scale"]) < 3.0:
                    self.assertLessEqual(triangles, 300, f"{wall}: {prop['name']} is small but has {triangles} triangles")
        self.assertLess(total, 340_000)  # 335,000 cost 5 % GPU time at most, measured at four places

    def test_light_stones_collide_like_the_full_ones(self):
        light = sorted((CLIENT / "Models" / "HollowChoir").glob("*/*_L[1-4].hmsh"))
        self.assertTrue(light)
        for path in light:
            full = CLIENT / "Models" / "Dreamscape" / path.parent.name / f"{path.stem[:-3]}.hmsh"
            collision = [[bytes(chunk[1]) for chunk in iter_chunks(p.read_bytes(), str(p)) if chunk[0] == b"LLOC"] for p in (path, full)]
            self.assertEqual(collision[0], collision[1], path.name)

    def test_light_stones_are_closed(self):
        """A light copy must not tear the hairline slits of the full mesh open."""
        def open_edges(path):
            total = 0.0
            for sub in parse_hmsh(path).submeshes:
                corners, points = np.unique(np.round(sub.positions, 5), axis=0, return_inverse=True)
                edges = {}
                for face in points.reshape(-1)[np.asarray(sub.indices).reshape(-1, 3)]:
                    if len(set(face.tolist())) == 3:
                        for a, b in zip(face.tolist(), np.roll(face, -1).tolist()):
                            edges[(min(a, b), max(a, b))] = edges.get((min(a, b), max(a, b)), 0) + 1
                total += sum(float(np.linalg.norm(corners[a] - corners[b])) for (a, b), n in edges.items() if n == 1)
            return total
        full = {}
        for path in sorted((CLIENT / "Models" / "HollowChoir").glob("*/*_L[1-4].hmsh")):
            source = CLIENT / "Models" / "Dreamscape" / path.parent.name / f"{path.stem[:-3]}.hmsh"
            full.setdefault(source, open_edges(source))
            with self.subTest(mesh=path.stem):
                self.assertLessEqual(open_edges(path), full[source] * 1.02 + 0.01)


class SitesTest(unittest.TestCase):
    def test_no_neon_leaves(self):
        for site, unique_id in SITES.items():
            self.assertEqual([p[0] for p in named(parts(unique_id), "LeafField")], [], f"{site}: neon green beside the abbey's grey stone")

    def test_sites_stand(self):
        for site, unique_id in SITES.items():
            with self.subTest(site=site):
                data = site_job(site)
                entity = placed(unique_id)
                self.assertIsNotNone(entity)
                self.assertEqual(entity.asset, data["worldModel"]["path"])
                for name in {p[k] for p in data["worldModel"]["props"] for k in ("mesh", "material") if k in p}:
                    self.assertTrue((CLIENT / name).is_file(), name)

    def test_way_is_free(self):
        for site in ("ponds", "churchyard"):
            for part in solid(parts(SITES[site])):
                points = world_points(part)
                points = points[distance_to_way(points[:, [0, 2]]) < 2.0]
                if len(points):
                    height = points[:, 1] - ground_below(points)
                    self.assertFalse(np.any((height > 0.15) & (height < 3.0)), f"{site}: {part[0]} {part[1]} stands in the way")

    def test_nothing_floats(self):
        for site, unique_id in SITES.items():
            for part in named(parts(unique_id), "Grave", "Column", "Archway", "Wall", "Bricks", "Lantern", "Bench", "stump", "Bush", "Marshtail"):
                points = world_points(part)
                floor = np.full(len(points), NAVE_FLOOR) if site == "nave" and 158 < part[1][0] < 211 else ground_below(points)
                self.assertLess(float(np.min(points[:, 1] - floor)), 0.12, f"{site}: {part[0]} {part[1]}")


if __name__ == "__main__":
    unittest.main()
