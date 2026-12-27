# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards that every model with a collision recipe also has its collision.

A recipe (editor-only chunk CSRC) says which shapes and submeshes block the player. Client, world server and navigation
read only the tree that is baked from it (chunk COLL). A generated model with a recipe and no tree looks right in every
picture, and people fall through it. `mmo_edit --rebake-collision <mesh>` bakes the tree.

Skips rather than fails when the data submodule is unavailable.
"""

import struct
import unittest
from pathlib import Path

MODELS = Path(__file__).resolve().parents[2] / "data/client/Models"
RECIPE, TREE = b"CRSC", b"LLOC"		# the engine writes the four letters in reverse


def chunk_names(path):
	names, size = set(), path.stat().st_size
	with path.open("rb") as file:
		while file.tell() + 8 <= size:
			name, length = struct.unpack("<4sI", file.read(8))
			names.add(name)
			file.seek(length, 1)
	return names


@unittest.skipUnless(MODELS.is_dir(), "data/client is not checked out")
class MeshCollisionBakedTests(unittest.TestCase):
	def test_every_collision_recipe_is_baked(self):
		recipes, missing = 0, []
		for path in sorted(MODELS.rglob("*.hmsh")):
			names = chunk_names(path)
			if RECIPE in names:
				recipes += 1
				if TREE not in names:
					missing.append(path.relative_to(MODELS).as_posix())
		self.assertGreater(recipes, 0, "no model with a recipe found: is the chunk name still right?")
		self.assertEqual([], missing, "models people fall through; bake them with mmo_edit --rebake-collision")


if __name__ == "__main__":
	unittest.main()
