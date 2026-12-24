# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Recipes for the ambient effects of the valley's old-magic places and beings.

Run from the repo root::

    python tools/particle_gen/recipes/old_magic_places.py

Writes two looping effects to ``data/client/Particles/OldMagic/``:

* ``FairyRing_Motes.hpar`` -- fireflies over the mushroom ring under the oak in the River Meadows. Small lights that go on
  and off while they wander, a few threads that wind out of the ground, a breath of mist between the mushrooms. By day
  they are hardly there, at night they mark the ring.
* ``Wisp.hpar`` -- a will-o'-wisp: a small cold flame in a ball of circling threads. It leaves sparks and threads behind
  where it drifts.

The first is placed at scale 1 by a small world model (``data/world/props/old_magic_fairy_ring.json``), so its numbers are
world units. The wisp is not placed anywhere: it is meant for the idle kit of a creature's aura visualization.
"""

import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))

import fx_common as fx  # noqa: E402
import hpar  # noqa: E402
from hpar import ParticleSystem, color_curve  # noqa: E402

FAIRY = (0.62, 1.00, 0.38)
FAIRY_WARM = (0.95, 0.98, 0.48)
MIST = (0.52, 0.78, 0.62)
WISP_CORE = (0.72, 1.00, 0.95)
WISP_BODY = (0.18, 0.82, 0.70)
WISP_DEEP = (0.08, 0.36, 0.62)


def firefly(colour, alpha):
    """Goes on, glows, goes off, twice in a life."""
    on, off = colour + (alpha,), colour + (0.0,)
    return color_curve((0.0, off), (0.10, on), (0.24, on), (0.40, off), (0.55, off), (0.66, on), (0.80, on), (1.0, off))


def fairy_ring():
    """Knee-high fireflies inside the ring, rising threads, ground mist. About 50 live."""
    return ParticleSystem(emitters=[
        fx.mist("Ring Mist", 2.4, 1.8, MIST, 0.06, 6.0, warmup_time=6.0, shape_extents=(1.7, 0.1, 1.7),
                offset=(0.0, 0.25, 0.0)),
        fx.threads("Rising Threads", 0.030, 1.8, FAIRY, 0.75, 4.0, 1.7, 0.1, 0.25, trail=1.1, end_colour=FAIRY_WARM,
                   warmup_time=4.0, shape_extents=(1.7, 0.1, 0.4), min_velocity=(0.0, 0.18, 0.0),
                   max_velocity=(0.0, 0.42, 0.0), noise_amplitude=1.1, noise_frequency=0.8),
        fx.sparks("Fireflies", 0.060, FAIRY_WARM, 1.0, 7.0, 1.8, 1.0, 3.4, warmup_time=7.0,
                  shape_extents=(1.8, 1.0, 1.8), offset=(0.0, 0.6, 0.0), noise_amplitude=0.9, noise_frequency=0.7,
                  color_over_lifetime=firefly(FAIRY_WARM, 1.0)),
        fx.sparks("Dust", 0.022, FAIRY, 1.0, 3.5, 1.9, 0.3, 7.0, warmup_time=3.5, shape_extents=(1.9, 0.3, 1.9),
                  offset=(0.0, 0.2, 0.0), min_velocity=(-0.03, 0.03, -0.03), max_velocity=(0.03, 0.18, 0.03)),
    ])


def wisp():
    """A cold flame, about 0.5 units across, that keeps its shape while it moves. About 50 live."""
    ramp = color_curve((0.0, WISP_CORE + (0.0,)), (0.15, WISP_CORE + (0.7,)), (0.5, WISP_BODY + (0.6,)),
                       (1.0, WISP_DEEP + (0.0,)))
    return ParticleSystem(emitters=[
        fx.halo("Halo", 1.3, 2.4, WISP_BODY, 0.16, 1.5, warmup_time=1.5),
        fx.flames("Cold Flame", 0.34, 13.0, ramp, 0.75, shape_extents=(0.04, 0.0, 0.0),
                  min_velocity=(-0.03, 0.20, -0.03), max_velocity=(0.03, 0.50, 0.03), offset=(0.0, 0.03, 0.0)),
        fx.core("Core", 0.15, 7.0, WISP_CORE, 0.9, 0.6),
        fx.threads("Shell", 0.022, 6.0, WISP_BODY, 0.9, 1.3, 0.24, 0.2, 3.2, trail=0.45, end_colour=WISP_CORE,
                   orbit_axis=hpar.ORBIT_PER_PARTICLE, shape_extents=(0.24, 0.2, 0.05)),
        fx.threads("Wake", 0.020, 3.0, WISP_BODY, 0.6, 2.2, 0.14, 0.2, 0.0, trail=0.9, end_colour=WISP_DEEP,
                   simulation_space=hpar.SIM_WORLD, noise_amplitude=1.4),
        fx.sparks("Wake Sparks", 0.026, WISP_CORE, 1.0, 2.4, 0.16, 0.25, 7.0, simulation_space=hpar.SIM_WORLD,
                  min_velocity=(-0.05, -0.18, -0.05), max_velocity=(0.05, 0.05, 0.05)),
    ])


if __name__ == "__main__":
    fx.write(fairy_ring(), "OldMagic", "FairyRing_Motes.hpar")
    fx.write(wisp(), "OldMagic", "Wisp.hpar")
