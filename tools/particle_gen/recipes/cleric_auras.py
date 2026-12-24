# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
The cleric's party auras and Faithward. Run from the repo root::

    py -3.14 tools/particle_gen/recipes/cleric_auras.py

Writes eight systems into ``data/client/Particles/Cleric/``.

Art direction: a consecration has two audiences. The **activation** on the caster is a big moment: the circle opens,
light runs out over the ground. The **apply** and **idle** effects play on every member of a party at once, for hours,
so they are nearly nothing: a thread, a mote. Healing Aura is gold with a trace of green, Protective Aura and Faithward
are silver and azure, and their threads turn the other way round.

Faithward sits on the chest bone, whose axes are not those of the world. Its threads wrap a ball, so that it looks the
same whatever way the bone is turned.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import cleric_common as cc
import fx_common as fx
from cleric_common import (
    AZURE, BALL, GOLD, IVORY, LIFE, LIFE_GOLD, SILVER, SUN, WARD, circle, motes, rays, winding, wrap)
from hpar import ParticleSystem


# --- One-shots -------------------------------------------------------------------------------

def healing_aura_activate():
    """At the caster's feet, ~2.2 s: the circle opens, a front of gold runs out and draws a green one after it, shafts
    stand in the consecrated ground, wide threads climb around the caster and motes rise everywhere."""
    return ParticleSystem(emitters=[
        circle("Consecration Circle", 6.0, GOLD, 1.0, 2.0, grow=0.45),
        fx.ground_front("Consecration Front", 1.2, 14.0, GOLD, 0.85, 0.95, delay=0.08),
        fx.ground_front("Consecration Echo", 1.0, 9.0, LIFE_GOLD, 0.55, 1.0, delay=0.28),
        rays("Consecration Shafts", 14, 0.34, 4.6, SUN, 0.6, 1.2, 1.7, delay=0.1, spread=0.8,
             shape_extents=(1.4, 0.0, 2.2)),
        winding("Consecration Threads", 18, 0.032, IVORY, LIFE, 1.5, 0.9, 0.05, 0.4, 3.6, 2.0, trail=0.6, delay=0.05,
                spread=0.7, shape_extents=(0.95, 0.4, 0.9)),
        fx.once(motes("Consecration Motes", 0.032, IVORY, 1.6, 0.0, 0.05, 0.8, 1.6, shape_extents=(1.4, 0.8, 2.6)), 64,
                delay=0.12, spread=0.8),
    ])


def protective_aura_activate():
    """At the caster's feet, ~2.2 s: the circle opens in silver, threads run around its rim and rise like a wall with
    narrow shafts between them. The core of it all is gold."""
    return ParticleSystem(emitters=[
        circle("Ward Circle", 6.0, WARD, 0.95, 2.0, spin=-0.25, grow=0.45),
        fx.ground_front("Ward Front", 1.2, 14.0, SILVER, 0.75, 0.95, delay=0.08),
        winding("Ward Wall", 36, 0.030, SILVER, AZURE, 1.4, 2.6, 0.05, 1.7, -1.5, 0.7, trail=0.6, delay=0.2,
                spread=0.7, noise_amplitude=0.2),
        rays("Ward Shafts", 16, 0.22, 3.2, SILVER, 0.55, 1.1, 2.55, delay=0.25, spread=0.7,
             shape_extents=(2.55, 0.0, 0.2)),
        winding("Ward Core Threads", 10, 0.030, IVORY, GOLD, 1.3, 0.55, 0.05, 0.3, 5.0, 2.2, trail=0.5, spread=0.5),
        fx.once(motes("Ward Motes", 0.030, SILVER, 1.6, 0.0, 0.05, 1.4, 1.0, shape_extents=(1.4, 1.4, 2.6)), 50,
                delay=0.12, spread=0.8),
    ])


def aura_apply(line, end, light, turn):
    """On everyone the aura reaches, ~1.1 s: a small circle lights up under the feet, a few threads run up to the chest
    and let go."""
    return ParticleSystem(emitters=[
        circle("Apply Circle", 1.7, line, 0.9, 1.0, spin=0.4 if turn > 0.0 else -0.4, grow=0.6),
        winding("Apply Threads", 7, 0.024, light, end, 0.85, 0.42, 0.05, 0.2, turn, 2.0, trail=0.4, spread=0.2),
        fx.once(motes("Apply Motes", 0.024, light, 0.9, 0.42, 0.1, 0.9, 1.3), 16, delay=0.05, spread=0.25),
    ])


def healing_aura_apply():
    """The aura's touch in gold."""
    return aura_apply(GOLD, LIFE, IVORY, 5.5)


def protective_aura_apply():
    """The aura's touch in silver."""
    return aura_apply(WARD, AZURE, SILVER, -5.5)


def faithward_apply():
    """On the chest, ~1.1 s: threads of silver snap around the torso and close to a shell, gold runs underneath, a thin
    front marks where the ward ends."""
    return ParticleSystem(emitters=[
        fx.flash("Ward Light", 2.6, AZURE, 0.75, 0.4),
        fx.front("Ward Front", 0.5, 2.3, SILVER, 0.6, 0.34),
        fx.once(wrap("Ward Threads", 0.030, SILVER, AZURE, 0.95, 0.72, 6.5, 0.34, shape_extents=(0.8, 0.0, 0.0)), 18,
                spread=0.15),
        fx.once(wrap("Ward Counter Threads", 0.020, SILVER, AZURE, 0.9, 0.66, -8.0, 0.28), 12, spread=0.2),
        fx.once(wrap("Ward Gold Threads", 0.022, IVORY, GOLD, 0.7, 0.46, 9.0, 0.24), 8, delay=0.05, spread=0.12),
        fx.once(fx.splinters("Ward Glints", 0.045, SILVER, 1.0, lifetime=0.9, radius=0.0, height=0.0, glint=0.6,
                             spin=7.0, orbital_speed=2.0, shape_extents=(0.8, 0.0, 0.0), **BALL), 24, spread=0.2),
    ])


# --- Loops -----------------------------------------------------------------------------------

def aura_idle(line, end, mote, turn):
    """On every member of the party for hours: a few threads circle the legs, a mote rises here and there."""
    return cc.warm(ParticleSystem(emitters=[
        fx.threads("Aura Threads", 0.022, 1.2, line, 0.95, lifetime=3.0, radius=0.44, height=0.7, orbital_speed=turn,
                   trail=1.0, end_colour=end, trail_segments=32, min_velocity=(0.0, 0.05, 0.0),
                   max_velocity=(0.0, 0.25, 0.0), noise_amplitude=0.3),
        motes("Aura Motes", 0.020, mote, 2.6, 0.44, 0.05, 0.9, 0.4, rate=4.5, orbital_speed=0.3 * turn),
    ]), 3.0)


def healing_aura_idle():
    """The quiet of Healing Aura. Steady state ~15."""
    return aura_idle(LIFE_GOLD, LIFE, IVORY, 1.6)


def protective_aura_idle():
    """The quiet of Protective Aura. Steady state ~15."""
    return aura_idle(SILVER, AZURE, SILVER, -1.6)


def faithward_idle():
    """On the chest for 15 s: threads of silver glide around the torso on a shell, a glint now and then. Steady state
    ~16."""
    return cc.warm(ParticleSystem(emitters=[
        wrap("Ward Threads", 0.020, SILVER, AZURE, 2.2, 0.68, 2.2, 0.75, rate=3.2, alpha=0.85),
        wrap("Ward Gold Threads", 0.014, IVORY, GOLD, 2.0, 0.55, -1.8, 0.7, rate=1.2, alpha=0.7),
        fx.splinters("Ward Glints", 0.030, SILVER, 1.0, rate=5.0, lifetime=1.8, radius=0.0, height=0.0, glint=0.75,
                     spin=3.0, orbital_speed=0.8, shape_extents=(0.72, 0.0, 0.0), **BALL),
    ]), 2.4)


EFFECTS = [
    (healing_aura_activate, "HealingAuraActivate.hpar"),
    (protective_aura_activate, "ProtectiveAuraActivate.hpar"),
    (healing_aura_apply, "HealingAuraApply.hpar"),
    (protective_aura_apply, "ProtectiveAuraApply.hpar"),
    (healing_aura_idle, "HealingAuraIdle.hpar"),
    (protective_aura_idle, "ProtectiveAuraIdle.hpar"),
    (faithward_apply, "FaithwardApply.hpar"),
    (faithward_idle, "FaithwardIdle.hpar"),
]


def main():
    for build, filename in EFFECTS:
        cc.write(build(), filename)


if __name__ == "__main__":
    main()
