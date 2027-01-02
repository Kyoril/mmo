# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards the set of terrain pages the continent (map 0) is made of.

* Neighbouring pages meet at the same height. An older editor saved blank pages where there was only
  open sea; they lay there as square green islands, up to 48 m above the seabed around them.
* A page is the same everywhere: terrain, distant stand-in, nav mesh and the nav map's list of pages.
  A page taken out of only one of them leaves an island without ground or a nav page that fails to load.
* A ground material names only models and textures that exist. A wrong path shows as an error in the
  client's log alone: the plant is missing, or the ground has no relief.

Reads the small distant pages (.tlod), whose borders are the terrain's own heights, so it takes a second.
"""

import array
import re
import struct
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TERRAIN = ROOT / "data/client/Worlds/Development/Development/Terrain"
NAV = ROOT / "data/editor/nav"
CLIENT = ROOT / "data/client"

PAGES_PER_SIDE = 64
LOD_SIDE = 33

# Distant ground without ocean is lifted up to 0.25 m above the sea, so borders may differ by that much.
MAX_STEP = 0.5


def page_of(path: Path) -> tuple[int, int]:
    x, z = path.name.split(".")[0].split("_")[:2]
    return int(x), int(z)


def read_lod_heights(path: Path) -> array.array:
    """The LOD_SIDE x LOD_SIDE heights of a .tlod file, index x + z * LOD_SIDE."""
    data = path.read_bytes()
    offset = 0
    while offset < len(data):
        magic, size = data[offset:offset + 4], struct.unpack_from("<I", data, offset + 4)[0]
        offset += 8
        if magic == b"LHGT":
            heights = array.array("f")
            heights.frombytes(data[offset:offset + size])
            return heights
        offset += size
    raise ValueError(f"{path} has no heights")


def read_nav_pages(path: Path) -> set[tuple[int, int]]:
    """The pages a nav .map file lists: magic, a flag, then one bit per page, row by row."""
    data = path.read_bytes()
    bits = data[5:]
    return {(i % PAGES_PER_SIDE, i // PAGES_PER_SIDE) for i in range(PAGES_PER_SIDE ** 2)
            if bits[i // 8] >> (i % 8) & 1}


class TerrainPagesDataTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tiles = {page_of(path) for path in TERRAIN.glob("*.tile")}
        if not cls.tiles or not (NAV / "Development.map").exists():
            raise unittest.SkipTest("data submodules unavailable")

    def test_neighbouring_pages_meet_at_the_same_height(self):
        heights = {page_of(path): read_lod_heights(path) for path in TERRAIN.glob("*.tlod")}
        steps = []
        for (x, z), page in heights.items():
            east, south = heights.get((x + 1, z)), heights.get((x, z + 1))
            if east:
                step = max(abs(page[LOD_SIDE - 1 + i * LOD_SIDE] - east[i * LOD_SIDE]) for i in range(LOD_SIDE))
                if step > MAX_STEP:
                    steps.append(f"{x}_{z} | {x + 1}_{z}: {step:.1f} m")
            if south:
                last_row = (LOD_SIDE - 1) * LOD_SIDE
                step = max(abs(page[last_row + i] - south[i]) for i in range(LOD_SIDE))
                if step > MAX_STEP:
                    steps.append(f"{x}_{z} | {x}_{z + 1}: {step:.1f} m")
        self.assertEqual(steps, [])

    def test_a_page_is_the_same_everywhere(self):
        for name, pages in (
            ("distant heights", {page_of(path) for path in TERRAIN.glob("*.tlod")}),
            ("distant colour", {page_of(path) for path in TERRAIN.glob("*_lod.htex")}),
            ("nav mesh", {page_of(path) for path in (NAV / "Development").glob("*.nav")}),
            ("nav map", read_nav_pages(NAV / "Development.map")),
        ):
            with self.subTest(name):
                self.assertEqual(sorted(pages ^ self.tiles), [])


class GroundMaterialFilesTest(unittest.TestCase):
    def test_every_model_and_texture_exists(self):
        folders: dict[Path, set[str]] = {}
        missing = []
        for material in sorted((CLIENT / "Models/Terrain").glob("*.hmi")):
            for name in set(re.findall(rb"(?:Models|Textures)/[\w/\- ]+\.(?:hmsh|htex)", material.read_bytes())):
                path = CLIENT / name.decode()
                if path.parent not in folders:
                    # Without regard to case, as the systems the client runs on.
                    folders[path.parent] = {f.name.lower() for f in path.parent.iterdir()} if path.parent.is_dir() else set()
                if path.name.lower() not in folders[path.parent]:
                    missing.append(f"{material.name}: {name.decode()}")
        self.assertEqual(missing, [])


if __name__ == "__main__":
    unittest.main()
