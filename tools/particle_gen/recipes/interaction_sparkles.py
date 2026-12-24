# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
The sparkle around everything the player can use or loot: ``Particles/Sparkles.hpar``.

It has to do two things: catch the eye from twenty units away, by day too, and not get in the way of the object
itself. So it is made of points of light on the object's outline, a few glints that are large enough for the
distance, and single threads that rise around it.

The client fits the cylinder emitters to the size of the object (``InteractionSparkles::Fit``). They are authored for
the reference size in ``interaction_sparkle_area.h``: radius 0.5, height 0.6.

    python tools/particle_gen/recipes/interaction_sparkles.py
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
from hpar import ParticleSystem, color_curve, float_curve

GOLD = (1.00, 0.80, 0.42)
PALE = (1.00, 0.92, 0.70)
RADIUS, HEIGHT = 0.5, 0.6


def sparkles():
    dust = fx.sparks("Glitter", 0.062, PALE, 1.0, 1.9, RADIUS, HEIGHT, rate=18.0, noise_amplitude=0.5,
                     min_velocity=(-0.04, 0.05, -0.04), max_velocity=(0.04, 0.32, 0.04))
    # A glint opens and closes once.
    glint = fx.halo("Glints", 0.34, 7.0, GOLD, 0.0, 0.8, min_start_size=0.16,
                    shape=fx.hpar.SHAPE_CYLINDER, shape_extents=(RADIUS, HEIGHT, 0.2), material_name=fx.SPARK,
                    size_over_life=float_curve((0.0, 0.1), (0.35, 1.0), (1.0, 0.1)),
                    color_over_lifetime=color_curve((0.0, PALE + (0.0,)), (0.35, PALE + (1.0,)), (1.0, GOLD + (0.0,))))
    rising = fx.threads("Rising threads", 0.044, 4.0, GOLD, 0.9, 2.2, RADIUS, 0.1, 1.5, trail=0.8,
                        min_velocity=(0.0, 0.25, 0.0), max_velocity=(0.0, 0.50, 0.0), noise_amplitude=1.1)
    # Hardly visible close by, but from a distance it is the light that shows where to go.
    glow = fx.halo("Glow", 2.2, 1.4, GOLD, 0.07, 1.6, offset=(0.0, HEIGHT * 0.5, 0.0))
    return ParticleSystem(emitters=[glow, rising, dust, glint])


if __name__ == "__main__":
    fx.write(sparkles(), "", "Sparkles.hpar")
