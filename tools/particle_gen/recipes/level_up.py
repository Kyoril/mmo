# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
A new level. Run from the repo root::

    py -3.14 tools/particle_gen/recipes/level_up.py

Writes ``data/client/Particles/LevelUp.hpar``, a one-shot at the player's feet.

Art direction: a celebration one sees often in a life, so it has to be generous without being loud. A column three times
the height of the hero, woven of threads and narrow shafts, never a solid beam: the hero stays visible in the middle of
it. What goes up comes down again as a rain of fine sparks, and that rain is what one remembers.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import hpar
from cleric_common import GOLD, HONEY, IVORY, SUN, circle, motes, rays, winding
from hpar import ParticleSystem


def level_up():
    """~3.2 s: the circle bursts open and a front runs out, threads race up in both directions around the hero, shafts
    stand up one after the other, sparks are flung out of the top and rain down for a second and a half."""
    return ParticleSystem(emitters=[
        circle("Level Circle", 4.6, GOLD, 1.0, 2.2, spin=0.5, grow=0.3),
        fx.ground_front("Level Front", 0.8, 11.0, IVORY, 0.9, 0.85),
        rays("Level Shafts", 14, 0.36, 6.5, SUN, 0.7, 1.15, 0.8, delay=0.05, spread=1.0),
        winding("Level Threads", 22, 0.036, IVORY, GOLD, 1.35, 0.72, 0.05, 0.3, 5.6, 4.4, trail=0.5, spread=0.95),
        winding("Level Counter Threads", 16, 0.026, GOLD, HONEY, 1.3, 0.6, 0.05, 0.3, -6.6, 4.6, trail=0.42,
                delay=0.1, spread=0.9),
        # Flung up to about five units, then it rains.
        fx.once(fx.embers("Level Rain", 0.030, IVORY, 1.0, lifetime=2.1, speed=1.6, trail=0.09, end_colour=HONEY,
                          shape=hpar.SHAPE_CYLINDER, shape_extents=(0.3, 0.8, 0.3), min_velocity=(-1.0, 6.0, -1.0),
                          max_velocity=(1.0, 10.0, 1.0), gravity=(0.0, -7.0, 0.0), drag=0.5, noise_amplitude=2.0), 56,
                delay=0.1, spread=0.7),
        fx.once(motes("Level Glitter", 0.030, IVORY, 1.9, 0.0, 0.3, 3.6, -0.6, shape_extents=(0.9, 3.6, 1.4)), 40,
                delay=0.5, spread=0.9),
    ])


def main():
    fx.write(level_up(), "", "LevelUp.hpar")


if __name__ == "__main__":
    main()
