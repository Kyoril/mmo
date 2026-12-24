# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
The cleric's cast in the hand, Smite and Holy Fire. Run from the repo root::

    py -3.14 tools/particle_gen/recipes/cleric_offense.py

Writes nine systems into ``data/client/Particles/Cleric/``.

Art direction: judgement is the same light as healing, only sharp. Smite is a needle of light that is there before one
sees it fall. Holy Fire burns nearly white and dies in amber: a flame that is red is a mage's.

=======================  ==============  ========  ==============================
HolyHandGlow.hpar        hand_r          looping   cast of a heal or resurrection
SmiteGather.hpar         hand_r          looping   cast of Smite
HolyFireGather.hpar      hand_r, hand_l  looping   cast of Holy Fire
HolyRelease.hpar         hand_r          one-shot  every spell of the cleric
SmiteImpact.hpar         target feet     one-shot  plays together with SmiteFlash
SmiteFlash.hpar          target chest    one-shot
HolyFireImpact.hpar      target feet     one-shot
HolyFireBurn.hpar        target feet     looping   damage over time, 6 s
HolyFireTick.hpar        target chest    one-shot  every tick of it
=======================  ==============  ========  ==============================

A bone turns with the animation, and the emitter with it. What sits on a hand or a chest is therefore built from balls,
and what has to rise or fall there is simulated in the world and moved by ``gravity``.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import cleric_common as cc
import fx_common as fx
import hpar
from cleric_common import (
    BALL, FIRE_AMBER, FIRE_GOLD, FIRE_WHITE, FLAT, GOLD, HAZE, HONEY, IVORY, SUN, motes, rays, winding, wrap)
from hpar import ParticleSystem, color_curve, float_curve


def holy_ramp(alpha, hot=FIRE_WHITE):
    """Colour of a holy flame: nearly white for a third of its life, then gold, amber only while it dies."""
    return color_curve(
        (0.0, (*hot, 0.0)), (0.10, (*hot, alpha)), (0.30, (*hot, alpha)),
        (0.60, (*FIRE_GOLD, alpha * 0.8)), (1.0, (*FIRE_AMBER, 0.0)))


def rising_flames(name, size, count, lifetime, radius, slow, fast, alpha=0.9, delay=0.0, spread=0.15):
    """Tongues that shoot up from the ground around a body, tip first."""
    return fx.once(fx.flames(name, size, 1.0, holy_ramp(alpha), lifetime, simulation_space=hpar.SIM_WORLD,
                             shape=hpar.SHAPE_CYLINDER, shape_extents=(radius, 0.25, radius),
                             min_velocity=(-0.4, slow, -0.4), max_velocity=(0.4, fast, 0.4), drag=2.6,
                             noise_amplitude=3.0, render_mode=hpar.RENDER_STRETCHED, length_scale=1.8), count, delay,
                   spread)


# --- In the hand -----------------------------------------------------------------------------

def holy_hand_glow():
    """A calm ball of light in the hand: threads wrap it in slow turns, a narrow shaft stands in it now and then, motes
    leave it upwards. Steady state ~40."""
    # The shafts stand in the world. Gravity is what turns them upright, whatever way the hand points.
    shafts = dict(simulation_space=hpar.SIM_WORLD, offset=FLAT, shape_extents=(0.05, 0.0, 0.08), min_velocity=FLAT,
                  max_velocity=FLAT, gravity=(0.0, 0.05, 0.0))
    return cc.warm(ParticleSystem(emitters=[
        fx.halo("Glow Light", 1.0, 8.0, HAZE, 0.5, lifetime=0.6),
        fx.core("Glow Core", 0.09, 12.0, IVORY, 0.8, lifetime=0.3),
        fx.shafts("Glow Shafts", 0.13, 1.5, 5.0, SUN, 0.5, 0.8, **shafts),
        wrap("Glow Threads", 0.022, IVORY, HONEY, 1.0, 0.24, 5.8, 0.42, rate=18.0),
        motes("Glow Motes", 0.015, IVORY, 1.1, 0.0, 0.0, 0.0, 0.0, rate=14.0, simulation_space=hpar.SIM_WORLD,
              shape_extents=(0.18, 0.0, 0.0), gravity=(0.0, 0.7, 0.0), **BALL),
    ]), 1.1)


def smite_gather():
    """Light is torn out of the air into the hand: straight streaks rush in from all sides, a hard point answers with
    short glare, tight threads whip around it. Steady state ~30."""
    return cc.warm(ParticleSystem(emitters=[
        fx.halo("Gather Light", 1.05, 10.0, HAZE, 0.5, lifetime=0.4),
        fx.core("Gather Core", 0.12, 18.0, IVORY, 1.0, lifetime=0.2),
        fx.halo("Gather Glare", 0.62, 9.0, IVORY, 0.65, lifetime=0.18, material_name=fx.GLARE, max_start_rotation=6.28),
        fx.embers("Gather Streaks", 0.020, IVORY, 1.0, lifetime=0.30, speed=-3.4, rate=42.0, trail=0.075,
                  simulation_space=hpar.SIM_LOCAL, shape_extents=(0.75, 0.0, 0.0), min_start_speed=-1.6, gravity=FLAT,
                  drag=0.0, radial_acceleration=-6.0, noise_amplitude=0.5),
        wrap("Gather Threads", 0.018, IVORY, HONEY, 0.5, 0.17, 14.0, 0.18, rate=30.0),
    ]), 0.6)


def holy_fire_gather():
    """White-gold tongues lick upwards out of the palm, threads wrap them, embers rise. In both hands. Steady state
    ~40."""
    return cc.warm(ParticleSystem(emitters=[
        fx.halo("Fire Light", 1.0, 8.0, FIRE_GOLD, 0.42, lifetime=0.5),
        fx.flames("Fire Flames", 0.30, 30.0, holy_ramp(0.8), 0.45, simulation_space=hpar.SIM_WORLD,
                  shape_extents=(0.06, 0.0, 0.0), gravity=(0.0, 4.5, 0.0), drag=1.5),
        fx.flames("Fire Licks", 0.16, 32.0, holy_ramp(1.0), 0.4, simulation_space=hpar.SIM_WORLD,
                  shape_extents=(0.10, 0.0, 0.0), gravity=(0.0, 6.0, 0.0), drag=1.5, noise_amplitude=3.0),
        wrap("Fire Threads", 0.018, FIRE_WHITE, FIRE_GOLD, 0.7, 0.23, 7.5, 0.28, rate=10.0),
        fx.embers("Fire Embers", 0.018, FIRE_WHITE, 1.0, rate=14.0, lifetime=0.9, speed=0.8, trail=0.12,
                  end_colour=FIRE_AMBER, gravity=(0.0, 1.9, 0.0), noise_amplitude=5.0),
    ]), 0.7)


def holy_release():
    """~0.6 s: the light leaves the hand in a blink of glare, the threads that held it fly apart, sparks scatter."""
    return ParticleSystem(emitters=[
        fx.flash("Release Light", 1.5, HAZE, 0.9, 0.28),
        fx.glare("Release Glare", 1.0, IVORY, 0.9, 0.14),
        fx.once(wrap("Release Threads", 0.022, IVORY, HONEY, 0.42, 0.20, 13.0, 0.16, radial_acceleration=6.0), 9),
        fx.once(fx.embers("Release Sparks", 0.018, IVORY, 1.0, lifetime=0.45, speed=4.2, trail=0.08, end_colour=HONEY,
                          gravity=(0.0, -1.5, 0.0), drag=3.0), 20),
        fx.once(motes("Release Motes", 0.018, IVORY, 0.65, 0.0, 0.0, 0.0, 0.0, simulation_space=hpar.SIM_WORLD,
                      shape_extents=(0.15, 0.0, 0.0), min_start_speed=0.3, max_start_speed=1.4,
                      gravity=(0.0, 0.8, 0.0), drag=2.0, **BALL), 14),
    ])


# --- Smite -----------------------------------------------------------------------------------

def smite_impact():
    """~0.9 s: needles of light fall through the target into the ground, behind them the shaft they came down in stands
    for a moment. Sparks jump off the ground, a front runs out."""
    return ParticleSystem(emitters=[
        fx.once(fx.embers("Smite Needles", 0.06, IVORY, 1.0, lifetime=0.17, speed=0.0, trail=0.10, end_colour=IVORY,
                          simulation_space=hpar.SIM_LOCAL, shape=hpar.SHAPE_CYLINDER, shape_extents=(0.10, 2.4, 0.2),
                          offset=(0.0, 3.2, 0.0), min_velocity=(-0.3, -42.0, -0.3), max_velocity=(0.3, -36.0, 0.3),
                          gravity=FLAT, drag=0.0, noise_amplitude=0.0, trail_segments=12,
                          size_over_life=float_curve((0.0, 1.0), (1.0, 1.0))), 16, spread=0.07),
        # Centred on the ground, so that the light is brightest where it strikes, and closes towards that point.
        rays("Smite Shafts", 6, 0.50, 13.0, SUN, 1.0, 0.48, 0.10, delay=0.03, spread=0.08, base=-6.5,
             size_over_life=float_curve((0.0, 0.8), (0.12, 1.0), (1.0, 0.22)),
             color_over_lifetime=color_curve((0.0, (*IVORY, 0.0)), (0.12, (*IVORY, 1.0)), (0.35, (*SUN, 0.7)),
                                             (1.0, (*GOLD, 0.0)))),
        fx.ground_front("Smite Front", 0.5, 4.2, GOLD, 0.95, 0.42, delay=0.09),
        fx.flash("Smite Ground Light", 2.4, HAZE, 0.9, 0.4, lift=0.25, delay=0.08),
        fx.once(fx.embers("Smite Sparks", 0.034, IVORY, 1.0, lifetime=0.55, speed=6.0, trail=0.08, end_colour=HONEY,
                          shape=hpar.SHAPE_CYLINDER, shape_extents=(0.15, 0.1, 0.2), min_velocity=(-0.6, 1.5, -0.6),
                          max_velocity=(0.6, 6.0, 0.6), gravity=(0.0, -11.0, 0.0), drag=1.2), 34, delay=0.09),
        fx.once(motes("Smite Motes", 0.024, IVORY, 0.8, 0.35, 0.2, 2.8, -0.5), 22, delay=0.1, spread=0.1),
    ])


def smite_flash():
    """On the chest, ~0.6 s: glare where the light goes through, streaks thrown off in all directions."""
    return ParticleSystem(emitters=[
        fx.flash("Flash Light", 3.0, HAZE, 1.0, 0.26, delay=0.04),
        fx.glare("Flash Glare", 2.3, IVORY, 1.0, 0.17, delay=0.04),
        fx.flash("Flash Point", 0.7, IVORY, 1.0, 0.10, delay=0.04, material=fx.SPARK),
        fx.once(fx.embers("Flash Streaks", 0.030, IVORY, 1.0, lifetime=0.4, speed=11.0, trail=0.075, end_colour=HONEY,
                          drag=4.5, gravity=(0.0, -4.0, 0.0), noise_amplitude=1.5), 26, delay=0.04),
        fx.once(motes("Flash Motes", 0.022, IVORY, 0.7, 0.0, 0.0, 0.0, 0.0, simulation_space=hpar.SIM_WORLD,
                      shape_extents=(0.2, 0.0, 0.0), min_start_speed=0.8, max_start_speed=3.6, drag=3.5,
                      gravity=(0.0, -0.8, 0.0), **BALL), 18, delay=0.05),
    ])


# --- Holy Fire -------------------------------------------------------------------------------

def holy_fire_impact():
    """~1.5 s: white-gold tongues race up the body from the ground, threads of fire twist through them, embers are flung
    high. Shafts of light stand in the flames: it is called, not lit."""
    return ParticleSystem(emitters=[
        fx.flash("Pyre Light", 4.0, FIRE_GOLD, 0.9, 0.5, lift=1.0),
        fx.ground_front("Pyre Front", 0.6, 4.6, FIRE_GOLD, 0.85, 0.45),
        rays("Pyre Shafts", 6, 0.34, 5.5, SUN, 0.8, 0.8, 0.35, spread=0.25),
        rising_flames("Pyre Flames", 0.70, 36, 0.58, 0.28, 3.0, 11.0, spread=0.26),
        rising_flames("Pyre Licks", 0.34, 42, 0.5, 0.5, 2.0, 9.0, alpha=1.0, spread=0.32),
        winding("Pyre Threads", 8, 0.045, FIRE_WHITE, FIRE_GOLD, 0.8, 0.55, 0.05, 0.3, 9.0, 4.5, trail=0.28, spread=0.2),
        fx.once(fx.embers("Pyre Embers", 0.036, FIRE_WHITE, 1.0, lifetime=1.15, speed=2.5, trail=0.10,
                          end_colour=FIRE_AMBER, shape=hpar.SHAPE_CYLINDER, shape_extents=(0.35, 0.8, 0.3),
                          min_velocity=(-0.8, 2.5, -0.8), max_velocity=(0.8, 8.5, 0.8), gravity=(0.0, -7.5, 0.0),
                          drag=0.8), 44, spread=0.15),
    ])


def holy_fire_burn():
    """While it burns, 6 s: small white-gold tongues climb close to the body, embers rise. Steady state ~42."""
    # Single flames show their shape, so they start less hot than the ones that overlap in a pyre.
    hot = (1.00, 0.80, 0.46)
    body = dict(shape=hpar.SHAPE_CYLINDER, min_velocity=(-0.05, 0.8, -0.05), max_velocity=(0.05, 1.7, 0.05),
                render_mode=hpar.RENDER_STRETCHED, length_scale=1.6, noise_amplitude=0.7)
    return cc.warm(ParticleSystem(emitters=[
        fx.flames("Burn Flames", 0.34, 30.0, holy_ramp(0.75, hot), 0.65, shape_extents=(0.235, 1.1, 0.06), **body),
        fx.flames("Burn Licks", 0.18, 28.0, holy_ramp(0.9, hot), 0.5, shape_extents=(0.25, 1.25, 0.06), **body),
        fx.embers("Burn Embers", 0.018, FIRE_WHITE, 1.0, rate=8.0, lifetime=1.1, speed=0.4, trail=0.14,
                  end_colour=FIRE_AMBER, shape=hpar.SHAPE_CYLINDER, shape_extents=(0.36, 1.4, 0.2),
                  gravity=(0.0, 2.0, 0.0), noise_amplitude=3.5),
    ]), 1.2)


def holy_fire_tick():
    """On the chest, ~0.7 s, every tick: the fire flares up out of the body once and throws a few embers."""
    return ParticleSystem(emitters=[
        fx.flash("Tick Light", 1.7, FIRE_GOLD, 0.6, 0.26),
        fx.once(fx.flames("Tick Flames", 0.34, 1.0, holy_ramp(0.95), 0.42, simulation_space=hpar.SIM_WORLD,
                          shape_extents=(0.2, 0.0, 0.0), min_start_speed=0.8, max_start_speed=3.0, drag=4.0,
                          gravity=(0.0, 7.0, 0.0), noise_amplitude=3.0, render_mode=hpar.RENDER_STRETCHED,
                          length_scale=1.6), 18, spread=0.06),
        fx.once(fx.embers("Tick Embers", 0.024, FIRE_WHITE, 1.0, lifetime=0.6, speed=5.0, trail=0.08,
                          end_colour=FIRE_AMBER, gravity=(0.0, -2.0, 0.0), drag=2.8), 16),
    ])


EFFECTS = [
    (holy_hand_glow, "HolyHandGlow.hpar"),
    (smite_gather, "SmiteGather.hpar"),
    (holy_fire_gather, "HolyFireGather.hpar"),
    (holy_release, "HolyRelease.hpar"),
    (smite_impact, "SmiteImpact.hpar"),
    (smite_flash, "SmiteFlash.hpar"),
    (holy_fire_impact, "HolyFireImpact.hpar"),
    (holy_fire_burn, "HolyFireBurn.hpar"),
    (holy_fire_tick, "HolyFireTick.hpar"),
]


def main():
    for build, filename in EFFECTS:
        cc.write(build(), filename)


if __name__ == "__main__":
    main()
