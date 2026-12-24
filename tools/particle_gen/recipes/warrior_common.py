# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Palette and helpers of the warrior effects, on top of the blocks in ``fx_common``.

Art direction: steel and weight. A warrior does not cast. Hits are cuts of light with hard, short glare, hot sparks
that fly in arcs, chips knocked off the armour, strings of blood and dust pressed out of the ground. Shouts are
pressure and heat. The weight of a hit is in its timing: one frame of light, then debris that is thrown fast and
slowed down.

One temperature per meaning:

* cold steel      weapon hits, the guard
* spark and ember what steel strikes out of steel, and rage
* gold            rally, last stand
* dull violet and crimson   dread
* pale jade       the wind of the Spear path

Effects on a bone turn with it. On ``spine_03``, ``head`` and ``foot_l`` of the humanoid rigs local X points up and
local -Y forward. Particles thrown from a bone therefore start evenly in all directions (``EVEN``), and what has to be
seen in front of the body sits at ``FRONT``.
"""

import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))

import fx_common as fx
import hpar
from fx_common import rgba
from hpar import Burst, Emitter, ParticleSystem, color_curve, float_curve

ROOT = fx.ROOT
OUT_DIR = os.path.join(ROOT, "data", "client", "Particles", "Warrior")

STEEL = (0.80, 0.91, 1.00)
STEEL_SHADE = (0.60, 0.72, 0.89)
SPARK_HOT = (1.00, 0.84, 0.52)
EMBER = (1.00, 0.46, 0.14)
EMBER_DEEP = (0.84, 0.17, 0.07)
GOLD = (1.00, 0.85, 0.50)
GOLD_DEEP = (0.96, 0.68, 0.26)
GUARD = (0.44, 0.63, 0.90)
GUARD_PALE = (0.74, 0.87, 1.00)
DREAD = (0.50, 0.33, 0.64)
DREAD_EDGE = (0.66, 0.17, 0.25)
WIND = (0.70, 0.95, 0.83)
WIND_DEEP = (0.46, 0.74, 0.63)
# Matter takes the light of the scene, so these are its colours by day.
IRON = (0.60, 0.62, 0.66)
EARTH = (0.63, 0.58, 0.52)
CLOD = (0.45, 0.37, 0.29)
WOUND = (0.80, 0.05, 0.07)

# In front of the chest, the face or the foot of a humanoid, in the space of its bone.
FRONT = (0.0, -0.32, 0.0)
# No direction of its own: the bone would turn it anywhere.
EVEN = dict(min_velocity=fx.STILL, max_velocity=fx.STILL)


def write(system, filename):
    """Writes an effect to ``data/client/Particles/Warrior/<filename>``."""
    fx.write(system, "Warrior", filename)


def struck_sparks(name, count, speed, width=0.026, lifetime=0.42, colour=SPARK_HOT, end_colour=EMBER, delay=0.0,
                  **overrides):
    """Sparks struck out of metal: they fly evenly in all directions, bend, cool down and fall."""
    params = dict(trail=0.06)
    params.update(overrides)
    return fx.once(fx.embers(name, width, colour, 1.0, lifetime, speed, end_colour=end_colour, **params), count, delay)


def hot_shards(name, count, size, speed, lifetime=0.7, delay=0.0, **overrides):
    """Glowing pieces of metal that break off, tumble and die out as they fall."""
    params = dict(simulation_space=hpar.SIM_WORLD, shape=hpar.SHAPE_SPHERE, shape_extents=(0.1, 0.0, 0.0),
                  min_start_speed=speed * 0.2, max_start_speed=speed, drag=1.8, gravity=(0.0, -7.0, 0.0),
                  noise_amplitude=0.0,
                  color_over_lifetime=color_curve((0.0, rgba(SPARK_HOT, 1.0)), (0.3, rgba(EMBER, 1.0)),
                                                  (0.7, rgba(EMBER_DEEP, 0.8)), (1.0, rgba(EMBER_DEEP, 0.0))), **EVEN)
    params.update(overrides)
    return fx.once(fx.splinters(name, size, EMBER, 1.0, lifetime, 0.0, 0.0, glint=0.45, spin=16.0, **params), count,
                   delay)


def knocked_chips(name, count, size, speed, colour=IRON, lifetime=0.6, delay=0.0, **overrides):
    """Chips of metal or earth that are knocked off evenly in all directions and fall."""
    params = dict(EVEN)
    params.update(overrides)
    return fx.chips(name, size, count, colour, speed, lifetime, delay, **params)


def pressed_dust(name, count, size, reach, alpha=0.3, lifetime=1.0, delay=0.0, spread=0.0, colour=EARTH, radius=0.3,
                 rise=0.35, **overrides):
    """Dust pressed out of the ground: thrown flat, brought to a halt after ``reach`` units, then it hangs and thins."""
    drag = overrides.get("drag", 3.4)
    params = dict(simulation_space=hpar.SIM_WORLD, shape_extents=(radius, 0.25, radius * 0.8),
                  min_velocity=(0.0, rise * 0.2, 0.0), max_velocity=(0.0, rise, 0.0),
                  min_start_speed=reach * drag * 0.45, max_start_speed=reach * drag, drag=drag, noise_amplitude=0.6,
                  size_over_life=float_curve((0.0, 0.45), (0.3, 0.95), (1.0, 1.5)),
                  color_over_lifetime=color_curve((0.0, rgba(colour, 0.0)), (0.08, rgba(colour, alpha)),
                                                  (0.45, rgba(colour, alpha * 0.7)), (1.0, rgba(colour, 0.0))))
    params.update(overrides)
    return fx.once(fx.dust(name, size, 1.0, colour, alpha, lifetime, **params), count, delay, spread)


def racing_threads(name, count, width, reach, colour, end_colour, lifetime=0.6, delay=0.0, turn=0.0, trail=0.16,
                   radius=0.4, height=0.35, **overrides):
    """Threads of light that run out flat over the ground and slow down after ``reach`` units."""
    drag = overrides.get("drag", 3.4)
    params = dict(simulation_space=hpar.SIM_LOCAL, shape=hpar.SHAPE_CYLINDER,
                  shape_extents=(radius, height, radius * 0.6), min_start_speed=reach * drag * 0.5,
                  max_start_speed=reach * drag, drag=drag, gravity=fx.STILL, noise_amplitude=2.5, noise_frequency=2.0,
                  orbital_speed=turn, trail_segments=16)
    params.update(overrides)
    return fx.once(fx.embers(name, width, colour, 1.0, lifetime, reach * drag, trail=trail, end_colour=end_colour,
                             **params), count, delay)


def rising_threads(name, count, width, colour, end_colour, lifetime, radius, turn, rise, trail=0.35, spread=0.3,
                   delay=0.0, height=0.35, **overrides):
    """Threads of heat that wind up around the body."""
    params = dict(min_velocity=(0.0, rise * 0.55, 0.0), max_velocity=(0.0, rise, 0.0), drag=0.7, trail_segments=28)
    params.update(overrides)
    return fx.once(fx.threads(name, width, 1.0, colour, 1.0, lifetime, radius, height, turn,
                              trail=trail, end_colour=end_colour, **params), count, delay, spread)


def rising_veils(name, count, width, colour, end_colour, alpha, lifetime, radius, turn, rise, trail=0.55, spread=0.3,
                 delay=0.0, height=0.45, **overrides):
    """Wide bands of warm light that wind up around the body with the threads."""
    params = dict(min_velocity=(0.0, rise * 0.55, 0.0), max_velocity=(0.0, rise, 0.0), noise_amplitude=0.7,
                  trail_segments=28, material_name=fx.VEIL)
    params.update(overrides)
    return fx.once(fx.threads(name, width, 1.0, colour, alpha, lifetime, radius, height, turn, trail=trail,
                              end_colour=end_colour, **params), count, delay, spread)


def rising_embers(name, count, width, colour, end_colour, lifetime, radius, height, rise, spread=0.3, delay=0.0,
                  **overrides):
    """Embers carried up around the body by the heat."""
    params = dict(simulation_space=hpar.SIM_WORLD, shape=hpar.SHAPE_CYLINDER,
                  shape_extents=(radius, height, radius * 0.8), min_velocity=(-0.2, rise * 0.35, -0.2),
                  max_velocity=(0.2, rise, 0.2), gravity=(0.0, 0.8, 0.0), drag=1.0, noise_amplitude=5.0,
                  # Fine enough that the turbulence pushes every ember somewhere else.
                  noise_frequency=4.5, trail=0.10)
    params.update(overrides)
    return fx.once(fx.embers(name, width, colour, 1.0, lifetime, 0.4, end_colour=end_colour, **params), count, delay,
                   spread)
