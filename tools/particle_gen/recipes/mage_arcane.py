# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Arcane school mage effects. Run from the repo root::

    py -3.14 tools/particle_gen/recipes/mage_arcane.py

Writes eight systems into ``data/client/Particles/Mage/``.

Art direction: drawn with a needle of light. Everything is built from the blocks in ``fx_common``:

* **Threads** carry the school. They cross, wrap balls and wind up bodies in both directions, always hair-thin.
* **Sigils** are circles of hairlines on the ground. They appear where a spell takes effect on the body, never large
  and never for long.
* **Sparks** and tiny splinters glitter in between. There are no stars and no puffs.
* **Mist** is a violet breath, fainter than the frost's.

Colours: pale violet lines (``ARCANE_LIGHT``), a pink accent for the hot parts, deeper violet for what fades. The
warrior's dread violet presses down and settles, arcane magic rises and circles.

Local forward is +X (``GameUnitC::GetForwardVector``), which is where the manastone forms.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import mage_common as mc
from mage_common import (
    ARCANE_HOT, ARCANE_LIGHT, ARCANE_LIGHT_PINK, ARCANE_LINE, ARCANE_MIST, ParticleSystem, hpar, write)

FLAT = (0.0, 0.0, 0.0)
BALL = dict(shape=hpar.SHAPE_SPHERE)
# In front of the chest, between the hands.
STONE_POINT = (0.35, 1.05, 0.0)


def wrap(name, width, rate, colour, alpha, lifetime, radius, speed, trail, end_colour=ARCANE_LINE, **overrides):
    """Threads that wrap a ball from all sides."""
    return fx.threads(name, width, rate, colour, alpha, lifetime=lifetime, radius=0.0, height=0.0,
                      orbital_speed=speed, orbit_axis=hpar.ORBIT_PER_PARTICLE, trail=trail,
                      end_colour=end_colour, shape_extents=(radius, 0.0, 0.0), min_velocity=FLAT, max_velocity=FLAT,
                      **BALL, **overrides)


# --- One-shots -------------------------------------------------------------------------------

def arcane_pulse():
    """At the caster's feet, spell radius 10, ~1.4 s: the air folds in for a blink, then a front of hairlines runs
    out and drags long curved threads and a veil of violet behind it."""
    def racing(name, width, count, speed, colour, trail, turn, **overrides):
        return fx.once(fx.embers(name, width, colour, 1.0, lifetime=0.95, speed=speed, trail=trail,
                                 end_colour=ARCANE_LINE, simulation_space=hpar.SIM_LOCAL, shape=hpar.SHAPE_CYLINDER,
                                 shape_extents=(0.5, 0.8, 0.3), min_start_speed=speed * 0.55, drag=2.1,
                                 gravity=FLAT, noise_amplitude=2.0, noise_frequency=0.5, orbital_speed=turn,
                                 trail_segments=24, **overrides), count, delay=0.10)

    return ParticleSystem(emitters=[
        fx.once(fx.sparks("Pulse Gather", 0.03, ARCANE_LIGHT_PINK, 1.0, lifetime=0.22, radius=1.7, height=2.0,
                          min_start_speed=-9.0, max_start_speed=-6.0), 40),
        fx.sigil("Pulse Sigil", 5.0, ARCANE_LIGHT, 1.0, 1.3, spin=1.2, grow=0.5),
        fx.ground_front("Pulse Front", 1.6, 25.0, ARCANE_LIGHT, 0.85, 0.75, delay=0.10),
        fx.ground_front("Pulse Echo", 1.2, 19.0, ARCANE_LINE, 0.5, 0.8, delay=0.20),
        fx.once(fx.mist("Pulse Mist", 3.8, 1.0, ARCANE_MIST, 0.10, lifetime=1.2, shape=hpar.SHAPE_CYLINDER,
                        shape_extents=(0.8, 0.4, 0.5), min_start_speed=4.0, max_start_speed=17.0, drag=2.2,
                        orbital_speed=0.7), 60, delay=0.10),
        racing("Pulse Threads", 0.075, 34, 27.0, ARCANE_LIGHT, 0.28, 1.1),
        racing("Pulse Counter Threads", 0.05, 34, 24.0, ARCANE_LIGHT_PINK, 0.24, -1.3),
        fx.once(fx.sparks("Pulse Glitter", 0.045, ARCANE_LIGHT_PINK, 1.0, lifetime=1.2, radius=0.0, height=0.0,
                          shape_extents=(4.5, 1.6, 8.5), gravity=(0.0, 0.4, 0.0)), 120, delay=0.16, spread=0.2),
        fx.flash("Pulse Light", 6.0, ARCANE_LINE, 1.0, 0.42, lift=1.0, delay=0.10),
        fx.flash("Pulse Flash", 1.3, ARCANE_HOT, 1.0, 0.13, lift=1.0, delay=0.10, material=fx.SPARK),
    ])


def arcane_disruption_cast():
    """On ``hand_r``, ~0.35 s: a few threads whip around the hand and snap."""
    return ParticleSystem(emitters=[
        fx.flash("Cast Light", 1.1, ARCANE_LINE, 0.9, 0.2),
        fx.flash("Cast Flash", 0.35, ARCANE_HOT, 1.0, 0.09, material=fx.SPARK),
        fx.once(wrap("Cast Threads", 0.026, 1.0, ARCANE_LIGHT, 1.0, 0.34, 0.24, 18.0, 0.14), 7),
        fx.once(wrap("Cast Counter Threads", 0.02, 1.0, ARCANE_LIGHT_PINK, 1.0, 0.32, 0.28, -20.0, 0.12), 7),
        fx.once(fx.embers("Cast Streaks", 0.02, ARCANE_LIGHT_PINK, 1.0, lifetime=0.32, speed=6.0, trail=0.07,
                          end_colour=ARCANE_LINE, gravity=FLAT, drag=4.0), 16),
    ])


def arcane_disruption_impact():
    """At the target's head, ~0.7 s: a tight ball of threads around the head is torn apart. The spell breaks, so
    everything is sudden: broken lines and tiny splinters, no mist that lingers."""
    return ParticleSystem(emitters=[
        fx.flash("Break Light", 2.4, ARCANE_LINE, 1.0, 0.26),
        fx.flash("Break Flash", 0.7, ARCANE_HOT, 1.0, 0.10, material=fx.SPARK),
        fx.front("Break Front", 0.3, 1.9, ARCANE_LIGHT, 0.5, 0.24),
        fx.once(wrap("Break Threads", 0.03, 1.0, ARCANE_LIGHT, 1.0, 0.5, 0.34, 17.0, 0.18, radial_acceleration=9.0),
                9),
        fx.once(wrap("Break Counter Threads", 0.022, 1.0, ARCANE_LIGHT_PINK, 1.0, 0.45, 0.38, -20.0, 0.15, radial_acceleration=9.0), 9),
        fx.once(fx.embers("Break Streaks", 0.026, ARCANE_LIGHT_PINK, 1.0, lifetime=0.4, speed=12.0, trail=0.08,
                          end_colour=ARCANE_LINE, gravity=FLAT, drag=5.0, noise_amplitude=7.0,
                          noise_frequency=2.5), 34),
        fx.once(fx.splinters("Break Splinters", 0.05, ARCANE_LIGHT, 1.0, lifetime=0.65, radius=0.0, height=0.0,
                             spin=18.0, glint=0.5, simulation_space=hpar.SIM_WORLD, shape_extents=(0.15, 0.0, 0.0),
                             min_start_speed=1.5, max_start_speed=6.0, drag=2.8, gravity=(0.0, -4.0, 0.0),
                             **BALL), 34),
    ])


def arcane_intellect_burst():
    """At the feet of the blessed one, ~1.8 s: a circle of hairlines draws itself on the ground, threads wind up the
    body in both directions and close above the head, where a point of light opens."""
    return ParticleSystem(emitters=[
        fx.sigil("Intellect Sigil", 2.7, ARCANE_LIGHT, 0.95, 1.7),
        fx.sigil("Intellect Inner Sigil", 1.5, ARCANE_LIGHT_PINK, 0.5, 1.5, delay=0.12, spin=-0.9),
        fx.once(fx.mist("Intellect Mist", 1.1, 1.0, ARCANE_MIST, 0.12, lifetime=1.4, shape=hpar.SHAPE_CYLINDER,
                        shape_extents=(0.4, 0.4, 0.3), min_velocity=(0.0, 0.3, 0.0), max_velocity=(0.0, 1.1, 0.0),
                        orbital_speed=1.4), 14, spread=0.3),
        fx.once(fx.threads("Intellect Threads", 0.034, 1.0, ARCANE_LIGHT, 1.0, lifetime=1.35, radius=0.55,
                           height=0.2, orbital_speed=6.5, trail=0.5, end_colour=ARCANE_LINE,
                           radial_acceleration=-0.5, min_velocity=(0.0, 1.5, 0.0), max_velocity=(0.0, 2.5, 0.0),
                           drag=0.6, trail_segments=32), 9, spread=0.45),
        fx.once(fx.threads("Intellect Counter Threads", 0.022, 1.0, ARCANE_LIGHT_PINK, 0.95, lifetime=1.25,
                           radius=0.48, height=0.2, orbital_speed=-7.5, trail=0.42, end_colour=ARCANE_LINE,
                           radial_acceleration=-0.4, min_velocity=(0.0, 1.5, 0.0), max_velocity=(0.0, 2.7, 0.0),
                           drag=0.6, trail_segments=32), 11, spread=0.5),
        fx.once(fx.sparks("Intellect Glitter", 0.024, ARCANE_HOT, 1.0, lifetime=1.3, radius=0.5, height=1.6,
                          min_velocity=(0.0, 0.2, 0.0), max_velocity=(0.0, 0.9, 0.0), orbital_speed=1.5), 60,
                delay=0.15, spread=0.5),
        # Above the head the threads close: a small ball of light opens and goes out.
        fx.flash("Intellect Crown Light", 1.2, ARCANE_LINE, 0.65, 0.7, lift=2.15, delay=0.8),
        fx.flash("Intellect Crown", 0.2, ARCANE_HOT, 1.0, 0.5, lift=2.15, delay=0.82, material=fx.SPARK),
        fx.once(wrap("Intellect Crown Threads", 0.02, 1.0, ARCANE_LIGHT, 1.0, 0.7, 0.24, 9.0, 0.24,
                     offset=(0.0, 2.15, 0.0)), 6, delay=0.72, spread=0.1),
        fx.once(wrap("Intellect Crown Counter Threads", 0.016, 1.0, ARCANE_LIGHT_PINK, 1.0, 0.7, 0.28, -10.0, 0.2, offset=(0.0, 2.15, 0.0)), 6, delay=0.72, spread=0.1),
    ])


def sleep_apply():
    """At the target's head, ~1.5 s: long, slow threads settle around the head like a veil and dust sinks. The
    softest effect of the mage: no flash, nothing sharp."""
    return ParticleSystem(emitters=[
        fx.flash("Sleep Light", 1.9, ARCANE_LINE, 0.55, 0.9),
        fx.once(fx.mist("Sleep Veil", 1.0, 1.0, ARCANE_MIST, 0.16, lifetime=1.5, shape_extents=(0.35, 0.0, 0.0),
                        orbital_speed=1.0, gravity=(0.0, -0.35, 0.0), **BALL), 12, spread=0.3),
        fx.once(fx.threads("Sleep Ribbons", 0.16, 1.0, ARCANE_LINE, 0.4, lifetime=1.5, radius=0.42, height=0.35,
                           orbital_speed=3.0, trail=0.7, trail_segments=48, material_name=fx.VEIL,
                           offset=(0.0, 0.1, 0.0), min_velocity=(0.0, -0.4, 0.0), max_velocity=(0.0, -0.2, 0.0)), 5,
                spread=0.3),
        fx.once(fx.threads("Sleep Threads", 0.024, 1.0, ARCANE_LIGHT, 0.9, lifetime=1.45, radius=0.4, height=0.5,
                           orbital_speed=3.4, trail=0.7, end_colour=ARCANE_LINE, trail_segments=32,
                           min_velocity=(0.0, -0.5, 0.0), max_velocity=(0.0, -0.15, 0.0)), 9, spread=0.4),
        fx.once(fx.sparks("Sleep Dust", 0.02, ARCANE_HOT, 0.9, lifetime=1.5, radius=0.45, height=0.5,
                          gravity=(0.0, -0.4, 0.0), orbital_speed=0.8), 40, spread=0.4),
    ])


def manastone_conjure():
    """On the caster, ~1.4 s: threads and sparks are drawn from around into a point in front of the chest, wrap it
    ever tighter, and the stone flashes into being."""
    at = dict(offset=STONE_POINT)
    return ParticleSystem(emitters=[
        fx.once(fx.sparks("Stone Gather", 0.024, ARCANE_LIGHT_PINK, 1.0, lifetime=0.6, radius=0.0, height=0.0,
                          shape_extents=(1.2, 0.0, 0.0), min_start_speed=-1.0, max_start_speed=-0.4,
                          radial_acceleration=-7.0, orbital_speed=3.0, noise_amplitude=0.3, **BALL, **at), 90,
                spread=0.55),
        fx.once(wrap("Stone Threads", 0.03, 1.0, ARCANE_LIGHT, 1.0, 0.75, 0.62, 8.0, 0.32,
                     radial_acceleration=-2.4, **at), 11, spread=0.5),
        fx.once(wrap("Stone Counter Threads", 0.022, 1.0, ARCANE_LIGHT_PINK, 1.0, 0.7, 0.62, -9.5, 0.28, radial_acceleration=-2.4, **at), 11, spread=0.5),
        fx.once(fx.halo("Stone Glow", 1.2, 1.0, ARCANE_LINE, 0.4, lifetime=0.8, **at), 6, spread=0.5),
        fx.once(fx.core("Stone Core", 0.12, 1.0, ARCANE_HOT, 0.9, lifetime=0.35, **at), 10, delay=0.2, spread=0.55),
        # The stone is there.
        fx.flash("Stone Light", 2.6, ARCANE_LINE, 1.0, 0.4, delay=0.72, offset=STONE_POINT),
        fx.flash("Stone Flash", 0.65, ARCANE_HOT, 1.0, 0.14, delay=0.72, offset=STONE_POINT, material=fx.SPARK),
        fx.once(fx.embers("Stone Streaks", 0.022, ARCANE_LIGHT_PINK, 1.0, lifetime=0.45, speed=6.5, trail=0.08,
                          end_colour=ARCANE_LINE, gravity=(0.0, -1.0, 0.0), drag=4.0, **at), 26, delay=0.72),
        fx.once(fx.splinters("Stone Splinters", 0.045, ARCANE_LIGHT, 1.0, lifetime=0.8, radius=0.0, height=0.0,
                             spin=10.0, glint=0.6, shape_extents=(0.1, 0.0, 0.0), min_start_speed=0.6,
                             max_start_speed=2.6, drag=2.4, gravity=(0.0, -1.6, 0.0), **BALL, **at), 26, delay=0.72),
    ])


# --- Loops -----------------------------------------------------------------------------------

def arcane_hand_channel():
    """On ``hand_r`` during arcane casts (1.5 to 3 s): the densest ball of threads, crossed around both axes, with a
    small bright point and sparks that are drawn in. Steady state ~70."""
    return mc.warm(ParticleSystem(emitters=[
        fx.mist("Channel Mist", 0.42, 9.0, ARCANE_MIST, 0.11, lifetime=0.9, simulation_space=hpar.SIM_WORLD,
                shape_extents=(0.12, 0.0, 0.0), min_velocity=(-0.1, 0.0, -0.1), max_velocity=(0.1, 0.4, 0.1), **BALL),
        fx.halo("Channel Light", 0.95, 8.0, ARCANE_LINE, 0.6, lifetime=0.5),
        fx.core("Channel Core", 0.09, 14.0, ARCANE_HOT, 0.8, lifetime=0.25),
        wrap("Channel Threads", 0.022, 15.0, ARCANE_LIGHT, 1.0, 0.8, 0.22, 8.5, 0.32),
        wrap("Channel Counter Threads", 0.018, 16.0, ARCANE_LIGHT_PINK, 0.95, 0.75, 0.26, -10.0, 0.28),
        wrap("Channel Fine Threads", 0.012, 12.0, ARCANE_HOT, 0.8, 0.6, 0.15, 14.0, 0.18),
        fx.sparks("Channel Gather", 0.014, ARCANE_HOT, 0.9, rate=32.0, lifetime=0.55, radius=0.0, height=0.0,
                  shape_extents=(0.55, 0.0, 0.0), radial_acceleration=-3.0, orbital_speed=5.0,
                  min_velocity=FLAT, max_velocity=FLAT, **BALL),
    ]), 0.8)


def sleep_aura():
    """Aura idle on a sleeping target, up to 20 s; origin at its feet: a slow, faint crown of threads above the head,
    and dust that drifts down past the body. Steady state ~35."""
    crown = dict(offset=(0.0, 1.95, 0.0))
    return mc.warm(ParticleSystem(emitters=[
        fx.mist("Dream Mist", 0.65, 2.2, ARCANE_MIST, 0.08, lifetime=2.8, shape=hpar.SHAPE_CYLINDER,
                shape_extents=(0.2, 0.2, 0.2), orbital_speed=0.5, min_velocity=(0.0, -0.1, 0.0),
                max_velocity=(0.0, 0.05, 0.0), **crown),
        fx.threads("Dream Ribbons", 0.12, 0.9, ARCANE_LINE, 0.32, lifetime=3.0, radius=0.34, height=0.12,
                   orbital_speed=1.4, trail=1.4, trail_segments=48, material_name=fx.VEIL,
                   min_velocity=(0.0, -0.05, 0.0), max_velocity=(0.0, 0.05, 0.0), noise_amplitude=0.1, **crown),
        fx.threads("Dream Threads", 0.018, 2.2, ARCANE_LIGHT, 0.8, lifetime=2.6, radius=0.36, height=0.18,
                   orbital_speed=1.7, trail=1.1, end_colour=ARCANE_LINE, trail_segments=32,
                   min_velocity=(0.0, -0.05, 0.0), max_velocity=(0.0, 0.05, 0.0), noise_amplitude=0.1, **crown),
        fx.sparks("Dream Dust", 0.016, ARCANE_HOT, 0.85, rate=9.0, lifetime=2.4, radius=0.42, height=1.9,
                  orbital_speed=0.4, min_velocity=(0.0, -0.28, 0.0), max_velocity=(0.0, -0.1, 0.0)),
    ]), 3.2)


EFFECTS = [
    (arcane_pulse, "ArcanePulse.hpar"),
    (arcane_disruption_cast, "ArcaneDisruptionCast.hpar"),
    (arcane_disruption_impact, "ArcaneDisruptionImpact.hpar"),
    (arcane_intellect_burst, "ArcaneIntellectBurst.hpar"),
    (sleep_apply, "SleepApply.hpar"),
    (manastone_conjure, "ManastoneConjure.hpar"),
    (arcane_hand_channel, "ArcaneHandChannel.hpar"),
    (sleep_aura, "SleepAura.hpar"),
]


def main():
    for build, filename in EFFECTS:
        write(build(), filename)


if __name__ == "__main__":
    main()
