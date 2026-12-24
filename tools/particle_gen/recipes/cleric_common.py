# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Shared palette and helpers for the cleric spell effects (``data/client/Particles/Cleric/``).

Art direction: consecrated light. It comes from above and settles: narrow, faint shafts, motes that sink, threads that
wrap a body calmly. Warm ivory and gold, honey where the light fades, never lemon yellow. Healing carries a hint of
fresh green as it ends, protection is cool silver and azure, damage strikes down in white-gold. Everything is built
from the blocks in ``fx_common``.

The holy circle on the ground belongs to blessings, auras and the resurrection. A plain heal or hit goes without, or
the circle stops meaning anything.

Looping emitters are allowed only in effects the visualization service tears down itself: cast-phase kits (destroyed
when the cast ends) and AURA_IDLE kits (destroyed with the aura). Everything else must be a one-shot, or it leaks for
the life of the unit. ``LOOPING_EFFECTS`` is the allow-list the data test checks against.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import hpar

# --- Colours of light ----------------------------------------------------------------------
IVORY = (1.00, 0.91, 0.74)       # the hottest lines
GOLD = (1.00, 0.76, 0.40)        # the body of holy light
HONEY = (0.96, 0.62, 0.30)       # where it fades
SUN = (1.00, 0.86, 0.60)         # shafts: they are faint, and gold that faint is brown
HAZE = (0.96, 0.82, 0.60)        # light in the air
LIFE = (0.68, 0.90, 0.62)        # healing, only as an end colour or in single motes
LIFE_GOLD = (0.98, 0.88, 0.64)   # the healing that lasts: gold with a little life in it
SILVER = (0.80, 0.90, 1.00)      # protection
WARD = (0.62, 0.80, 1.00)        # its circle, where silver would be plain white
AZURE = (0.46, 0.70, 1.00)       # where protection fades
WARD_HAZE = (0.60, 0.74, 0.95)
# Holy fire: nearly white, then gold, and amber only as it dies. Redder than that it is a mage's fire.
FIRE_WHITE = (1.00, 0.90, 0.66)
FIRE_GOLD = (1.00, 0.70, 0.30)
FIRE_AMBER = (0.96, 0.44, 0.13)

FLAT = (0.0, 0.0, 0.0)
BALL = dict(shape=hpar.SHAPE_SPHERE)

LOOPING_EFFECTS = {
    "HolyHandGlow.hpar",
    "SmiteGather.hpar",
    "HolyFireGather.hpar",
    "ResurrectionChannel.hpar",
    "HolyFireBurn.hpar",
    "RenewingLightIdle.hpar",
    "FaithwardIdle.hpar",
    "HealingAuraIdle.hpar",
    "ProtectiveAuraIdle.hpar",
}


def circle(name, size, colour, alpha, lifetime, delay=0.0, spin=0.25, grow=0.8):
    """The holy circle: hairlines on the ground that draw themselves, turn slowly and dissolve."""
    return fx.sigil(name, size, colour, alpha, lifetime, delay, spin, grow, fx.HOLY_CIRCLE)


def rays(name, count, width, height, colour, alpha, lifetime, radius, delay=0.0, spread=0.3, **overrides):
    """A handful of narrow shafts of light that come and go one after the other around a body. The picture fades
    towards its ends, so they start below the ground."""
    overrides.setdefault("base", -0.16 * height)
    return fx.once(fx.shafts(name, width, height, 1.0, colour, alpha, lifetime, radius, **overrides), count, delay,
                   spread)


def winding(name, count, width, colour, end_colour, lifetime, radius, base, height, turn, climb, trail=0.55, delay=0.0,
            spread=0.4, **overrides):
    """Threads that wind around a body, born between ``base`` and ``base + height``. ``climb`` is their speed upwards,
    negative ones sink."""
    params = dict(offset=(0.0, base, 0.0), min_velocity=(0.0, climb * 0.6, 0.0), max_velocity=(0.0, climb, 0.0),
                  drag=0.5, trail_segments=32)
    params.update(overrides)
    return fx.once(fx.threads(name, width, 1.0, colour, 1.0, lifetime, radius, height, turn, trail, end_colour, **params),
                   count, delay, spread)


def motes(name, size, colour, lifetime, radius, base, height, climb, rate=1.0, **overrides):
    """Motes of light that sink or, with a positive ``climb``, rise."""
    slow, fast = climb * 0.45, climb
    params = dict(offset=(0.0, base, 0.0), min_velocity=(-0.05, min(slow, fast), -0.05),
                  max_velocity=(0.05, max(slow, fast), 0.05), drag=0.2)
    params.update(overrides)
    return fx.sparks(name, size, colour, 1.0, lifetime, radius, height, rate, **params)


def wrap(name, width, colour, end_colour, lifetime, radius, speed, trail, rate=1.0, alpha=1.0, **overrides):
    """Threads that wrap a ball from all sides. Looks the same whatever way the bone it sits on is turned."""
    params = dict(orbit_axis=hpar.ORBIT_PER_PARTICLE, shape_extents=(radius, 0.0, 0.0), min_velocity=FLAT,
                  max_velocity=FLAT, **BALL)
    params.update(overrides)
    return fx.threads(name, width, rate, colour, alpha, lifetime, 0.0, 0.0, speed, trail, end_colour, **params)


def warm(system, seconds):
    """Pre-simulates a loop, so that it appears in its steady state."""
    for emitter in system.emitters:
        emitter.warmup_time = seconds
    return system


def write(system, filename):
    """Writes an effect to ``data/client/Particles/Cleric/<filename>``."""
    if filename not in LOOPING_EFFECTS:
        assert not any(e.loop for e in system.emitters), "%s is a one-shot but loops" % filename
    fx.write(system, "Cleric", filename)
