# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards the index of buildings that reach far over their terrain page (docs/placement-reach.md).

Client and editor load a building with the page its origin lies in. One that reaches 50 m or more over the border of
that page is listed in Worlds/<n>/<n>/Entities/Reach.wrch and stays loaded with every page it stands on. A stale index
would let a town vanish around the player again, so this compares it with the placements and models of every world.

Skips rather than fails when the data submodule is unavailable.
"""

import math
import struct
import sys
import unittest
from functools import lru_cache
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/world"))

from worldkit.formats.hwmo import parse_hwmo  # noqa: E402
from worldkit.formats.wobj import parse_wobj  # noqa: E402

CLIENT = ROOT / "data/client"
PAGE_SIZE = 1600.0 / 3.0
MINIMUM_OVERHANG = 50.0		# MinimumPlacementOverhang in src/shared/game_common/placement_reach.h
MAX_DEPTH = 8				# nested child models, as in world_model_bounds.cpp
TOLERANCE = 0.5				# meters a corner may differ from the engine's 32 bit result


def place(bounds, position, rotation, scale):
	"""The box around a box that was scaled, rotated (w, x, y, z) and moved."""
	w, x, y, z = rotation
	matrix = np.array([
		[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
		[2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
		[2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]])
	corners = np.array([[bounds[i][0], bounds[j][1], bounds[k][2]] for i in (0, 1) for j in (0, 1) for k in (0, 1)])
	corners = (corners * np.array(scale)) @ matrix.T + np.array(position)
	return corners.min(0), corners.max(0)


@lru_cache(None)
def model_bounds(path, depth=0):
	model = parse_hwmo(CLIENT / path)
	low, high = np.array(model.bounds_min), np.array(model.bounds_max)
	if depth < MAX_DEPTH:
		for child in model.children:
			child_path = child.model.replace("\\", "/")
			if child.visible and child_path and child_path != path:
				child_low, child_high = place(model_bounds(child_path, depth + 1), child.position, child.rotation, child.scale)
				low, high = np.minimum(low, child_low), np.maximum(high, child_high)
	return low, high


def page(coordinate):
	return min(max(math.floor(coordinate / PAGE_SIZE) + 32, 0), 63)


def read_index(path):
	"""{unique id: (origin page, (min x, min z, max x, max z))}"""
	if not path.is_file():
		return {}
	data = path.read_bytes()
	magic, size, version, count = struct.unpack_from("<4sIII", data)
	assert magic == b"HCRW" and size == len(data) - 8 and version == 1, f"{path} is no index of version 1"
	entries = [struct.unpack_from("<QHBBBB", data, 16 + 14 * i) for i in range(count)]
	return {entry[0]: (entry[1], entry[2:]) for entry in entries}


class PlacementReachTest(unittest.TestCase):
	def test_index_matches_the_world(self):
		folders = sorted((CLIENT / "Worlds").glob("*/*/Entities"))
		if not folders:
			self.skipTest("no worlds, the data submodule is not checked out")

		problems = []
		buildings = 0
		for folder in folders:
			index = read_index(folder / "Reach.wrch")
			placements = {}
			folder_pages = {}
			for file in folder.glob("*/*.wobj"):
				placement = parse_wobj(file)
				if placement.kind == "wmo":
					self.assertEqual(int(file.stem), placement.unique_id, f"{file} is not named after its id")
					placements[placement.unique_id] = placement
					folder_pages[placement.unique_id] = int(file.parent.name)
			buildings += len(placements)

			for unique_id in index.keys() - placements.keys():
				problems.append(f"{folder.parent.name}: {unique_id} is in the index but not in the world")

			for unique_id, placement in placements.items():
				low, high = place(model_bounds(placement.asset.replace("\\", "/")), placement.position, placement.rotation, placement.scale)
				x, z = page(placement.position[0]), page(placement.position[2])
				start_x, start_z = (x - 32) * PAGE_SIZE, (z - 32) * PAGE_SIZE
				overhang = max(start_x - low[0], high[0] - start_x - PAGE_SIZE, start_z - low[2], high[2] - start_z - PAGE_SIZE)

				entry = index.get(unique_id)
				name = f"{folder.parent.name}: {placement.asset} ({unique_id}), {overhang:.0f} m over its page,"
				if entry is None:
					if overhang >= MINIMUM_OVERHANG + TOLERANCE:
						problems.append(f"{name} is not in the index")
					continue
				if overhang < MINIMUM_OVERHANG - TOLERANCE:
					problems.append(f"{name} does not belong in the index")

				if entry[0] != folder_pages[unique_id]:
					problems.append(f"{name} is stored with page {folder_pages[unique_id]} but the index says {entry[0]}")

				# Both ways of rounding are fine for a corner right on a border
				def pages(margin):
					return (min(x, page(low[0] - margin)), min(z, page(low[2] - margin)), max(x, page(high[0] + margin)), max(z, page(high[2] + margin)))
				if entry[0] != (x << 8 | z) or entry[1] not in (pages(TOLERANCE), pages(-TOLERANCE)):
					problems.append(f"{name} stands on pages {pages(0)} but the index says {entry[1]}")

		self.assertGreater(buildings, 0, "no building found, so nothing was compared")
		self.assertEqual([], problems, "Run mmo_edit --bake-placement-reach Worlds/<n>/<n> for the worlds named here.")


if __name__ == "__main__":
	unittest.main()
