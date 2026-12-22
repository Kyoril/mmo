# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Brother Wystan, the Fourth Book (Hollow Choir, the locked scriptorium). Run from the repo root::

    py -3 tools/particle_gen/recipes/hollow_choir_wystan.py

Writes five systems into ``data/client/Particles/HollowChoir/``:

==========================  ==========  ==================================================
File                        Lifetime    Kit
==========================  ==========  ==================================================
Wystan_InkGround.hpar       looping     Written Name GROUND_ACTIVE (2 s mark + 12 s ink, r 3.5)
Wystan_InkHit.hpar          one-shot    Written Name tick IMPACT (every 2 s)
Wystan_ReadingCast.hpar     one-shot    Reading Aloud CASTING (3 s interruptible cast)
Wystan_ReadingRelease.hpar  one-shot    Reading Aloud CAST_SUCCEEDED
Wystan_Copying.hpar         looping     Copying AURA_IDLE on a scribe
==========================  ==========  ==================================================

Every origin is a unit's feet or the ground, y up (no ``attach_bone``), for the reasons given in
``hollow_choir_mereth.py``, whose helpers this module borrows.

Art direction: writing. Pale parchment light stands for what is being written, blue-black ink
for what the writing does. Oswin is amber, Mereth teal, Veyr magenta; nothing else in the choir
is pale and dark blue. The handwriting itself is the ``T_Particle_Script`` sprite, whose outer
ruling lies at 0.92 of the half size, so ``size = 2 * radius / 0.92``.

Written Name warns with its picture alone: the parchment script lies on the floor for two
seconds while nothing hurts, and the pool of ink only opens with the first tick. A looping
emitter counts its cycle from the start of the zone, so a 2 s cycle beats with the ticks.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from hollow_choir_mereth import (BEAM, GLOW, RING, STAR, Burst, ParticleSystem, _column_flash, _e,  # noqa: E402
                                 _fade, _flat_ring, _hide_start, _loop, _pin, color_curve,
                                 float_curve, hpar, rgba, write)

SCRIPT = "Particles/Particle_Script.hmi"
SMOKE = "Particles/Particle_Smoke.hmi"

PARCH_HOT = (1.00, 0.99, 0.94)      # wet strokes, flashes
PARCHMENT = (0.95, 0.92, 0.82)      # the written line; the renderer warms it to parchment
INK_BLACK = (0.02, 0.03, 0.09)      # the pool
INK_DEEP = (0.08, 0.10, 0.22)
INK_BLUE = (0.40, 0.48, 0.72)       # writing lying in the ink
INK_SHEEN = (0.74, 0.82, 0.96)      # drops catching the light

RADIUS = 3.5
MARK = 2.0                          # seconds until the first tick
SCRIPT_SIZE = 2.0 * RADIUS / 0.92


def _script(name, size, **kw):
    """The handwriting lying on the floor."""
    base = dict(name=name, render_mode=hpar.RENDER_HORIZONTAL, material_name=SCRIPT,
                min_velocity=(0.0, 0.05, 0.0), max_velocity=(0.0, 0.05, 0.0),
                min_start_size=size, max_start_size=size,
                size_over_life=float_curve((0.0, 1.0), (1.0, 1.0)))
    base.update(kw)
    return _e(**base)


# =========================================================================================
# 1. Written Name -- the mark, then the ink
# =========================================================================================

def ink_ground():
    # The mark: written in from the middle outward within a quarter of a second, then it dries
    # brighter and brighter until the ink runs.
    mark = _script("Written Mark", SCRIPT_SIZE, bursts=[Burst(0.0, 1)],
                   min_lifetime=2.25, max_lifetime=2.25, min_start_rotation=0.0, max_start_rotation=0.0,
                   size_over_life=float_curve((0.0, 0.72), (0.12, 1.0), (1.0, 1.0)),
                   color_over_lifetime=color_curve(
                       (0.00, rgba(PARCH_HOT, 0.0)),
                       (0.10, rgba(PARCHMENT, 0.75)),
                       (0.60, rgba(PARCHMENT, 0.85)),
                       (0.88, rgba(PARCH_HOT, 1.0)),
                       (1.00, rgba(INK_SHEEN, 0.0))))
    # The outer line closes in on the circle: a clock for the two seconds.
    clock = _e(name="Mark Clock", bursts=[Burst(0.0, 1)], min_lifetime=MARK, max_lifetime=MARK,
               min_velocity=(0.0, 0.06, 0.0), max_velocity=(0.0, 0.06, 0.0),
               min_start_size=RADIUS * 3.2, max_start_size=RADIUS * 3.2,
               render_mode=hpar.RENDER_HORIZONTAL, material_name=RING,
               size_over_life=float_curve((0.0, 0.15), (1.0, 1.0)),
               color_over_lifetime=color_curve(
                   (0.00, rgba(PARCHMENT, 0.0)),
                   (0.15, rgba(PARCHMENT, 0.30)),
                   (0.92, rgba(PARCH_HOT, 0.55)),
                   (1.00, rgba(PARCH_HOT, 0.0))))
    page = _e(name="Mark Light", bursts=[Burst(0.0, 2)], min_lifetime=2.1, max_lifetime=2.1,
              min_velocity=(0.0, 0.03, 0.0), max_velocity=(0.0, 0.03, 0.0),
              min_start_size=8.6, max_start_size=8.6, render_mode=hpar.RENDER_HORIZONTAL,
              size_over_life=float_curve((0.0, 0.8), (1.0, 1.0)),
              color_over_lifetime=_fade(PARCHMENT, 0.22, peak=0.2, end=PARCHMENT, hold=0.85, hold_alpha=1.0))
    dust = _e(name="Mark Dust", duration=1.7, spawn_rate=20.0,
              shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.1, RADIUS * 0.95),
              min_velocity=(-0.05, 0.3, -0.05), max_velocity=(0.05, 0.9, 0.05),
              min_lifetime=0.6, max_lifetime=1.0, min_start_size=0.10, max_start_size=0.18,
              material_name=STAR, size_over_life=float_curve((0.0, 0.5), (0.3, 1.0), (1.0, 0.3)),
              color_over_lifetime=_fade(PARCH_HOT, 0.85, peak=0.2, end=PARCHMENT, hold=0.6))

    # The ink: opens with the first tick. One long cycle, so the opening bursts fire once.
    def ink(emitter, rate):
        emitter = _loop(emitter, rate, cycle=40.0)
        emitter.start_delay = MARK
        return emitter

    open_pool = _e(name="Ink Opens", start_delay=MARK - 0.08, bursts=[Burst(0.0, 2)],
                   min_lifetime=3.2, max_lifetime=3.2,
                   min_velocity=(0.0, 0.03, 0.0), max_velocity=(0.0, 0.03, 0.0),
                   min_start_size=8.8, max_start_size=8.8, render_mode=hpar.RENDER_HORIZONTAL,
                   size_over_life=float_curve((0.0, 0.25), (0.10, 1.0), (1.0, 1.0)),
                   color_over_lifetime=color_curve(
                       (0.00, rgba(INK_BLACK, 0.9)),
                       (0.60, rgba(INK_BLACK, 0.8)),
                       (1.00, rgba(INK_BLACK, 0.0))))
    pool = ink(_e(name="Ink Pool", min_lifetime=3.2, max_lifetime=3.6,
                  min_velocity=(0.0, 0.02, 0.0), max_velocity=(0.0, 0.02, 0.0),
                  min_start_size=8.4, max_start_size=9.0,
                  min_angular_velocity=-0.1, max_angular_velocity=0.1,
                  render_mode=hpar.RENDER_HORIZONTAL,
                  size_over_life=float_curve((0.0, 0.97), (1.0, 1.0)),
                  color_over_lifetime=color_curve(
                      (0.00, rgba(INK_BLACK, 0.0)),
                      (0.25, rgba(INK_BLACK, 0.78)),
                      (0.75, rgba(INK_DEEP, 0.72)),
                      (1.00, rgba(INK_DEEP, 0.0)))), rate=1.9)
    lobes = ink(_e(name="Ink Lobes", bursts=[Burst(MARK, 11)],
                   shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.0, 2.5),
                   min_velocity=(0.0, 0.03, 0.0), max_velocity=(0.0, 0.03, 0.0),
                   min_lifetime=2.4, max_lifetime=3.2, min_start_size=2.6, max_start_size=3.8,
                   min_angular_velocity=-0.2, max_angular_velocity=0.2,
                   render_mode=hpar.RENDER_HORIZONTAL, material_name=SMOKE,
                   size_over_life=float_curve((0.0, 0.7), (1.0, 1.15)),
                   color_over_lifetime=_fade(INK_BLACK, 0.95, peak=0.25, end=INK_BLACK)), rate=6.0)
    lines = ink(_script("Writing In The Ink", SCRIPT_SIZE, bursts=[Burst(MARK, 1)],
                        min_start_rotation=0.0, max_start_rotation=0.0,
                        min_lifetime=2.0, max_lifetime=2.0,
                        color_over_lifetime=color_curve(
                            (0.00, rgba(INK_BLUE, 0.0)),
                            (0.35, rgba(INK_SHEEN, 0.72)),
                            (0.65, rgba(INK_BLUE, 0.72)),
                            (1.00, rgba(INK_BLUE, 0.0)))), rate=1.0)
    # The edge has to be readable at a glance in the middle of a fight: sheen beads on the rim.
    drag = 3.0
    kick = (RADIUS - 0.1) * drag / (1.0 - drag / 60.0)
    beads = ink(_hide_start(_e(name="Ink Rim Beads", bursts=[Burst(MARK, 56)],
                               shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.0, 0.2),
                               min_start_speed=kick, max_start_speed=kick, drag=drag,
                               min_lifetime=3.2, max_lifetime=3.6,
                               min_start_size=0.24, max_start_size=0.36,
                               size_over_life=float_curve((0.0, 0.8), (1.0, 1.0)),
                               color_over_lifetime=color_curve(
                                   (0.00, rgba(INK_SHEEN, 0.0)),
                                   (0.20, rgba(INK_SHEEN, 0.80)),
                                   (0.75, rgba(INK_BLUE, 0.70)),
                                   (1.00, rgba(INK_BLUE, 0.0)))), 0.3), rate=20.0)

    # The beat: with every tick the pool throws drops up and a ripple out.
    def beat(emitter):
        emitter.loop = True
        emitter.duration = MARK
        emitter.start_delay = MARK
        emitter.max_particles = sum(b.count for b in emitter.bursts) * 2 + 6
        return emitter

    drops = beat(_e(name="Tick Drops", bursts=[Burst(0.0, 34)],
                    shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.0, RADIUS * 0.85),
                    min_velocity=(-0.4, 2.4, -0.4), max_velocity=(0.4, 5.2, 0.4),
                    gravity=(0.0, -9.8, 0.0), min_lifetime=0.55, max_lifetime=0.95,
                    min_start_size=0.10, max_start_size=0.20,
                    render_mode=hpar.RENDER_STRETCHED, length_scale=2.2, material_name=BEAM,
                    size_over_life=float_curve((0.0, 1.0), (1.0, 0.6)),
                    color_over_lifetime=color_curve(
                        (0.00, rgba(INK_SHEEN, 0.0)),
                        (0.08, rgba(INK_SHEEN, 0.95)),
                        (0.50, rgba(INK_BLUE, 0.90)),
                        (1.00, rgba(INK_DEEP, 0.0)))))
    ripple = beat(_e(name="Tick Ripple", bursts=[Burst(0.0, 1)], min_lifetime=0.8, max_lifetime=0.8,
                     min_velocity=(0.0, 0.07, 0.0), max_velocity=(0.0, 0.07, 0.0),
                     min_start_size=RADIUS * 3.2, max_start_size=RADIUS * 3.2,
                     render_mode=hpar.RENDER_HORIZONTAL, material_name=RING,
                     size_over_life=float_curve((0.0, 0.1), (0.6, 0.85), (1.0, 1.0)),
                     color_over_lifetime=color_curve(
                         (0.00, rgba(INK_SHEEN, 0.0)),
                         (0.12, rgba(INK_SHEEN, 0.8)),
                         (1.00, rgba(INK_BLUE, 0.0)))))
    return ParticleSystem(emitters=[
        open_pool, pool, lobes, page, lines, mark, clock, ripple, beads, dust, drops,
    ])


# =========================================================================================
# 2. Written Name -- a tick on somebody standing in it
# =========================================================================================

def ink_hit():
    ring = _flat_ring("Hit Ring", 0.6, 2.6, INK_BLUE, 0.75, 0.55, hot=INK_SHEEN)
    climb = _e(name="Hit Ink", bursts=[Burst(0.0, 12)],
               shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.7, 0.38),
               min_velocity=(-0.1, 1.0, -0.1), max_velocity=(0.1, 2.4, 0.1), drag=1.6,
               orbital_speed=1.8, min_lifetime=0.5, max_lifetime=0.8,
               min_start_size=0.35, max_start_size=0.6, material_name=SMOKE,
               size_over_life=float_curve((0.0, 0.6), (1.0, 1.2)),
               color_over_lifetime=_fade(INK_DEEP, 0.7, peak=0.15, end=INK_BLACK))
    drops = _e(name="Hit Drops", bursts=[Burst(0.0, 14)],
               shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.3, 0.3),
               min_start_speed=0.6, max_start_speed=1.6,
               min_velocity=(0.0, 2.0, 0.0), max_velocity=(0.0, 3.8, 0.0),
               gravity=(0.0, -9.8, 0.0), min_lifetime=0.45, max_lifetime=0.75,
               min_start_size=0.06, max_start_size=0.12,
               render_mode=hpar.RENDER_STRETCHED, length_scale=2.2, material_name=BEAM,
               size_over_life=float_curve((0.0, 1.0), (1.0, 0.5)),
               color_over_lifetime=_fade(INK_SHEEN, 0.9, peak=0.1, end=INK_BLUE, hold=0.6))
    return ParticleSystem(emitters=[climb, ring, drops])


# =========================================================================================
# 3. Reading Aloud -- 3 s interruptible cast and its release
# =========================================================================================

READ_TIMES = [0.0, 0.7, 1.3, 1.8, 2.2, 2.55]


def reading_cast():
    # The page he reads lies written round his feet and fills with light until he has read it.
    page = _script("Read Page", 6.0, bursts=[Burst(0.0, 1)], min_lifetime=3.05, max_lifetime=3.05,
                   min_start_rotation=0.0, max_start_rotation=0.0,
                   min_angular_velocity=0.25, max_angular_velocity=0.25,
                   size_over_life=float_curve((0.0, 0.6), (0.2, 1.0), (1.0, 1.08)),
                   color_over_lifetime=color_curve(
                       (0.00, rgba(PARCHMENT, 0.0)),
                       (0.12, rgba(PARCHMENT, 0.45)),
                       (0.90, rgba(PARCH_HOT, 0.95)),
                       (1.00, rgba(PARCH_HOT, 0.0))))

    # Lines of writing leave the book: small written circles that rise and widen, faster and
    # faster. They are the read-out of the cast bar for whoever holds the interrupt.
    def line(name, times, size, alpha):
        return _script(name, size, duration=max(0.1, times[-1] + 0.05), bursts=[Burst(t, 1) for t in times],
                       min_velocity=(0.0, 1.35, 0.0), max_velocity=(0.0, 1.35, 0.0),
                       min_angular_velocity=0.9, max_angular_velocity=0.9,
                       min_lifetime=1.5, max_lifetime=1.5,
                       size_over_life=float_curve((0.0, 0.55), (0.5, 1.0), (1.0, 1.7)),
                       color_over_lifetime=color_curve(
                           (0.00, rgba(PARCH_HOT, 0.0)),
                           (0.25, rgba(PARCH_HOT, alpha)),
                           (0.60, rgba(PARCHMENT, alpha * 0.75)),
                           (1.00, rgba(INK_BLUE, 0.0))))

    glow = _pin(_e(name="Book Light", duration=2.9, spawn_rate=9.0, min_lifetime=0.6, max_lifetime=0.7,
                   min_start_size=1.0, max_start_size=1.3,
                   size_over_life=float_curve((0.0, 0.8), (1.0, 1.15)),
                   color_over_lifetime=_fade(PARCHMENT, 0.34, peak=0.3, end=PARCHMENT)))
    letters = _e(name="Rising Letters", duration=2.7, spawn_rate=26.0,
                 shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.8, 0.8),
                 min_velocity=(-0.1, 0.8, -0.1), max_velocity=(0.1, 1.9, 0.1),
                 drag=0.4, orbital_speed=0.9, min_lifetime=0.9, max_lifetime=1.4,
                 min_start_size=0.10, max_start_size=0.18, material_name=STAR,
                 min_angular_velocity=-2.0, max_angular_velocity=2.0,
                 size_over_life=float_curve((0.0, 0.4), (0.3, 1.0), (1.0, 0.3)),
                 color_over_lifetime=_fade(PARCH_HOT, 0.9, peak=0.2, end=INK_SHEEN, hold=0.6))
    ink = _e(name="Ink Drawn In", duration=2.7, spawn_rate=9.0,
             shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.1, 3.0),
             min_velocity=(0.0, 0.1, 0.0), max_velocity=(0.0, 0.3, 0.0),
             radial_acceleration=-3.4, orbital_speed=0.7, drag=0.8,
             min_lifetime=0.9, max_lifetime=1.2, min_start_size=0.7, max_start_size=1.2,
             material_name=SMOKE, size_over_life=float_curve((0.0, 0.8), (1.0, 0.4)),
             color_over_lifetime=_fade(INK_DEEP, 0.6, peak=0.3, end=INK_BLACK))
    return ParticleSystem(emitters=[
        ink, page, line("Read Lines", READ_TIMES[:3], 1.5, 0.75), line("Read Lines Late", READ_TIMES[3:], 1.9, 1.0),
        glow, letters,
    ])


def reading_release():
    # The page goes out over the whole room, and the room goes dark for a moment behind it.
    script = _script("Released Page", 5.0, bursts=[Burst(0.0, 1)],
                     min_lifetime=1.0, max_lifetime=1.1,
                     size_over_life=float_curve((0.0, 1.0), (0.5, 6.0), (1.0, 7.6)),
                     color_over_lifetime=color_curve(
                         (0.00, rgba(PARCH_HOT, 0.0)),
                         (0.08, rgba(PARCH_HOT, 1.0)),
                         (0.45, rgba(PARCHMENT, 0.7)),
                         (1.00, rgba(INK_BLUE, 0.0))))
    ring = _flat_ring("Released Ring", 3.0, 52.0, INK_SHEEN, 0.42, 1.05, growth=0.5, hot=PARCH_HOT, end_colour=INK_BLUE)
    dark = _e(name="Released Ink", bursts=[Burst(0.0, 2)], min_lifetime=0.9, max_lifetime=0.9,
              min_velocity=(0.0, 0.03, 0.0), max_velocity=(0.0, 0.03, 0.0),
              min_start_size=14.0, max_start_size=14.0, render_mode=hpar.RENDER_HORIZONTAL,
              size_over_life=float_curve((0.0, 0.3), (0.35, 1.0), (1.0, 1.25)),
              color_over_lifetime=color_curve(
                  (0.00, rgba(INK_BLACK, 0.75)),
                  (0.40, rgba(INK_BLACK, 0.55)),
                  (1.00, rgba(INK_DEEP, 0.0))))
    pages = _e(name="Released Letters", simulation_space=hpar.SIM_WORLD, bursts=[Burst(0.0, 60)],
               shape=hpar.SHAPE_CONE, shape_extents=(0.0, 1.2, 0.6),
               min_velocity=(0.0, 0.3, 0.0), max_velocity=(0.0, 2.2, 0.0),
               min_start_speed=7.0, max_start_speed=19.0, drag=1.7,
               min_lifetime=0.7, max_lifetime=1.2, min_start_size=0.16, max_start_size=0.3,
               render_mode=hpar.RENDER_STRETCHED, length_scale=3.5, material_name=BEAM,
               size_over_life=float_curve((0.0, 1.0), (1.0, 0.4)),
               color_over_lifetime=color_curve(
                   (0.00, rgba(PARCH_HOT, 0.0)),
                   (0.06, rgba(PARCH_HOT, 0.95)),
                   (0.50, rgba(INK_SHEEN, 0.7)),
                   (1.00, rgba(INK_BLUE, 0.0))))
    ink = _e(name="Released Wash", simulation_space=hpar.SIM_WORLD, bursts=[Burst(0.0, 30)],
             shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.0, 0.8),
             min_velocity=(0.0, 0.05, 0.0), max_velocity=(0.0, 0.5, 0.0),
             min_start_speed=7.0, max_start_speed=18.0, drag=1.8,
             min_lifetime=0.8, max_lifetime=1.3, min_start_size=1.6, max_start_size=2.8,
             min_angular_velocity=-0.6, max_angular_velocity=0.6, material_name=SMOKE,
             size_over_life=float_curve((0.0, 0.5), (0.35, 1.0), (1.0, 1.5)),
             color_over_lifetime=_fade(INK_DEEP, 0.55, peak=0.12, end=INK_BLACK))
    return ParticleSystem(emitters=[
        dark, ink, script, ring, pages,
        _column_flash("Released Flash", 2.4, 2.2, PARCH_HOT, 0.55, 0.28, count=6),
    ])


# =========================================================================================
# 4. Copying -- a scribe that still writes
# =========================================================================================

def copying():
    """Seen from across the room this has to answer one question: does that one still write?"""
    page = _loop(_script("Copied Page", 2.6, bursts=[Burst(0.0, 1)],
                         min_lifetime=2.4, max_lifetime=2.4,
                         min_start_rotation=0.0, max_start_rotation=0.0,
                         color_over_lifetime=color_curve(
                             (0.00, rgba(PARCHMENT, 0.0)),
                             (0.30, rgba(PARCHMENT, 0.50)),
                             (0.70, rgba(PARCHMENT, 0.50)),
                             (1.00, rgba(INK_BLUE, 0.0)))), rate=0.85, cycle=40.0)
    lines = _loop(_script("Copied Lines", 0.9,
                          min_velocity=(0.0, 1.0, 0.0), max_velocity=(0.0, 1.0, 0.0),
                          min_angular_velocity=0.8, max_angular_velocity=0.8,
                          min_lifetime=2.6, max_lifetime=2.6,
                          size_over_life=float_curve((0.0, 0.5), (0.5, 1.0), (1.0, 1.5)),
                          color_over_lifetime=color_curve(
                              (0.00, rgba(PARCHMENT, 0.0)),
                              (0.40, rgba(PARCHMENT, 0.0)),
                              (0.60, rgba(PARCH_HOT, 0.75)),
                              (1.00, rgba(INK_BLUE, 0.0)))), rate=0.8)
    drops = _loop(_e(name="Copied Ink", shape=hpar.SHAPE_CONE, shape_extents=(0.0, 1.1, 0.4),
                     min_velocity=(-0.05, 0.4, -0.05), max_velocity=(0.05, 1.0, 0.05),
                     orbital_speed=0.7, min_lifetime=1.2, max_lifetime=1.8,
                     min_start_size=0.08, max_start_size=0.15, material_name=STAR,
                     size_over_life=float_curve((0.0, 0.4), (0.3, 1.0), (1.0, 0.3)),
                     color_over_lifetime=_fade(INK_SHEEN, 0.85, peak=0.2, end=INK_BLUE, hold=0.6)), rate=9.0)
    haze = _loop(_e(name="Copied Haze", shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.9, 0.35),
                    min_velocity=(0.0, 0.15, 0.0), max_velocity=(0.0, 0.4, 0.0),
                    min_lifetime=1.5, max_lifetime=2.0, min_start_size=0.6, max_start_size=1.0,
                    min_angular_velocity=-0.4, max_angular_velocity=0.4, material_name=SMOKE,
                    size_over_life=float_curve((0.0, 0.7), (1.0, 1.2)),
                    color_over_lifetime=_fade(INK_DEEP, 0.4, peak=0.35, end=INK_BLACK)), rate=3.0)
    return ParticleSystem(emitters=[haze, page, lines, drops])


EFFECTS = [
    (ink_ground, "Wystan_InkGround.hpar"),
    (ink_hit, "Wystan_InkHit.hpar"),
    (reading_cast, "Wystan_ReadingCast.hpar"),
    (reading_release, "Wystan_ReadingRelease.hpar"),
    (copying, "Wystan_Copying.hpar"),
]


if __name__ == "__main__":
    for build, filename in EFFECTS:
        write(build(), filename)
