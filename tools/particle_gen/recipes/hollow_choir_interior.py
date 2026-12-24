# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Air of the Hollow Choir: three quiet loops that hang in the rooms of ``Models/Dungeon/HollowChoir_Interior.hwmo``. Run
from the repo root::

    python tools/particle_gen/recipes/hollow_choir_interior.py

Each fills a box of 1.65 x 1.2 x 1.65 units around its origin. They hang all over the dungeon, so none of them has more
than about 20 particles.

* ``Choir_Incense.hpar``: long faint strands of incense that climb slowly, with a few warm motes in them.
* ``Choir_Requiem.hpar``: grey-blue threads that sway where the dead are mourned, and motes.
* ``Choir_Echo.hpar``: violet threads that tremble and are gone, the rest of a tone, and motes.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import hollow_choir_common as hc
from hollow_choir_common import ParticleSystem, float_curve, hpar

INCENSE = (0.92, 0.84, 0.70)
INCENSE_MOTE = (1.00, 0.84, 0.52)
REQUIEM = (0.60, 0.74, 0.92)
ECHO = (0.70, 0.58, 0.96)

BOX = dict(shape=hpar.SHAPE_BOX, shape_extents=(1.65, 1.2, 1.65))


def motes(colour):
    """Sparse points of light that drift upwards and twinkle."""
    return fx.sparks("Motes", 0.030, colour, 0.8, 6.0, 0.0, 0.0, rate=1.9, noise_amplitude=0.12, noise_frequency=0.45,
                     drag=0.0, min_velocity=(-0.08, 0.03, -0.08), max_velocity=(0.08, 0.22, 0.08), **BOX)


def incense():
    """Long faint strands of incense that climb slowly and sway."""
    climb = dict(trail_segments=48, drag=0.5, min_velocity=(-0.03, 0.24, -0.03), max_velocity=(0.03, 0.40, 0.03),
                 gravity=(0.0, 0.14, 0.0), noise_amplitude=0.30, noise_frequency=1.0, **BOX)
    return hc.warm(ParticleSystem(emitters=[
        fx.threads("Incense Strands", 0.10, 1.4, INCENSE, 0.24, 6.0, 0.0, 0.0, 0.0, 4.0,
                   size_over_life=float_curve((0.0, 0.5), (1.0, 1.7)), material_name=fx.VEIL, **climb),
        fx.threads("Incense Threads", 0.024, 0.8, INCENSE, 0.22, 6.0, 0.0, 0.0, 0.0, 2.4, **climb),
        motes(INCENSE_MOTE),
    ]), 6.0)


def requiem():
    """A few grey-blue threads that sway like a voice far away, and motes."""
    sway = dict(trail_segments=48, drag=0.5, noise_amplitude=0.45, noise_frequency=1.1, max_velocity=(0.0, 0.3, 0.0),
                **BOX)
    return hc.warm(ParticleSystem(emitters=[
        fx.threads("Requiem Voices", 0.14, 0.8, REQUIEM, 0.20, 5.0, 0.0, 0.0, 0.3, 1.8, material_name=fx.VEIL, **sway),
        fx.threads("Requiem Threads", 0.022, 1.2, REQUIEM, 0.45, 5.0, 0.0, 0.0, 0.3, 1.5, **sway),
        motes(REQUIEM),
    ]), 5.0)


def echo():
    """Violet threads that tremble for a moment and fade, the rest of a tone, and motes."""
    return hc.warm(ParticleSystem(emitters=[
        fx.threads("Echo Threads", 0.022, 2.0, ECHO, 0.60, 2.2, 0.0, 0.0, 0.0, 0.7, trail_segments=40, drag=2.5,
                   noise_amplitude=3.6, noise_frequency=2.6, **BOX),
        motes(ECHO),
    ]), 6.0)


if __name__ == "__main__":
    for build, filename in ((incense, "Choir_Incense.hpar"), (requiem, "Choir_Requiem.hpar"),
                            (echo, "Choir_Echo.hpar")):
        fx.write(build(), "", filename)
