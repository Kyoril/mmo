# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Fire school mage effects. Run from the repo root::

    py -3.14 tools/particle_gen/recipes/mage_fire.py

Writes eight systems into ``data/client/Particles/Mage/``.

Art direction: real fire with a will of its own. Everything is built from the blocks in ``fx_common``:

* **Flames** are drawn tongues with a tip that lick, turn and are eaten away from their thin parts. Many small ones
  that overlap make a body of fire, a few large ones look like cut-outs.
* **Embers** are thrown, bend in the air and fall. Each draws a short streak.
* **Threads** of fire wind around a projectile and a gathered spell, as the other schools' threads do.
* **Smoke** comes last, dark and thin, and only where something exploded.

Fire has one colour curve, ``FIRE_RAMP``: nearly white-yellow at birth, orange in its body, deep red when it dies.
Particles that emit light need no pale colours for their hot parts: where flames overlap they add up.

==========================  ============  ==========  =======================================
File                        Attach        Lifetime    Notes
==========================  ============  ==========  =======================================
FireballImpact.hpar         spine_03      one-shot    origin = target torso
FireBlastImpact.hpar        target feet   one-shot    eruption column through the target
FireBlastHand.hpar          hand_r        one-shot    cast flare
FireBarrageImpact.hpar      spine_03      one-shot    nine of them within 1.5 s
FireHandChannel.hpar        hand_r        looping     torn down at cast end
FireballTrail.hpar          projectile    looping     node flies at 24 u/s
FireBarrageTrail.hpar       projectile    looping     3 at once, 25 u/s
FireballBurn.hpar           target feet   looping     DoT aura idle
==========================  ============  ==========  =======================================

The hand turns with the cast animation, so what should rise there is simulated in the world and lifted by
``gravity``. A projectile's node looks along its path, so (0, 0, -1) is backwards.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import mage_common as mc
from mage_common import (
    FIRE_LIGHT_BODY, FIRE_LIGHT_EDGE, FIRE_LIGHT_HOT, ParticleSystem, color_curve, float_curve, hpar, rgba, write)

FLAT = (0.0, 0.0, 0.0)
BALL = dict(shape=hpar.SHAPE_SPHERE)
# Smoke takes the light of the scene, so this is the colour of soot by day.
SOOT = (0.20, 0.17, 0.16)


def fire_ramp(alpha, fade_in=0.10):
    return color_curve(
        (0.0, rgba(FIRE_LIGHT_HOT, 0.0)), (fade_in, rgba(FIRE_LIGHT_HOT, alpha)),
        (0.32, rgba(FIRE_LIGHT_BODY, alpha)), (0.68, rgba(FIRE_LIGHT_EDGE, alpha * 0.75)),
        (1.0, rgba(FIRE_LIGHT_EDGE, 0.0)))


def burst_flames(name, size, count, speed, lifetime, alpha=0.9, radius=0.15, lift=1.0, delay=0.0, **overrides):
    """Tongues thrown outwards, tip first, that slow down and lift."""
    params = dict(simulation_space=hpar.SIM_WORLD, shape_extents=(radius, 0.0, 0.0), min_start_speed=speed * 0.25,
                  max_start_speed=speed, drag=4.5, gravity=(0.0, 2.5 * lift, 0.0), noise_amplitude=3.0,
                  render_mode=hpar.RENDER_STRETCHED, length_scale=1.5,
                  size_over_life=float_curve((0.0, 0.35), (0.3, 1.0), (1.0, 1.35)))
    params.update(overrides)
    return fx.once(fx.flames(name, size, 1.0, fire_ramp(alpha), lifetime, **params), count, delay=delay)


# --- One-shots -------------------------------------------------------------------------------

def fireball_impact():
    """At the target's torso, ~1.6 s: a hard flash, a ball of tongues that tears itself apart and lifts, embers that
    fly far and fall, late threads of smoke."""
    return ParticleSystem(emitters=[
        fx.once(fx.smoke("Fireball Smoke", 1.5, 1.0, SOOT, 0.34, lifetime=1.6, simulation_space=hpar.SIM_WORLD,
                         shape_extents=(0.35, 0.0, 0.0), min_start_speed=0.4, max_start_speed=1.6, drag=1.6,
                         gravity=(0.0, 1.1, 0.0), **BALL), 10, delay=0.12, spread=0.12),
        fx.flash("Fireball Light", 4.4, FIRE_LIGHT_BODY, 1.0, 0.42),
        fx.front("Fireball Front", 0.6, 3.2, FIRE_LIGHT_BODY, 0.3, 0.28),
        burst_flames("Fireball Flames", 0.85, 40, 7.0, 0.55),
        burst_flames("Fireball Licks", 0.42, 52, 10.5, 0.45, alpha=1.0),
        burst_flames("Fireball Rising Flames", 0.6, 22, 2.4, 0.75, alpha=0.7, radius=0.35, lift=2.6, delay=0.06),
        fx.flash("Fireball Flash", 1.3, FIRE_LIGHT_HOT, 1.0, 0.13, material=fx.SPARK),
        fx.once(fx.embers("Fireball Embers", 0.05, FIRE_LIGHT_HOT, 1.0, lifetime=1.05, speed=11.0, trail=0.10,
                          end_colour=FIRE_LIGHT_BODY, min_velocity=(-0.5, 0.5, -0.5),
                          max_velocity=(0.5, 4.5, 0.5)), 54),
        fx.once(fx.sparks("Fireball Glimmer", 0.03, FIRE_LIGHT_HOT, 1.0, lifetime=1.5, radius=0.0, height=0.0,
                          simulation_space=hpar.SIM_WORLD, shape_extents=(0.4, 0.0, 0.0), min_start_speed=0.5,
                          max_start_speed=3.5, drag=2.2, gravity=(0.0, 0.7, 0.0), noise_amplitude=3.0, **BALL), 36),
    ])


def fire_barrage_impact():
    """At the target's torso, ~0.6 s: a small, sharp burst. Nine of them land within 1.5 s and have to stay nine."""
    return ParticleSystem(emitters=[
        fx.flash("Barrage Light", 2.0, FIRE_LIGHT_BODY, 0.8, 0.2),
        burst_flames("Barrage Flames", 0.45, 16, 5.5, 0.34),
        burst_flames("Barrage Licks", 0.24, 18, 8.5, 0.28, alpha=1.0),
        fx.flash("Barrage Flash", 0.7, FIRE_LIGHT_HOT, 1.0, 0.09, material=fx.SPARK),
        fx.once(fx.embers("Barrage Embers", 0.032, FIRE_LIGHT_HOT, 1.0, lifetime=0.55, speed=9.0, trail=0.08,
                          end_colour=FIRE_LIGHT_BODY, min_velocity=(-0.4, 0.0, -0.4),
                          max_velocity=(0.4, 3.0, 0.4)), 18),
    ])


def fire_blast_impact():
    """Under the target's feet, ~1.6 s: the ground tears open in a front of fire, a column of tongues shoots about
    three units up through the body and twists, embers are flung high and rain down, smoke follows."""
    return ParticleSystem(emitters=[
        fx.once(fx.smoke("Blast Smoke", 1.6, 1.0, SOOT, 0.34, lifetime=1.7, simulation_space=hpar.SIM_WORLD,
                         shape_extents=(0.35, 1.6, 0.3), min_velocity=(-0.3, 0.8, -0.3),
                         max_velocity=(0.3, 2.4, 0.3), shape=hpar.SHAPE_CYLINDER, drag=0.8), 12, delay=0.18,
                spread=0.2),
        fx.ground_front("Blast Front", 0.8, 6.0, FIRE_LIGHT_BODY, 0.9, 0.5),
        fx.flash("Blast Light", 5.2, FIRE_LIGHT_BODY, 1.0, 0.45, lift=1.0),
        fx.once(fx.flames("Blast Column", 0.8, 1.0, fire_ramp(0.9), 0.52, simulation_space=hpar.SIM_WORLD,
                          shape=hpar.SHAPE_CYLINDER, shape_extents=(0.28, 0.2, 0.25), min_velocity=(-0.4, 4.0, -0.4),
                          max_velocity=(0.4, 11.0, 0.4), drag=2.6, render_mode=hpar.RENDER_STRETCHED,
                          length_scale=1.8, noise_amplitude=3.0), 52, spread=0.16),
        fx.once(fx.flames("Blast Licks", 0.38, 1.0, fire_ramp(1.0), 0.46, simulation_space=hpar.SIM_WORLD,
                          shape=hpar.SHAPE_CYLINDER, shape_extents=(0.55, 0.2, 0.3), min_velocity=(-0.8, 3.0, -0.8),
                          max_velocity=(0.8, 9.0, 0.8), drag=2.4, render_mode=hpar.RENDER_STRETCHED,
                          length_scale=1.8, noise_amplitude=4.0), 56, spread=0.2),
        # Flames that run out over the ground.
        burst_flames("Blast Ground Flames", 0.42, 34, 8.0, 0.5, radius=0.3, lift=1.6, shape=hpar.SHAPE_CYLINDER,
                     shape_extents=(0.3, 0.1, 0.2), length_scale=1.2),
        fx.once(fx.threads("Blast Threads", 0.06, 1.0, FIRE_LIGHT_HOT, 1.0, lifetime=0.85, radius=0.6, height=0.4,
                           orbital_speed=9.0, trail=0.32, end_colour=FIRE_LIGHT_BODY, min_velocity=(0.0, 2.2, 0.0),
                           max_velocity=(0.0, 5.5, 0.0), drag=1.2), 12, spread=0.2),
        fx.once(fx.embers("Blast Embers", 0.05, FIRE_LIGHT_HOT, 1.0, lifetime=1.25, speed=4.5, trail=0.11,
                          end_colour=FIRE_LIGHT_BODY, shape=hpar.SHAPE_CYLINDER, shape_extents=(0.35, 0.6, 0.3),
                          min_velocity=(-1.0, 3.0, -1.0), max_velocity=(1.0, 11.0, 1.0), gravity=(0.0, -9.0, 0.0),
                          drag=0.8), 58, spread=0.1),
        fx.once(fx.sparks("Blast Glimmer", 0.03, FIRE_LIGHT_HOT, 1.0, lifetime=1.5, radius=0.6, height=2.2,
                          simulation_space=hpar.SIM_WORLD, min_velocity=(-0.4, 0.4, -0.4),
                          max_velocity=(0.4, 1.8, 0.4), noise_amplitude=3.0), 40, delay=0.1, spread=0.2),
        fx.flash("Blast Flash", 1.7, FIRE_LIGHT_HOT, 1.0, 0.15, lift=0.7, material=fx.SPARK),
    ])


def fire_blast_hand():
    """On ``hand_r`` when Fire Blast or a Fire Barrage comet is let go, ~0.4 s: a snap of small tongues and a few
    embers that are flicked up."""
    return ParticleSystem(emitters=[
        fx.flash("Hand Light", 1.3, FIRE_LIGHT_BODY, 0.8, 0.2),
        burst_flames("Hand Flames", 0.30, 12, 3.2, 0.3, radius=0.05, lift=2.0),
        burst_flames("Hand Licks", 0.16, 12, 5.0, 0.26, alpha=1.0, radius=0.05),
        fx.flash("Hand Flash", 0.42, FIRE_LIGHT_HOT, 1.0, 0.09, material=fx.SPARK),
        fx.once(fx.embers("Hand Embers", 0.022, FIRE_LIGHT_HOT, 1.0, lifetime=0.55, speed=4.5, trail=0.09,
                          end_colour=FIRE_LIGHT_BODY, gravity=(0.0, -2.0, 0.0)), 18),
    ])


# --- Loops -----------------------------------------------------------------------------------

def fire_hand_channel():
    """On ``hand_r`` during the 2 s cast of Fireball and the 1.5 s channel of Fire Barrage: small tongues lick
    upwards around a hot point, threads of fire wrap it, embers rise. Steady state ~70."""
    return mc.warm(ParticleSystem(emitters=[
        fx.halo("Channel Light", 1.05, 8.0, FIRE_LIGHT_BODY, 0.55, lifetime=0.5),
        fx.flames("Channel Flames", 0.36, 34.0, fire_ramp(0.8), 0.45, simulation_space=hpar.SIM_WORLD,
                  shape_extents=(0.07, 0.0, 0.0), gravity=(0.0, 4.5, 0.0), drag=1.5),
        fx.flames("Channel Licks", 0.18, 30.0, fire_ramp(1.0), 0.38, simulation_space=hpar.SIM_WORLD,
                  shape_extents=(0.12, 0.0, 0.0), gravity=(0.0, 6.0, 0.0), drag=1.5, noise_amplitude=3.0),
        fx.core("Channel Core", 0.16, 14.0, FIRE_LIGHT_HOT, 0.7, lifetime=0.25),
        fx.threads("Channel Threads", 0.022, 8.0, FIRE_LIGHT_HOT, 1.0, lifetime=0.7, radius=0.0, height=0.0,
                   orbital_speed=8.5, orbit_axis=hpar.ORBIT_PER_PARTICLE, trail=0.24, end_colour=FIRE_LIGHT_BODY, shape_extents=(0.24, 0.0, 0.0),
                   min_velocity=FLAT, max_velocity=FLAT, **BALL),
        fx.threads("Channel Counter Threads", 0.016, 9.0, FIRE_LIGHT_HOT, 0.9, lifetime=0.6, radius=0.0, height=0.0,
                   orbital_speed=-10.0, orbit_axis=hpar.ORBIT_PER_PARTICLE, trail=0.2, end_colour=FIRE_LIGHT_BODY,
                   shape_extents=(0.28, 0.0, 0.0), min_velocity=FLAT, max_velocity=FLAT, **BALL),
        fx.embers("Channel Embers", 0.02, FIRE_LIGHT_HOT, 1.0, rate=16.0, lifetime=0.9, speed=0.9, trail=0.12,
                  end_colour=FIRE_LIGHT_BODY, gravity=(0.0, 1.8, 0.0), noise_amplitude=5.0),
    ]), 0.6)


def fireball_trail():
    """On the Fireball projectile (24 u/s): a burning core whose tongues are blown backwards, threads of fire spiral
    around its path, embers fall out of it, a thin line of smoke stays. Steady state ~170."""
    return ParticleSystem(emitters=[
        fx.smoke("Ball Smoke", 0.9, 34.0, SOOT, 0.16, lifetime=0.9, simulation_space=hpar.SIM_WORLD,
                 shape_extents=(0.1, 0.0, 0.0), min_velocity=(-0.2, 0.0, -0.2), max_velocity=(0.2, 0.6, 0.2), **BALL),
        fx.flight("Ball Veil", 0.7, 14.0, FIRE_LIGHT_EDGE, 0.5, radius=0.08, orbital_speed=12.0, trail=0.17,
                  trail_segments=32, material_name=fx.VEIL),
        fx.halo("Ball Light", 2.4, 16.0, FIRE_LIGHT_BODY, 0.4, lifetime=0.25),
        # Left behind in the air, so they form the tail.
        fx.flames("Ball Tail", 0.6, 84.0, fire_ramp(0.75), 0.27, simulation_space=hpar.SIM_WORLD,
                  shape_extents=(0.12, 0.0, 0.0), min_velocity=(-0.5, -0.4, -4.0), max_velocity=(0.5, 0.7, -1.0),
                  render_mode=hpar.RENDER_STRETCHED, length_scale=1.7, noise_amplitude=2.5),
        # Ride along and lick over the core.
        fx.flames("Ball Flames", 0.66, 64.0, fire_ramp(0.95), 0.24, shape_extents=(0.14, 0.0, 0.0),
                  min_velocity=(-0.6, -0.6, -5.5), max_velocity=(0.6, 0.6, -2.0),
                  render_mode=hpar.RENDER_STRETCHED, length_scale=1.5, noise_amplitude=3.0),
        fx.core("Ball Core", 0.5, 22.0, FIRE_LIGHT_HOT, 0.9, lifetime=0.15),
        fx.flight("Ball Threads", 0.05, 17.0, FIRE_LIGHT_HOT, 0.95, radius=0.3, orbital_speed=26.0, trail=0.26,
                  end_colour=FIRE_LIGHT_BODY, trail_segments=40),
        fx.embers("Ball Embers", 0.035, FIRE_LIGHT_HOT, 1.0, rate=46.0, lifetime=0.8, speed=2.4, trail=0.09,
                  end_colour=FIRE_LIGHT_BODY, inherit_velocity=0.10, gravity=(0.0, -2.5, 0.0), noise_amplitude=5.0),
    ])


def fire_barrage_trail():
    """On each of the three comets of a Fire Barrage volley (25 u/s): a small Fireball without smoke. Steady state
    ~70, and up to nine of them fly at once."""
    return ParticleSystem(emitters=[
        fx.flight("Comet Veil", 0.36, 8.0, FIRE_LIGHT_EDGE, 0.5, radius=0.04, orbital_speed=14.0, trail=0.15,
                  trail_segments=24, material_name=fx.VEIL),
        fx.halo("Comet Light", 1.3, 14.0, FIRE_LIGHT_BODY, 0.45, lifetime=0.25),
        fx.flames("Comet Tail", 0.30, 40.0, fire_ramp(0.8), 0.24, simulation_space=hpar.SIM_WORLD,
                  shape_extents=(0.06, 0.0, 0.0), min_velocity=(-0.4, -0.3, -4.0), max_velocity=(0.4, 0.5, -1.0),
                  render_mode=hpar.RENDER_STRETCHED, length_scale=1.8),
        fx.flames("Comet Flames", 0.30, 44.0, fire_ramp(1.0), 0.18, shape_extents=(0.06, 0.0, 0.0),
                  min_velocity=(-0.4, -0.4, -4.5), max_velocity=(0.4, 0.4, -1.5),
                  render_mode=hpar.RENDER_STRETCHED, length_scale=1.5),
        fx.core("Comet Core", 0.24, 20.0, FIRE_LIGHT_HOT, 0.9, lifetime=0.15),
        fx.flight("Comet Threads", 0.032, 8.0, FIRE_LIGHT_HOT, 0.9, radius=0.15, orbital_speed=34.0, trail=0.2,
                  end_colour=FIRE_LIGHT_BODY, trail_segments=32),
        fx.embers("Comet Embers", 0.026, FIRE_LIGHT_HOT, 1.0, rate=24.0, lifetime=0.55, speed=2.0, trail=0.08,
                  end_colour=FIRE_LIGHT_BODY, inherit_velocity=0.10, gravity=(0.0, -2.0, 0.0)),
    ])


def fireball_burn():
    """Aura idle on a target that burns after a Fireball (4 s); origin at its feet: small flames climb the body here
    and there and go out, embers rise, a trace of smoke. Steady state ~45."""
    return mc.warm(ParticleSystem(emitters=[
        fx.smoke("Burn Smoke", 0.9, 3.0, SOOT, 0.16, lifetime=1.6, shape=hpar.SHAPE_CYLINDER,
                 shape_extents=(0.25, 1.4, 0.2), min_velocity=(-0.05, 0.4, -0.05), max_velocity=(0.05, 0.9, 0.05)),
        fx.flames("Burn Flames", 0.36, 26.0, fire_ramp(0.75), 0.6, shape=hpar.SHAPE_CYLINDER,
                  shape_extents=(0.26, 1.1, 0.1), min_velocity=(-0.05, 0.8, -0.05), max_velocity=(0.05, 1.8, 0.05)),
        fx.flames("Burn Licks", 0.18, 26.0, fire_ramp(0.9), 0.45, shape=hpar.SHAPE_CYLINDER,
                  shape_extents=(0.29, 1.3, 0.1), min_velocity=(-0.05, 0.9, -0.05), max_velocity=(0.05, 2.0, 0.05)),
        fx.embers("Burn Embers", 0.022, FIRE_LIGHT_HOT, 1.0, rate=11.0, lifetime=1.1, speed=0.5, trail=0.14,
                  end_colour=FIRE_LIGHT_BODY, shape=hpar.SHAPE_CYLINDER, shape_extents=(0.36, 1.5, 0.2),
                  gravity=(0.0, 2.2, 0.0), noise_amplitude=4.0),
    ]), 1.6)


EFFECTS = [
    (fireball_impact, "FireballImpact.hpar"),
    (fire_barrage_impact, "FireBarrageImpact.hpar"),
    (fire_blast_impact, "FireBlastImpact.hpar"),
    (fire_blast_hand, "FireBlastHand.hpar"),
    (fire_hand_channel, "FireHandChannel.hpar"),
    (fireball_trail, "FireballTrail.hpar"),
    (fire_barrage_trail, "FireBarrageTrail.hpar"),
    (fireball_burn, "FireballBurn.hpar"),
]


def main():
    for build, filename in EFFECTS:
        write(build(), filename)


if __name__ == "__main__":
    main()
