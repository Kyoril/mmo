# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Both human rigs carry the whole walk family. Without the side walks a strafing walker falls back to "Walk"
and slides sideways. The clips also share the length of "Walk", so that the feet stay in step while they blend."""

import struct
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
RIGS = [
    "Models/Character/Human/Female/HumanFemale_V2.skel",
    "Models/Character/Human/Male/HumanMale.skel",
]
SIDE_WALKS = ["WalkLeft", "WalkRight", "WalkForwardLeft", "WalkForwardRight"]


def clip_durations(path):
    """Clip name -> duration in seconds, see SkeletonSerializer::Export."""
    data = path.read_bytes()
    clips = {}
    pos = 0
    while pos < len(data):
        magic = data[pos:pos + 4]
        size, = struct.unpack_from("<I", data, pos + 4)
        if magic in (b"ANIM", b"MINA"):
            length = data[pos + 8]
            name = data[pos + 9:pos + 9 + length].decode()
            clips[name], = struct.unpack_from("<f", data, pos + 9 + length)
        pos += 8 + size
    return clips


class WalkClipTests(unittest.TestCase):
    def test_every_human_rig_has_the_side_walks_in_step_with_walk(self):
        for rig in RIGS:
            clips = clip_durations(ROOT / "data/client" / rig)
            for name in SIDE_WALKS:
                with self.subTest(rig=rig, clip=name):
                    self.assertIn(name, clips)
                    self.assertAlmostEqual(clips[name], clips["Walk"], places=3)


if __name__ == "__main__":
    unittest.main()
