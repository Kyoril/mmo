# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Prior Wystan, the Fourth Book (Hollow Choir, the locked scriptorium). Run from the repo root::

    python tools/particle_gen/recipes/hollow_choir_wystan.py [name ...]

Art direction: writing. Handwriting in pale parchment light, the script circle, is what is being written; it draws
itself around the one it is about. Black ink with a trace of brown is what the writing does. Ink is matter: drops,
strings and stains that take the light of the room and give none.

==========================  ==========  ==================================================
File                        Lifetime    Kit
==========================  ==========  ==================================================
Wystan_InkGround.hpar       looping     Written Name GROUND_ACTIVE (2 s mark, 12 s ink, radius 3.5)
Wystan_InkHit.hpar          one-shot    Written Name IMPACT, target (every 2 s)
Wystan_ReadingCast.hpar     one-shot    Reading Aloud CASTING (3 s, can be interrupted)
Wystan_ReadingRelease.hpar  one-shot    Reading Aloud CAST_SUCCEEDED, reaches 17 units
Wystan_Copying.hpar         looping     Copying AURA_IDLE on a scribe
==========================  ==========  ==================================================
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import hollow_choir_common as hc
from hollow_choir_common import FLAT, Burst, ParticleSystem, color_curve, float_curve, hpar, rgba

PAGE_WHITE = (1.00, 0.93, 0.76)
PAGE_GOLD = (0.98, 0.78, 0.46)
PAGE_EDGE = (0.78, 0.50, 0.24)
INK = (0.055, 0.045, 0.050)
INK_BROWN = (0.17, 0.10, 0.06)

INK_RADIUS = 3.5
MARK = 2.0


def script(name, radius, colour, alpha, lifetime, delay=0.0, spin=0.25, grow=0.96, material=fx.SCRIPT, curve=None):
    """A circle of handwriting on the floor whose outermost line lies at ``radius``. ``curve``: (time, alpha) keys."""
    emitter = fx.sigil(name, radius / hc.SCRIPT_LINE, colour, alpha, lifetime, delay, spin, grow, material)
    emitter.size_over_life = float_curve((0.0, grow), (0.15, 1.0), (1.0, 1.0))
    if curve:
        emitter.color_over_lifetime = color_curve(*[(t, rgba(colour, alpha * a)) for t, a in curve])
    return emitter


def written_lines(name, radius, colour, alpha, lifetime, rise, spin=0.7):
    """Lines of handwriting that leave the page and rise around the body."""
    emitter = script(name, radius, colour, alpha, lifetime, spin=spin, grow=0.9,
                     curve=((0.0, 0.0), (0.18, 1.0), (0.55, 0.8), (1.0, 0.0)))
    emitter.min_velocity = emitter.max_velocity = (0.0, rise, 0.0)
    emitter.offset = (0.0, 0.1, 0.0)
    emitter.max_start_rotation = 6.28
    return emitter


def letters(name, width, rate, colour, alpha, lifetime, radius, height, rise, **overrides):
    """Strokes of a pen without a hand: short threads that curl as they rise."""
    params = dict(shape_extents=(radius * 0.6, height, radius * 0.8), min_velocity=(-0.1, rise * 0.5, -0.1),
                  max_velocity=(0.1, rise, 0.1), noise_amplitude=20.0, noise_frequency=3.2, drag=2.0,
                  end_colour=PAGE_GOLD)
    params.update(overrides)
    return fx.threads(name, width, rate, colour, alpha, lifetime, radius, height, 0.8, 0.22, **params)


def drops(name, size, rate, lifetime, radius, up, **overrides):
    """Drops of ink that jump up from the floor and fall back."""
    params = dict(shape=hpar.SHAPE_CYLINDER, shape_extents=(radius * 0.5, 0.05, radius),
                  min_velocity=(-0.5, up * 0.4, -0.5), max_velocity=(0.5, up, 0.5), min_start_speed=0.0,
                  max_start_speed=0.3, gravity=(0.0, -9.0, 0.0), drag=0.2, noise_amplitude=0.0, trail=0.07,
                  material_name=fx.BLOOD)
    params.update(overrides)
    return fx.embers(name, size, INK, 1.0, lifetime, 0.0, rate, **params)


def after_mark(emitter, count):
    """Starts a loop when the warning is over, with ``count`` particles in its first frame."""
    hc.at_once(emitter, count)
    emitter.start_delay = MARK
    emitter.bursts = [Burst(MARK, count)]
    return emitter


def ink_ground():
    """Radius 3.5, its edge drawn in ink from the first moment. For 2 s a circle of handwriting glows on the floor, ever
    brighter, while a ring grows in it until it meets the edge. Then the script turns to ink: black writing stands on a
    dark stain, strings of ink crawl over it, a thin golden line keeps the edge, and every 2 s drops jump up and a ring
    runs out."""
    r = INK_RADIUS
    clock = hc.ring("Mark Clock", r, PAGE_WHITE, 0.95, MARK, lines=2, spin=0.2, fade_in=0.05, fade_out=0.96)
    clock.size_over_life = float_curve((0.0, 0.15), (0.5, 0.575), (1.0, 1.0))
    pool = hc.strings("Ink Strings", 0.40, 16.0, INK, 1.0, 3.4, r, 0.02, 0.45, trail=2.6, end_colour=INK_BROWN,
                      shape_extents=(r * 0.48, 0.02, r * 0.84), offset=(0.0, 0.09, 0.0), min_velocity=FLAT,
                      max_velocity=FLAT, noise_amplitude=0.5, noise_frequency=1.6, drag=1.5, trail_segments=56)
    writing = fx.lasting_sigil("Ink Writing", 0.93 * r / hc.SCRIPT_LINE, INK, 1.0, -0.10, fx.INK, 3.4)
    ripple = hc.wave("Ink Ripple", 0.7, r, PAGE_EDGE, 0.8, 1.1, growth=0.5, hold=0.6)
    splash = drops("Ink Drops", 0.075, 0.0, 0.85, r, 5.2)
    for emitter, count in ((ripple, 1), (splash, 26)):
        emitter.loop = True
        emitter.start_delay = emitter.duration = MARK
        emitter.bursts = [Burst(0.0, count)]
        emitter.max_particles = 2 * count
    return ParticleSystem(emitters=[
        after_mark(fx.smoke("Ink Stain", 3.6, 8.0, INK, 0.75, 3.4, shape_extents=(r * 0.42, 0.0, r * 0.56),
                            offset=(0.0, 0.08, 0.0), render_mode=hpar.RENDER_HORIZONTAL, noise_amplitude=0.0), 26),
        after_mark(writing, 1),
        after_mark(pool, 42),
        hc.at_once(hc.groove("Ink Edge", r, INK, 9.0, width=0.34, lifetime=2.6, speed=2.4, trail=1.9), 18),
        script("Mark", r, PAGE_GOLD, 1.0, 2.35, spin=0.12,
               curve=((0.0, 0.0), (0.10, 0.45), (0.45, 0.55), (0.82, 1.0), (1.0, 0.0))),
        clock,
        hc.lasting_ring("Edge", r, PAGE_GOLD, 0.60, lines=2, spin=0.15),
        ripple,
        splash,
    ])


def ink_hit():
    """On a target that stands in the ink, 0.7 s, every 2 s: drops and strings of ink are thrown up the body, a small
    circle of script flares at the feet and breaks."""
    return ParticleSystem(emitters=[
        script("Hit Script", 0.85, PAGE_GOLD, 0.95, 0.55, spin=1.6, grow=0.7,
               curve=((0.0, 0.0), (0.12, 1.0), (0.5, 0.7), (1.0, 0.0))),
        fx.once(hc.strings("Hit Strings", 0.075, 1.0, INK, 1.0, 0.65, 0.32, 0.2, 3.2, trail=0.30, end_colour=INK_BROWN,
                           min_velocity=(-0.2, 1.4, -0.2), max_velocity=(0.2, 3.6, 0.2), drag=1.4), 12, spread=0.08),
        fx.once(drops("Hit Drops", 0.060, 1.0, 0.65, 0.45, 5.0), 24, spread=0.05),
        fx.once(letters("Hit Letters", 0.026, 1.0, PAGE_WHITE, 1.0, 0.55, 0.5, 0.9, 2.4), 12, delay=0.04, spread=0.08),
    ])


def reading_cast():
    """3 s: he reads aloud. A circle of handwriting at his feet fills with light, line after line leaves it and rises
    around him, sooner and brighter towards the end, letters curl up from the page and strings of ink are drawn in."""
    lines = (0.0, 0.7, 1.3, 1.8, 2.2, 2.55)
    soft = written_lines("Soft Lines", 1.05, PAGE_GOLD, 0.60, 1.5, 1.35)
    loud = written_lines("Loud Lines", 1.20, PAGE_WHITE, 1.0, 1.3, 1.6)
    inwards = hc.strings("Drawn Ink", 0.10, 1.0, INK, 1.0, 1.1, 2.9, 0.02, 0.9, trail=0.55, end_colour=INK_BROWN,
                         shape_extents=(2.8, 0.02, 0.4), offset=(0.0, 0.07, 0.0), min_velocity=FLAT, max_velocity=FLAT,
                         min_start_speed=-2.6, max_start_speed=-1.8, drag=0.0, noise_amplitude=0.0)
    return ParticleSystem(emitters=[
        fx.once(inwards, 30, spread=1.9),
        script("Page", 2.76, PAGE_GOLD, 1.0, 3.05, spin=0.18,
               curve=((0.0, 0.0), (0.08, 0.35), (0.5, 0.55), (0.92, 1.0), (1.0, 0.0))),
        hc.ring("Page Edge", 2.76, PAGE_GOLD, 0.6, 3.05, lines=1),
        hc.beats(soft, lines[:3]),
        hc.beats(loud, lines[3:]),
        fx.once(letters("Letters", 0.030, 1.0, PAGE_WHITE, 1.0, 1.0, 1.4, 0.2, 2.8), 62, spread=2.3),
        fx.once(fx.sparks("Page Motes", 0.030, PAGE_WHITE, 1.0, 1.1, 1.5, 1.4, max_velocity=(0.05, 0.8, 0.05)), 26,
                spread=2.2),
    ])


def reading_release():
    """The word is spoken, 1.2 s: the page itself runs out over the floor to 17 units with a hairline front at its edge
    and strings of ink behind it, letters are torn off and fly."""
    along_floor = dict(shape=hpar.SHAPE_CYLINDER, shape_extents=(0.6, 0.0, 0.1), min_velocity=FLAT, max_velocity=FLAT)
    page = script("Flying Page", 2.3, PAGE_GOLD, 0.90, 1.10, spin=0.35)
    page.size_over_life = float_curve((0.0, 1.0), (0.5, 6.0), (1.0, 17.5 / 2.3))
    page.color_over_lifetime = color_curve((0.0, rgba(PAGE_WHITE, 0.0)), (0.06, rgba(PAGE_WHITE, 0.9)),
                                           (0.5, rgba(PAGE_GOLD, 0.6)), (1.0, rgba(PAGE_EDGE, 0.0)))
    return ParticleSystem(emitters=[
        fx.once(hc.strings("Flying Ink", 0.20, 1.0, INK, 1.0, 1.05, 0.0, 0.0, 0.0, trail=0.40, end_colour=INK_BROWN,
                           offset=(0.0, 0.25, 0.0), noise_amplitude=20.0, noise_frequency=0.8, **along_floor,
                           **hc.reach(15.0, 3.0, 1.05)), 40, spread=0.10),
        fx.flash("Word Light", 3.8, PAGE_GOLD, 0.85, 0.35, lift=1.3),
        page,
        hc.wave("Word Front", 1.0, 16.0, PAGE_WHITE, 0.90, 1.05, growth=0.5, end_colour=PAGE_GOLD, count=2,
                spacing=0.05),
        fx.once(letters("Flying Letters", 0.055, 1.0, PAGE_WHITE, 1.0, 1.0, 0.5, 1.0, 2.5,
                        shape_extents=(0.5, 1.4, 0.1), offset=(0.0, 0.9, 0.0), min_start_speed=5.0,
                        max_start_speed=34.0, drag=2.8, noise_amplitude=60.0, noise_frequency=1.6), 54, spread=0.06),
    ])


def copying():
    """On a scribe as long as he writes, to be seen from across the room: a glowing circle of handwriting at his feet,
    one line after the other rising around him, letters that curl upwards and drops of ink from the pen."""
    line = written_lines("Copied Lines", 0.95, PAGE_WHITE, 1.0, 2.0, 1.15)
    line.loop = True
    line.bursts, line.spawn_rate, line.duration, line.max_particles = [], 0.8, 1.0, 3
    return hc.warm(ParticleSystem(emitters=[
        fx.lasting_sigil("Copy Page", 1.2 / hc.SCRIPT_LINE, PAGE_GOLD, 0.95, 0.20, fx.SCRIPT, 3.2),
        line,
        letters("Copied Letters", 0.028, 9.0, PAGE_WHITE, 1.0, 1.1, 0.9, 0.3, 2.4),
        drops("Pen Drops", 0.040, 6.0, 0.7, 0.35, 1.2, offset=(0.35, 1.05, 0.0), shape_extents=(0.1, 0.05, 0.1)),
    ]), 2.5)


EFFECTS = [
    (ink_ground, "Wystan_InkGround.hpar"),
    (ink_hit, "Wystan_InkHit.hpar"),
    (reading_cast, "Wystan_ReadingCast.hpar"),
    (reading_release, "Wystan_ReadingRelease.hpar"),
    (copying, "Wystan_Copying.hpar"),
]


if __name__ == "__main__":
    hc.main(EFFECTS)
