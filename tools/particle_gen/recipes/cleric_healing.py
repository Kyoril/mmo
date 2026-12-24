# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Cleric healing effects. Run from the repo root::

    py -3.14 tools/particle_gen/recipes/cleric_healing.py

Writes seven systems into ``data/client/Particles/Cleric/``. All of them stand at the feet of a body.

Art direction: light settles on a body, it does not strike it. Shafts come and go one after the other, threads wind
down (a heal) or up (a blessing) around the body, motes sink. Nothing is sudden, except the moment of the
resurrection. A trace of green in the colour a thread dies with tells a heal from a blessing.

=============================  ========  ===========================================
HealingLightImpact.hpar        one-shot  the direct heal, seen all the time
DivineVitalityImpact.hpar      one-shot  a blessing for 30 minutes
RenewingLightImpact.hpar       one-shot  a heal over time begins
RenewingLightIdle.hpar         looping   while it lasts (12 s)
RenewingLightTick.hpar         one-shot  every 3 s
ResurrectionChannel.hpar       looping   the caster, for the 10 s of the cast
ResurrectionImpact.hpar        one-shot  the one who comes back
=============================  ========  ===========================================
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import cleric_common as cc
import fx_common as fx
import hpar
from cleric_common import FLAT, GOLD, HAZE, HONEY, IVORY, LIFE, LIFE_GOLD, SUN, circle, motes, rays, winding
from hpar import ParticleSystem


# --- One-shots -------------------------------------------------------------------------------

def healing_light_impact():
    """~1.6 s: narrow shafts open above the target, threads wind down its body and turn green as they fade, motes sink
    through the light, and where they land a few rise again as fresh life."""
    return ParticleSystem(emitters=[
        fx.flash("Heal Light", 2.6, HAZE, 0.5, 0.9, lift=1.1, delay=0.08),
        rays("Heal Shafts", 9, 0.28, 4.4, SUN, 0.6, 0.8, 0.5, spread=0.5),
        winding("Heal Threads", 10, 0.028, IVORY, LIFE, 1.15, 0.46, 1.0, 1.0, 4.6, -1.0, trail=0.5, spread=0.5),
        fx.once(motes("Heal Motes", 0.028, IVORY, 1.2, 0.5, 0.9, 2.0, -1.3), 34, spread=0.45),
        fx.once(motes("Heal Life", 0.026, LIFE, 1.1, 0.42, 0.1, 0.9, 1.1, orbital_speed=1.2), 18, delay=0.45,
                spread=0.35),
    ])


def divine_vitality_impact():
    """~2 s: a circle opens under the blessed one, two strands of gold climb the body in calm turns and close above the
    head to a thin crown of light. A few feathers come down."""
    crown = circle("Vitality Crown", 0.95, IVORY, 1.0, 1.0, delay=0.85, spin=0.9, grow=0.5)
    crown.offset = (0.0, 2.12, 0.0)
    return ParticleSystem(emitters=[
        circle("Vitality Circle", 3.0, GOLD, 0.95, 1.8),
        rays("Vitality Shafts", 7, 0.26, 4.6, SUN, 0.5, 1.2, 0.8, spread=0.8),
        winding("Vitality Threads", 10, 0.032, GOLD, HONEY, 1.45, 0.52, 0.05, 0.3, 4.6, 2.2, trail=0.6, spread=0.5),
        winding("Vitality Fine Threads", 9, 0.020, IVORY, GOLD, 1.35, 0.44, 0.05, 0.3, 5.6, 2.4, trail=0.45,
                spread=0.6),
        fx.once(motes("Vitality Motes", 0.028, IVORY, 1.4, 0.55, 0.1, 1.6, 0.9, orbital_speed=1.0), 40, spread=0.7),
        fx.once(fx.feathers("Vitality Feathers", 0.17, IVORY, 0.9, 1.7, 0.6, 0.9, offset=(0.0, 1.7, 0.0)), 5,
                delay=0.45, spread=0.4),
        crown,
    ])


def renewing_light_impact():
    """~1.4 s: a fine shower of light falls on the target. Where it lands, a thin front runs out, and the first green
    threads begin to climb."""
    return ParticleSystem(emitters=[
        fx.flash("Renew Light", 2.2, HAZE, 0.45, 0.8, lift=0.9, delay=0.1),
        # Drops of light: short, straight streaks.
        fx.once(fx.embers("Renew Shower", 0.020, LIFE_GOLD, 1.0, lifetime=0.62, speed=0.0, trail=0.09, end_colour=LIFE,
                          simulation_space=hpar.SIM_LOCAL, shape=hpar.SHAPE_CYLINDER, shape_extents=(0.38, 1.0, 0.7),
                          offset=(0.0, 2.3, 0.0), min_velocity=(-0.1, -5.5, -0.1), max_velocity=(0.1, -3.8, 0.1),
                          gravity=FLAT, drag=0.0, noise_amplitude=0.8), 34, spread=0.5),
        fx.once(motes("Renew Motes", 0.028, IVORY, 1.1, 0.5, 1.0, 1.8, -1.7), 30, spread=0.45),
        fx.ground_front("Renew Front", 0.5, 2.9, LIFE_GOLD, 0.75, 0.8, delay=0.38),
        winding("Renew Threads", 7, 0.026, LIFE_GOLD, LIFE, 0.95, 0.46, 0.05, 0.3, 5.0, 1.6, trail=0.45, delay=0.35,
                spread=0.25),
    ])


def renewing_light_tick():
    """~0.8 s, every 3 s: a ring of fine threads lifts from the feet to the chest and lets go of a few motes."""
    return ParticleSystem(emitters=[
        fx.flash("Tick Light", 1.7, HAZE, 0.4, 0.6, lift=1.0, delay=0.1),
        winding("Tick Threads", 9, 0.026, LIFE_GOLD, LIFE, 0.75, 0.42, 0.05, 0.25, 6.0, 2.6, trail=0.32, spread=0.14),
        fx.once(motes("Tick Motes", 0.026, LIFE_GOLD, 0.8, 0.42, 0.1, 0.9, 2.0, orbital_speed=1.5), 20, spread=0.15),
    ])


def resurrection_impact():
    """~3 s, the greatest moment of the class: a needle of light finds the dead, the heaven opens above them in shafts and
    the circle burns itself into the ground. Threads lift the body, feathers sink."""
    needles = fx.once(fx.embers("Return Needles", 0.05, IVORY, 1.0, lifetime=0.26, speed=0.0, trail=0.16,
                                end_colour=GOLD, simulation_space=hpar.SIM_LOCAL, shape=hpar.SHAPE_CYLINDER,
                                shape_extents=(0.06, 1.5, 0.12), offset=(0.0, 6.5, 0.0),
                                min_velocity=(0.0, -30.0, 0.0), max_velocity=(0.0, -26.0, 0.0), gravity=FLAT, drag=0.0,
                                noise_amplitude=0.0, trail_segments=12), 7, spread=0.12)
    return ParticleSystem(emitters=[
        needles,
        circle("Return Circle", 5.4, GOLD, 1.0, 2.6, delay=0.2, grow=0.3),
        rays("Return Shafts", 18, 0.46, 7.5, SUN, 0.75, 1.5, 0.9, delay=0.18, spread=1.1),
        fx.flash("Return Light", 5.0, HAZE, 0.9, 1.1, lift=1.2, delay=0.22),
        winding("Return Threads", 20, 0.034, IVORY, GOLD, 1.7, 0.75, 0.05, 0.5, 4.4, 2.6, trail=0.7, delay=0.3,
                spread=1.0),
        fx.once(motes("Return Motes", 0.034, IVORY, 2.0, 1.1, 0.6, 3.6, -0.9), 60, delay=0.3, spread=1.0),
        fx.once(fx.feathers("Return Feathers", 0.20, IVORY, 0.95, 2.2, 0.9, 1.6, offset=(0.0, 1.9, 0.0)), 14,
                delay=0.45, spread=0.8),
    ])


# --- Loops -----------------------------------------------------------------------------------

def renewing_light_idle():
    """Quiet, because half a party may wear it: some threads climb the body slowly, a mote rises here and there. Steady
    state ~20."""
    return cc.warm(ParticleSystem(emitters=[
        fx.threads("Renew Threads", 0.025, 2.2, LIFE_GOLD, 1.0, lifetime=2.4, radius=0.42, height=0.6,
                   orbital_speed=2.2, trail=0.9, end_colour=LIFE, trail_segments=32, min_velocity=(0.0, 0.35, 0.0),
                   max_velocity=(0.0, 0.7, 0.0)),
        motes("Renew Motes", 0.020, LIFE_GOLD, 2.2, 0.44, 0.1, 1.3, 0.45, rate=5.0, orbital_speed=0.7),
        motes("Renew Life", 0.018, LIFE, 2.0, 0.40, 0.1, 1.2, 0.5, rate=2.5, orbital_speed=0.7),
    ]), 2.4)


def resurrection_channel():
    """The prayer: the circle breathes under the caster, faint shafts wander around it, threads climb in a wide, slow
    turn and motes are drawn upwards. Steady state ~50."""
    return cc.warm(ParticleSystem(emitters=[
        fx.lasting_sigil("Prayer Circle", 3.6, GOLD, 0.85, spin=0.14, material=fx.HOLY_CIRCLE),
        fx.shafts("Prayer Shafts", 0.24, 4.2, 2.6, SUN, 0.42, lifetime=2.4, radius=1.2, base=-0.6),
        fx.threads("Prayer Threads", 0.026, 3.0, IVORY, 0.9, lifetime=2.6, radius=1.0, height=0.3, orbital_speed=1.8,
                   trail=0.9, end_colour=HONEY, trail_segments=32, min_velocity=(0.0, 0.5, 0.0),
                   max_velocity=(0.0, 1.1, 0.0), noise_amplitude=0.4),
        motes("Prayer Motes", 0.024, IVORY, 2.4, 0.9, 0.1, 1.2, 0.9, rate=14.0, orbital_speed=0.6),
    ]), 2.4)


EFFECTS = [
    (healing_light_impact, "HealingLightImpact.hpar"),
    (divine_vitality_impact, "DivineVitalityImpact.hpar"),
    (renewing_light_impact, "RenewingLightImpact.hpar"),
    (renewing_light_idle, "RenewingLightIdle.hpar"),
    (renewing_light_tick, "RenewingLightTick.hpar"),
    (resurrection_channel, "ResurrectionChannel.hpar"),
    (resurrection_impact, "ResurrectionImpact.hpar"),
]


def main():
    for build, filename in EFFECTS:
        cc.write(build(), filename)


if __name__ == "__main__":
    main()
