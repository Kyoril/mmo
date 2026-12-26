# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""deploy/patch/texture_limits.txt against the textures of data/client.

Without this a misspelled exception or a texture without mip levels only shows as a warning of the
nightly's cook job.
"""

import struct
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
CLIENT = REPO / "data" / "client"
LIMITS = REPO / "deploy" / "patch" / "texture_limits.txt"


def read_limits():
	rules = {}
	for line in LIMITS.read_text(encoding="utf-8").splitlines():
		if line.strip() and not line.startswith("#"):
			limit, path = line.split(None, 1)
			rules[path.strip()] = int(limit)
	return rules


@unittest.skipUnless((CLIENT / "Textures").is_dir(), "data/client is not checked out")
class TextureLimitsTest(unittest.TestCase):
	def test_every_path_exists(self):
		missing = [path for path in read_limits() if not (CLIENT / path).exists()]
		self.assertEqual(missing, [])

	def test_every_texture_can_be_reduced_to_its_limit(self):
		rules = read_limits()
		stuck = []
		for folder in (path for path in rules if path.endswith("/")):
			for file in (CLIENT / folder).rglob("*.htex"):
				name = file.relative_to(CLIENT).as_posix()
				limit = rules[max((path for path in rules if name == path or (path.endswith("/") and name.startswith(path))), key=len)]
				with open(file, "rb") as handle:
					header = handle.read(142)
				width, height = struct.unpack_from("<HH", header, 10)
				mips = sum(1 for length in struct.unpack_from("<16I", header, 78) if length)
				levels = 0
				while max(width, height) >> levels > limit:
					levels += 1
				if levels >= mips:
					stuck.append("{} ({} x {}, {} mip levels)".format(name, width, height, mips))
		self.assertEqual(stuck, [], "import these with mip levels, or give them their own limit")


if __name__ == "__main__":
	unittest.main()
