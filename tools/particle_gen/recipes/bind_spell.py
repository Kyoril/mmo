# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Bind (spell 17): the soul is tied to a hearth. Run from the repo root::

    py -3.14 tools/particle_gen/recipes/bind_spell.py

Writes ``data/client/Particles/Bind/BindCast.hpar``, a one-shot at the feet of the one who is bound.

Art direction: everything is drawn **in**. Fronts close from outside onto the spot, threads of the soul's pale blue
spiral inwards and tie themselves around the body. Then the hearth answers with ember light from the ground.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import hpar
from cleric_common import SUN, circle, rays, winding
from hpar import ParticleSystem

HEARTH = (1.00, 0.66, 0.32)
HEARTH_HOT = (1.00, 0.86, 0.60)
HEARTH_EDGE = (0.94, 0.42, 0.14)
SOUL = (0.72, 0.90, 1.00)
SOUL_DEEP = (0.42, 0.70, 0.98)


def bind_cast():
    """~2.8 s: the hearth's circle opens, a front closes onto the spot, blue threads spiral in from three units away and
    tie themselves around the body. At 0.8 s the knot is tied: warm light, shafts, and embers that rise out of the circle."""
    return ParticleSystem(emitters=[
        circle("Hearth Circle", 4.6, HEARTH, 1.0, 2.6, grow=0.9),
        fx.ground_front("Binding Front", 9.0, 0.8, HEARTH, 0.8, 0.95),
        # High drag, so that the pull follows the thread on its way around: without it they circle and never arrive.
        winding("Soul Threads", 16, 0.034, SOUL, SOUL_DEEP, 1.25, 2.8, 0.05, 0.4, 3.0, 0.0, trail=0.55, spread=0.55,
                shape_extents=(2.6, 0.4, 0.9), radial_acceleration=-15.0, drag=6.0, gravity=(0.0, 4.5, 0.0),
                noise_amplitude=0.3),
        winding("Soul Knot", 12, 0.026, SOUL, SOUL_DEEP, 1.3, 0.46, 0.15, 1.2, 6.0, 0.8, trail=0.5, delay=0.6,
                spread=0.7),
        rays("Hearth Shafts", 9, 0.32, 5.0, SUN, 0.65, 1.1, 0.7, delay=0.75, spread=0.6),
        fx.flash("Hearth Light", 4.0, HEARTH, 0.8, 0.9, lift=0.9, delay=0.78),
        fx.once(fx.embers("Hearth Embers", 0.026, HEARTH_HOT, 1.0, lifetime=1.4, speed=0.4, trail=0.14,
                          end_colour=HEARTH_EDGE, shape=hpar.SHAPE_CYLINDER, shape_extents=(1.0, 0.2, 1.6),
                          gravity=(0.0, 1.5, 0.0), noise_amplitude=3.0,
                          min_velocity=(-0.1, 0.5, -0.1), max_velocity=(0.1, 1.8, 0.1)), 46,
                delay=0.7, spread=0.7),
    ])


def main():
    fx.write(bind_cast(), "Bind", "BindCast.hpar")


if __name__ == "__main__":
    main()
