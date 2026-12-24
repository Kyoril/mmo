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
2.7 s sequence, so the loop does not show. Drawn licks only fill the gaps around it. The brazier in Haven
(``haven_plaza_brazier.py``) burns with the same cards.

Layers (all looping, ``SIM_WORLD``): smoke plume, heat glow, flame body, flame licks, hot bed, embers. The colours of
the licks look pale on paper: overlapping cards push them towards red.
The plume climbs about 14 m and drifts with a light wind, so a camp gives itself away from afar.
Draw order follows emitter depth, not this list. Roughly 180 live particles in total.
"""

import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))

import hpar  # noqa: E402
from hpar import Emitter, ParticleSystem, color_curve, float_curve  # noqa: E402
import fx_common as fx  # noqa: E402

FIRE_LICK = "Particles/Particle_FireLick.hmi"       # 4x1 sheet of soft ragged flame licks (1:2 frames)
SMOKE_STREAM = "Particles/Particle_SmokeStream.hmi" # 4x1 sheet of fibrous 1:3 wisps
CAMPFIRE = "Particles/Particle_Campfire.hmi"        # 8x8 flipbook of 1:2 frames, colour baked in

WHITE_HOT = (1.00, 0.98, 0.90)
YELLOW = (1.00, 0.92, 0.58)
ORANGE = (1.00, 0.78, 0.36)
SMOKE_LIT = (0.96, 0.84, 0.72)     # just above the flames, warmed by them
SMOKE_GREY = (0.86, 0.86, 0.87)
AMBER = (1.00, 0.86, 0.46)    # the tips: few licks overlap up there, so a darker orange would turn red
# Light, as seen on screen
EMBER_HOT = (1.00, 0.62, 0.24)
EMBER = (1.00, 0.34, 0.08)
HEAT = (1.00, 0.44, 0.14)


def rgba(rgb, a):
    return (rgb[0], rgb[1], rgb[2], a)


def budget(rate, max_lifetime, margin=1.3):
    """max_particles that can never truncate a continuous emitter."""
    return int(rate * max_lifetime * margin) + 4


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


def embers(name, width, rate, lifetime, radius, rise):
    """Embers that ride the hot air: they leave the coals at very different speeds, sway, flicker and go out."""
    return fx.embers(name, width, EMBER_HOT, 1.0, lifetime, 0.2, rate, trail=0.10, warmup_time=lifetime,
                     shape=hpar.SHAPE_CYLINDER, shape_extents=(radius, 0.1, radius), offset=(0.0, 0.3, 0.0),
                     min_lifetime=lifetime * 0.35, min_velocity=(-0.2, rise * 0.35, -0.2), max_velocity=(0.2, rise, 0.2),
                     gravity=(0.06, 0.30, 0.02), drag=0.35, noise_amplitude=1.5, noise_frequency=1.3,
                     color_over_lifetime=color_curve(
                         (0.00, rgba(EMBER_HOT, 0.0)), (0.06, rgba(EMBER_HOT, 1.0)), (0.20, rgba(EMBER_HOT, 0.45)),
                         (0.32, rgba(EMBER_HOT, 1.0)), (0.48, rgba(EMBER, 0.45)), (0.60, rgba(EMBER, 0.95)),
                         (0.74, rgba(EMBER, 0.30)), (0.86, rgba(EMBER, 0.60)), (1.00, rgba(EMBER, 0.0))))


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

        # 2. Hot bed -- light that flickers over the coals.
        fx.halo("Hot Bed", 1.1, 5.0, HEAT, 0.30, 0.9, shape=hpar.SHAPE_CYLINDER, shape_extents=(0.3, 0.1, 0.3),
                offset=(0.0, 0.25, 0.0), warmup_time=1.0),

        # 3. Heat glow -- a large faint halo.
        fx.halo("Heat Glow", 3.4, 1.6, HEAT, 0.10, 1.9, offset=(0.0, 0.7, 0.0), warmup_time=2.0),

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

        # 5. Embers -- sparks thrown up by the fire. They wind upwards on the hot air, each with a short bent tail.
        embers("Embers", 0.030, 9.0, 3.6, 0.32, 1.5),
        embers("Fine Embers", 0.016, 14.0, 2.4, 0.38, 1.9),
    ])


def flame_cards(name, height, rate, radius=0.04, **fields):
    """The simulated fire: upright cards, ``height`` units tall and centred on the emitter. The tiny rise only tells
    the stretched quad which way is up."""
    return looping(name, rate, 2.7, 2.7, radius,
                   min_lifetime=2.6,
                   min_velocity=(-0.001, 0.02, -0.001), max_velocity=(0.001, 0.03, 0.001),
                   gravity=(0.0, 0.0, 0.0),
                   min_start_size=height * 0.48, max_start_size=height * 0.52,
                   sprite_sheet_columns=8, sprite_sheet_rows=8, sprite_animation=hpar.SPRITE_ANIMATE_OVER_LIFE,
                   render_mode=hpar.RENDER_STRETCHED, length_scale=2.0, material_name=CAMPFIRE,
                   size_over_life=float_curve((0.0, 1.0), (1.0, 1.0)),
                   color_over_lifetime=color_curve(
                       (0.00, (1.0, 1.0, 1.0, 0.0)),
                       (0.18, (1.0, 1.0, 1.0, 0.95)),
                       (0.80, (1.0, 1.0, 1.0, 0.95)),
                       (1.00, (1.0, 1.0, 1.0, 0.0))), **fields)


def build_body():
    """The flame cards on their own: the world model places this system 1.15 m above the ground, apart from the rest."""
    return ParticleSystem(emitters=[flame_cards("Flame Body", 2.4, 1.1)])


def main():
    fx.write(build(), "", "Campfire.hpar")
    fx.write(build_body(), "", "Campfire_Body.hpar")


if __name__ == "__main__":
    main()
