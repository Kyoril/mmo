# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Shared palette and helpers for the scout ability effects (``data/client/Particles/Scout/``).

The effects are built from the blocks in ``fx_common``; read its module docstring first.

Identity: **quick, precise, dirty.** Cold silver hairlines for the blades, dark blood that follows the cut, torn
charcoal smoke for evasion, amber threads for energy, a calm crimson mark, a pale gold orbit for the stun. A scout
strikes every second, so everything is short and thin, and nothing fills the screen.

Two lifetimes: one-shots have every emitter ``loop=False`` and end on their own, loops (aura idles, the knife's trail)
are torn down by the engine and stay sparse.

**Directions on bones.** An effect on a bone turns with it. On every rig with the usual skeleton the bones of the torso
and the head have +X up, +Y to the back and +Z to the right side of the body, and a weapon in ``hand_r`` points along
``BLADE``. ``on_body`` and ``along_blade`` hide that. On a model without the bone the same numbers point forward and to
the side, which still looks right for blood and sparks.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
from fx_common import Burst, Emitter, color_curve, float_curve, hpar  # noqa: F401  (re-exported)
from hpar import ParticleSystem  # noqa: F401  (re-exported)

# --- Palette -------------------------------------------------------------------------------
STEEL_HOT = (0.90, 0.95, 1.00)      # the edge itself
STEEL = (0.66, 0.79, 0.96)          # cold silver
STEEL_DIM = (0.44, 0.57, 0.80)      # what is left of a cut
BLOOD = (0.55, 0.03, 0.04)          # dark: the sun makes it brighter
BLOOD_DARK = (0.34, 0.02, 0.03)
SMOKE = (0.35, 0.34, 0.385)         # the paler wisps of the smoke: a cold violet tint
SMOKE_DARK = (0.18, 0.172, 0.20)    # its charcoal body
SHADOW = (0.62, 0.55, 0.88)         # the threads inside the smoke
SHADOW_DEEP = (0.40, 0.32, 0.72)
SHADOW_DIM = (0.45, 0.41, 0.58)     # a breath of light in the smoke
TRICK_HOT = (0.88, 0.84, 1.00)      # the Trickster path: what comes from a dodge is violet
TRICK = (0.68, 0.57, 1.00)
TRICK_DEEP = (0.47, 0.36, 0.92)
ENERGY_HOT = (1.00, 0.88, 0.60)     # the colour of the energy bar
ENERGY = (1.00, 0.70, 0.27)
ENERGY_DEEP = (0.94, 0.45, 0.13)
MARK_HOT = (1.00, 0.66, 0.54)
MARK = (0.95, 0.30, 0.22)
MARK_DEEP = (0.74, 0.14, 0.14)
STUN_HOT = (1.00, 0.95, 0.80)
STUN = (1.00, 0.84, 0.52)
STUN_DEEP = (0.88, 0.60, 0.28)
WIND = (0.80, 0.91, 0.97)
WIND_DEEP = (0.52, 0.70, 0.84)
DUST = (0.50, 0.47, 0.42)

FLAT = (0.0, 0.0, 0.0)
# A drop of blood stays solid until it is gone.
DROP_LIFE = color_curve((0.0, BLOOD + (0.0,)), (0.05, BLOOD + (1.0,)), (0.75, BLOOD + (1.0,)), (1.0,
                                                                                                BLOOD_DARK + (0.0,)))
BALL = dict(shape=hpar.SHAPE_SPHERE)

# The weapon in hand_r: where the hand holds it and where its tip points, in the space of the bone.
GRIP = (-0.10, -0.05, 0.0)
BLADE = (-0.28, 0.06, 0.96)


def write(system, filename):
    """Writes ``system`` to ``data/client/Particles/Scout/<filename>``."""
    fx.write(system, "Scout", filename)


def write_all(effects, wanted):
    """Builds and writes ``effects``, a list of (function, file name). ``wanted``: names without ending, empty for all."""
    for build, filename in effects:
        if not wanted or filename[:-5] in wanted:
            write(build(), filename)


def warm(system, seconds):
    """Lets an idle appear in its steady state instead of building up."""
    for emitter in system.emitters:
        emitter.warmup_time = seconds
    return system


def on_body(left, up, front):
    """A vector for an effect on ``spine_03`` or ``head``, given as seen from the body it hangs on. For someone who
    stands in front of it, left is the right side of the picture."""
    return (up, -front, -left)


# In front of the chest. The bone sits in the middle of the body, which would hide the middle of every cut.
CHEST = on_body(0.0, -0.10, 0.30)
# In front of the brow, for a blow to the head.
BROW = on_body(0.0, 0.08, 0.20)


def along_blade(distance, aside=(0.0, 0.0, 0.0)):
    """A point on the weapon in ``hand_r``, ``distance`` units from the grip."""
    return tuple(g + b * distance + a for g, b, a in zip(GRIP, BLADE, aside))


def thrown(direction, slow, fast, spread):
    """Velocities between ``slow`` and ``fast`` in ``direction``, each component up to ``spread`` off."""
    ends = [(d * slow, d * fast) for d in direction]
    return dict(min_velocity=tuple(min(pair) - spread for pair in ends),
                max_velocity=tuple(max(pair) + spread for pair in ends))


def wrap(name, width, rate, colour, alpha, lifetime, radius, speed, trail, end_colour=None, **overrides):
    """Threads that wrap a ball from all sides."""
    params = dict(orbit_axis=hpar.ORBIT_PER_PARTICLE, shape_extents=(radius, 0.0, 0.0), min_velocity=FLAT,
                  max_velocity=FLAT, **BALL)
    params.update(overrides)
    return fx.threads(name, width, rate, colour, alpha, lifetime, 0.0, 0.0, speed, trail, end_colour, **params)


def steel_sparks(name, count, speed, colour=STEEL_HOT, end_colour=STEEL, width=0.022, lifetime=0.28, delay=0.0,
                 **overrides):
    """Hair-thin sparks that jump off an edge."""
    params = dict(gravity=(0.0, -7.0, 0.0), drag=3.0, trail=0.055, noise_amplitude=1.5)
    params.update(overrides)
    return fx.once(fx.embers(name, width, colour, 1.0, lifetime, speed, end_colour=end_colour, **params), count, delay)


def drops(name, count, size=0.04, speed=1.5, lifetime=0.5, delay=0.0, **overrides):
    """Drops of blood that fly in a curve and fall."""
    params = dict(simulation_space=hpar.SIM_WORLD, shape_extents=(0.08, 0.0, 0.0), min_start_speed=speed * 0.3,
                  max_start_speed=speed, gravity=(0.0, -9.0, 0.0), drag=0.6, noise_amplitude=0.0,
                  material_name=fx.BLOOD_DROP, color_over_lifetime=DROP_LIFE, **BALL)
    params.update(overrides)
    return fx.once(fx.sparks(name, size, BLOOD, 1.0, lifetime, 0.0, 0.0, **params), count, delay)


def blood_mist(name, count, size=0.45, alpha=0.30, lifetime=0.45, delay=0.0, **overrides):
    """A breath of blood in the air of the cut."""
    params = dict(simulation_space=hpar.SIM_WORLD, shape_extents=(0.08, 0.0, 0.0), min_start_speed=0.2,
                  max_start_speed=0.9, drag=3.0, material_name=fx.BLOOD_MIST, **BALL)
    params.update(overrides)
    return fx.once(fx.smoke(name, size, 1.0, BLOOD, alpha, lifetime, **params), count, delay)
