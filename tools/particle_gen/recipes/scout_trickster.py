# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Scout Trickster talents: Riposte, Slip the Blade, Cheap Shot, the Energy gains of Opportunist and Slippery, and the
counterstrike of Smoke and Mirrors. Run from the repo root::

    py -3.14 tools/particle_gen/recipes/scout_trickster.py [names without ending]

Writes eight systems into ``data/client/Particles/Scout/``. Palette and helpers: ``scout_common``.

The path's colour is a pale violet. It marks everything that comes *from a dodge*, so violet on the blade means "the
answer is ready". Steel stays the blade, amber stays energy, crimson stays blood and weakness.

The arming effects fire every few seconds in a fight: they are small and quick and sit on the weapon. Three idles can
hang on the same hand at the same time, so each has its own movement: Riposte circles the blade,
Slip the Blade curls off
it as smoke, Steady Hand (``scout_utility``) runs along the edge.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import scout_common as sc
from scout_common import (
    BALL, BLADE, BLOOD, CHEST, ENERGY, ENERGY_DEEP, ENERGY_HOT, FLAT, MARK, MARK_DEEP, MARK_HOT, SMOKE, STEEL_HOT,
    TRICK,
    TRICK_DEEP, TRICK_HOT, ParticleSystem, along_blade, hpar, on_body, steel_sparks, thrown, warm, wrap)

# All along the weapon, from the hand to the tip.
ALONG_WEAPON = dict(shape=hpar.SHAPE_BOX, shape_extents=(0.06, 0.05, 0.50), offset=along_blade(0.28))


# --- Riposte -------------------------------------------------------------------------------------

def riposte_ready():
    """On ``hand_r``, ~0.4 s: the blade flicks round. Violet threads whip in a circle around it and snap shut."""
    return ParticleSystem(emitters=[
        fx.flash("Flick Light", 0.5, TRICK, 0.4, 0.16, offset=along_blade(0.2)),
        fx.once(wrap("Flick Threads", 0.030, 1.0, TRICK_HOT, 1.0, 0.36, 0.21, 17.0, 0.13, end_colour=TRICK,
                     radial_acceleration=-2.0, offset=along_blade(0.2)), 6, spread=0.05),
        fx.once(wrap("Flick Counter Threads", 0.020, 1.0, TRICK, 1.0, 0.32, 0.16, -21.0, 0.10, end_colour=TRICK_DEEP,
                     offset=along_blade(0.2)), 5, spread=0.06),
        steel_sparks("Flick Sparks", 9, 3.2, colour=TRICK_HOT, end_colour=TRICK, width=0.018, lifetime=0.26, delay=0.08,
                     gravity=(0.0, -1.5, 0.0), drag=4.5, offset=along_blade(0.35)),
    ])


def riposte_aura():
    """Idle on ``hand_r`` while Riposte is ready, up to 8 s: thin violet threads circle the blade. Steady state ~6."""
    circling = dict(orbit_axis=hpar.ORBIT_FORWARD, shape=hpar.SHAPE_SPHERE, shape_extents=(0.10, 0.0, 0.0),
                    min_velocity=tuple(0.18 * b for b in BLADE), max_velocity=tuple(0.42 * b for b in BLADE), drag=0.2,
                    noise_amplitude=0.1, offset=along_blade(0.05))
    return warm(ParticleSystem(emitters=[
        fx.threads("Riposte Threads", 0.020, 2.4, TRICK_HOT, 0.95, 1.2, 0.0, 0.0, 6.0, trail=0.42, end_colour=TRICK,
                   trail_segments=32, **circling),
        fx.threads("Riposte Counter Threads", 0.013, 2.0, TRICK, 0.8, 1.2, 0.0, 0.0, -7.5, trail=0.32,
                   end_colour=TRICK_DEEP, trail_segments=32, **circling),
        fx.sparks("Riposte Glitter", 0.014, TRICK_HOT, 0.9, 0.8, 0.0, 0.0, rate=3.0, **ALONG_WEAPON),
    ]), 1.3)


# --- Slip the Blade --------------------------------------------------------------------------------

def slip_the_blade_ready():
    """On ``hand_r``, ~0.6 s: violet smoke slips off the weapon and a hard light runs along the edge to the tip, where it
    flares. Bigger than Riposte, because it is the critical strike."""
    return ParticleSystem(emitters=[
        fx.once(fx.mist("Slip Mist", 0.46, 1.0, TRICK, 0.42, 0.6, simulation_space=hpar.SIM_WORLD,
                        noise_amplitude=1.2, min_velocity=FLAT, max_velocity=FLAT, **ALONG_WEAPON), 7, spread=0.08),
        fx.once(fx.threads("Slip Threads", 0.026, 1.0, TRICK, 1.0, 0.55, 0.0, 0.0, 0.0, trail=0.24,
                           end_colour=TRICK_DEEP,
                           simulation_space=hpar.SIM_WORLD, noise_amplitude=9.0, noise_frequency=2.0, drag=2.5,
                           **ALONG_WEAPON), 9, spread=0.1),
        fx.once(fx.embers("Slip Edge", 0.060, STEEL_HOT, 1.0, 0.26, 0.0, trail=0.12, end_colour=TRICK_HOT,
                          simulation_space=hpar.SIM_LOCAL, shape=hpar.SHAPE_POINT, gravity=FLAT, drag=1.0,
                          noise_amplitude=0.0, offset=along_blade(0.0), **thrown(BLADE, 2.6, 2.9, 0.0)), 2, delay=0.06),
        fx.flash("Slip Light", 0.6, TRICK, 0.5, 0.24, delay=0.22, offset=along_blade(0.5)),
        fx.glare("Slip Glare", 0.20, TRICK_HOT, 0.8, 0.12, delay=0.22, offset=along_blade(0.5)),
        steel_sparks("Slip Sparks", 14, 0.7, colour=TRICK_HOT, end_colour=TRICK, width=0.020, lifetime=0.34, delay=0.22,
                     gravity=(0.0, -2.0, 0.0), drag=4.0, offset=along_blade(0.5), **thrown(BLADE, 1.0, 4.5, 0.6)),
    ])


def slip_the_blade_aura():
    """Idle on ``hand_r`` while the critical strike is ready, up to 6 s: violet smoke and a thread curl off the weapon and
    drift up, points of light glitter on it. Steady state ~10."""
    # Straight up, whatever way the hand turns: gravity is the only force that knows the world.
    rising = dict(simulation_space=hpar.SIM_WORLD, min_velocity=FLAT, max_velocity=FLAT, gravity=(0.0, 0.8, 0.0))
    return warm(ParticleSystem(emitters=[
        fx.mist("Slip Curl", 0.32, 5.0, TRICK, 0.30, 0.9, noise_amplitude=0.9, **rising, **ALONG_WEAPON),
        fx.threads("Slip Wisps", 0.026, 3.4, TRICK, 1.0, 0.9, 0.0, 0.0, 0.0, trail=0.40, end_colour=TRICK_DEEP,
                   **{**rising, **ALONG_WEAPON, "noise_amplitude": 2.4, "noise_frequency": 2.6}),
        fx.sparks("Slip Glitter", 0.020, TRICK_HOT, 1.0, 0.55, 0.0, 0.0, rate=8.0, **ALONG_WEAPON),
    ]), 1.0)


# --- Energy gains ----------------------------------------------------------------------------------

def energy_gain():
    """On the scout, origin at the feet, ~0.5 s: a few amber threads run up the body and throw sparks at the chest. It can
    fire every two seconds, so it is a flicker and not a column."""
    return ParticleSystem(emitters=[
        fx.once(fx.threads("Gain Threads", 0.032, 1.0, ENERGY_HOT, 1.0, 0.46, 0.36, 0.3, 7.0, trail=0.20,
                           end_colour=ENERGY_DEEP, min_velocity=(0.0, 2.6, 0.0), max_velocity=(0.0, 4.4, 0.0), drag=1.6,
                           offset=(0.0, 0.25, 0.0)), 10, spread=0.08),
        fx.flash("Gain Light", 0.9, ENERGY, 0.28, 0.28, lift=1.15, delay=0.10),
        fx.once(fx.sparks("Gain Sparks", 0.022, ENERGY_HOT, 1.0, 0.5, 0.30, 0.9, min_velocity=(0.0, 0.5, 0.0),
                          max_velocity=(0.0, 1.8, 0.0), offset=(0.0, 0.6, 0.0)), 16, delay=0.08, spread=0.12),
    ])


# --- Cheap Shot --------------------------------------------------------------------------------------

def cheap_shot_apply():
    """On the target, origin at its feet, ~0.6 s, together with Knockout's blow: the guard breaks. A crimson front cracks
    around the chest, splinters burst off it and fall."""
    chest = (0.0, 1.2, 0.0)
    crack = fx.front("Guard Crack", 0.35, 0.95, MARK_DEEP, 0.55, 0.22)
    crack.offset = chest
    return ParticleSystem(emitters=[
        fx.flash("Guard Light", 1.0, MARK_DEEP, 0.45, 0.18, offset=chest),
        crack,
        fx.once(fx.splinters("Guard Splinters", 0.055, MARK_DEEP, 1.0, 0.6, 0.30, 0.5, thickness=0.1, spin=16.0,
                             glint=0.35,
                             simulation_space=hpar.SIM_WORLD, min_start_speed=1.2, max_start_speed=4.2, drag=1.8,
                             gravity=(0.0, -7.0, 0.0), min_velocity=(0.0, 0.2, 0.0), max_velocity=(0.0, 2.0, 0.0),
                             offset=(0.0, 1.0, 0.0)), 24),
        steel_sparks("Guard Sparks", 22, 5.5, colour=MARK_HOT, end_colour=MARK_DEEP, width=0.022, lifetime=0.32,
                     offset=chest),
    ])


def cheap_shot_aura():
    """Idle while the target is exposed, 6 s, origin at its feet: crimson splinters peel off the torso and sink, and a
    broken thread circles the chest now and then. Mark Weakness hangs above the head, this stays on the body. Steady
    state ~12."""
    torso = dict(offset=(0.0, 0.95, 0.0))
    return warm(ParticleSystem(emitters=[
        fx.splinters("Exposed Splinters", 0.050, MARK, 0.95, 1.3, 0.34, 0.5, rate=7.0, thickness=0.1, spin=5.0,
                     glint=0.55,
                     min_start_speed=0.05, max_start_speed=0.25, gravity=(0.0, -0.8, 0.0), min_velocity=FLAT,
                     max_velocity=FLAT, **torso),
        fx.threads("Exposed Threads", 0.018, 1.6, MARK, 0.8, 1.3, 0.38, 0.45, 2.6, trail=0.30, end_colour=MARK_DEEP,
                   min_velocity=(0.0, -0.25, 0.0), max_velocity=(0.0, 0.05, 0.0), **torso),
        fx.sparks("Exposed Dust", 0.014, MARK_HOT, 0.8, 1.0, 0.34, 0.5, rate=3.0, min_velocity=(0.0, -0.3, 0.0),
                  max_velocity=(0.0, -0.05, 0.0), **torso),
    ]), 1.5)


# --- Counterstrike -----------------------------------------------------------------------------------

def counterstrike_impact():
    """In front of the target's chest, ~0.6 s: smoke is torn open by a violet cut, violet sparks fly and a little blood."""
    return ParticleSystem(emitters=[
        fx.once(fx.smoke("Counter Smoke", 0.65, 1.0, SMOKE, 0.75, 0.55, simulation_space=hpar.SIM_WORLD,
                         shape_extents=(0.12, 0.0, 0.0), min_start_speed=0.8, max_start_speed=2.6, drag=3.5,
                         offset=CHEST, **BALL), 9),
        fx.flash("Counter Light", 1.2, TRICK, 0.8, 0.16, offset=CHEST),
        fx.slash("Counter Cut", 1.45, TRICK, 1.0, lifetime=0.30, roll=(1.15, 1.45), delay=0.02, offset=CHEST),
        fx.slash("Counter Echo", 1.15, TRICK_DEEP, 0.9, lifetime=0.40, roll=(1.30, 1.60), delay=0.07,
                 offset=tuple(c + d for c, d in zip(CHEST, on_body(0.0, -0.12, 0.0)))),
        steel_sparks("Counter Sparks", 14, 6.0, colour=TRICK_HOT, end_colour=TRICK, delay=0.03, offset=CHEST,
                     **thrown(on_body(0.9, 0.1, 0.3), 0.0, 3.0, 0.8)),
        fx.blood("Counter Blood", 9, 1.2, width=0.065, lifetime=0.42, colour=BLOOD, delay=0.05, offset=CHEST,
                 **thrown(on_body(0.9, 0.0, 0.3), 0.4, 3.6, 0.6)),
    ])


EFFECTS = [
    (riposte_ready, "RiposteReady.hpar"),
    (riposte_aura, "RiposteAura.hpar"),
    (slip_the_blade_ready, "SlipTheBladeReady.hpar"),
    (slip_the_blade_aura, "SlipTheBladeAura.hpar"),
    (energy_gain, "EnergyGain.hpar"),
    (cheap_shot_apply, "CheapShotApply.hpar"),
    (cheap_shot_aura, "CheapShotAura.hpar"),
    (counterstrike_impact, "CounterstrikeImpact.hpar"),
]


if __name__ == "__main__":
    sc.write_all(EFFECTS, set(sys.argv[1:]))
