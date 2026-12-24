# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Recipes for wind one can see: the glider, the updrafts that carry it and the gates it has to fly through.

Run from the repo root::

    python tools/particle_gen/recipes/wind.py

Writes four effects to ``data/client/Particles/``. The client places all of them itself:

* ``GliderOpen.hpar`` -- one-shot when the canopy snaps open above the head: air is pressed out in hairlines, dust and lint
  fly out of the linen.
* ``GliderTrail.hpar`` -- loop on each wing tip: thin lines of torn air behind the glider.
* ``Updraft.hpar`` -- loop: a column of rising air, authored for a footprint of 6 x 6 units. The client fits the boxes and the
  rates to the footprint of each updraft. It stands among buildings, so it stays sparse and pale.
* ``QuestGate.hpar`` -- loop: light that streams along one edge of a quest gate, authored as a post 10 units high around the
  origin that streams upwards. The client turns it for the lintel and fits its length. Seen from a hundred units away.
"""

import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))

import fx_common as fx  # noqa: E402
import hpar  # noqa: E402
from hpar import ParticleSystem  # noqa: E402

AIR = (0.72, 0.86, 1.00)
AIR_DEEP = (0.42, 0.60, 0.95)
LINEN = (0.86, 0.80, 0.68)
GOLD = (1.00, 0.76, 0.34)
GOLD_PALE = (1.00, 0.92, 0.66)


def glider_open():
    """Air bursts out sideways under the canopy, lint and dust hang behind. About 60 particles, 1 s."""
    return ParticleSystem(emitters=[
        fx.once(fx.threads("Air", 0.030, 1.0, AIR, 0.8, 0.55, 0.5, 0.15, 1.5, trail=0.22, end_colour=AIR_DEEP,
                           min_start_speed=3.0, max_start_speed=6.5, drag=3.0, noise_amplitude=2.0), 16),
        fx.once(fx.dust("Dust", 0.8, 1.0, LINEN, 0.30, 0.9, shape_extents=(1.1, 0.2, 0.4), min_start_speed=0.5,
                        max_start_speed=1.6, drag=2.0), 9, spread=0.08),
        fx.once(fx.splinters("Lint", 0.030, LINEN, 0.9, 1.0, 1.3, 0.2, thickness=0.4, spin=6.0,
                             min_velocity=(-0.6, 0.1, -0.6), max_velocity=(0.6, 1.0, 0.6), gravity=(0.0, -0.7, 0.0),
                             noise_amplitude=1.2, material_name=fx.CHIP), 26),
    ])


def glider_trail():
    """Three hairlines that weave behind the wing tip. About 6 live."""
    return ParticleSystem(emitters=[
        fx.flight("Torn Air", 0.030, 3.2, AIR, 0.55, 0.05, 1.8, 0.55, lifetime=1.5, end_colour=AIR_DEEP),
        fx.threads("Curls", 0.016, 7.0, AIR, 0.45, 0.9, 0.05, 0.05, 0.0, trail=0.5, end_colour=AIR_DEEP,
                   simulation_space=hpar.SIM_WORLD, noise_amplitude=2.4),
    ])


def updraft():
    """Long threads that wind upwards, with bits of straw between them. About 25 live."""
    box = dict(shape=hpar.SHAPE_BOX, warmup_time=4.0)
    return ParticleSystem(emitters=[
        fx.threads("Rising Air", 0.050, 5.0, AIR, 0.34, 3.4, 0.0, 0.0, 0.22, trail=0.75, end_colour=AIR_DEEP,
                   shape_extents=(6.0, 0.2, 6.0), min_velocity=(0.0, 3.2, 0.0), max_velocity=(0.0, 5.2, 0.0),
                   noise_amplitude=1.5, noise_frequency=0.8, drag=0.0, **box),
        fx.sparks("Motes", 0.045, LINEN, 0.55, 4.2, 0.0, 0.0, 2.4, shape_extents=(6.0, 0.5, 6.0),
                  min_velocity=(0.0, 1.6, 0.0), max_velocity=(0.0, 3.2, 0.0), orbital_speed=0.7, drag=0.0, **box),
    ])


def quest_gate():
    """One post of the gate: ribbons and sparks that stream along it, and light in the air that shows the shape from
    afar. About 90 live for 10 units."""
    box = dict(shape=hpar.SHAPE_BOX, warmup_time=2.5)
    return ParticleSystem(emitters=[
        fx.halo("Glow", 1.9, 7.0, GOLD, 0.16, 1.6, shape_extents=(0.2, 10.0, 0.2), **box),
        fx.threads("Stream", 0.13, 11.0, GOLD, 0.95, 2.2, 0.0, 0.0, 1.6, trail=0.60, end_colour=GOLD_PALE,
                   shape_extents=(0.5, 10.0, 0.5), min_velocity=(0.0, 2.0, 0.0), max_velocity=(0.0, 3.2, 0.0),
                   noise_amplitude=0.9, noise_frequency=0.9, drag=0.0, trail_segments=16, **box),
        fx.threads("Fine Stream", 0.05, 11.0, GOLD_PALE, 0.95, 2.0, 0.0, 0.0, 2.4, trail=0.50, end_colour=GOLD,
                   shape_extents=(0.8, 10.0, 0.8), min_velocity=(0.0, 2.4, 0.0), max_velocity=(0.0, 4.2, 0.0),
                   noise_amplitude=1.6, drag=0.0, trail_segments=16, **box),
        fx.sparks("Sparks", 0.075, GOLD_PALE, 1.0, 2.2, 0.0, 0.0, 13.0, shape_extents=(0.9, 10.0, 0.9),
                  min_velocity=(-0.2, 0.6, -0.2), max_velocity=(0.2, 2.6, 0.2), drag=0.0, **box),
    ])


if __name__ == "__main__":
    for name, build in (("GliderOpen", glider_open), ("GliderTrail", glider_trail), ("Updraft", updraft),
                        ("QuestGate", quest_gate)):
        fx.write(build(), "", name + ".hpar")
