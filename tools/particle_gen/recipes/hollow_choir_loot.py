# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Effects of the Hollow Choir's loot. Run from the repo root::

    python tools/particle_gen/recipes/hollow_choir_loot.py [name ...]

Art direction: the rot of a grave, driven in by a coffin nail. Dull bone green over shadow violet. The rot itself is
matter, strings and drops that creep and drip; only a faint light goes with it.

==========================  ==========  ==================================================
File                        Lifetime    Kit
==========================  ==========  ==================================================
Loot_CoffinRotHit.hpar      one-shot    Coffin Rot IMPACT (Coffin Nail Dagger)
Loot_CoffinRotAura.hpar     looping     Coffin Rot AURA_IDLE on the victim (9 s)
==========================  ==========  ==================================================
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import hollow_choir_common as hc
from hollow_choir_common import ParticleSystem, hpar

ROT_LIGHT = (0.78, 0.92, 0.50)
ROT_GREEN = (0.50, 0.55, 0.36)
ROT_DARK = (0.24, 0.30, 0.11)
SHADOW_VIOLET = (0.52, 0.36, 0.74)

WAIST = (0.0, 1.0, 0.0)


def coffin_rot_hit():
    """0.7 s at the waist: a short pale glare where the nail went in, strings and drops of rot burst out and fall,
    violet threads curl away, a green haze stays for a moment."""
    return ParticleSystem(emitters=[
        fx.once(fx.mist("Rot Haze", 0.75, 1.0, ROT_GREEN, 0.26, 0.65, offset=WAIST, max_velocity=(0.0, 0.5, 0.0)), 7,
                delay=0.05),
        fx.flash("Rot Light", 1.6, SHADOW_VIOLET, 0.8, 0.25, offset=WAIST),
        fx.glare("Rot Glare", 1.3, ROT_LIGHT, 0.8, 0.12, offset=WAIST),
        fx.once(fx.threads("Rot Threads", 0.034, 1.0, SHADOW_VIOLET, 1.0, 0.6, 0.0, 0.0, 0.0, 0.26,
                           end_colour=ROT_GREEN, shape=hpar.SHAPE_SPHERE, shape_extents=(0.28, 0.0, 0.0),
                           offset=WAIST, min_start_speed=1.5, max_start_speed=4.2, drag=3.5, noise_amplitude=16.0,
                           noise_frequency=2.2), 20),
        fx.blood("Rot Strings", 22, 3.6, width=0.075, lifetime=0.6, colour=ROT_DARK, offset=WAIST),
        fx.once(fx.embers("Rot Splinters", 0.024, ROT_LIGHT, 1.0, 0.55, 4.0, end_colour=ROT_GREEN, offset=WAIST), 14),
    ])


def coffin_rot_aura():
    """9 s on the victim, quiet: strings of rot creep up the legs, violet threads wind against them, a few spores
    sink, a trace of haze."""
    return hc.warm(ParticleSystem(emitters=[
        fx.mist("Rot Haze", 0.55, 1.6, ROT_GREEN, 0.14, 1.7, offset=(0.0, 0.55, 0.0), max_velocity=(0.0, 0.25, 0.0)),
        hc.strings("Creeping Rot", 0.045, 4.5, ROT_DARK, 1.0, 1.5, 0.33, 0.3, 1.7, trail=0.55, end_colour=ROT_GREEN,
                   offset=(0.0, 0.3, 0.0), min_velocity=(0.0, 0.35, 0.0), max_velocity=(0.0, 0.8, 0.0)),
        fx.threads("Rot Threads", 0.026, 3.0, SHADOW_VIOLET, 0.9, 1.3, 0.38, 0.5, -1.5, 0.45, end_colour=ROT_GREEN,
                   offset=(0.0, 0.7, 0.0), max_velocity=(0.0, 0.5, 0.0)),
        fx.sparks("Spores", 0.026, ROT_LIGHT, 0.9, 1.7, 0.45, 1.0, rate=3.5, offset=(0.0, 0.9, 0.0),
                  min_velocity=(-0.05, -0.35, -0.05), max_velocity=(0.05, -0.08, 0.05)),
    ]), 1.5)


if __name__ == "__main__":
    hc.main([(coffin_rot_hit, "Loot_CoffinRotHit.hpar"), (coffin_rot_aura, "Loot_CoffinRotAura.hpar")])
