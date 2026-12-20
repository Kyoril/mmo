# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Recipe for ``data/client/Particles/Campfire.hpar`` and ``Campfire_Body.hpar`` -- the fire of every campfire in the world.

Run from the repo root::

    python tools/particle_gen/recipes/campfire.py

Placed by ``Models/FalwynPlains/Props/Camp/Campfire.hwmo`` (job: ``data/world/props/campfire.json``)
as particle-system mesh references on ``SM_hc_CampFire_A``: stone ring 1.9 m across,
logs leaning together up to 0.57 m. The numbers below are world units.

The body of the fire is ``Particle_Campfire``, a flipbook of a small gas simulation baked by
``make_sprites.py T_Particle_Campfire``: two or three cards at a time, each in another part of the
2.7 s sequence, so the loop does not show. The drawn licks of the brazier in Haven
(``haven_plaza_brazier.py``, which also explains why the colours look pale on paper) only fill the
gaps around it.

Layers (all looping, ``SIM_WORLD``): smoke plume, heat glow, flame body, flame licks, hot bed, embers.
The plume climbs about 14 m and drifts with a light wind, so a camp gives itself away from afar.
Draw order follows emitter depth, not this list. Roughly 180 live particles in total.
"""

import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))

import hpar  # noqa: E402
from hpar import Emitter, ParticleSystem, color_curve, float_curve  # noqa: E402
from haven_plaza_brazier import (  # noqa: E402
    EMBER, EMBER_HOT, FIRE_LICK, GLOW, ORANGE, WHITE_HOT, YELLOW, budget, rgba)

SMOKE_STREAM = "Particles/Particle_SmokeStream.hmi" # 4x1 sheet of fibrous 1:3 wisps
CAMPFIRE = "Particles/Particle_Campfire.hmi"        # 8x8 flipbook of 1:2 frames, colour baked in

SMOKE_LIT = (0.96, 0.84, 0.72)     # just above the flames, warmed by them
SMOKE_GREY = (0.86, 0.86, 0.87)
AMBER = (1.00, 0.86, 0.46)    # the tips: few licks overlap up there, so the brazier's orange turns red


def flame_ramp(alpha):
    """Hot between the logs, amber at the tips. Seen from a few metres, so it stays out of the reds."""
    return color_curve(
        (0.00, rgba(WHITE_HOT, 0.0)),
        (0.10, rgba(WHITE_HOT, alpha)),
        (0.35, rgba(YELLOW, alpha)),
        (0.70, rgba(AMBER, alpha * 0.70)),
        (0.88, rgba(ORANGE, alpha * 0.20)),
        (1.00, rgba(ORANGE, 0.0)),
    )


def looping(name, rate, life, warmup, radius, **fields):
    """A continuous emitter spawning on a disc of the given radius."""
    return Emitter(
        name=name, simulation_space=hpar.SIM_WORLD,
        loop=True, duration=2.0, warmup_time=warmup,
        spawn_rate=rate, max_particles=budget(rate, life), max_lifetime=life,
        shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.0, radius), **fields)


def build():
    licks = dict(sprite_sheet_columns=4, sprite_sheet_rows=1, sprite_animation=hpar.SPRITE_RANDOM_STATIC,
                 render_mode=hpar.RENDER_STRETCHED, length_scale=2.0, material_name=FIRE_LICK)

    return ParticleSystem(emitters=[
        # 1. Flame licks -- the body and silhouette.
        looping("Flame Licks", 16.0, 1.25, 1.5, 0.42,
                min_lifetime=0.55,
                min_velocity=(-0.08, 0.30, -0.08), max_velocity=(0.08, 1.00, 0.08),
                min_start_size=0.26, max_start_size=0.50,
                gravity=(0.0, 0.65, 0.0), noise_amplitude=0.60, noise_frequency=1.6,
                size_over_life=float_curve((0.0, 0.5), (0.22, 1.0), (0.7, 0.8), (1.0, 0.4)),
                color_over_lifetime=flame_ramp(0.42), **licks),

        # 2. Hot bed -- flickering blobs over the coals (no bloom in the engine, this stands in).
        looping("Hot Bed", 6.0, 0.9, 1.0, 0.30,
                min_lifetime=0.5,
                min_velocity=(0.0, 0.05, 0.0), max_velocity=(0.0, 0.20, 0.0),
                min_start_size=0.65, max_start_size=1.05,
                render_mode=hpar.RENDER_BILLBOARD, material_name=GLOW,
                size_over_life=float_curve((0.0, 0.8), (1.0, 1.15)),
                color_over_lifetime=color_curve(
                    (0.00, rgba(WHITE_HOT, 0.0)),
                    (0.30, rgba(YELLOW, 0.38)),
                    (1.00, rgba(AMBER, 0.0)))),

        # 3. Heat glow -- a large faint halo.
        looping("Heat Glow", 2.0, 1.8, 2.0, 0.20,
                min_lifetime=1.3,
                min_velocity=(0.0, 0.25, 0.0), max_velocity=(0.0, 0.40, 0.0),
                min_start_size=1.8, max_start_size=2.5,
                render_mode=hpar.RENDER_BILLBOARD, material_name=GLOW,
                size_over_life=float_curve((0.0, 0.8), (1.0, 1.1)),
                color_over_lifetime=color_curve(
                    (0.00, rgba(AMBER, 0.0)),
                    (0.35, rgba(AMBER, 0.13)),
                    (1.00, rgba(ORANGE, 0.0)))),

        # 4. Smoke plume -- one stream, not puffs: about a dozen long, very faint wisps overlap at any
        #    height. They all start alike (narrow velocity and lifetime spread keep the stream
        #    together) and they start slightly against the wind, which is an acceleration: the stream stands
        #    upright for the first few metres and drifts away higher up. The stretched wisps lean with it.
        looping("Smoke Plume", 8.0, 12.0, 12.0, 0.10,
                min_lifetime=10.5,
                min_velocity=(-0.20, 1.10, -0.07), max_velocity=(-0.14, 1.28, -0.01),
                min_start_size=0.34, max_start_size=0.56,
                gravity=(0.100, 0.0, 0.028), noise_amplitude=0.11, noise_frequency=0.40,
                sprite_sheet_columns=4, sprite_sheet_rows=1, sprite_animation=hpar.SPRITE_RANDOM_STATIC,
                render_mode=hpar.RENDER_STRETCHED, length_scale=3.0, material_name=SMOKE_STREAM,
                size_over_life=float_curve((0.0, 0.8), (0.3, 1.7), (1.0, 4.2)),
                color_over_lifetime=color_curve(
                    (0.00, rgba(SMOKE_LIT, 0.0)),
                    (0.07, rgba(SMOKE_LIT, 0.0)),
                    (0.18, rgba(SMOKE_LIT, 0.13)),
                    (0.35, rgba(SMOKE_GREY, 0.15)),
                    (0.70, rgba(SMOKE_GREY, 0.12)),
                    (1.00, rgba(SMOKE_GREY, 0.0)))),

        # 5. Embers -- sparks thrown up in spread speeds, pulsing as they drift.
        looping("Embers", 11.0, 4.0, 4.0, 0.35,
                min_lifetime=1.2,
                min_velocity=(-0.20, 0.45, -0.20), max_velocity=(0.20, 1.60, 0.20),
                min_start_size=0.028, max_start_size=0.062,
                gravity=(0.0, 0.22, 0.0), drag=0.40, noise_amplitude=0.70, noise_frequency=1.6,
                render_mode=hpar.RENDER_BILLBOARD, material_name=GLOW,
                size_over_life=float_curve((0.0, 1.0), (1.0, 0.5)),
                color_over_lifetime=color_curve(
                    (0.00, rgba(EMBER_HOT, 0.0)),
                    (0.05, rgba(EMBER_HOT, 1.0)),
                    (0.18, rgba(EMBER_HOT, 0.55)),
                    (0.30, rgba(YELLOW, 1.0)),
                    (0.45, rgba(EMBER, 0.50)),
                    (0.58, rgba(EMBER, 0.95)),
                    (0.72, rgba(EMBER, 0.40)),
                    (0.85, rgba(ORANGE, 0.75)),
                    (1.00, rgba(ORANGE, 0.0)))),
    ])


def build_body():
    """The flipbook cards. They are 2.4 m tall and centred on the emitter, so the world model places this
    system 1.15 m above the ground, apart from the rest (an emitter has no offset of its own)."""
    return ParticleSystem(emitters=[
        # Flame body -- the simulated fire. The tiny rise only tells the stretched quad which way is up.
        looping("Flame Body", 1.1, 2.7, 2.7, 0.04,
                min_lifetime=2.6,
                min_velocity=(-0.001, 0.02, -0.001), max_velocity=(0.001, 0.03, 0.001),
                gravity=(0.0, 0.0, 0.0),
                min_start_size=1.15, max_start_size=1.25,
                sprite_sheet_columns=8, sprite_sheet_rows=8, sprite_animation=hpar.SPRITE_ANIMATE_OVER_LIFE,
                render_mode=hpar.RENDER_STRETCHED, length_scale=2.0, material_name=CAMPFIRE,
                size_over_life=float_curve((0.0, 1.0), (1.0, 1.0)),
                color_over_lifetime=color_curve(
                    (0.00, (1.0, 1.0, 1.0, 0.0)),
                    (0.18, (1.0, 1.0, 1.0, 0.95)),
                    (0.80, (1.0, 1.0, 1.0, 0.95)),
                    (1.00, (1.0, 1.0, 1.0, 0.0)))),
    ])


def main():
    directory = sys.argv[1] if len(sys.argv) > 1 else os.path.join("data", "client", "Particles")
    for name, system in (("Campfire.hpar", build()), ("Campfire_Body.hpar", build_body())):
        out = os.path.join(directory, name)
        hpar.save(system, out)
        print("wrote", out)


if __name__ == "__main__":
    main()
