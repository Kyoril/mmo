# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Frost-school mage effects. Run from the repo root::

    py -3.14 tools/particle_gen/recipes/mage_frost.py

Writes eleven systems into ``data/client/Particles/Mage/``: five one-shots and six loops.

Art direction: cold light on real ice. Everything is built from the blocks in ``fx_common``:

* **Threads** of light carry the movement. They orbit a body, spiral around a projectile, race over the ground.
* **Splinters** of ice tumble and flash when they face the viewer. They give the school its material.
* **Mist** lies low and sinks. It is faint and combed, never a cloud.
* **Fronts** are thin and uneven, they show where a spell reaches.

Notes that are not obvious from the parameters:

* Deep blue turns into a flat, saturated stroke once it glows, and FROST_ICE turns to cyan. Use FROST_LIGHT and
  FROST_LINE for anything that emits light.
* Stationary loops warm up (``mc.warm``), so an aura appears in steady state. Loops on a projectile must not, or
  their particles pile up at the launch point.
* Loops never pulse: a constant rate and curves that fade in and out keep the live number constant.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import mage_common as mc
from mage_common import FROST_HOT, FROST_LIGHT, FROST_LINE, FROST_MIST, ParticleSystem, hpar, write

FLAT = (0.0, 0.0, 0.0)


# --- One-shots -------------------------------------------------------------------------------

def frostbolt_impact():
    """At the target's torso, ~1.2 s: a point of light bursts, splinters and bent streaks fly out and fall, a cold
    breath hangs in the air and ice dust glitters down."""
    return ParticleSystem(emitters=[
        fx.flash("Frostbolt Light", 3.2, FROST_LIGHT, 1.0, 0.3),
        fx.flash("Frostbolt Flash", 0.8, FROST_HOT, 1.0, 0.12, material=fx.SPARK),
        fx.front("Frostbolt Front", 0.5, 2.5, FROST_LINE, 0.3, 0.26),
        fx.once(fx.mist("Frostbolt Breath", 1.25, 1.0, FROST_MIST, 0.26, lifetime=1.15, simulation_space=hpar.SIM_WORLD,
                        shape=hpar.SHAPE_SPHERE, shape_extents=(0.2, 0.0, 0.0), min_start_speed=0.8,
                        max_start_speed=3.4, drag=3.0, gravity=(0.0, -0.35, 0.0)), 18),
        fx.once(fx.embers("Frostbolt Streaks", 0.034, FROST_LIGHT, 1.0, lifetime=0.5, speed=12.0, trail=0.08,
                          drag=4.0, gravity=(0.0, -4.0, 0.0)), 34),
        fx.once(fx.splinters("Frostbolt Splinters", 0.085, FROST_LIGHT, 1.0, lifetime=0.95, radius=0.0, height=0.0,
                             spin=14.0, glint=0.45, simulation_space=hpar.SIM_WORLD, shape=hpar.SHAPE_SPHERE,
                             shape_extents=(0.15, 0.0, 0.0), min_start_speed=1.8, max_start_speed=7.5, drag=2.2,
                             gravity=(0.0, -6.5, 0.0), min_velocity=(0.0, 0.3, 0.0),
                             max_velocity=(0.0, 1.8, 0.0)), 52),
        fx.once(fx.sparks("Frostbolt Dust", 0.022, FROST_HOT, 1.0, lifetime=1.25, radius=0.0, height=0.0,
                          simulation_space=hpar.SIM_WORLD, shape=hpar.SHAPE_SPHERE, shape_extents=(0.2, 0.0, 0.0),
                          min_start_speed=0.6, max_start_speed=4.5, drag=3.0, gravity=(0.0, -0.8, 0.0)), 46),
    ])


def ice_lance_impact():
    """At the target's torso, ~0.8 s: harder and thinner than the Frostbolt. Long streaks shoot upwards out of the
    hit, the lance breaks into many small splinters, hardly any mist."""
    return ParticleSystem(emitters=[
        fx.flash("Lance Light", 2.4, FROST_LIGHT, 1.0, 0.18),
        fx.flash("Lance Flash", 0.6, FROST_HOT, 1.0, 0.09, material=fx.SPARK),
        fx.once(fx.embers("Lance Streaks", 0.03, FROST_HOT, 1.0, lifetime=0.36, speed=17.0, trail=0.09,
                          end_colour=FROST_LIGHT, drag=5.0, noise_amplitude=0.6, gravity=(0.0, -3.0, 0.0),
                          min_velocity=(-0.5, 1.0, -0.5), max_velocity=(0.5, 6.0, 0.5)), 30),
        fx.once(fx.splinters("Lance Splinters", 0.06, FROST_LIGHT, 1.0, lifetime=0.8, radius=0.0, height=0.0,
                             spin=18.0, glint=0.5, simulation_space=hpar.SIM_WORLD, shape=hpar.SHAPE_SPHERE,
                             shape_extents=(0.1, 0.0, 0.0), min_start_speed=2.0, max_start_speed=9.0, drag=2.6,
                             gravity=(0.0, -9.0, 0.0), min_velocity=(0.0, 0.6, 0.0),
                             max_velocity=(0.0, 3.0, 0.0)), 64),
        fx.once(fx.mist("Lance Breath", 0.8, 1.0, FROST_MIST, 0.18, lifetime=0.7, simulation_space=hpar.SIM_WORLD,
                        shape=hpar.SHAPE_SPHERE, shape_extents=(0.1, 0.0, 0.0), min_start_speed=0.5,
                        max_start_speed=2.2, drag=3.0), 8),
        fx.once(fx.sparks("Lance Dust", 0.018, FROST_HOT, 1.0, lifetime=0.9, radius=0.0, height=0.0,
                          simulation_space=hpar.SIM_WORLD, shape=hpar.SHAPE_SPHERE, shape_extents=(0.15, 0.0, 0.0),
                          min_start_speed=0.8, max_start_speed=5.0, drag=3.4, gravity=(0.0, -1.0, 0.0)), 34),
    ])


def frost_nova():
    """At the caster's feet, spell radius 10, ~1.6 s: a thin front runs out, spikes of ice shoot up in its wake ring
    by ring, streaks and splinters race over the ground and the cold rolls after them."""
    def spikes(name, radius, thickness, count, size, delay):
        return fx.once(fx.crystals(name, size, FROST_LINE, 1.0, lifetime=1.25, radius=radius, thickness=thickness,
                                   simulation_space=hpar.SIM_WORLD), count, delay=delay, spread=0.10)

    return ParticleSystem(emitters=[
        fx.ground_front("Nova Front", 2.0, 25.0, FROST_LIGHT, 0.85, 0.75),
        fx.ground_front("Nova Second Front", 1.5, 19.0, FROST_LINE, 0.4, 0.8, delay=0.07),
        fx.once(fx.mist("Nova Cold", 4.4, 1.0, FROST_MIST, 0.19, lifetime=1.6, simulation_space=hpar.SIM_WORLD,
                        shape=hpar.SHAPE_CYLINDER, shape_extents=(0.8, 0.25, 0.6), min_start_speed=4.0,
                        max_start_speed=17.0, drag=2.0, min_velocity=FLAT, max_velocity=(0.0, 0.4, 0.0)), 84),
        spikes("Nova Spikes Near", 2.4, 1.8, 20, 0.55, 0.08),
        spikes("Nova Spikes Middle", 5.0, 2.4, 40, 0.75, 0.17),
        spikes("Nova Spikes Far", 8.2, 3.0, 58, 0.95, 0.29),
        fx.once(fx.embers("Nova Streaks", 0.055, FROST_LIGHT, 1.0, lifetime=0.75, speed=30.0, trail=0.13,
                          shape=hpar.SHAPE_CYLINDER, shape_extents=(0.6, 0.35, 0.4), min_start_speed=13.0, drag=2.6,
                          gravity=(0.0, -0.6, 0.0), noise_amplitude=5.0, noise_frequency=0.6), 64),
        fx.once(fx.splinters("Nova Splinters", 0.11, FROST_LIGHT, 1.0, lifetime=1.05, radius=0.6, height=0.3,
                             spin=16.0, glint=0.4, simulation_space=hpar.SIM_WORLD, min_start_speed=7.0,
                             max_start_speed=24.0, drag=2.4, gravity=(0.0, -5.0, 0.0), min_velocity=(0.0, 0.6, 0.0),
                             max_velocity=(0.0, 4.0, 0.0)), 120),
        fx.once(fx.sparks("Nova Dust", 0.035, FROST_HOT, 1.0, lifetime=1.5, radius=0.0, height=0.0,
                          simulation_space=hpar.SIM_WORLD, shape_extents=(5.0, 1.1, 9.0),
                          gravity=(0.0, -0.3, 0.0)), 110, delay=0.12, spread=0.2),
        fx.flash("Nova Light", 6.0, FROST_LIGHT, 1.0, 0.4, lift=0.9),
        fx.flash("Nova Flash", 1.3, FROST_HOT, 1.0, 0.14, lift=0.8, material=fx.SPARK),
    ])


def frost_armor_burst():
    """On the caster's feet when Frost Armor is cast, ~1.5 s: threads of frost wind up the body from the ground,
    splinters fly in from around and lock onto it, and a thin front of frost runs out over the floor."""
    return ParticleSystem(emitters=[
        fx.ground_front("Armor Front", 0.6, 4.0, FROST_LIGHT, 0.75, 0.85),
        fx.once(fx.mist("Armor Ground Mist", 1.5, 1.0, FROST_MIST, 0.24, lifetime=1.4, shape=hpar.SHAPE_CYLINDER,
                        shape_extents=(0.45, 0.25, 0.3), min_start_speed=0.8, max_start_speed=1.6, drag=2.2), 26,
                spread=0.1),
        fx.once(fx.mist("Armor Rising Mist", 1.1, 1.0, FROST_MIST, 0.18, lifetime=1.2,
                        shape_extents=(0.3, 0.6, 0.2), orbital_speed=2.0,
                        min_velocity=(0.0, 0.8, 0.0), max_velocity=(0.0, 1.8, 0.0), drag=1.2), 16, spread=0.3),
        fx.once(fx.threads("Armor Threads", 0.036, 1.0, FROST_LIGHT, 1.0, lifetime=1.15, radius=0.58, height=0.3,
                           orbital_speed=7.5, trail=0.5, end_colour=FROST_LINE,
                           min_velocity=(0.0, 1.3, 0.0), max_velocity=(0.0, 2.6, 0.0), drag=1.1), 14, spread=0.4),
        fx.once(fx.threads("Armor Fine Threads", 0.018, 1.0, FROST_HOT, 0.8, lifetime=1.0, radius=0.48, height=0.6,
                           orbital_speed=9.0, trail=0.35, end_colour=FROST_LIGHT,
                           min_velocity=(0.0, 1.0, 0.0), max_velocity=(0.0, 2.4, 0.0), drag=1.0), 14, spread=0.45),
        fx.once(fx.threads("Armor Veil", 0.28, 1.0, FROST_LIGHT, 0.26, lifetime=1.05, radius=0.52, height=0.3,
                           orbital_speed=6.0, trail=0.5, trail_segments=48, material_name=fx.VEIL,
                           min_velocity=(0.0, 1.1, 0.0), max_velocity=(0.0, 2.2, 0.0), drag=1.0), 8, spread=0.35),
        # Thrown inwards and stopped by drag: they come to rest at the body.
        fx.once(fx.splinters("Armor Splinters", 0.055, FROST_LIGHT, 1.0, lifetime=1.15, radius=1.5, height=1.8,
                             thickness=0.5, glint=0.35, spin=9.0, orbital_speed=1.6,
                             min_start_speed=-4.4, max_start_speed=-3.0, drag=3.4), 60, spread=0.25),
        fx.once(fx.sparks("Armor Lock", 0.024, FROST_HOT, 1.0, lifetime=0.6, radius=0.4, height=1.75,
                          min_start_speed=0.4, max_start_speed=1.5, drag=3.0, noise_amplitude=2.0), 60,
                delay=0.45, spread=0.18),
    ])


def chilled_burst():
    """A modest breath of cold on an attacker of Frost Armor and on a target of Frostburn; origin at its feet, ~0.9 s:
    a few threads snap around the legs, splinters jump off, a small front runs out."""
    return ParticleSystem(emitters=[
        fx.ground_front("Chill Front", 0.4, 1.9, FROST_LIGHT, 0.6, 0.5),
        fx.once(fx.mist("Chill Mist", 0.95, 1.0, FROST_MIST, 0.22, lifetime=0.9, shape=hpar.SHAPE_CYLINDER,
                        shape_extents=(0.3, 0.7, 0.2), min_start_speed=0.3, max_start_speed=0.9, drag=2.0,
                        gravity=(0.0, -0.4, 0.0)), 12),
        fx.once(fx.threads("Chill Threads", 0.026, 1.0, FROST_LIGHT, 0.95, lifetime=0.75, radius=0.42, height=0.9,
                           orbital_speed=8.0, trail=0.3, end_colour=FROST_LINE), 7, spread=0.12),
        fx.once(fx.splinters("Chill Splinters", 0.05, FROST_LIGHT, 1.0, lifetime=0.7, radius=0.35, height=1.1,
                             spin=12.0, glint=0.5, min_start_speed=0.6, max_start_speed=2.4, drag=2.2,
                             gravity=(0.0, -4.0, 0.0), min_velocity=(0.0, 0.2, 0.0),
                             max_velocity=(0.0, 1.4, 0.0)), 22),
        fx.once(fx.sparks("Chill Dust", 0.018, FROST_HOT, 0.9, lifetime=0.8, radius=0.35, height=1.3), 18),
    ])


# --- Loops -----------------------------------------------------------------------------------

def frost_hand_channel():
    """On ``hand_r`` during a 1.5-1.8 s cast: threads circle a small bright point both ways, dust is drawn in from
    around, splinters form, and cold falls off the hand. Steady state ~70, most of them a few pixels large."""
    ball = dict(shape=hpar.SHAPE_SPHERE)
    return mc.warm(ParticleSystem(emitters=[
        fx.mist("Channel Cold", 0.42, 12.0, FROST_MIST, 0.16, lifetime=0.9, simulation_space=hpar.SIM_WORLD,
                shape_extents=(0.12, 0.0, 0.0), min_velocity=(-0.1, -0.7, -0.1), max_velocity=(0.1, -0.2, 0.1), **ball),
        fx.halo("Channel Light", 0.9, 8.0, FROST_LIGHT, 0.45, lifetime=0.5),
        fx.core("Channel Core", 0.09, 14.0, FROST_HOT, 0.8, lifetime=0.25),
        fx.threads("Channel Threads", 0.022, 11.0, FROST_LIGHT, 1.0, lifetime=0.75, radius=0.0, height=0.0,
                   orbital_speed=8.0, orbit_axis=hpar.ORBIT_PER_PARTICLE, trail=0.28, end_colour=FROST_LINE, shape_extents=(0.22, 0.0, 0.0),
                   min_velocity=FLAT, max_velocity=FLAT, **ball),
        fx.threads("Channel Counter Threads", 0.015, 12.0, FROST_HOT, 0.8, lifetime=0.65, radius=0.0, height=0.0,
                   orbital_speed=-10.0, orbit_axis=hpar.ORBIT_PER_PARTICLE, trail=0.2, end_colour=FROST_LIGHT,
                   shape_extents=(0.26, 0.0, 0.0),
                   min_velocity=FLAT, max_velocity=FLAT, **ball),
        fx.splinters("Channel Splinters", 0.036, FROST_LIGHT, 1.0, rate=18.0, lifetime=0.7, radius=0.0, height=0.0,
                     glint=0.5, spin=8.0, orbital_speed=3.0, shape_extents=(0.2, 0.0, 0.0), **ball),
        fx.sparks("Channel Gather", 0.014, FROST_HOT, 0.9, rate=30.0, lifetime=0.55, radius=0.0, height=0.0,
                  shape_extents=(0.55, 0.0, 0.0), radial_acceleration=-3.0, orbital_speed=4.0,
                  min_velocity=FLAT, max_velocity=FLAT, **ball),
    ]), 0.6)


def frostbolt_trail():
    """On the Frostbolt projectile (28 u/s): a hard bright point inside a handful of tumbling splinters. Threads
    spiral around its path, mist and ice dust stay behind. Steady state ~130."""
    ball = dict(shape=hpar.SHAPE_SPHERE)
    return ParticleSystem(emitters=[
        fx.mist("Bolt Mist", 1.1, 50.0, FROST_MIST, 0.13, lifetime=0.6, simulation_space=hpar.SIM_WORLD,
                shape_extents=(0.1, 0.0, 0.0), min_velocity=(-0.3, -0.4, -0.3), max_velocity=(0.3, 0.2, 0.3), **ball),
        fx.flight("Bolt Veil", 0.36, 11.0, FROST_LINE, 0.3, radius=0.06, orbital_speed=12.0, trail=0.16,
                  trail_segments=32, material_name=fx.VEIL),
        fx.halo("Bolt Light", 1.7, 16.0, FROST_LIGHT, 0.4, lifetime=0.25),
        fx.flight("Bolt Threads", 0.05, 19.0, FROST_LIGHT, 1.0, radius=0.26, orbital_speed=30.0, trail=0.28,
                  end_colour=FROST_LINE, trail_segments=40),
        fx.flight("Bolt Fine Threads", 0.026, 22.0, FROST_HOT, 0.8, radius=0.36, orbital_speed=-22.0, trail=0.2,
                  end_colour=FROST_LIGHT, trail_segments=32),
        fx.core("Bolt Core", 0.24, 22.0, FROST_HOT, 0.9, lifetime=0.15),
        fx.splinters("Bolt Ice", 0.15, FROST_LIGHT, 1.0, rate=60.0, lifetime=0.3, radius=0.0, height=0.0, glint=0.2,
                     spin=16.0, shape_extents=(0.16, 0.0, 0.0), **ball),
        fx.splinters("Bolt Splinters", 0.055, FROST_LIGHT, 1.0, rate=46.0, lifetime=0.55, radius=0.0, height=0.0,
                     glint=0.5, spin=14.0, simulation_space=hpar.SIM_WORLD, inherit_velocity=0.12,
                     shape_extents=(0.15, 0.0, 0.0), min_velocity=(-0.8, -0.6, -0.8), max_velocity=(0.8, 0.9, 0.8),
                     gravity=(0.0, -3.0, 0.0), **ball),
        fx.sparks("Bolt Dust", 0.02, FROST_HOT, 1.0, rate=46.0, lifetime=0.7, radius=0.0, height=0.0,
                  simulation_space=hpar.SIM_WORLD, shape_extents=(0.2, 0.0, 0.0), **ball),
    ])


def ice_lance_trail():
    """On the Ice Lance projectile (35 u/s): one long, straight needle of light with two tight spirals around it and
    a short glittering wake. Steady state ~70."""
    ball = dict(shape=hpar.SHAPE_SPHERE)
    return ParticleSystem(emitters=[
        fx.mist("Lance Wake", 0.9, 44.0, FROST_MIST, 0.09, lifetime=0.4, simulation_space=hpar.SIM_WORLD,
                shape_extents=(0.05, 0.0, 0.0), min_velocity=(-0.15, -0.2, -0.15), max_velocity=(0.15, 0.1, 0.15), **ball),
        fx.halo("Lance Light", 1.2, 16.0, FROST_LIGHT, 0.3, lifetime=0.22),
        fx.flight("Lance Needle", 0.11, 24.0, FROST_HOT, 1.0, radius=0.012, orbital_speed=0.0, trail=0.07,
                  lifetime=0.3, end_colour=FROST_LIGHT, trail_segments=8),
        fx.flight("Lance Threads", 0.026, 19.0, FROST_LIGHT, 1.0, radius=0.13, orbital_speed=48.0, trail=0.2,
                  end_colour=FROST_LINE, trail_segments=48),
        fx.splinters("Lance Splinters", 0.042, FROST_LIGHT, 1.0, rate=46.0, lifetime=0.45, radius=0.0, height=0.0,
                     glint=0.5, spin=18.0, simulation_space=hpar.SIM_WORLD, inherit_velocity=0.15,
                     shape_extents=(0.06, 0.0, 0.0), min_velocity=(-0.7, -0.5, -0.7), max_velocity=(0.7, 0.7, 0.7),
                     gravity=(0.0, -3.0, 0.0), **ball),
        fx.sparks("Lance Dust", 0.016, FROST_HOT, 1.0, rate=42.0, lifetime=0.55, radius=0.0, height=0.0,
                  simulation_space=hpar.SIM_WORLD, shape_extents=(0.08, 0.0, 0.0), **ball),
    ])


def frozen_root():
    """Aura idle on a rooted enemy for up to 8 s; origin at its feet: a crown of ice grows around the feet, spike by
    spike, the cold creeps over the ground and splinters break off. Steady state ~70."""
    return mc.warm(ParticleSystem(emitters=[
        fx.mist("Root Cold", 1.2, 7.0, FROST_MIST, 0.18, lifetime=2.4, shape=hpar.SHAPE_CYLINDER,
                shape_extents=(0.45, 0.2, 0.4), min_velocity=FLAT, max_velocity=(0.0, 0.05, 0.0),
                min_start_speed=0.05, max_start_speed=0.25, orbital_speed=0.2),
        fx.crystals("Root Spikes", 0.62, FROST_LINE, 1.0, lifetime=2.4, radius=0.42, thickness=0.3, rate=7.0),
        fx.crystals("Root Small Spikes", 0.34, FROST_LINE, 0.9, lifetime=1.9, radius=0.68, thickness=0.45,
                    rate=11.0),
        fx.threads("Root Threads", 0.02, 2.2, FROST_LIGHT, 0.8, lifetime=2.0, radius=0.5, height=0.5,
                   orbital_speed=1.8, trail=0.8, end_colour=FROST_LINE),
        fx.splinters("Root Splinters", 0.034, FROST_LIGHT, 1.0, rate=8.0, lifetime=1.6, radius=0.5, height=0.7,
                     thickness=0.35, glint=0.7, spin=4.0, min_velocity=(-0.05, 0.02, -0.05),
                     max_velocity=(0.05, 0.25, 0.05)),
    ]), 2.4)


def frostburn_veil():
    """Aura idle on an enemy that takes frost damage over time (8 s); origin at its feet. Quiet, because it may be on
    several enemies at once: thin threads creep up the body, dust sinks, a breath of cold. Steady state ~35."""
    return mc.warm(ParticleSystem(emitters=[
        fx.mist("Burn Cold", 0.9, 3.0, FROST_MIST, 0.11, lifetime=2.2, shape=hpar.SHAPE_CYLINDER,
                shape_extents=(0.3, 1.3, 0.2), min_velocity=(0.0, -0.18, 0.0), max_velocity=(0.0, -0.04, 0.0),
                orbital_speed=0.4),
        fx.threads("Burn Threads", 0.02, 2.6, FROST_LIGHT, 0.85, lifetime=1.8, radius=0.4, height=0.9,
                   orbital_speed=2.6, trail=0.7, end_colour=FROST_LINE, min_velocity=(0.0, 0.2, 0.0),
                   max_velocity=(0.0, 0.55, 0.0)),
        fx.splinters("Burn Splinters", 0.032, FROST_LIGHT, 1.0, rate=6.0, lifetime=1.7, radius=0.42, height=1.5,
                     glint=0.7, min_velocity=(-0.04, -0.3, -0.04), max_velocity=(0.04, -0.05, 0.04)),
        fx.sparks("Burn Dust", 0.013, FROST_HOT, 0.9, rate=9.0, lifetime=1.4, radius=0.4, height=1.7),
    ]), 2.4)


def frost_armor_aura():
    """Aura idle on the mage for 30 minutes; origin at the feet. Hair-thin threads of frost circle the body at
    different heights and speeds, splinters tumble around it and flash when they face the viewer, and cold mist
    hangs around the feet. Nothing pulses. Steady state ~100 particles, most of them a few pixels large."""
    return mc.warm(ParticleSystem(emitters=[
        fx.mist("Armor Cold", 1.35, 8.0, FROST_MIST, 0.15, lifetime=3.2, shape=hpar.SHAPE_CYLINDER,
                shape_extents=(0.35, 0.3, 0.3), min_velocity=(0.0, -0.04, 0.0), max_velocity=(0.0, 0.06, 0.0),
                min_start_speed=0.04, max_start_speed=0.16, orbital_speed=0.3),
        fx.mist("Armor Breath", 0.95, 3.0, FROST_MIST, 0.10, lifetime=2.8, shape=hpar.SHAPE_CYLINDER,
                shape_extents=(0.35, 1.3, 0.2), min_velocity=(0.0, -0.22, 0.0), max_velocity=(0.0, -0.08, 0.0),
                orbital_speed=0.6),
        fx.threads("Armor Threads", 0.026, 2.6, FROST_LIGHT, 0.85, lifetime=2.6, radius=0.46, height=1.6,
                   orbital_speed=2.2, trail=0.9, end_colour=FROST_LINE),
        fx.threads("Armor Fine Threads", 0.014, 3.2, FROST_HOT, 0.6, lifetime=2.6, radius=0.52, height=1.6,
                   orbital_speed=1.5, trail=0.8, end_colour=FROST_LIGHT),
        fx.threads("Armor Veil", 0.24, 1.3, FROST_LIGHT, 0.17, lifetime=3.0, radius=0.46, height=1.4,
                   orbital_speed=1.6, trail=1.2, trail_segments=48, material_name=fx.VEIL),
        fx.splinters("Armor Splinters", 0.042, FROST_LIGHT, 1.0, rate=12.0, lifetime=2.8, radius=0.54, height=1.75,
                     thickness=0.35, glint=0.75, spin=3.5, orbital_speed=0.6),
        fx.sparks("Armor Glimmer", 0.014, FROST_HOT, 0.9, rate=12.0, lifetime=1.7, radius=0.5, height=1.8,
                  orbital_speed=0.8),
    ]), 3.4)


EFFECTS = [
    (frostbolt_impact, "FrostboltImpact.hpar"),
    (ice_lance_impact, "IceLanceImpact.hpar"),
    (frost_nova, "FrostNova.hpar"),
    (frost_armor_burst, "FrostArmorBurst.hpar"),
    (chilled_burst, "ChilledBurst.hpar"),
    (frost_hand_channel, "FrostHandChannel.hpar"),
    (frostbolt_trail, "FrostboltTrail.hpar"),
    (ice_lance_trail, "IceLanceTrail.hpar"),
    (frozen_root, "FrozenRoot.hpar"),
    (frostburn_veil, "FrostburnVeil.hpar"),
    (frost_armor_aura, "FrostArmorAura.hpar"),
]


def main():
    for build, filename in EFFECTS:
        write(build(), filename)


if __name__ == "__main__":
    main()
