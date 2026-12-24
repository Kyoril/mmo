# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
What a warrior does with body and voice. Run from the repo root::

    python tools/particle_gen/recipes/warrior_abilities.py

Writes seven systems into ``data/client/Particles/Warrior/``. Nothing here is conjured: a shout is a front of pressure
that runs over the ground and whirls up dust, courage and rage are heat that rises around the body in threads and
embers. The three groups keep apart by temperature and direction:

* rally and last stand are gold and rise,
* rage is ember red, tight around the body and fast,
* dread is dull violet with a crimson edge, runs outwards and sinks.

====================  =============  ===============================================================
File                  Attach         Notes
====================  =============  ===============================================================
CleaveBurst.hpar      hand_r         0.3 s into the swing, the arcs follow the hand, 0.6 s
ChargeDust.hpar       caster         the caster runs away from it, 1.7 s
ShockwaveDust.hpar    caster         spell radius 10, 1.6 s
RallyBurst.hpar       caster, group  Battlecry, on everybody who hears it, 1.4 s
RageBurst.hpar        caster         Bloodrush, 1.2 s
DreadBurst.hpar       caster, foes   Provoke and Demoralizing Shout, 1.3 s
GuardBurst.hpar       caster         Last Stand, 1.5 s
====================  =============  ===============================================================

Local forward is +X (``GameUnitC::GetForwardVector``).
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import warrior_common as wc
from warrior_common import ParticleSystem, float_curve, hpar

SOOT = (0.24, 0.19, 0.17)
GLOOM = (0.20, 0.13, 0.24)


def cleave_burst():
    """On the weapon hand: the blade draws two arcs of steel through everything around, sparks fly off its edge."""
    return ParticleSystem(emitters=[
        fx.sweep("Cleave Arc", 2.3, wc.STEEL, 1.0, 0.40, turns=1.05, height=0.0),
        fx.sweep("Cleave Echo", 1.8, wc.STEEL_SHADE, 0.8, 0.46, turns=0.95, height=0.12, delay=0.05),
        fx.glare("Cleave Glare", 0.8, wc.SPARK_HOT, 0.8, 0.10),
        wc.struck_sparks("Cleave Sparks", 26, 7.0, lifetime=0.5, shape_extents=(0.9, 0.0, 0.0)),
        wc.pressed_dust("Cleave Wake", 8, 1.1, 1.0, alpha=0.22, lifetime=0.7, delay=0.08, shape=hpar.SHAPE_SPHERE,
                        shape_extents=(0.9, 0.0, 0.0), **wc.EVEN),
    ])


def charge_dust():
    """At the feet of a warrior who storms off: the ground gives way under the first step, dust and clods stay behind
    along the way, and streaks of air are drawn out behind the body."""
    streaks = fx.once(fx.threads("Charge Streaks", 0.032, 1.0, wc.STEEL, 0.75, lifetime=0.4, radius=0.38, height=1.5,
                                 orbital_speed=0.0, trail=0.16, end_colour=wc.STEEL_SHADE, trail_in_world=True,
                                 noise_amplitude=0.0, **wc.EVEN), 26, spread=0.7)
    kick = fx.ground_front("Charge Kick", 0.7, 5.0, wc.SPARK_HOT, 0.5, 0.45)
    # Stays where the warrior stood.
    kick.simulation_space = hpar.SIM_WORLD
    return ParticleSystem(emitters=[
        fx.once(fx.mist("Charge Dust", 2.2, 1.0, wc.EARTH, 0.24, lifetime=1.2, simulation_space=hpar.SIM_WORLD,
                        shape_extents=(0.2, 0.3, 0.35), min_velocity=(-1.8, 0.1, -0.8), max_velocity=(-0.2, 0.9, 0.8),
                        drag=1.6, size_over_life=float_curve((0.0, 0.4), (0.3, 0.9), (1.0, 1.5))), 40, spread=0.7),
        kick,
        streaks,
        wc.rising_embers("Charge Embers", 30, 0.03, wc.SPARK_HOT, wc.EMBER, 0.6, 0.25, 0.3, 1.6, spread=0.65,
                         gravity=(0.0, -3.0, 0.0), min_velocity=(-2.5, 0.4, -0.9), max_velocity=(-0.4, 2.2, 0.9)),
        wc.knocked_chips("Charge Clods", 18, 0.08, 2.0, colour=wc.CLOD, lifetime=0.8,
                         min_velocity=(-3.5, 1.4, -1.4), max_velocity=(-0.5, 3.6, 1.4)),
    ])


def shockwave_dust():
    """A blow into the ground, spell radius 10: a front runs out, right behind it a wall of dust and streaks of heat,
    earth is thrown up on the way, the dust stays hanging."""
    return ParticleSystem(emitters=[
        wc.pressed_dust("Shock Wall", 46, 4.2, 9.5, alpha=0.20, lifetime=1.6, radius=0.8, rise=1.0, drag=3.0,
                        min_start_speed=15.0),
        wc.pressed_dust("Shock Shade", 18, 3.0, 7.0, alpha=0.45, lifetime=1.4, delay=0.03, radius=0.8, rise=1.3,
                        colour=wc.CLOD, drag=3.0),
        fx.ground_front("Shock Front", 1.6, 25.0, wc.SPARK_HOT, 0.75, 0.6),
        wc.racing_threads("Shock Streaks", 38, 0.06, 10.5, wc.SPARK_HOT, wc.EMBER, lifetime=0.85, trail=0.16,
                          noise_amplitude=5.0),
        fx.flash("Shock Light", 5.0, wc.EMBER, 0.7, 0.26, lift=0.4),
        wc.hot_shards("Shock Shards", 20, 0.10, 9.0, lifetime=0.9, shape=hpar.SHAPE_CYLINDER,
                      shape_extents=(0.8, 0.1, 0.6), min_velocity=(0.0, 1.5, 0.0), max_velocity=(0.0, 6.0, 0.0)),
        wc.knocked_chips("Shock Clods", 24, 0.14, 13.0, colour=wc.CLOD, lifetime=1.0, shape=hpar.SHAPE_CYLINDER,
                         shape_extents=(1.0, 0.1, 0.8), min_velocity=(0.0, 2.0, 0.0), max_velocity=(0.0, 7.5, 0.0),
                         drag=1.6),
    ])


def rally_burst():
    """A battle cry that lifts the heart: a gold front runs off, warm threads wind up around the body on wide veils of
    heat, embers are carried up past the head."""
    return ParticleSystem(emitters=[
        fx.ground_front("Rally Front", 0.8, 6.0, wc.GOLD, 0.75, 0.6),
        wc.rising_veils("Rally Veils", 9, 0.11, wc.GOLD, wc.GOLD, 0.85, 1.15, 0.5, 4.2, 2.3),
        wc.rising_threads("Rally Threads", 10, 0.032, wc.GOLD, wc.GOLD_DEEP, 1.1, 0.55, 5.5, 2.9, trail=0.42),
        wc.rising_threads("Rally Counter Threads", 8, 0.022, wc.GOLD, wc.GOLD_DEEP, 1.0, 0.42, -6.5, 3.3, trail=0.34,
                          delay=0.05),
        wc.rising_embers("Rally Embers", 40, 0.022, wc.GOLD, wc.GOLD_DEEP, 1.15, 0.5, 1.2, 3.0, spread=0.45),
        fx.flash("Rally Light", 3.6, wc.GOLD, 0.5, 0.7, lift=1.1),
    ])


def rage_burst():
    """The blood boils: threads of ember red snap tight around the body and race up it, small tongues of flame lick
    off it, sparks shoot up, dark heat follows. Nothing flies far."""
    heat = wc.color_curve((0.0, wc.rgba(wc.EMBER, 0.0)), (0.15, wc.rgba(wc.EMBER, 0.7)),
                          (0.5, wc.rgba(wc.EMBER_DEEP, 0.65)), (1.0, wc.rgba(wc.EMBER_DEEP, 0.0)))
    return ParticleSystem(emitters=[
        fx.once(fx.smoke("Rage Smoke", 1.0, 1.0, SOOT, 0.32, lifetime=1.1, shape_extents=(0.25, 1.1, 0.2),
                         min_velocity=(-0.1, 0.7, -0.1), max_velocity=(0.1, 1.7, 0.1)), 9, delay=0.12, spread=0.3),
        fx.flash("Rage Light", 2.8, wc.EMBER_DEEP, 0.9, 0.55, lift=1.1),
        fx.once(fx.flames("Rage Flames", 0.24, 1.0, heat, 0.42, shape=hpar.SHAPE_CYLINDER,
                          shape_extents=(0.27, 1.45, 0.1), min_velocity=(-0.1, 1.0, -0.1), max_velocity=(0.1, 2.6, 0.1),
                          render_mode=hpar.RENDER_STRETCHED, length_scale=1.7), 48, spread=0.45),
        wc.rising_threads("Rage Threads", 13, 0.036, wc.EMBER, wc.EMBER_DEEP, 0.75, 0.62, 10.0, 3.0, trail=0.26,
                          radial_acceleration=-1.6, spread=0.35, height=0.9),
        wc.rising_threads("Rage Counter Threads", 10, 0.024, wc.SPARK_HOT, wc.EMBER_DEEP, 0.7, 0.55, -11.5, 3.2,
                          trail=0.22, radial_acceleration=-1.4, spread=0.38, height=0.9),
        wc.rising_embers("Rage Embers", 40, 0.026, wc.SPARK_HOT, wc.EMBER_DEEP, 0.8, 0.32, 1.2, 3.4, spread=0.45),
        fx.ground_front("Rage Front", 0.5, 3.2, wc.EMBER_DEEP, 0.8, 0.4),
    ])


def dread_burst():
    """A voice that takes the courage: a dull violet front with a crimson one at its heels runs out low, veils creep
    after it over the ground, dark dust rolls away and settles. Nothing rises."""
    return ParticleSystem(emitters=[
        wc.pressed_dust("Dread Gloom", 24, 3.2, 2.8, alpha=0.27, lifetime=1.3, colour=GLOOM, rise=0.15,
                        material_name=fx.SMOKE),
        fx.ground_front("Dread Front", 0.8, 9.0, wc.DREAD, 0.9, 0.65),
        fx.ground_front("Dread Heel", 0.6, 6.5, wc.DREAD_EDGE, 0.7, 0.7, delay=0.08),
        wc.racing_threads("Dread Veils", 14, 0.18, 3.2, wc.DREAD, wc.DREAD_EDGE, lifetime=1.05, turn=1.3, trail=0.7,
                          trail_segments=24, material_name=fx.VEIL),
        wc.racing_threads("Dread Threads", 18, 0.036, 3.4, wc.DREAD, wc.DREAD_EDGE, lifetime=1.0, turn=1.6,
                          trail=0.42, trail_segments=24, height=0.9, gravity=(0.0, -1.2, 0.0)),
        fx.once(fx.sparks("Dread Ash", 0.026, wc.DREAD_EDGE, 1.0, lifetime=1.2, radius=0.7, height=1.9,
                          gravity=(0.0, -1.6, 0.0), min_start_speed=0.5, max_start_speed=2.2), 34, spread=0.2),
    ])


def guard_burst():
    """Not one step back: bands of cold steel close around the body one above the other and hold, glints hang around
    them, and inside a few gold threads still burn."""
    band = dict(lifetime=0.95, turns=1.1, count=2)
    return ParticleSystem(emitters=[
        fx.ground_front("Guard Front", 4.6, 1.8, wc.GUARD, 0.7, 0.45),
        fx.sweep("Guard Band Low", 0.95, wc.GUARD, 0.75, height=0.35, **band),
        fx.sweep("Guard Band Middle", 0.86, wc.GUARD_PALE, 0.75, height=0.95, delay=0.10, **band),
        fx.sweep("Guard Band High", 0.74, wc.GUARD, 0.75, height=1.5, delay=0.20, **band),
        fx.once(fx.splinters("Guard Glints", 0.045, wc.GUARD_PALE, 1.0, lifetime=1.2, radius=0.85, height=1.9,
                             gravity=(0.0, -0.25, 0.0), orbital_speed=-0.9), 34, delay=0.08, spread=0.3),
        wc.rising_threads("Guard Heart", 10, 0.03, wc.GOLD, wc.GOLD_DEEP, 1.1, 0.36, -5.0, 2.4, trail=0.4,
                          delay=0.18, height=0.6),
        fx.flash("Guard Light", 2.8, wc.GOLD, 0.35, 0.9, lift=1.0, delay=0.2),
    ])


EFFECTS = [
    (cleave_burst, "CleaveBurst.hpar"),
    (charge_dust, "ChargeDust.hpar"),
    (shockwave_dust, "ShockwaveDust.hpar"),
    (rally_burst, "RallyBurst.hpar"),
    (rage_burst, "RageBurst.hpar"),
    (dread_burst, "DreadBurst.hpar"),
    (guard_burst, "GuardBurst.hpar"),
]


def main():
    for build, filename in EFFECTS:
        wc.write(build(), filename)


if __name__ == "__main__":
    main()
