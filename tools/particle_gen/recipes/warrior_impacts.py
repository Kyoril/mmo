# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
What a warrior's weapon does to its target. Run from the repo root::

    python tools/particle_gen/recipes/warrior_impacts.py

Writes three systems into ``data/client/Particles/Warrior/``. They play on a bone of the target in the moment of the
hit, some of them every second, so they are short: a cut of light that is there at once, a glare of one or two frames,
then debris that is thrown fast and slowed down. How hard a hit was shows in how much flies away and how far, not in
the size of the flash.

====================  ==================  ==================================================
File                  Attach              Notes
====================  ==================  ==================================================
SteelImpact.hpar      spine_03, head      every ordinary hit, 0.5 s
HeavyImpact.hpar      spine_03            Execute and Shield Slam, 0.9 s
BloodImpact.hpar      spine_03, foot_l    Rend and Crippling Strike, 0.7 s
====================  ==================  ==================================================
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import warrior_common as wc
from warrior_common import FRONT, ParticleSystem, hpar


def steel_impact():
    """A blade on armour: one cold cut, a glare where the metal gives, sparks that fly off in arcs, a few chips."""
    return ParticleSystem(emitters=[
        fx.flash("Steel Light", 1.7, wc.STEEL_SHADE, 0.7, 0.16, offset=FRONT),
        fx.slash("Steel Cut", 1.4, wc.STEEL, 1.0, 0.22, offset=FRONT),
        fx.glare("Steel Glare", 0.85, wc.SPARK_HOT, 0.9, 0.09, offset=FRONT),
        wc.struck_sparks("Steel Sparks", 24, 7.5, offset=FRONT),
        wc.knocked_chips("Steel Chips", 6, 0.035, 3.2, offset=FRONT),
    ])


def heavy_impact():
    """The full weight of a body behind the steel: two cuts in the same breath, a fan of sparks that fly far, metal
    that breaks off glowing, dents and dust that are beaten out of the armour."""
    return ParticleSystem(emitters=[
        fx.flash("Heavy Light", 3.4, wc.GOLD_DEEP, 0.8, 0.26, offset=FRONT),
        wc.pressed_dust("Heavy Dust", 9, 0.8, 0.6, alpha=0.4, lifetime=1.0, delay=0.03, offset=FRONT,
                        shape=hpar.SHAPE_SPHERE, shape_extents=(0.25, 0.0, 0.0), **wc.EVEN),
        fx.slash("Heavy Cut", 2.0, wc.SPARK_HOT, 1.0, 0.26, offset=FRONT),
        fx.slash("Heavy Second Cut", 1.45, wc.STEEL, 0.9, 0.22, delay=0.05, offset=FRONT),
        fx.glare("Heavy Glare", 1.4, wc.SPARK_HOT, 1.0, 0.11, offset=FRONT),
        wc.struck_sparks("Heavy Sparks", 46, 12.5, width=0.032, lifetime=0.75, trail=0.07, drag=2.6, offset=FRONT),
        wc.hot_shards("Heavy Shards", 20, 0.06, 7.0, lifetime=0.9, offset=FRONT),
    ])


def blood_impact():
    """A wound: a thin red line that opens, strings of blood pulled out of it that bend and fall, drops, and a fine
    spray that stays in the air for a moment."""
    return ParticleSystem(emitters=[
        fx.once(fx.dust("Wound Spray", 0.65, 1.0, wc.WOUND, 0.7, lifetime=0.6, material_name=fx.BLOOD_MIST,
                        shape=hpar.SHAPE_SPHERE, shape_extents=(0.1, 0.0, 0.0), min_start_speed=0.3,
                        max_start_speed=1.6, drag=3.0, offset=FRONT), 9),
        fx.slash("Wound Cut", 1.15, (1.0, 0.36, 0.30), 0.95, 0.18, offset=FRONT),
        fx.blood("Wound Strings", 30, 6.5, width=0.062, lifetime=0.6, colour=wc.WOUND, trail=0.11, trail_segments=10,
                 noise_amplitude=6.0, noise_frequency=2.0, drag=2.2, offset=FRONT),
        fx.once(fx.sparks("Wound Drops", 0.055, wc.WOUND, 1.0, lifetime=0.7, radius=0.0, height=0.0,
                          simulation_space=hpar.SIM_WORLD, shape=hpar.SHAPE_SPHERE, shape_extents=(0.08, 0.0, 0.0),
                          min_start_speed=1.0, max_start_speed=4.5, gravity=(0.0, -9.0, 0.0), drag=0.8,
                          noise_amplitude=0.0, material_name=fx.BLOOD_DROP, offset=FRONT,
                          color_over_lifetime=wc.color_curve((0.0, wc.rgba(wc.WOUND, 1.0)),
                                                             (0.7, wc.rgba(wc.WOUND, 1.0)),
                                                             (1.0, wc.rgba(wc.WOUND, 0.0))), **wc.EVEN), 20),
    ])


EFFECTS = [
    (steel_impact, "SteelImpact.hpar"),
    (heavy_impact, "HeavyImpact.hpar"),
    (blood_impact, "BloodImpact.hpar"),
]


def main():
    for build, filename in EFFECTS:
        wc.write(build(), filename)


if __name__ == "__main__":
    main()
