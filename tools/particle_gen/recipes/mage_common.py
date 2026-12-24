# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Shared palette and helpers for the mage spell effects (``data/client/Particles/Mage/``).

The effects are built from the blocks in ``fx_common``, which draw with the glow material: linear light that blooms.
Read its module docstring first. The sprites and constants of ``warrior_common`` are still exported for recipes of
other classes that build on them; the mage does not use them any more.

Mage effects come in two lifetimes, and they follow different rules:

* **One-shot** (casts, impacts, novas): every emitter ``loop=False`` so ``ParticleSystem::IsFinished`` can
  auto-destroy the system.
* **Looping** (cast channels on ``hand_r``, projectile trails, aura-idle states): every emitter ``loop=True`` with a
  continuous ``spawn_rate``. These are torn down by the engine (cast end, projectile impact, aura removal), never by
  themselves. Keep their live particle count low -- Frost Armor's idle loop runs for 30 minutes on every mage in view.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import warrior_common as wc
from warrior_common import (  # noqa: F401  (re-exported for the school recipes)
    BEAM, GLOW, RING, STAR, HOT, Burst, Emitter, ParticleSystem, color_curve, float_curve,
    hpar, rgba, spark_burst, ground_ring, dust_cloud, soft_flash, energy_swirl)

# --- Palette -----------------------------------------------------------------------------
# Frost: white-hot core -> pale cyan -> saturated azure.
FROST_HOT = (0.92, 0.98, 1.00)
FROST_ICE = (0.55, 0.88, 1.00)
FROST_DEEP = (0.20, 0.55, 1.00)
FROST_MIST = (0.70, 0.85, 0.98)
# Colours of light for the glow material. FROST_DEEP would turn into a flat, saturated stroke and FROST_ICE to cyan.
FROST_LIGHT = (0.64, 0.84, 1.00)
FROST_LINE = (0.42, 0.72, 1.00)

# Fire: yellow-white core -> orange -> crimson; smoke stays a lifted warm grey.
FIRE_HOT = (1.00, 0.95, 0.70)
FIRE_ORANGE = (1.00, 0.55, 0.12)
FIRE_RED = (0.95, 0.22, 0.06)
FIRE_SMOKE = (0.32, 0.26, 0.24)
# Light of fire: the hottest part, the body of a flame, its dying edge.
FIRE_LIGHT_HOT = (1.00, 0.80, 0.42)
FIRE_LIGHT_BODY = (1.00, 0.50, 0.14)
FIRE_LIGHT_EDGE = (0.92, 0.22, 0.05)

# Arcane: pink-white core -> violet -> magenta accent.
ARCANE_HOT = (0.98, 0.90, 1.00)
ARCANE_VIOLET = (0.66, 0.40, 1.00)
ARCANE_MAGENTA = (0.95, 0.40, 0.90)
ARCANE_BLUE = (0.45, 0.55, 1.00)
# Light of arcane magic: pale violet lines, a pink accent, a deeper violet for what fades.
ARCANE_LIGHT = (0.80, 0.66, 1.00)
ARCANE_LIGHT_PINK = (1.00, 0.62, 0.96)
ARCANE_LINE = (0.60, 0.42, 1.00)
ARCANE_MIST = (0.62, 0.50, 0.95)

ROOT = wc.ROOT
OUT_DIR = os.path.join(ROOT, "data", "client", "Particles", "Mage")


def write(system, filename):
    """Write ``system`` to ``data/client/Particles/Mage/<filename>``."""
    path = os.path.join(OUT_DIR, filename)
    os.makedirs(OUT_DIR, exist_ok=True)
    hpar.save(system, path)
    print("wrote %s (%d emitters, %d bytes)"
          % (path, len(system.emitters), os.path.getsize(path)))


def looping(emitter, rate, lifetime=None):
    """Turn a burst-style emitter into a continuous loop: ``loop=True``, no bursts, a
    steady ``spawn_rate``, and ``max_particles`` sized to ``rate * max_lifetime`` plus
    headroom so the cap never thins the effect out."""
    emitter.loop = True
    emitter.bursts = []
    emitter.spawn_rate = rate
    emitter.duration = 1.0
    if lifetime is not None:
        emitter.min_lifetime = lifetime * 0.7
        emitter.max_lifetime = lifetime
    emitter.max_particles = int(rate * emitter.max_lifetime * 1.3) + 4
    return emitter


def warm(system, seconds):
    """Pre-simulate a stationary loop so it appears already in steady state instead of fading in. Only for loops on a
    node that is not moving at spawn: a projectile trail must not warm up, or its world-space particles pile up at the
    launch point."""
    for emitter in system.emitters:
        emitter.warmup_time = seconds
    return system
