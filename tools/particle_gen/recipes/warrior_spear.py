# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
The Spear path's effects (``data/client/Particles/Warrior/``): Spear Whirl, Impale, Spear
Storm and Momentum.

    python tools/particle_gen/recipes/warrior_spear.py
    python tools/particle_gen/preview.py data/client/Particles/Warrior/SpearWhirl.hpar --figure --camera top --view-height 16

Read ``warrior_common``'s docstring first: no additive blending, no bloom, so everything is
density at low alpha, saturated hue and motion. The Spear path's identity is **momentum**:
sweeping, fast, wind-driven. Its icons are the green nature set, so the colour language is
green-white wind over pale steel, never the warrior's red rage or gold rally.

The signature element is ``SWEEP`` (``make_sprites.sweep``): a comet arc on a circle centred
on the quad. A ``RENDER_HORIZONTAL`` particle carrying it, spun by ``angular_velocity``, sends
the arc travelling *around* the caster at a fixed radius -- the quad size sets the reach
(world radius = 0.4 * size, so Spear Whirl's 6.5 yards is a size 16 quad). The head leads
when the spin is counter-clockwise seen from above, i.e. negative angular velocity, and every
orbiting emitter here spins the same way (negative ``orbital_speed``) so the gusts follow the
blade.

There is no per-emitter offset in the engine, so anything that has to hang at waist height
or at the far end of Impale's line is thrown there and parked by drag (``park``), invisible
during the flight. Local +X is the unit's forward (``GameUnitC::GetForwardVector``); local
space is rotated by the owner's yaw, which is what points Impale's line where the caster
faces. Horizontal quads keep world axes, which does not matter for the round sweeps.

Effect lifetimes follow the mage rules: one-shots have every emitter ``loop=False``; the
Momentum aura idle loops at a low live count and is torn down by aura removal.
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import warrior_common as wc
from scout_common import e, looping
from warrior_common import BEAM, GLOW, RING, STAR, Burst, ParticleSystem, color_curve, float_curve, hpar, rgba

SWEEP = "Particles/Particle_Sweep.hmi"
SMOKE = "Particles/Particle_Smoke.hmi"
FEATHER = "Particles/Particle_Feather.hmi"

# --- Palette -------------------------------------------------------------------------------
WIND_HOT = (0.93, 1.00, 0.94)      # the cutting edge, white with a breath of green
WIND = (0.52, 0.96, 0.62)          # saturated pale green: the Spear path's wind
WIND_DEEP = (0.22, 0.78, 0.46)     # deeper jade for the bodies of gusts
STEEL = (0.84, 0.92, 0.97)         # pale steel glints
LEAF = (0.50, 0.80, 0.28)          # torn leaves in the storm
DUST = (0.62, 0.62, 0.50)          # ground dust, nudged toward green-grey

FPS = 60.0
SPIN = -1.0                        # every sweep and orbit turns counter-clockwise from above


def park(distance, drag):
    """Launch speed that comes to rest ``distance`` away under ``drag`` (60 fps Euler)."""
    return distance * drag / (1.0 - drag / FPS)


def fade(colour, alpha, hot=None, peak=0.12, hold=0.45, hidden=0.0):
    """Invisible for the first ``hidden`` of life, in to ``alpha`` (starting from ``hot``) at
    ``peak``, down to 60 % by ``hold``, then out to zero."""
    hot = hot or colour

    def at(t):
        return hidden + t * (1.0 - hidden)

    keys = []
    if hidden > 0.0:
        keys.append((0.0, rgba(hot, 0.0)))
    keys += [(at(0.0), rgba(hot, 0.0)), (at(peak), rgba(hot, alpha)),
             (at(hold), rgba(colour, alpha * 0.6)), (1.0, rgba(colour, 0.0))]
    return color_curve(*keys)


def sweep_arc(name, radius, height, spin_seconds, lifetime, alpha, delay=0.0, count=1,
              rotation=(0.0, 6.28), colour=WIND, hot=WIND_HOT, grow=1.08):
    """One spinning comet arc at ``radius`` and ``height``, a full turn per ``spin_seconds``.
    Parked at its height by a fast drag lift, hidden for the few frames that takes."""
    size = radius / 0.4
    drag = 30.0
    lift = park(height, drag)
    hidden = min(0.35, 0.10 / lifetime)
    speed = SPIN * 2.0 * math.pi / spin_seconds
    return e(name=name, start_delay=delay, bursts=[Burst(0.0, count)],
             min_lifetime=lifetime * 0.92, max_lifetime=lifetime,
             min_start_size=size * 0.97, max_start_size=size,
             min_start_rotation=rotation[0], max_start_rotation=rotation[1],
             min_angular_velocity=speed * 1.04, max_angular_velocity=speed * 0.96,
             min_velocity=(0.0, lift, 0.0), max_velocity=(0.0, lift, 0.0), drag=drag,
             render_mode=hpar.RENDER_HORIZONTAL, material_name=SWEEP,
             size_over_life=float_curve((0.0, 0.86), (0.5, 1.0), (1.0, grow)),
             color_over_lifetime=fade(colour, alpha, hot, peak=0.10, hold=0.5, hidden=hidden))


def ring_out(name, start, end, colour, alpha, lifetime, delay=0.0, height=0.05):
    """A flat ring that holds its alpha while it grows (ground_ring fades first above ~4x)."""
    return e(name=name, start_delay=delay, bursts=[Burst(0.0, 1)],
             min_lifetime=lifetime, max_lifetime=lifetime,
             min_start_size=start, max_start_size=start,
             min_velocity=(0.0, height, 0.0), max_velocity=(0.0, height, 0.0),
             render_mode=hpar.RENDER_HORIZONTAL, material_name=RING,
             size_over_life=float_curve((0.0, 1.0), (0.3, 0.72 * end / start), (1.0, end / start)),
             color_over_lifetime=color_curve(
                 (0.00, rgba(WIND_HOT, 0.0)), (0.08, rgba(WIND_HOT, alpha)),
                 (0.60, rgba(colour, alpha * 0.7)), (1.00, rgba(colour, 0.0))))


def gust_ring(name, count, radius, lifetime, alpha, size, delay=0.0, rise=(0.2, 1.4),
              orbit=3.0, material=GLOW, colour=WIND, hot=WIND_HOT, drag=3.0, spread=0.25,
              grow=1.3, gravity=0.0):
    """Motes thrown flat and outward from the feet, parked by drag around ``radius`` while
    the orbit swirls them along the sweep: the gusts the blade leaves behind. A height-0 cone
    spawns with a horizontal outward direction."""
    v = park(radius, drag)
    return e(name=name, simulation_space=hpar.SIM_LOCAL, start_delay=delay,
             bursts=[Burst(0.0, count)],
             shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.0, 0.6),
             min_start_speed=v * (1.0 - spread), max_start_speed=v,
             min_velocity=(0.0, rise[0], 0.0), max_velocity=(0.0, rise[1], 0.0),
             min_lifetime=lifetime * 0.7, max_lifetime=lifetime,
             min_start_size=size * 0.6, max_start_size=size,
             min_angular_velocity=-1.0, max_angular_velocity=1.0,
             drag=drag, orbital_speed=SPIN * orbit, gravity=(0.0, gravity, 0.0),
             material_name=material,
             size_over_life=float_curve((0.0, 0.6), (0.3, 1.0), (1.0, grow)),
             color_over_lifetime=fade(colour, alpha, hot, peak=0.15, hold=0.5))


def parked_flash(name, forward, height, size, colour, alpha, lifetime, delay=0.0,
                 material=GLOW, grow=1.4, spin=0.0):
    """A single sprite thrown to (``forward``, ``height``) and revealed on arrival."""
    drag = 16.0
    arrive = math.log(25.0) / drag
    hidden = min(0.6, arrive / lifetime)
    return e(name=name, start_delay=delay, bursts=[Burst(0.0, 1)],
             min_lifetime=lifetime, max_lifetime=lifetime,
             min_start_size=size, max_start_size=size,
             min_velocity=(park(forward, drag), park(height, drag), 0.0),
             max_velocity=(park(forward, drag), park(height, drag), 0.0), drag=drag,
             min_angular_velocity=spin, max_angular_velocity=spin,
             material_name=material,
             size_over_life=float_curve((0.0, 0.5), (hidden, 0.5), (hidden + 0.15 * (1.0 - hidden), 1.0), (1.0, grow)),
             color_over_lifetime=fade(colour, alpha, WIND_HOT, peak=0.06, hold=0.4, hidden=hidden))


def sparks(name, count, speed, colour=STEEL, hot=WIND_HOT, size=0.09, lifetime=0.4, delay=0.0,
           height=0.0, gravity=-6.0, drag=2.2, up=1.6):
    """Bright stretched sparks; the one place alpha runs high, nothing accumulates on them."""
    lift = park(height, 12.0) if height else 0.0
    return e(name=name, simulation_space=hpar.SIM_WORLD, start_delay=delay,
             bursts=[Burst(0.0, count)],
             shape=hpar.SHAPE_SPHERE, shape_extents=(0.15, 0.0, 0.0),
             min_velocity=(-1.0, 0.4 + lift * 0.0, -1.0), max_velocity=(1.0, up, 1.0),
             min_start_speed=speed * 0.5, max_start_speed=speed,
             min_lifetime=lifetime * 0.55, max_lifetime=lifetime,
             min_start_size=size * 0.6, max_start_size=size,
             gravity=(0.0, gravity, 0.0), drag=drag,
             render_mode=hpar.RENDER_STRETCHED, length_scale=6.0, material_name=BEAM,
             size_over_life=float_curve((0.0, 1.0), (1.0, 0.3)),
             color_over_lifetime=color_curve(
                 (0.00, rgba(hot, 1.0)), (0.40, rgba(colour, 0.85)), (1.00, rgba(colour, 0.0))))


def leaves(name, count, radius, lifetime, delay=0.0, alpha=0.75, orbit=2.5, size=0.32):
    """Torn leaves riding the gusts: feather sprites tumbling outward and up, then falling."""
    em = gust_ring(name, count, radius, lifetime, alpha, size, delay=delay, rise=(1.8, 4.2),
                   orbit=orbit, material=FEATHER, colour=LEAF, hot=(0.80, 0.95, 0.55),
                   drag=2.2, grow=1.0, gravity=-2.6)
    em.min_angular_velocity, em.max_angular_velocity = -7.0, 7.0
    em.color_over_lifetime = color_curve(
        (0.00, rgba(LEAF, 0.0)), (0.08, rgba(LEAF, alpha)), (0.70, rgba(LEAF, alpha * 0.8)),
        (1.00, rgba(LEAF, 0.0)))
    return em


# ===========================================================================================
# Spear Whirl -- one full sweep of the spear around the caster at 6.5 yards
# ===========================================================================================

def spear_whirl():
    return ParticleSystem(emitters=[
        sweep_arc("Whirl Arc", 6.4, 0.95, spin_seconds=0.48, lifetime=0.62, alpha=0.88),
        sweep_arc("Whirl Arc Inner", 4.9, 0.70, spin_seconds=0.44, lifetime=0.58, alpha=0.55,
                  delay=0.03, colour=WIND_DEEP),
        sweep_arc("Whirl Arc Echo", 5.8, 1.25, spin_seconds=0.52, lifetime=0.70, alpha=0.40,
                  delay=0.08, colour=STEEL, hot=WIND_HOT),
        gust_ring("Whirl Gust Motes", 80, 6.2, 0.95, 0.34, 0.55, orbit=4.0, drag=6.0),
        gust_ring("Whirl Trailing Gusts", 26, 5.6, 1.35, 0.22, 1.7, delay=0.10, orbit=2.2,
                  material=SMOKE, colour=WIND_DEEP, rise=(0.3, 0.9), drag=3.5, grow=1.7),
        gust_ring("Whirl Glints", 7, 6.2, 0.40, 0.95, 0.55, orbit=12.0, material=STAR,
                  colour=STEEL, rise=(0.6, 1.2), drag=8.0, spread=0.05, grow=0.4),
        ring_out("Whirl Ground Ring", 1.5, 13.5, WIND, 0.22, 0.50),
        leaves("Whirl Leaves", 10, 5.0, 1.3, delay=0.05),
    ])


# ===========================================================================================
# Impale -- a forward thrust streak along the 8-yard line, a piercing burst at its end
# ===========================================================================================

THRUST_DRAG = 7.5
THRUST_HEIGHT = 1.15


def thrust_lines():
    vx = park(8.0, THRUST_DRAG)
    vy = park(THRUST_HEIGHT, THRUST_DRAG)
    return e(name="Thrust Lines", bursts=[Burst(0.0, 12), Burst(0.04, 8)], duration=0.06,
             min_velocity=(vx * 0.86, vy * 0.85, -1.4), max_velocity=(vx * 1.06, vy * 1.15, 1.4),
             min_lifetime=0.42, max_lifetime=0.50,
             min_start_size=0.05, max_start_size=0.10, drag=THRUST_DRAG,
             render_mode=hpar.RENDER_STRETCHED, length_scale=26.0, material_name=BEAM,
             size_over_life=float_curve((0.0, 1.0), (1.0, 0.4)),
             color_over_lifetime=color_curve(
                 (0.00, rgba(WIND_HOT, 0.0)), (0.16, rgba(WIND_HOT, 0.0)), (0.24, rgba(WIND_HOT, 0.95)),
                 (0.55, rgba(WIND, 0.65)), (1.00, rgba(WIND, 0.0))))


def thrust_tunnel():
    vx = park(7.5, 6.0)
    vy = park(THRUST_HEIGHT, 6.0)
    return e(name="Thrust Wind", spawn_rate=420.0, duration=0.12, max_particles=240,
             shape=hpar.SHAPE_SPHERE, shape_extents=(0.35, 0.0, 0.0),
             min_velocity=(vx * 0.35, vy * 0.6, -0.9), max_velocity=(vx * 1.0, vy * 1.3, 0.9),
             min_lifetime=0.35, max_lifetime=0.55,
             min_start_size=0.18, max_start_size=0.42, drag=6.0,
             material_name=GLOW,
             size_over_life=float_curve((0.0, 0.6), (0.4, 1.0), (1.0, 1.5)),
             color_over_lifetime=fade(WIND, 0.30, WIND_HOT, peak=0.12, hold=0.5, hidden=0.08))


def impale_shards():
    """Shards that fly on past the end of the line: revealed only beyond ~6 yards."""
    drag = 5.0
    vx = park(11.0, drag)
    vy = park(THRUST_HEIGHT, drag)
    return e(name="Pierce Shards", start_delay=0.02, bursts=[Burst(0.0, 16)],
             min_velocity=(vx * 0.85, vy * 0.6, -3.0), max_velocity=(vx * 1.1, vy * 1.8, 3.0),
             min_lifetime=0.42, max_lifetime=0.52, drag=drag,
             min_start_size=0.06, max_start_size=0.11,
             render_mode=hpar.RENDER_STRETCHED, length_scale=7.0, material_name=BEAM,
             size_over_life=float_curve((0.0, 1.0), (1.0, 0.3)),
             color_over_lifetime=color_curve(
                 (0.00, rgba(STEEL, 0.0)), (0.30, rgba(STEEL, 0.0)), (0.38, rgba(WIND_HOT, 1.0)),
                 (0.65, rgba(STEEL, 0.8)), (1.00, rgba(WIND, 0.0))))


def thrust_lance():
    """A few wide soft streaks under the thin lines: the body of the thrust at range."""
    vx = park(8.0, THRUST_DRAG)
    vy = park(THRUST_HEIGHT, THRUST_DRAG)
    return e(name="Thrust Lance", bursts=[Burst(0.0, 5)],
             min_velocity=(vx * 0.92, vy * 0.95, -0.3), max_velocity=(vx * 1.02, vy * 1.05, 0.3),
             min_lifetime=0.40, max_lifetime=0.46,
             min_start_size=0.32, max_start_size=0.48, drag=THRUST_DRAG,
             render_mode=hpar.RENDER_STRETCHED, length_scale=9.0, material_name=BEAM,
             size_over_life=float_curve((0.0, 1.0), (1.0, 0.6)),
             color_over_lifetime=color_curve(
                 (0.00, rgba(WIND_HOT, 0.0)), (0.16, rgba(WIND_HOT, 0.0)), (0.26, rgba(WIND_HOT, 0.42)),
                 (0.60, rgba(WIND, 0.28)), (1.00, rgba(WIND, 0.0))))


def impale_thrust():
    return ParticleSystem(emitters=[
        thrust_lines(),
        thrust_lance(),
        thrust_tunnel(),
        parked_flash("Pierce Flash", 8.0, THRUST_HEIGHT, 1.9, WIND, 0.62, 0.42, delay=0.02),
        parked_flash("Pierce Ring", 8.0, THRUST_HEIGHT, 2.8, WIND, 0.50, 0.46, delay=0.03,
                     material=RING, grow=1.7),
        parked_flash("Pierce Star", 8.0, THRUST_HEIGHT, 1.3, STEEL, 0.95, 0.36, delay=0.02,
                     material=STAR, grow=0.6, spin=6.0),
        impale_shards(),
    ])


def impale_impact():
    return ParticleSystem(emitters=[
        sparks("Impale Sparks", 16, 6.5, size=0.09, lifetime=0.38),
        e(name="Impale Flash", bursts=[Burst(0.0, 1)], min_lifetime=0.18, max_lifetime=0.18,
          min_start_size=1.2, max_start_size=1.2,
          size_over_life=float_curve((0.0, 0.6), (0.3, 1.0), (1.0, 1.3)),
          color_over_lifetime=color_curve((0.0, rgba(WIND_HOT, 0.7)), (0.4, rgba(WIND, 0.4)),
                                          (1.0, rgba(WIND, 0.0)))),
        e(name="Impale Ring", bursts=[Burst(0.0, 1)], min_lifetime=0.30, max_lifetime=0.30,
          min_start_size=0.4, max_start_size=0.4, material_name=RING,
          size_over_life=float_curve((0.0, 1.0), (0.35, 3.0), (1.0, 4.2)),
          color_over_lifetime=color_curve((0.0, rgba(WIND_HOT, 0.0)), (0.1, rgba(WIND_HOT, 0.6)),
                                          (0.6, rgba(WIND, 0.4)), (1.0, rgba(WIND, 0.0)))),
        e(name="Impale Glint", bursts=[Burst(0.0, 1)], min_lifetime=0.28, max_lifetime=0.28,
          min_start_size=0.9, max_start_size=0.9, material_name=STAR,
          min_angular_velocity=6.0, max_angular_velocity=6.0,
          size_over_life=float_curve((0.0, 0.2), (0.2, 1.0), (1.0, 0.3)),
          color_over_lifetime=color_curve((0.0, rgba(WIND_HOT, 0.0)), (0.12, rgba(WIND_HOT, 0.95)),
                                          (1.0, rgba(STEEL, 0.0)))),
    ])


# ===========================================================================================
# Spear Storm -- the capstone: accelerating revolutions, a wind vortex, a heavy final hit
# ===========================================================================================

FINAL = 0.95    # the final hit, a beat after the third revolution starts


def vortex(name, material, rate, alpha, size, colour, lifetime, grow):
    return e(name=name, spawn_rate=rate, duration=0.95,
             shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.0, 2.6),
             min_velocity=(0.0, 2.4, 0.0), max_velocity=(0.0, 5.2, 0.0),
             min_start_speed=0.3, max_start_speed=1.2,
             min_lifetime=lifetime * 0.7, max_lifetime=lifetime,
             min_start_size=size * 0.6, max_start_size=size,
             min_angular_velocity=-1.5, max_angular_velocity=1.5,
             orbital_speed=SPIN * 4.8, radial_acceleration=1.4, drag=0.4,
             material_name=material,
             size_over_life=float_curve((0.0, 0.5), (0.3, 1.0), (1.0, grow)),
             color_over_lifetime=fade(colour, alpha, WIND_HOT, peak=0.15, hold=0.5))


def wind_columns():
    """Motes parked on the 6-yard ring, then lifted by a reversed gravity while they orbit: a
    ring of rising wind columns at the edge of the storm."""
    em = gust_ring("Storm Wind Columns", 70, 5.4, 1.1, 0.30, 0.45, delay=0.15, rise=(0.0, 0.6),
                   orbit=2.6, drag=3.4, gravity=9.0, colour=WIND, grow=1.6)
    em.min_angular_velocity, em.max_angular_velocity = -1.0, 1.0
    return em


def spear_storm():
    return ParticleSystem(emitters=[
        sweep_arc("Storm Arc 1", 4.4, 0.60, spin_seconds=0.48, lifetime=0.55, alpha=0.48),
        sweep_arc("Storm Arc 2", 5.4, 1.00, spin_seconds=0.40, lifetime=0.55, alpha=0.52,
                  delay=0.24, colour=WIND_DEEP),
        sweep_arc("Storm Arc 3", 6.4, 1.40, spin_seconds=0.33, lifetime=0.55, alpha=0.58,
                  delay=0.46),
        sweep_arc("Storm Arc Echoes", 5.8, 1.0, spin_seconds=0.36, lifetime=0.75, alpha=0.24,
                  delay=0.30, count=3, colour=STEEL),
        sweep_arc("Storm Final Arc", 6.8, 0.90, spin_seconds=0.26, lifetime=0.38, alpha=0.66,
                  delay=FINAL - 0.06, grow=1.15),
        vortex("Storm Vortex Haze", SMOKE, 80.0, 0.22, 1.3, WIND_DEEP, 1.0, 1.8),
        vortex("Storm Vortex Streaks", GLOW, 170.0, 0.48, 0.40, WIND, 0.9, 1.2),
        wind_columns(),
        leaves("Storm Leaves", 22, 5.5, 1.5, delay=0.15, orbit=3.2, alpha=0.6),
        # --- the final hit
        ring_out("Storm Final Ring", 1.0, 15.0, WIND, 0.50, 0.55, delay=FINAL),
        ring_out("Storm Final Ring Inner", 0.6, 8.0, WIND_HOT, 0.40, 0.35, delay=FINAL),
        parked_flash("Storm Final Flash", 0.0, 1.0, 4.2, WIND, 0.55, 0.30, delay=FINAL - 0.20),
        sparks("Storm Final Sparks", 44, 9.0, size=0.11, lifetime=0.6, delay=FINAL, up=5.0,
               gravity=-9.0),
        gust_ring("Storm Final Dust", 30, 4.5, 0.9, 0.30, 1.4, delay=FINAL, rise=(0.1, 0.6),
                  orbit=0.8, material=SMOKE, colour=DUST, hot=(0.80, 0.84, 0.70), drag=3.2,
                  grow=1.8),
    ])


# ===========================================================================================
# Momentum -- a quick whoosh on every proc, a light green wind while the buff lasts
# ===========================================================================================

def momentum_proc():
    return ParticleSystem(emitters=[
        sweep_arc("Proc Arc", 1.05, 0.95, spin_seconds=0.22, lifetime=0.36, alpha=0.80),
        sweep_arc("Proc Arc High", 0.85, 1.40, spin_seconds=0.20, lifetime=0.34, alpha=0.62,
                  delay=0.04, colour=WIND_DEEP),
        e(name="Proc Spiral", bursts=[Burst(0.0, 26)],
          shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.0, 0.85),
          min_velocity=(0.0, 1.4, 0.0), max_velocity=(0.0, 3.4, 0.0),
          min_lifetime=0.35, max_lifetime=0.55,
          min_start_size=0.12, max_start_size=0.26,
          orbital_speed=SPIN * 7.0, drag=1.2,
          size_over_life=float_curve((0.0, 0.6), (0.3, 1.0), (1.0, 0.7)),
          color_over_lifetime=fade(WIND, 0.45, WIND_HOT, peak=0.12, hold=0.5)),
        ring_out("Proc Ground Ring", 0.5, 2.6, WIND, 0.30, 0.32),
    ])


def momentum_aura():
    motes = looping(e(name="Momentum Motes", shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.0, 0.95),
                      min_velocity=(0.0, 0.45, 0.0), max_velocity=(0.0, 1.0, 0.0),
                      min_start_speed=0.0, max_start_speed=0.15,
                      min_start_size=0.13, max_start_size=0.26,
                      orbital_speed=SPIN * 2.6,
                      size_over_life=float_curve((0.0, 0.5), (0.3, 1.0), (1.0, 0.6)),
                      color_over_lifetime=fade(WIND, 0.40, WIND_HOT, peak=0.2, hold=0.6)),
                    rate=16.0, lifetime=1.4)
    wisps = looping(e(name="Momentum Wisps", shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.0, 0.8),
                      min_velocity=(0.0, 0.3, 0.0), max_velocity=(0.0, 0.8, 0.0),
                      min_start_size=0.35, max_start_size=0.6,
                      min_angular_velocity=-0.8, max_angular_velocity=0.8,
                      orbital_speed=SPIN * 2.2, material_name="Particles/Particle_Wisp.hmi",
                      size_over_life=float_curve((0.0, 0.6), (0.4, 1.0), (1.0, 1.2)),
                      color_over_lifetime=fade(WIND_DEEP, 0.28, WIND, peak=0.25, hold=0.6)),
                    rate=4.5, lifetime=1.3)
    return ParticleSystem(emitters=[motes, wisps])


EFFECTS = {
    "SpearWhirl.hpar": spear_whirl,
    "ImpaleThrust.hpar": impale_thrust,
    "ImpaleImpact.hpar": impale_impact,
    "SpearStorm.hpar": spear_storm,
    "MomentumProc.hpar": momentum_proc,
    "MomentumAura.hpar": momentum_aura,
}


def main():
    for filename, build in EFFECTS.items():
        wc.write(build(), filename)


if __name__ == "__main__":
    main()
