# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""The simplified plant models (<name>_LOD1.hmsh to <name>_LOD3.hmsh) still look like their plant.

They are written by `mmo_edit --build-foliage-lods`. A tree of few large branches must not lose any of them,
and no level may stand out from the outline of the full model."""

import sys
import unittest
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "world"))

from worldkit.formats.hmsh import MeshData, Submesh, parse_hmsh  # noqa: E402

MODELS = ROOT / "data" / "client" / "Models"

# Crowns of fewer pieces keep all of them (MinPiecesToThinOut in foliage_lod_job.cpp)
DENSE_CROWN = 300

# Share of the pieces a dense crown keeps at each level, with some room for rounding
KEPT = {1: 1.0, 2: 0.45, 3: 0.27}


def count_pieces(sub: Submesh) -> int:
    """Number of loose pieces, found by spreading the smallest vertex number over connected triangles. Triangles without an
    area (some rocks of the kits have them) are no pieces, nobody can see them."""
    _, welded = np.unique(np.round(sub.positions * 10000).astype(np.int64), axis=0, return_inverse=True)
    corners = sub.positions[sub.indices.reshape(-1, 3)]
    area = np.linalg.norm(np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0]), axis=1) / 2
    triangles = welded.ravel()[sub.indices.reshape(-1, 3)][area > 1e-6]
    label = np.arange(welded.max() + 1)
    while True:
        smallest = label[triangles].min(axis=1)
        spread = label.copy()
        for corner in range(3):
            np.minimum.at(spread, triangles[:, corner], smallest)
        if np.array_equal(spread, label):
            return len(np.unique(label[triangles[:, 0]]))
        label = spread


def leaves(mesh: MeshData) -> dict[str, Submesh]:
    """The submeshes by material, without trunks and fruit: loose twigs and small apples may be dropped."""
    return {s.material: s for s in mesh.submeshes if not any(word in s.material for word in ("Bark", "Trunk", "_Branch", "_Apple"))}


class FoliageLodTest(unittest.TestCase):
    def test_simplified_plants_look_like_the_full_ones(self):
        first_levels = sorted(MODELS.rglob("*_LOD1.hmsh"))
        self.assertGreater(len(first_levels), 40)
        for first in first_levels:
            name = first.name.replace("_LOD1.hmsh", "")
            full = parse_hmsh(first.with_name(f"{name}.hmsh"))
            low, high = full.bounds
            triangles = sum(len(s.indices) for s in full.submeshes)
            for level in KEPT:
                if level == 3 and not first.with_name(f"{name}_LOD3.hmsh").is_file():
                    continue  # left out where it would save little
                with self.subTest(plant=name, level=level):
                    lod = parse_hmsh(first.with_name(f"{name}_LOD{level}.hmsh"))
                    lod_low, lod_high = lod.bounds
                    overhang = max((low - lod_low).max(), (lod_high - high).max())
                    self.assertLess(overhang, 0.03 * float(np.linalg.norm(high - low)), "stands out from the plant")

                    count = sum(len(s.indices) for s in lod.submeshes)
                    self.assertLess(count, triangles, "saves nothing")
                    triangles = count

                    kept = leaves(lod)
                    for material, sub in leaves(full).items():
                        pieces = count_pieces(sub)
                        expected = pieces if pieces < DENSE_CROWN else pieces * KEPT[level]
                        self.assertGreaterEqual(count_pieces(kept[material]), expected, f"{material} lost leaves")


if __name__ == "__main__":
    unittest.main()
