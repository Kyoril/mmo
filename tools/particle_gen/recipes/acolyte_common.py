# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Palette and building blocks of the acolyte's effects (``data/client/Particles/Acolyte/``), on top of ``fx_common``.

The idea of the class is darkness that is alive. Light alone looks like the mage, darkness alone cannot be seen at
night, so every effect has both: matter that swallows the light behind it, and thin light that crawls inside it.

==========  ==============================================  =========================================
School      Matter                                          Light
==========  ==============================================  =========================================
Shadow      black violet smoke, strands of darkness         violet to indigo, lilac at the hottest
Blight      olive brown murk, drops that run and fall       acid green, wet and creeping
Dread       black red smoke, black strands that grip        dull rose and crimson, the skull of vapour
==========  ==============================================  =========================================

``strands`` are the class's own block: ribbons of matter instead of light. They take the light of the scene, by day
they are black, at night they show wherever something glows behind them.

The skull belongs to the fear spells alone and there is never more than one. The void circle belongs to the summons.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import hpar
from hpar import ParticleSystem, color_curve, float_curve  # noqa: F401  (for the recipes)

# --- Palette, as seen on the screen ----------------------------------------------------------
VOID_HOT = (0.88, 0.76, 1.00)      # pale lilac, only for the hottest points
VOID = (0.68, 0.36, 1.00)          # violet
VOID_DEEP = (0.42, 0.22, 0.95)     # indigo, what the violet fades to
UMBRA = (0.13, 0.07, 0.21)         # smoke, black against any light
INK = (0.11, 0.05, 0.18)           # strands of darkness
HAZE = (0.40, 0.22, 0.80)          # mist that lets the smoke in front of it be seen

BLIGHT_HOT = (0.86, 1.00, 0.50)
BLIGHT = (0.66, 0.88, 0.28)        # acid green
BLIGHT_DEEP = (0.42, 0.53, 0.15)
MURK = (0.27, 0.25, 0.12)          # olive brown smoke
SLIME = (0.24, 0.27, 0.10)         # strands of rot
SICK = (0.52, 0.62, 0.26)          # mist

DREAD_HOT = (1.00, 0.74, 0.72)
DREAD = (0.88, 0.42, 0.48)         # dull rose
DREAD_DEEP = (0.58, 0.20, 0.27)    # crimson
DREAD_SMOKE = (0.15, 0.07, 0.08)
SINEW = (0.22, 0.08, 0.10)         # strands that grip
DREAD_HAZE = (0.46, 0.16, 0.22)    # mist behind the smoke
SKULL = (0.52, 0.31, 0.34)         # brighter or purer reds look like plastic

STILL = fx.STILL
BALL = dict(shape=hpar.SHAPE_SPHERE)
AROUND = dict(shape=hpar.SHAPE_CYLINDER)


def write(system, filename):
    """Writes ``system`` to ``data/client/Particles/Acolyte/<filename>``."""
    fx.write(system, "Acolyte", filename)


def warm(system, seconds):
    """Starts a stationary loop in its steady state. Not for projectiles: what they leave behind would pile up where
    they start."""
    for emitter in system.emitters:
        emitter.warmup_time = seconds
    return system


def main(effects):
    """Writes the effects named on the command line, or all of them."""
    wanted = set(sys.argv[1:])
    for filename, build in effects.items():
        if not wanted or filename in wanted or filename[:-5] in wanted:
            write(build(), filename)


# --- Blocks ----------------------------------------------------------------------------------

def wrap(name, width, rate, colour, alpha, lifetime, radius, speed, trail, end_colour=None, **overrides):
    """Threads that wrap a ball from all sides."""
    params = dict(shape_extents=(radius, 0.0, 0.0), min_velocity=STILL, max_velocity=STILL, **BALL)
    params.update(overrides)
    return fx.threads(name, width, rate, colour, alpha, lifetime, 0.0, 0.0, speed, trail, end_colour,
                      orbit_axis=hpar.ORBIT_PER_PARTICLE, **params)


def gloom(name, size, rate, colour, alpha, lifetime, **overrides):
    """Low smoke: large level wisps that flow into each other. Rolled and dense, the same smoke looks like scratches on
    a bright ground."""
    params = dict(min_start_rotation=-0.35, max_start_rotation=0.35)
    params.update(overrides)
    return fx.smoke(name, size, rate, colour, alpha, lifetime, **params)


def plume(name, size, rate, colour, alpha, lifetime, **overrides):
    """Rising smoke: the wisps stand upright and reach for the sky."""
    params = dict(min_start_rotation=1.15, max_start_rotation=2.0)
    params.update(overrides)
    return fx.smoke(name, size, rate, colour, alpha, lifetime, **params)


def strands(name, width, rate, colour, lifetime, radius, height, orbital_speed, trail=0.6, alpha=1.0, **overrides):
    """Ribbons of matter: darkness, tar or sinew that winds like a thread but swallows light instead of giving it."""
    params = dict(material_name=fx.BLOOD, trail_segments=32)
    params.update(overrides)
    return fx.threads(name, width, rate, colour, alpha, lifetime, radius, height, orbital_speed, trail, **params)


def roots(name, width, count, colour, lifetime, radius, height, turn=2.0, delay=0.0, spread=0.3, **overrides):
    """Strands that grow out of the ground slowly, then faster, and close around the legs. ``height`` is about where
    their tips end."""
    push = 2.0 * height / (lifetime * lifetime)
    params = dict(shape_extents=(radius, 0.02, 0.25), min_velocity=(0.0, 0.06, 0.0), max_velocity=(0.0, 0.16, 0.0),
                  gravity=(0.0, push, 0.0), drag=0.0, radial_acceleration=-0.5, noise_amplitude=0.35,
                  noise_frequency=4.0, trail_segments=48, min_lifetime=lifetime * 0.85)
    params.update(overrides)
    return fx.once(strands(name, width, 1.0, colour, lifetime, radius, 0.02, turn, trail=lifetime * 0.95, **params),
                   count, delay, spread)


def whips(name, width, count, speed, colour, end_colour, lifetime=0.5, trail=0.16, delay=0.0, spread=0.0,
          noise=9.0, **overrides):
    """Threads that are flung out, lose their way in the air and curl."""
    params = dict(gravity=STILL, drag=4.0, noise_amplitude=noise, noise_frequency=1.5, trail_segments=16)
    params.update(overrides)
    return fx.once(fx.embers(name, width, colour, 1.0, lifetime, speed, trail=trail, end_colour=end_colour, **params),
                   count, delay, spread)


def drops(name, size, rate, colour, alpha, lifetime, **overrides):
    """Heavy drops that fall and stretch on their way."""
    params = dict(simulation_space=hpar.SIM_WORLD, gravity=(0.0, -7.0, 0.0), noise_amplitude=0.0, drag=0.3,
                  min_velocity=STILL, max_velocity=STILL, render_mode=hpar.RENDER_STRETCHED, length_scale=1.7,
                  color_over_lifetime=color_curve((0.0, (*colour, 0.0)), (0.12, (*colour, alpha)),
                                                  (0.75, (*colour, alpha)), (1.0, (*colour, 0.0))),
                  material_name=fx.DROP)
    params.update(overrides)
    return fx.sparks(name, size, colour, alpha, lifetime, 0.0, 0.0, rate, **params)


def splash(name, width, count, speed, lifetime=0.5, colour=BLIGHT, end_colour=BLIGHT_DEEP, delay=0.0, **overrides):
    """Strings of something wet, thrown and pulled down."""
    params = dict(gravity=(0.0, -9.0, 0.0), noise_amplitude=1.5, drag=1.2, trail_segments=10,
                  min_velocity=(-0.4, 0.4, -0.4), max_velocity=(0.4, 1.8, 0.4))
    params.update(overrides)
    return fx.once(fx.embers(name, width, colour, 1.0, lifetime, speed, trail=0.10, end_colour=end_colour, **params),
                   count, delay)


def motes(name, size, count, colour, lifetime, radius, delay=0.0, spread=0.0, **overrides):
    """A one-shot cloud of points of light around the origin."""
    params = dict(shape_extents=(radius, 0.0, 0.0), **BALL)
    params.update(overrides)
    return fx.once(fx.sparks(name, size, colour, 1.0, lifetime, 0.0, 0.0, **params), count, delay, spread)


def shroud(name, size, offset, delay):
    """The smoke behind a skull. By day it is the only thing that gives the vapour a shape."""
    return fx.once(plume(name, size, 1.0, DREAD_SMOKE, 0.75, lifetime=1.15, min_lifetime=0.9,
                         shape_extents=(size * 0.22, 0.0, 0.0), offset=offset, min_velocity=(0.0, 0.2, 0.0),
                         max_velocity=(0.0, 0.5, 0.0), **BALL), 9, delay, 0.12)


def face(name, size, alpha, period, lifetime, offset=STILL):
    """The skull of vapour in a loop: it looms up once every ``period`` seconds, stays faint and dissolves."""
    return fx.halo(name, size, 1.0 / period, SKULL, alpha, lifetime, min_lifetime=lifetime, max_particles=1,
                   offset=offset, material_name=fx.SKULL, size_over_life=float_curve((0.0, 0.7), (1.0, 1.15)),
                   color_over_lifetime=color_curve((0.0, (*SKULL, 0.0)), (0.35, (*SKULL, alpha)),
                                                   (0.6, (*SKULL, alpha * 0.8)), (1.0, (*SKULL, 0.0))))
