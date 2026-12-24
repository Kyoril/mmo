# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Shared pieces of the Hollow Choir effects (``data/client/Particles/HollowChoir/``), on top of ``fx_common``.

The bosses warn with their pictures: an area says where it hurts, a wave says when. The blocks here therefore take
real radii in world units instead of particle sizes, and they keep the edge of a zone readable in two ways at once:
thin rings that stand exactly on it from the first frame, and threads that run along it. Movement is what the eye
finds first, on dark stone as well as on light stone.

Conventions of all recipes of the choir:

* No effect hangs on a bone. The origin is the feet of the caster or the target, or the middle of a ground zone, y up.
* A unit looks along its local +X.
* A looping zone starts with bursts that fire once (``at_once``), so that it is complete right away. No particle of a
  zone lives longer than 4 s: the engine gives an ended zone that long to burn out.
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import hpar
from fx_common import rgba
from hpar import Burst, ParticleSystem, color_curve, float_curve  # noqa: F401  (the recipes import them from here)

FLAT = (0.0, 0.0, 0.0)

# Light of a beeswax candle: paler and more yellow than the fire of a mage.
WAX_HOT = (1.00, 0.86, 0.52)
WAX_GOLD = (1.00, 0.68, 0.28)
WAX_EDGE = (0.90, 0.38, 0.12)
# Matter that belongs to it
WAX = (0.90, 0.78, 0.56)
WICK_SMOKE = (0.56, 0.52, 0.58)
SOOT = (0.16, 0.09, 0.05)

# Where the line of a sprite lies, as a share of the particle's size.
RING_LINE = 0.40
SCRIPT_LINE = 0.46

# A cycle that no zone outlives: bursts of a looping emitter fire once.
ONCE = 1000.0


def write(system, filename):
    """Writes an effect to ``data/client/Particles/HollowChoir/<filename>``."""
    fx.write(system, "HollowChoir", filename)


def main(effects):
    """Builds all ``effects``, a list of (function, file name), or those whose file name contains an argument."""
    only = [name.lower() for name in sys.argv[1:]]
    for build, filename in effects:
        if not only or any(name in filename.lower() for name in only):
            write(build(), filename)


def at_once(emitter, count):
    """Gives a loop ``count`` particles in its first frame."""
    emitter.bursts = [Burst(0.0, count)]
    emitter.duration = ONCE
    emitter.max_particles += count
    return emitter


def warm(system, seconds):
    """Simulates a loop ahead of time, so that it appears in steady state."""
    for emitter in system.emitters:
        emitter.warmup_time = seconds
    return system


def reach(distance, drag, lifetime):
    """The speed that carries a particle ``distance`` units within its life, for shapes that throw outwards."""
    speed = distance * drag / ((1.0 - drag / 60.0) * (1.0 - math.exp(-drag * lifetime)))
    return dict(drag=drag, min_start_speed=speed, max_start_speed=speed)


def ring(name, radius, colour, alpha, lifetime, delay=0.0, lines=2, spin=0.12, fade_in=0.05, fade_out=0.90,
         end_colour=None, swell=1.0, height=0.05):
    """Hairlines that stand on a circle of ``radius``. Several of them, each turned at random, close the gaps of the
    sprite. ``swell`` is the size they snap in from, as a share of the final one."""
    end_colour = end_colour or colour
    emitter = fx.ground_front(name, radius / RING_LINE, radius / RING_LINE, colour, alpha, lifetime, delay)
    emitter.bursts = [Burst(0.0, lines)]
    emitter.max_particles = lines + 1
    emitter.offset = (0.0, height, 0.0)
    emitter.min_velocity = emitter.max_velocity = FLAT
    emitter.min_angular_velocity, emitter.max_angular_velocity = -spin, spin
    emitter.size_over_life = float_curve((0.0, swell), (min(0.5, fade_in * 2.0), 1.0), (1.0, 1.0))
    emitter.color_over_lifetime = color_curve(
        (0.0, rgba(colour, 0.0)), (fade_in, rgba(colour, alpha)),
        (0.5 * (fade_in + fade_out), rgba(colour, alpha * 0.85)), (fade_out, rgba(end_colour, alpha)),
        (1.0, rgba(end_colour, 0.0)))
    return emitter


def lasting_ring(name, radius, colour, alpha, period=3.0, lines=2, spin=0.10, end_colour=None, height=0.05):
    """The same hairlines for as long as the effect runs, there within a few frames."""
    emitter = ring(name, radius, colour, alpha, period, 0.0, lines, spin, 0.08, 0.60, end_colour, 1.0, height)
    emitter.loop = True
    emitter.spawn_rate = 1.5 * lines / period
    emitter.max_particles = 2 * lines + 2
    return at_once(emitter, lines)


def runners(name, radius, width, rate, colour, alpha, lifetime, speed, trail, end_colour=None, height=0.10,
            **overrides):
    """Threads that run along a circle of ``radius``: the moving edge of a zone. ``speed`` is in units per second."""
    params = dict(shape_extents=(radius, 0.03, 0.06), offset=(0.0, height, 0.0), min_velocity=FLAT, max_velocity=FLAT,
                  noise_amplitude=0.0, trail_segments=32)
    params.update(overrides)
    return fx.threads(name, width, rate, colour, alpha, lifetime, radius, 0.0, speed / radius, trail, end_colour,
                      **params)


def groove(name, radius, colour, rate, alpha=0.95, width=0.30, lifetime=1.4, speed=2.6, trail=1.2, **overrides):
    """The dark line along the inner side of a rim of light. Light alone is lost on pale stone, and next to the dark it
    looks brighter."""
    params = dict(height=0.04, material_name=fx.BLOOD, trail_segments=40)
    params.update(overrides)
    return runners(name, radius - 0.11, width, rate, colour, alpha, lifetime, speed, trail, **params)


def wave(name, start, end, colour, alpha, lifetime, delay=0.0, growth=0.4, hold=0.85, end_colour=None, count=1,
         spacing=0.05, detune=0.0, height=0.05):
    """Hairline fronts that run from the radius ``start`` to ``end``: ``hold`` of the way in the first ``growth`` of
    their time, while they are bright. ``count`` fronts follow each other ``spacing`` seconds apart, ``detune`` lets
    each run at a speed of its own."""
    end_colour = end_colour or colour
    ratio = end / start
    size = start / RING_LINE
    emitter = fx.ground_front(name, size, size * ratio, colour, alpha, lifetime, delay)
    emitter.min_start_size = size * (1.0 - detune)
    emitter.bursts = [Burst(i * spacing, 1) for i in range(count)]
    emitter.duration = count * spacing + 0.05
    emitter.max_particles = count + 1
    emitter.offset = (0.0, height, 0.0)
    emitter.min_velocity = emitter.max_velocity = FLAT
    emitter.size_over_life = float_curve((0.0, 1.0), (growth, 1.0 + (ratio - 1.0) * hold), (1.0, ratio))
    emitter.color_over_lifetime = color_curve(
        (0.0, rgba(colour, 0.0)), (0.07, rgba(colour, alpha)), (growth, rgba(colour, alpha * 0.85)),
        (0.5 + 0.5 * growth, rgba(end_colour, alpha * 0.5)), (1.0, rgba(end_colour, 0.0)))
    return emitter


def beats(emitter, times, count=1):
    """Lets a one-shot fire at each of ``times`` instead of once."""
    emitter.bursts = [Burst(t, count) for t in times]
    emitter.duration = times[-1] + 0.05
    emitter.max_particles = count * len(times) + 1
    return emitter


def strings(name, width, rate, colour, alpha, lifetime, radius, height, orbital_speed, trail=0.4, **overrides):
    """Threads of matter instead of light: ink, wax or smoke. They take the light of the scene."""
    overrides.setdefault("material_name", fx.BLOOD)
    return fx.threads(name, width, rate, colour, alpha, lifetime, radius, height, orbital_speed, trail, **overrides)


def smoke_strands(name, width, rate, colour, alpha, lifetime, radius, height, rise=0.5, trail=1.2, **overrides):
    """Thin smoke that leaves a wick: long strands that rise, sway and widen. They take the light of the scene."""
    params = dict(shape_extents=(radius, height, 0.1), min_velocity=(-0.03, rise * 0.6, -0.03),
                  max_velocity=(0.03, rise, 0.03), noise_amplitude=0.9, noise_frequency=1.1, drag=0.4,
                  trail_segments=32, size_over_life=float_curve((0.0, 0.5), (1.0, 1.6)), material_name=fx.BLOOD)
    params.update(overrides)
    return fx.threads(name, width, rate, colour, alpha, lifetime, radius, height, 0.0, trail, **params)


def ground_mist(name, size, rate, colour, alpha, lifetime, radius, height=0.25, **overrides):
    """Mist that lies on the floor inside ``radius``."""
    params = dict(shape_extents=(radius * 0.5, height, radius), min_velocity=(0.0, -0.02, 0.0),
                  max_velocity=(0.0, 0.05, 0.0))
    params.update(overrides)
    return fx.mist(name, size, rate, colour, alpha, lifetime, **params)


def wax_ramp(alpha, fade_in=0.12):
    """The colour curve of every candle flame."""
    return color_curve((0.0, rgba(WAX_HOT, 0.0)), (fade_in, rgba(WAX_HOT, alpha)), (0.40, rgba(WAX_GOLD, alpha)),
                       (0.75, rgba(WAX_EDGE, alpha * 0.75)), (1.0, rgba(WAX_EDGE, 0.0)))


def candles(name, size, rate, radius, lifetime=0.5, thickness=0.12, alpha=1.0, height=None, **overrides):
    """Small flames that stand on a circle of ``radius``, each for a moment, never two at the same time in one place."""
    params = dict(shape=hpar.SHAPE_CYLINDER, shape_extents=(radius, 0.0, thickness),
                  offset=(0.0, size * 0.42 if height is None else height, 0.0), min_velocity=(-0.02, 0.05, -0.02),
                  max_velocity=(0.02, 0.35, 0.02), noise_amplitude=0.5, min_start_rotation=-0.15,
                  max_start_rotation=0.15, min_angular_velocity=-0.4, max_angular_velocity=0.4)
    params.update(overrides)
    return fx.flames(name, size, rate, wax_ramp(alpha), lifetime, **params)
