# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Talent Reset (spell 199). Run from the repo root::

    py -3.14 tools/particle_gen/recipes/reset_talents.py

Writes ``data/client/Particles/ResetTalents.hpar``, a one-shot at the player's feet.

Art direction: what was learned is let go. The talents are a map of stars, so points of cold light leave the body, and
the lines that tied them together unwind outwards and fade. The colour is that of memory: silver and pale blue.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
from cleric_common import AZURE, SILVER, WARD_HAZE, motes, rays, winding
from hpar import ParticleSystem

VIOLET = (0.62, 0.56, 1.00)


def reset_talents():
    """~2.4 s: a rune circle turns backwards, threads that lay close around the body loosen, widen and climb away, points
    of light rise after them like stars set free."""
    return ParticleSystem(emitters=[
        fx.sigil("Memory Circle", 3.0, SILVER, 0.85, 2.0, spin=-0.8, grow=0.7),
        fx.flash("Memory Light", 3.0, WARD_HAZE, 0.5, 1.2, lift=1.1, delay=0.1),
        rays("Memory Shafts", 8, 0.26, 5.0, SILVER, 0.45, 1.2, 0.6, delay=0.1, spread=0.8),
        winding("Memory Threads", 16, 0.030, SILVER, AZURE, 1.5, 0.36, 0.3, 1.1, -4.2, 2.0, trail=0.6, spread=0.8,
                radial_acceleration=1.1),
        winding("Memory Fine Threads", 12, 0.020, SILVER, VIOLET, 1.4, 0.34, 0.3, 1.1, 5.0, 2.2, trail=0.5, delay=0.1,
                spread=0.8, radial_acceleration=0.9),
        fx.once(motes("Memory Stars", 0.034, SILVER, 1.9, 0.42, 0.3, 1.5, 2.2, radial_acceleration=0.3), 54, delay=0.15,
                spread=1.0),
    ])


def main():
    fx.write(reset_talents(), "", "ResetTalents.hpar")


if __name__ == "__main__":
    main()
