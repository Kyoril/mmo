# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Building blocks of the fine particle effects: threads, splinters, sparks, embers, flames, mist and fronts of light.

They use the glow material (``make_fx_material.py``), which emits linear light and blooms. Rules that follow from it:

* Colours are authored as they should look on screen. Brightness comes from the material (``Intensity``), not from
  colours near white, and more alpha means more light, not more paint.
* Fine means small: threads 0.015 to 0.04 units wide, splinters and sparks 0.01 to 0.06. The eye reads the
  movement, not the sprite. If an effect looks weak, add particles or light, not size.
* Mist is the exception: large and faint, and always several wisps on top of each other.

* Sparks that fly are ``embers``: short ribbons that bend with their path. Stretched sprites look like needles.
* Behind a projectile use ``flight``. Its ribbons mark the way through the world while their particles ride along,
  so they run into the target on impact instead of flying on behind it.

Every block is a loop. ``once`` turns one into a one-shot for casts and impacts. ``flash``, ``front`` and
``ground_front`` are one-shots by nature.
"""

import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))

import hpar
from hpar import Burst, Emitter, color_curve, float_curve

FX = "Particles/FX/"
THREAD = FX + "FX_Thread.hmi"
VEIL = FX + "FX_Veil.hmi"
SPLINTER = FX + "FX_Splinter.hmi"
SPARK = FX + "FX_Spark.hmi"
MIST = FX + "FX_Mist.hmi"
RING = FX + "FX_Ring.hmi"
FLAME = FX + "FX_Flame.hmi"
SMOKE = FX + "FX_Smoke.hmi"
HALO = FX + "FX_Halo.hmi"
SPIKE = FX + "FX_Spike.hmi"
SIGIL = FX + "FX_Sigil.hmi"

STILL = (0.0, 0.0, 0.0)


def _rgba(colour, alpha):
    return (colour[0], colour[1], colour[2], alpha)


def _loop(name, rate, lifetime, colour, alpha, end_colour, fade_in, fade_out, overrides, **defaults):
    params = dict(
        name=name, simulation_space=hpar.SIM_LOCAL, loop=True, duration=1.0, spawn_rate=rate,
        max_particles=int(rate * lifetime * 1.3) + 4,
        min_lifetime=lifetime * 0.65, max_lifetime=lifetime,
        shape=hpar.SHAPE_CYLINDER, min_velocity=STILL, max_velocity=STILL, gravity=STILL,
        size_over_life=float_curve((0.0, 1.0), (1.0, 1.0)),
        color_over_lifetime=color_curve(
            (0.0, _rgba(colour, 0.0)), (fade_in, _rgba(colour, alpha)),
            (fade_out, _rgba(end_colour or colour, alpha * 0.85)), (1.0, _rgba(end_colour or colour, 0.0))))
    params.update(defaults)
    params.update(overrides)
    return Emitter(**params)


def threads(name, width, rate, colour, alpha, lifetime, radius, height, orbital_speed, trail=0.5, end_colour=None,
            **overrides):
    """Threads of light that circle the emitter. ``width`` is the ribbon's, its bright line takes a quarter of it."""
    return _loop(name, rate, lifetime, colour, alpha, end_colour, 0.25, 0.65, overrides,
                 shape_extents=(radius, height, 0.12),
                 min_velocity=(0.0, -0.12, 0.0), max_velocity=(0.0, 0.16, 0.0),
                 min_start_size=width * 0.6, max_start_size=width,
                 orbital_speed=orbital_speed, noise_amplitude=0.7, noise_frequency=1.6, drag=0.8,
                 render_mode=hpar.RENDER_TRAIL, trail_duration=trail, trail_segments=24, material_name=THREAD)


def splinters(name, size, colour, alpha, lifetime, radius, height, rate=1.0, thickness=0.3, glint=0.7, spin=4.0,
              **overrides):
    """Tumbling ice splinters. ``glint`` decides how much they disappear between two flashes."""
    return _loop(name, rate, lifetime, colour, alpha, None, 0.15, 0.7, overrides,
                 shape_extents=(radius, height, thickness),
                 min_velocity=(-0.05, -0.12, -0.05), max_velocity=(0.05, 0.10, 0.05),
                 min_start_size=size * 0.35, max_start_size=size,
                 min_start_rotation=0.0, max_start_rotation=6.28,
                 min_angular_velocity=-spin, max_angular_velocity=spin,
                 noise_amplitude=0.35, noise_frequency=1.3, drag=0.8,
                 sprite_sheet_columns=2, sprite_sheet_rows=2, sprite_animation=hpar.SPRITE_RANDOM_STATIC,
                 render_mode=hpar.RENDER_TUMBLING, length_scale=1.7, glint=glint, material_name=SPLINTER)


def sparks(name, size, colour, alpha, lifetime, radius, height, rate=1.0, **overrides):
    """Points of light that drift and twinkle."""
    twinkle = color_curve(
        (0.0, _rgba(colour, 0.0)), (0.15, _rgba(colour, alpha)), (0.35, _rgba(colour, alpha * 0.35)),
        (0.55, _rgba(colour, alpha)), (0.75, _rgba(colour, alpha * 0.3)), (1.0, _rgba(colour, 0.0)))
    overrides.setdefault("color_over_lifetime", twinkle)
    return _loop(name, rate, lifetime, colour, alpha, None, 0.2, 0.6, overrides,
                 shape_extents=(radius, height, 0.3),
                 min_velocity=(-0.05, -0.05, -0.05), max_velocity=(0.05, 0.15, 0.05),
                 min_start_size=size * 0.6, max_start_size=size,
                 noise_amplitude=0.8, noise_frequency=1.8, drag=1.0,
                 render_mode=hpar.RENDER_BILLBOARD, material_name=SPARK)


def embers(name, width, colour, alpha, lifetime, speed, rate=1.0, trail=0.09, end_colour=None, **overrides):
    """Sparks thrown outwards that fall in a curve. Each draws a short bent streak behind it."""
    return _loop(name, rate, lifetime, colour, alpha, end_colour, 0.03, 0.55, overrides,
                 simulation_space=hpar.SIM_WORLD,
                 shape=hpar.SHAPE_SPHERE, shape_extents=(0.12, 0.0, 0.0),
                 min_start_speed=speed * 0.3, max_start_speed=speed, gravity=(0.0, -6.0, 0.0), drag=1.6,
                 noise_amplitude=3.0, noise_frequency=1.4,
                 min_start_size=width * 0.5, max_start_size=width,
                 size_over_life=float_curve((0.0, 1.0), (0.5, 0.9), (1.0, 0.3)),
                 render_mode=hpar.RENDER_TRAIL, trail_duration=trail, trail_segments=8, material_name=THREAD)


def flight(name, width, rate, colour, alpha, radius, orbital_speed, trail, lifetime=0.3, end_colour=None, **overrides):
    """Ribbons that spiral around the path of a projectile (its node looks along the path). They live only briefly:
    the projectile stops where it hits, and what still circles there is a ring in the middle of the impact."""
    return _loop(name, rate, lifetime, colour, alpha, end_colour, 0.2, 0.7, overrides,
                 trail_in_world=True, orbit_axis=hpar.ORBIT_FORWARD, orbital_speed=orbital_speed,
                 shape=hpar.SHAPE_SPHERE, shape_extents=(radius, 0.0, 0.0),
                 min_start_size=width * 0.6, max_start_size=width,
                 render_mode=hpar.RENDER_TRAIL, trail_duration=trail, trail_segments=24, material_name=THREAD)


def flames(name, size, rate, ramp, lifetime, **overrides):
    """Tongues of flame that lick upwards and are eaten away. ``ramp`` is the colour curve."""
    return _loop(name, rate, lifetime, STILL, 1.0, None, 0.2, 0.6, overrides,
                 color_over_lifetime=ramp, shape=hpar.SHAPE_SPHERE, shape_extents=(0.1, 0.0, 0.0),
                 min_start_size=size * 0.55, max_start_size=size,
                 min_start_rotation=-0.35, max_start_rotation=0.35,
                 min_angular_velocity=-0.8, max_angular_velocity=0.8,
                 noise_amplitude=1.6, noise_frequency=1.4,
                 sprite_sheet_columns=2, sprite_sheet_rows=2, sprite_animation=hpar.SPRITE_RANDOM_STATIC,
                 size_over_life=float_curve((0.0, 0.55), (0.35, 1.0), (1.0, 1.25)),
                 render_mode=hpar.RENDER_BILLBOARD, material_name=FLAME)


def crystals(name, height, colour, alpha, lifetime, radius, thickness, rate=1.0, **overrides):
    """Clusters of ice spikes that shoot up from the ground, stand and dissolve."""
    return _loop(name, rate, lifetime, colour, alpha, None, 0.05, 0.6, overrides,
                 shape_extents=(radius, 0.0, thickness),
                 # Too slow to see, it only sets the direction the spikes point in.
                 min_velocity=(-0.0004, 0.001, -0.0004), max_velocity=(0.0004, 0.0012, 0.0004),
                 # The picture is twice as high as wide and its lower half is empty.
                 min_start_size=height * 0.45, max_start_size=height, length_scale=2.0,
                 sprite_sheet_columns=4, sprite_sheet_rows=1, sprite_animation=hpar.SPRITE_RANDOM_STATIC,
                 size_over_life=float_curve((0.0, 0.05), (0.07, 1.06), (0.12, 1.0), (1.0, 0.96)),
                 render_mode=hpar.RENDER_STRETCHED, material_name=SPIKE)


def halo(name, size, rate, colour, alpha, lifetime, **overrides):
    """Faint light in the air around a bright core."""
    return _loop(name, rate, lifetime, colour, alpha, None, 0.4, 0.6, overrides,
                 shape=hpar.SHAPE_POINT, min_start_size=size * 0.85, max_start_size=size,
                 render_mode=hpar.RENDER_BILLBOARD, material_name=HALO)


def core(name, size, rate, colour, alpha, lifetime, **overrides):
    """The bright point in the middle of a projectile or a gathered spell."""
    overrides.setdefault("material_name", SPARK)
    return halo(name, size, rate, colour, alpha, lifetime, **overrides)


def smoke(name, size, rate, colour, alpha, lifetime, **overrides):
    """Dark, torn smoke. Takes the light of the scene and gives none."""
    overrides.setdefault("material_name", SMOKE)
    overrides.setdefault("min_start_rotation", 0.0)
    overrides.setdefault("max_start_rotation", 6.28)
    return mist(name, size, rate, colour, alpha, lifetime, **overrides)


def mist(name, size, rate, colour, alpha, lifetime, **overrides):
    """Torn wisps of mist that grow, turn slowly and dissolve."""
    return _loop(name, rate, lifetime, colour, alpha, None, 0.3, 0.55, overrides,
                 shape_extents=(0.3, 0.3, 0.2),
                 min_start_size=size * 0.65, max_start_size=size,
                 # The strands of the sprite lie across it. Mist that hangs in the air keeps them level.
                 min_start_rotation=-0.4, max_start_rotation=0.4,
                 min_angular_velocity=-0.12, max_angular_velocity=0.12,
                 noise_amplitude=0.25, noise_frequency=0.9, drag=0.6,
                 sprite_sheet_columns=2, sprite_sheet_rows=2, sprite_animation=hpar.SPRITE_RANDOM_STATIC,
                 size_over_life=float_curve((0.0, 0.7), (1.0, 1.35)),
                 render_mode=hpar.RENDER_BILLBOARD, material_name=MIST)


def sigil(name, size, colour, alpha, lifetime, delay=0.0, spin=0.5, grow=0.85):
    """An arcane circle of hairlines on the ground that draws itself, turns and dissolves."""
    return Emitter(
        name=name, simulation_space=hpar.SIM_LOCAL, loop=False, duration=0.05, start_delay=delay,
        spawn_rate=0.0, max_particles=2, bursts=[Burst(0.0, 1)], shape=hpar.SHAPE_POINT, offset=(0.0, 0.05, 0.0),
        min_lifetime=lifetime, max_lifetime=lifetime, min_velocity=STILL, max_velocity=STILL, gravity=STILL,
        min_start_size=size, max_start_size=size, min_angular_velocity=spin, max_angular_velocity=spin,
        render_mode=hpar.RENDER_HORIZONTAL, material_name=SIGIL,
        size_over_life=float_curve((0.0, grow), (0.3, 1.0), (1.0, 1.03)),
        color_over_lifetime=color_curve((0.0, _rgba(colour, 0.0)), (0.25, _rgba(colour, alpha)),
                                        (0.55, _rgba(colour, alpha * 0.8)), (1.0, _rgba(colour, 0.0))))


def flash(name, size, colour, alpha, lifetime, lift=0.0, delay=0.0, material=HALO, offset=None):
    """One burst of light, ``lift`` units above the origin or at ``offset``."""
    return Emitter(
        name=name, simulation_space=hpar.SIM_LOCAL, loop=False, duration=0.05, start_delay=delay,
        spawn_rate=0.0, max_particles=2, bursts=[Burst(0.0, 1)], shape=hpar.SHAPE_POINT,
        min_lifetime=lifetime, max_lifetime=lifetime, min_velocity=STILL, max_velocity=STILL, gravity=STILL,
        offset=offset or (0.0, lift, 0.0), min_start_size=size, max_start_size=size,
        render_mode=hpar.RENDER_BILLBOARD, material_name=material,
        size_over_life=float_curve((0.0, 0.5), (0.25, 1.0), (1.0, 1.2)),
        color_over_lifetime=color_curve((0.0, _rgba(colour, alpha)), (0.3, _rgba(colour, alpha * 0.6)),
                                        (1.0, _rgba(colour, 0.0))))


def front(name, start, end, colour, alpha, lifetime, delay=0.0):
    """The thin shock front of a burst in the air. Always faces the camera."""
    emitter = ground_front(name, start, end, colour, alpha, lifetime, delay)
    emitter.min_velocity = emitter.max_velocity = STILL
    emitter.render_mode = hpar.RENDER_BILLBOARD
    return emitter


def ground_front(name, start, end, colour, alpha, lifetime, delay=0.0):
    """A thin front that runs out over the ground and dissolves on its way."""
    ratio = end / start
    return Emitter(
        name=name, simulation_space=hpar.SIM_LOCAL, loop=False, duration=0.1, start_delay=delay,
        spawn_rate=0.0, max_particles=2, bursts=[Burst(0.0, 1)],
        min_lifetime=lifetime, max_lifetime=lifetime, min_velocity=(0.0, 0.04, 0.0), max_velocity=(0.0, 0.04, 0.0),
        gravity=STILL, min_start_size=start, max_start_size=start, min_start_rotation=0.0, max_start_rotation=6.28,
        render_mode=hpar.RENDER_HORIZONTAL, material_name=RING,
        size_over_life=float_curve((0.0, 1.0), (0.35, 1.0 + (ratio - 1.0) * 0.72), (1.0, ratio)),
        color_over_lifetime=color_curve((0.0, _rgba(colour, 0.0)), (0.08, _rgba(colour, alpha)),
                                        (0.45, _rgba(colour, alpha * 0.7)), (1.0, _rgba(colour, 0.0))))


def once(emitter, count, delay=0.0, spread=0.0):
    """Turns a loop into a one-shot of ``count`` particles, born within ``spread`` seconds."""
    emitter.loop = False
    emitter.start_delay = delay
    emitter.max_particles = count + 2
    if spread > 0.0:
        emitter.bursts = []
        emitter.duration = spread
        emitter.spawn_rate = count / spread
    else:
        emitter.bursts = [Burst(0.0, count)]
        emitter.duration = 0.1
        emitter.spawn_rate = 0.0
    return emitter
