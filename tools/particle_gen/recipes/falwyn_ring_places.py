# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Recipes for the air around the landmarks in the land around Falwyn Forest (docs/falwyn-ring.md).

Run from the repo root::

    python tools/particle_gen/recipes/falwyn_ring_places.py

Writes nine looping effects to ``data/client/Particles/FalwynRing/``. The world models of the landmarks place them at scale 1,
so all numbers are world units. Every place keeps to one hue, the one its fog and light have as well:

* ``Grove_Motes``      -- teal lights that sink and rise between the four elders around the spring.
* ``RootGate_Motes``   -- moss-green lights below the root that spans the road.
* ``Umbrella_Spores``  -- pale jade spores that trickle from the caps of the umbrella mushrooms.
* ``Sleeper_Breath``   -- golden mist that leaves the giant's mouth, along +Z.
* ``Willow_Fireflies`` -- fireflies in the curtain of the great willow.
* ``Torn_Rising``      -- crumbs of earth and violet threads that rise from the crater towards the ground above it.
* ``Forge_Fire``       -- sparks, heat and smoke of the forge between the dragon's ribs.
* ``WindGate_Streaks`` -- the wind that runs through the arch along +Z, and what it carries.
* ``Spring_Steam``     -- white steam over a warm spring and its basins, drifts down the slope along +Z.
"""

import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))

import fx_common as fx  # noqa: E402
import hpar  # noqa: E402
from hpar import Emitter, ParticleSystem, color_curve, float_curve  # noqa: E402

FOLDER = "FalwynRing"

TEAL, TEAL_PALE = (0.34, 0.92, 0.78), (0.74, 1.00, 0.90)
MOSS, MOSS_PALE = (0.62, 0.94, 0.38), (0.90, 1.00, 0.62)
JADE = (0.60, 0.96, 0.78)
HONEY, HONEY_GREEN = (1.00, 0.88, 0.42), (0.80, 0.98, 0.40)
BREATH = (0.92, 0.80, 0.56)
VIOLET, LILAC = (0.46, 0.38, 1.00), (0.74, 0.70, 1.00)
EARTH = (0.42, 0.36, 0.30)
EMBER, EMBER_DEEP = (1.00, 0.62, 0.26), (0.92, 0.26, 0.10)
STEAM = (0.94, 0.98, 1.00)
SILVER, SILVER_DEEP = (0.78, 0.90, 1.00), (0.48, 0.64, 0.92)


def firefly(colour, alpha):
    """Goes on, glows, goes off, twice in a life."""
    on, off = colour + (alpha,), colour + (0.0,)
    return color_curve((0.0, off), (0.10, on), (0.24, on), (0.40, off), (0.55, off), (0.66, on), (0.80, on), (1.0, off))


def grove_motes():
    """Slow lights in a circle 40 m across. About 110 live."""
    return ParticleSystem(emitters=[
        fx.sparks("Lights", 0.075, TEAL_PALE, 1.0, 11.0, 20.0, 5.0, 7.0, warmup_time=11.0, offset=(0.0, 4.5, 0.0),
                  min_velocity=(-0.10, -0.16, -0.10), max_velocity=(0.10, 0.18, 0.10), noise_frequency=0.4),
        fx.threads("Threads from the Spring", 0.040, 1.3, TEAL, 0.7, 8.0, 5.0, 0.3, 0.12, trail=2.2,
                   end_colour=TEAL_PALE, warmup_time=8.0, offset=(0.0, 0.6, 0.0), min_velocity=(0.0, 0.30, 0.0),
                   max_velocity=(0.0, 0.75, 0.0), noise_amplitude=1.0, noise_frequency=0.5),
        fx.mist("Breath of the Spring", 5.0, 1.1, TEAL, 0.07, 9.0, warmup_time=9.0, shape_extents=(7.0, 0.2, 7.0),
                offset=(0.0, 0.7, 0.0)),
    ])


def root_gate_motes():
    """Lights that hang below the root. About 45 live."""
    return ParticleSystem(emitters=[
        fx.sparks("Lights", 0.055, MOSS_PALE, 1.0, 8.0, 7.0, 3.5, 4.6, warmup_time=8.0, offset=(0.0, 4.0, 0.0),
                  noise_frequency=0.5, color_over_lifetime=firefly(MOSS_PALE, 1.0)),
        fx.threads("Threads", 0.030, 0.8, MOSS, 0.6, 6.0, 5.5, 2.5, 0.10, trail=1.6, end_colour=MOSS_PALE,
                   warmup_time=6.0, offset=(0.0, 4.2, 0.0), min_velocity=(0.0, -0.35, 0.0),
                   max_velocity=(0.0, -0.10, 0.0), noise_frequency=0.7),
    ])


def umbrella_spores():
    """Spores that sink from a height of four metres. About 40 live."""
    return ParticleSystem(emitters=[
        fx.sparks("Spores", 0.045, JADE, 0.95, 9.0, 5.5, 1.0, 5.0, warmup_time=9.0, offset=(0.0, 3.6, 0.0),
                  min_velocity=(-0.05, -0.46, -0.05), max_velocity=(0.05, -0.22, 0.05), noise_amplitude=0.45,
                  noise_frequency=0.6),
        fx.mist("Haze below the Caps", 3.2, 0.7, JADE, 0.05, 8.0, warmup_time=8.0, shape_extents=(4.5, 0.2, 4.5),
                offset=(0.0, 0.7, 0.0)),
    ])


def sleeper_breath():
    """Mist that leaves the mouth, sinks and spreads. About 16 live."""
    return ParticleSystem(emitters=[
        fx.mist("Breath", 5.5, 1.6, BREATH, 0.13, 10.0, warmup_time=10.0, shape=hpar.SHAPE_BOX,
                shape_extents=(1.4, 0.4, 0.4), min_velocity=(-0.25, -0.55, 0.9), max_velocity=(0.25, -0.25, 1.7),
                drag=0.12, noise_amplitude=0.18),
        fx.sparks("Dust in it", 0.040, BREATH, 0.8, 8.0, 2.5, 1.0, 2.0, warmup_time=8.0,
                  min_velocity=(-0.2, -0.4, 0.6), max_velocity=(0.2, 0.0, 1.5), drag=0.15),
    ])


def willow_fireflies():
    """Fireflies between the hanging twigs. About 60 live."""
    return ParticleSystem(emitters=[
        fx.sparks("Fireflies", 0.070, HONEY, 1.0, 9.0, 10.0, 3.0, 5.0, warmup_time=9.0, offset=(0.0, 3.2, 0.0),
                  noise_amplitude=0.9, noise_frequency=0.5, color_over_lifetime=firefly(HONEY, 1.0)),
        fx.sparks("Green Fireflies", 0.055, HONEY_GREEN, 1.0, 8.0, 14.0, 1.2, 3.0, warmup_time=8.0,
                  offset=(0.0, 1.4, 0.0), noise_amplitude=0.9, noise_frequency=0.6,
                  color_over_lifetime=firefly(HONEY_GREEN, 1.0)),
    ])


def torn_rising():
    """What the spell tore out is still on its way up. About 150 live."""
    return ParticleSystem(emitters=[
        fx.splinters("Crumbs of Earth", 0.24, EARTH, 1.0, 26.0, 24.0, 1.0, rate=3.6, thickness=1.0, glint=0.0, spin=0.5,
                     warmup_time=26.0, offset=(0.0, 1.5, 0.0), min_velocity=(-0.06, 0.55, -0.06),
                     max_velocity=(0.06, 1.35, 0.06), drag=0.0, noise_amplitude=0.12, noise_frequency=0.3,
                     material_name=fx.CHIP),
        fx.threads("Threads", 0.030, 1.6, VIOLET, 0.40, 9.0, 9.0, 0.6, 0.22, trail=0.9, end_colour=LILAC,
                   warmup_time=9.0, offset=(0.0, 0.8, 0.0), min_velocity=(0.0, 0.5, 0.0), max_velocity=(0.0, 1.1, 0.0),
                   drag=0.0, noise_amplitude=2.0, noise_frequency=0.8),
        fx.sparks("Lights", 0.075, LILAC, 1.0, 13.0, 22.0, 2.0, 4.0, warmup_time=13.0, offset=(0.0, 2.5, 0.0),
                  min_velocity=(-0.05, 0.4, -0.05), max_velocity=(0.05, 1.2, 0.05), drag=0.0, noise_amplitude=0.4,
                  noise_frequency=0.4),
    ])


def forge_fire():
    """The forge between the dragon's ribs: sparks over the coals, heat above them and one thin stream of smoke out of
    the chimney (its mouth is at y 3.0, z -0.5). The hearth stands at the origin, open to +Z. About 95 live."""
    return ParticleSystem(emitters=[
        fx.sparks("Sparks", 0.030, EMBER, 1.0, 2.6, 0.0, 0.0, 7.0, warmup_time=3.0, shape=hpar.SHAPE_BOX,
                  shape_extents=(0.35, 0.05, 0.25), offset=(0.0, 1.0, 0.15), min_velocity=(-0.10, 0.35, 0.0),
                  max_velocity=(0.10, 1.15, 0.25), drag=0.1, noise_amplitude=0.6, noise_frequency=1.0),
        fx.threads("Heat", 0.020, 0.7, EMBER_DEEP, 0.55, 2.0, 0.0, 0.0, 0.0, trail=0.7, end_colour=EMBER,
                   warmup_time=2.0, shape=hpar.SHAPE_BOX, shape_extents=(0.30, 0.05, 0.20), offset=(0.0, 0.95, 0.15),
                   min_velocity=(0.0, 0.30, 0.0), max_velocity=(0.0, 0.60, 0.0), noise_frequency=1.1),
        # One stream, as over the campfires: they all start alike and lean with the wind higher up
        Emitter(name="Smoke", simulation_space=hpar.SIM_WORLD, loop=True, duration=2.0, warmup_time=10.0,
                spawn_rate=6.0, max_particles=82, min_lifetime=8.8, max_lifetime=10.0,
                shape=hpar.SHAPE_SPHERE, shape_extents=(0.08, 0.08, 0.08), offset=(0.0, 3.0, -0.5),
                min_velocity=(-0.16, 0.95, -0.06), max_velocity=(-0.10, 1.10, 0.0),
                min_start_size=0.26, max_start_size=0.42, gravity=(0.10, 0.0, 0.028), noise_amplitude=0.10,
                noise_frequency=0.40, sprite_sheet_columns=4, sprite_sheet_rows=1,
                sprite_animation=hpar.SPRITE_RANDOM_STATIC, render_mode=hpar.RENDER_STRETCHED, length_scale=3.0,
                material_name="Particles/Particle_SmokeStream.hmi",
                size_over_life=float_curve((0.0, 0.8), (0.3, 1.7), (1.0, 4.0)),
                color_over_lifetime=color_curve((0.0, (0.92, 0.84, 0.76, 0.0)), (0.10, (0.92, 0.84, 0.76, 0.12)),
                                                (0.40, (0.86, 0.86, 0.87, 0.13)), (0.75, (0.86, 0.86, 0.87, 0.09)),
                                                (1.0, (0.86, 0.86, 0.87, 0.0)))),
    ])


def wind_gate_streaks():
    """Long lines of air through the arch along +Z, with torn heather in them. About 40 live."""
    box = dict(shape=hpar.SHAPE_BOX, shape_extents=(5.0, 4.5, 3.0), offset=(0.0, 5.5, -22.0), drag=0.0)
    return ParticleSystem(emitters=[
        fx.threads("Air", 0.030, 3.0, SILVER, 0.15, 4.2, 0.0, 0.0, 0.0, trail=0.35, end_colour=SILVER_DEEP,
                   warmup_time=4.0, min_velocity=(-0.4, -0.3, 8.5), max_velocity=(0.4, 0.4, 11.5), noise_amplitude=3.4,
                   noise_frequency=0.9, **box),
        fx.splinters("Heather", 0.11, (0.52, 0.36, 0.44), 1.0, 4.4, 0.0, 0.0, rate=2.4, glint=0.0, spin=7.0, warmup_time=4.0,
                     min_velocity=(-0.5, -0.5, 6.5), max_velocity=(0.5, 0.5, 10.5), noise_amplitude=1.6,
                     noise_frequency=0.7, material_name=fx.LEAF, **box),
        fx.mist("Driven Mist", 4.5, 1.6, SILVER, 0.06, 4.6, warmup_time=4.0, min_velocity=(-0.3, -0.2, 6.0),
                max_velocity=(0.3, 0.2, 8.5), **box),
    ])


def spring_steam():
    """Thin steam over warm water, a circle 26 m across. About 14 clouds live."""
    return ParticleSystem(emitters=[
        fx.mist("Steam", 6.5, 1.5, STEAM, 0.075, 9.0, warmup_time=9.0, shape_extents=(11.0, 0.2, 11.0), offset=(0.0, 0.9, 0.0),
                min_velocity=(-0.10, 0.10, 0.05), max_velocity=(0.10, 0.34, 0.35)),
    ])


if __name__ == "__main__":
    fx.write(grove_motes(), FOLDER, "Grove_Motes.hpar")
    fx.write(root_gate_motes(), FOLDER, "RootGate_Motes.hpar")
    fx.write(umbrella_spores(), FOLDER, "Umbrella_Spores.hpar")
    fx.write(sleeper_breath(), FOLDER, "Sleeper_Breath.hpar")
    fx.write(willow_fireflies(), FOLDER, "Willow_Fireflies.hpar")
    fx.write(torn_rising(), FOLDER, "Torn_Rising.hpar")
    fx.write(forge_fire(), FOLDER, "Forge_Fire.hpar")
    fx.write(wind_gate_streaks(), FOLDER, "WindGate_Streaks.hpar")
    fx.write(spring_steam(), FOLDER, "Spring_Steam.hpar")
