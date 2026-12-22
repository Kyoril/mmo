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
from worldkit.formats.hfol import load_hfol  # noqa: E402
from worldkit.formats.hmsh import parse_hmsh  # noqa: E402
from worldkit.formats.wobj import parse_wobj  # noqa: E402
from worldkit.geometry import quat_to_matrix  # noqa: E402

CLIENT = ROOT / "data" / "client"
WORLD = CLIENT / "Worlds" / "Development" / "Development"
WALLS = {"west": 7312084455190362117, "gate": 7312084455190362118, "ascent": 7312084455190362119, "north": 7312084455190362120}

# The way from the fork at the west gate to the arch of the abbey, (x, z).
WAY = [(59.0, 498.0), (54.0, 459.3), (50.3, 432.0), (52.3, 403.9), (52.0, 400.0), (60.0, 362.0), (71.6, 352.1), (73.4, 351.6),
       (75.8, 352.9), (79.1, 363.8), (82.0, 374.0), (87.2, 367.7), (98.0, 345.0), (112.0, 344.0)]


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


def distance_to_way(points):
    """Distance in the ground plane from each (x, z) to the way."""
    points = np.asarray(points, float)
    best = np.full(len(points), 1e9)
    for a, b in zip(WAY, WAY[1:]):
        a, b = np.array(a), np.array(b)
        t = np.clip(((points - a) @ (b - a)) / ((b - a) @ (b - a)), 0, 1)
        best = np.minimum(best, np.linalg.norm(points - (a + t[:, None] * (b - a)), axis=1))
    return best


def job(wall):
    return json.loads((ROOT / "data" / "world" / "kits" / f"abbey_cliffs_{wall}.json").read_text(encoding="utf-8"))


@lru_cache(None)
def mesh_points(mesh):
    return np.concatenate([s.positions for s in parse_hmsh(CLIENT / mesh).submeshes])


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


if __name__ == "__main__":
    unittest.main()
