# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Brother Oswin, Keeper of the Vigil (Hollow Choir, boss 1). Run from the repo root::

    python tools/particle_gen/recipes/hollow_choir_oswin.py [name ...]

Art direction: the candle bearer. Beeswax gold: many small flames, embers, drops and chips of wax, and the thin smoke of
candles that went out. The grave strike belongs to the graves: stone chips, dust and a cold light in the cracks. The
same cold light stands for the souls that Last Vigil raises.

==============================  ==========  ===============================================
File                            Lifetime    Kit, attached to
==============================  ==========  ===============================================
Oswin_GraveStrikeWindup.hpar    1.5 s       CASTING, caster; cone on local +X
Oswin_GraveStrikeImpact.hpar    one-shot    CAST_SUCCEEDED, caster; cone on local +X
Oswin_LastVigilCast.hpar        2 s         CASTING, caster
Oswin_LastVigilRelease.hpar     one-shot    CAST_SUCCEEDED, caster
Oswin_CandleGround.hpar         2.0 s       GROUND_ACTIVE, radius 3.5
Oswin_CandleFlare.hpar          one-shot    GROUND_EXPIRED, radius 3.5
Oswin_CandleBurn.hpar           one-shot    IMPACT, target
==============================  ==========  ===============================================

The cone of the grave strike is 100 degrees wide and 8 units long. No spawn shape is a cone on the floor, so it is
drawn with three tricks:

* Its two edges are threads with one fixed velocity: exact rays that reach 8 units at the end of their life.
* Its front is an arc. Threads start in the corners and run to the middle; a constant acceleration bends their path,
  and over 50 degrees that parabola stays within 0.1 units of the circle.
* What fills it is thrown with a constant speed forward plus a kick in a random direction. As long as the kick is
  smaller than sin(50 deg) of the forward speed, everything stays between the edges (``fan``). Things that lie there
  are spread over the largest circle that fits in (``CONE_DISC``).
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import hollow_choir_common as hc
from hollow_choir_common import (SOOT, WAX, WAX_EDGE, WAX_GOLD, WAX_HOT, WICK_SMOKE, ParticleSystem, candles,
                                 color_curve, hpar, rgba, wax_ramp)

# Matter
STONE = (0.58, 0.56, 0.54)
STONE_DUST = (0.80, 0.78, 0.75)
# The cold light of the graves and the souls in it.
GRAVE_LIGHT = (0.82, 0.95, 0.96)
GRAVE_LINE = (0.60, 0.80, 0.85)
GRAVE_MIST = (0.62, 0.76, 0.80)

CONE_HALF = math.radians(50.0)
CONE_REACH = 8.0
SIN_HALF = math.sin(CONE_HALF)
# The largest circle between the edges and the front of the cone: its middle on the axis and its radius.
CONE_MIDDLE = CONE_REACH / (1.0 + SIN_HALF)
CONE_DISC = CONE_MIDDLE * SIN_HALF

CANDLE_RADIUS = 3.5


# --- Grave Strike ----------------------------------------------------------------------------

def line_ramp(hot, colour):
    """Threads that draw a line stay bright until they arrive."""
    return color_curve((0.0, rgba(hot, 0.0)), (0.05, rgba(hot, 1.0)), (0.6, rgba(colour, 1.0)),
                       (0.96, rgba(colour, 1.0)), (1.0, rgba(colour, 0.0)))


def edge_threads(name, side, width, count, hot, colour, lifetime, delay, spread, trail, start=0.0, material=fx.THREAD):
    """Threads that shoot along one edge of the cone and reach its corner at the end of their life. With ``start`` above
    0 the line runs parallel to the edge, inside the cone."""
    speed = CONE_REACH / lifetime
    velocity = (speed * math.cos(CONE_HALF), 0.0, side * speed * SIN_HALF)
    ramp = line_ramp(hot, colour)
    return fx.once(fx.threads(name, width, 1.0, colour, 1.0, lifetime, 0.0, 0.0, 0.0, trail, shape=hpar.SHAPE_POINT,
                              offset=(start, 0.10, 0.0), min_velocity=velocity, max_velocity=velocity,
                              min_lifetime=lifetime, noise_amplitude=0.0, drag=0.0, color_over_lifetime=ramp,
                              material_name=material), count, delay, spread)


def front_threads(name, side, width, count, hot, colour, lifetime, delay, spread, trail):
    """Threads that run along the front of the cone, from the corner on ``side`` to the middle."""
    acceleration = 2.0 * CONE_REACH * (1.0 - math.cos(CONE_HALF)) / lifetime ** 2
    velocity = (acceleration * lifetime, 0.0, -side * CONE_REACH * SIN_HALF / lifetime)
    ramp = line_ramp(hot, colour)
    return fx.once(fx.threads(name, width, 1.0, colour, 1.0, lifetime, 0.0, 0.0, 0.0, trail, shape=hpar.SHAPE_POINT,
                              offset=(CONE_REACH * math.cos(CONE_HALF), 0.10, side * CONE_REACH * SIN_HALF),
                              min_velocity=velocity, max_velocity=velocity, gravity=(-acceleration, 0.0, 0.0),
                              min_lifetime=lifetime, noise_amplitude=0.0, drag=0.0, color_over_lifetime=ramp),
                   count, delay, spread)


def fan(drag, low=0.0, high=0.0, reach=1.0, slow=1.0):
    """Throws particles so that ``drag`` stops them inside the cone. ``low`` and ``high`` are their speed upwards.
    ``reach`` shortens the throw, ``slow`` below 1 lets some of them stay behind."""
    speed = CONE_MIDDLE * drag * reach / (1.0 - drag / 60.0)
    return dict(shape=hpar.SHAPE_CYLINDER, shape_extents=(0.05, 0.1, 0.05), drag=drag,
                min_start_speed=speed * slow * SIN_HALF * 0.45,
                max_start_speed=speed * slow * SIN_HALF, min_velocity=(speed * slow, low, 0.0),
                max_velocity=(speed, high, 0.0))


def grave_strike_windup():
    """1.5 s: two lines of candle light race out along the edges of the cone and close it along its front. Cold cracks
    crawl over the floor between them, pebbles start to jump, dust rises, the lines burn brighter before the blow."""
    pebbles = fx.chips("Windup Pebbles", 0.055, 44, STONE, 0.0, lifetime=0.42, simulation_space=hpar.SIM_LOCAL,
                       shape=hpar.SHAPE_CYLINDER, shape_extents=(CONE_DISC * 0.5, 0.0, CONE_DISC),
                       offset=(CONE_MIDDLE, 0.03, 0.0), min_velocity=(-0.2, 0.9, -0.2), max_velocity=(0.2, 1.9, 0.2))
    emitters = [
        fx.once(fx.dust("Windup Dust", 1.5, 1.0, STONE_DUST, 0.20, lifetime=1.2,
                        shape_extents=(CONE_DISC * 0.5, 0.1, CONE_DISC), offset=(CONE_MIDDLE, 0.25, 0.0),
                        min_velocity=(-0.1, 0.02, -0.1), max_velocity=(0.1, 0.25, 0.1)), 20, delay=0.25, spread=1.0),
        fx.once(fx.threads("Windup Cracks", 0.055, 1.0, GRAVE_LIGHT, 0.85, 1.0, 0.0, 0.0, 0.0, 0.8,
                           end_colour=GRAVE_LINE, offset=(0.0, 0.07, 0.0), noise_amplitude=26.0, noise_frequency=4.0,
                           trail_segments=56, **fan(1.8, reach=1.1)), 46, spread=1.2),
        fx.once(pebbles, 44, delay=0.55, spread=0.9),
    ]
    for side, label in ((1, "L"), (-1, "R")):
        emitters += [edge_threads("Edge Soot " + label, side, 0.30, 12, SOOT, SOOT, 0.75, 0.0, 1.4, 0.60, 0.25,
                                  fx.BLOOD),
                     edge_threads("Edge " + label, side, 0.10, 26, WAX_HOT, WAX_GOLD, 0.75, 0.0, 1.4, 0.45),
                     edge_threads("Edge Surge " + label, side, 0.16, 14, WAX_HOT, WAX_HOT, 0.55, 0.9, 0.55, 0.38),
                     front_threads("Front " + label, side, 0.10, 20, WAX_HOT, WAX_GOLD, 0.62, 0.42, 1.0, 0.45)]
    return ParticleSystem(emitters=emitters)


def grave_strike_impact():
    """The blow, 1.2 s: a flash where the blade meets the stone, cold cracks shoot through the whole cone, a front of
    dust rolls out to its end with chips of stone in front of it, embers fall behind."""
    at_blade = (1.4, 0.35, 0.0)
    return ParticleSystem(emitters=[
        fx.once(fx.dust("Strike Dust", 2.4, 1.0, STONE_DUST, 0.55, lifetime=1.3, simulation_space=hpar.SIM_LOCAL,
                        offset=(0.0, 0.4, 0.0), **fan(2.6, 0.1, 1.2)), 46),
        edge_threads("Strike Edge L", 1, 0.13, 7, GRAVE_LIGHT, GRAVE_LINE, 0.38, 0.0, 0.10, 0.30),
        edge_threads("Strike Edge R", -1, 0.13, 7, GRAVE_LIGHT, GRAVE_LINE, 0.38, 0.0, 0.10, 0.30),
        fx.once(fx.threads("Strike Cracks", 0.075, 1.0, GRAVE_LIGHT, 1.0, 0.75, 0.0, 0.0, 0.0, 0.7,
                           end_colour=GRAVE_LINE, offset=(0.0, 0.07, 0.0), noise_amplitude=80.0, noise_frequency=4.0,
                           trail_segments=60, **fan(5.0)), 34),
        fx.flash("Strike Light", 3.4, GRAVE_LIGHT, 0.8, 0.32, offset=at_blade),
        fx.glare("Strike Glare", 1.7, WAX_HOT, 0.9, 0.14, offset=at_blade),
        fx.chips("Strike Chips", 0.10, 46, STONE, 0.0, lifetime=0.9, offset=(0.3, 0.1, 0.0),
                 **fan(1.6, 1.5, 6.5, 1.1, 0.5)),
        fx.once(fx.embers("Strike Embers", 0.035, WAX_HOT, 1.0, 0.75, 0.0, trail=0.08, end_colour=WAX_GOLD,
                          offset=(0.3, 0.2, 0.0), gravity=(0.0, -9.0, 0.0), **fan(1.8, 1.0, 5.5, 1.1, 0.5)), 26),
    ])


# --- Last Vigil ------------------------------------------------------------------------------

def last_vigil_cast():
    """2 s: circles close in on the graves around the caster three times, souls climb out of the floor, and the last
    candles of the vigil hang in the air, one after the other going out."""
    pulses = hc.beats(hc.wave("Vigil Circle", 3.0, 2.16, GRAVE_LINE, 0.8, 0.7, end_colour=GRAVE_LIGHT, growth=0.5,
                              hold=0.5), (0.0, 0.7, 1.4))
    return ParticleSystem(emitters=[
        fx.once(hc.ground_mist("Vigil Grave Mist", 1.7, 1.0, GRAVE_MIST, 0.20, 1.3, 2.4), 22, spread=1.7),
        pulses,
        fx.once(fx.spirits("Vigil Souls", 0.26, 1.0, GRAVE_LINE, 0.34, 1.3, 1.5, 0.15, rise=1.9, trail_segments=40,
                           shape_extents=(1.5, 0.15, 1.7)), 15, spread=1.6),
        fx.once(fx.threads("Vigil Soul Threads", 0.03, 1.0, GRAVE_LIGHT, 1.0, 1.2, 1.5, 0.15, 0.6, 0.6,
                           end_colour=GRAVE_LINE, shape_extents=(1.5, 0.15, 1.7), min_velocity=(-0.1, 1.2, -0.1),
                           max_velocity=(0.1, 2.4, 0.1), noise_amplitude=3.4, noise_frequency=1.3, drag=0.5), 26,
                spread=1.65),
        fx.once(candles("Vigil Candles", 0.17, 1.0, 1.2, lifetime=0.8, height=0.35, shape_extents=(1.25, 1.5, 0.7),
                        orbital_speed=0.4), 22, spread=1.7),
        fx.once(hc.smoke_strands("Vigil Wick Smoke", 0.08, 1.0, WICK_SMOKE, 0.30, 1.1, 1.25, 1.4, rise=0.6), 9,
                delay=0.35, spread=1.4),
    ])


def last_vigil_release():
    """1.5 s: the graves open. A front runs out to 5.6, souls are thrown up and out on winding paths, the candles are
    blown out in a rain of embers."""
    return ParticleSystem(emitters=[
        fx.flash("Raise Light", 4.0, GRAVE_LINE, 0.8, 0.35, lift=1.1),
        hc.wave("Raise Front", 0.5, 5.6, GRAVE_LIGHT, 1.0, 0.6, growth=0.35, hold=0.75, end_colour=GRAVE_LINE, count=2,
                spacing=0.07),
        fx.once(hc.ground_mist("Raise Mist", 1.9, 1.0, GRAVE_MIST, 0.22, 1.2, 0.8, min_start_speed=1.0,
                               max_start_speed=8.0, drag=2.4), 24),
        fx.once(fx.spirits("Raise Souls", 0.30, 1.0, GRAVE_LINE, 0.42, 1.1, 0.5, 0.4, rise=5.0, trail_segments=40,
                           min_start_speed=1.5, max_start_speed=6.0, drag=1.9, noise_amplitude=6.0), 16, spread=0.08),
        fx.once(fx.threads("Raise Soul Threads", 0.034, 1.0, GRAVE_LIGHT, 1.0, 1.05, 0.4, 0.5, 1.0, 0.42,
                           end_colour=GRAVE_LINE, min_start_speed=2.0, max_start_speed=8.0,
                           min_velocity=(0.0, 1.5, 0.0),
                           max_velocity=(0.0, 6.0, 0.0), drag=2.0, noise_amplitude=8.0, noise_frequency=1.2), 32,
                spread=0.06),
        fx.once(fx.embers("Raise Embers", 0.028, WAX_HOT, 1.0, 0.9, 4.5, end_colour=WAX_GOLD, offset=(0.0, 1.0, 0.0),
                          gravity=(0.0, -3.0, 0.0)), 18),
        fx.once(fx.sparks("Raise Motes", 0.024, GRAVE_LIGHT, 1.0, 1.4, 1.3, 0.5, simulation_space=hpar.SIM_WORLD,
                          shape_extents=(1.3, 0.5, 2.2), min_velocity=(-0.1, 0.5, -0.1), max_velocity=(0.1, 1.6, 0.1)),
                26,
                delay=0.1, spread=0.5),
    ])


# --- Guttering Candle ------------------------------------------------------------------------

def candle_ground():
    """2.0 s warning, radius 3.5: a ring of small flames on a thin golden line. Lines close in on it four times, faster
    and faster, threads of wax light run along it, embers rise from the floor and the light grows until it bursts."""
    r = CANDLE_RADIUS
    growing = color_curve((0.0, rgba(WAX_GOLD, 0.0)), (0.35, rgba(WAX_GOLD, 0.06)), (0.90, rgba(WAX_GOLD, 0.24)),
                          (1.0, rgba(WAX_GOLD, 0.0)))
    pulses = hc.beats(hc.wave("Closing Lines", r * 1.18, r, WAX_GOLD, 0.55, 0.5, growth=0.6, hold=0.8,
                              end_colour=WAX_HOT), (0.0, 0.55, 1.0, 1.35))
    return ParticleSystem(emitters=[
        fx.once(fx.halo("Candle Glow", 3.6 * r, 1.0, WAX_GOLD, 0.3, 2.05, offset=(0.0, 0.15, 0.0), min_lifetime=2.05,
                        shape=hpar.SHAPE_POINT, render_mode=hpar.RENDER_HORIZONTAL, color_over_lifetime=growing), 1),
        fx.once(hc.groove("Candle Soot", r, SOOT, 1.0, speed=3.6), 40, spread=0.70),
        hc.ring("Candle Rim", r, WAX_GOLD, 0.8, 2.1, lines=2, swell=0.93, fade_in=0.04, fade_out=0.93,
                end_colour=WAX_HOT),
        pulses,
        fx.once(hc.runners("Candle Runners", r, 0.07, 1.0, WAX_HOT, 1.0, 0.95, 3.4, 0.45, end_colour=WAX_GOLD), 26,
                spread=1.35),
        fx.once(candles("Rim Candles", 0.46, 1.0, r, lifetime=0.55), 125, spread=1.75),
        fx.once(hc.smoke_strands("Candle Smoke", 0.09, 1.0, WICK_SMOKE, 0.28, 1.2, r, 0.1, rise=0.9), 14, delay=0.25,
                spread=1.2),
        fx.once(fx.embers("Candle Embers", 0.034, WAX_HOT, 1.0, 1.0, 0.3, trail=0.14, end_colour=WAX_GOLD,
                          shape=hpar.SHAPE_CYLINDER, shape_extents=(r * 0.5, 0.1, r), gravity=(0.0, 1.8, 0.0),
                          noise_amplitude=4.0), 34, spread=1.5),
    ])


def candle_flare():
    """The candles flare up, 1.5 s, radius 3.5: flames shoot up from the whole floor at once, wax is thrown about, a
    front runs over the edge to 5.0, embers rain, smoke follows."""
    r = CANDLE_RADIUS
    whole = dict(shape=hpar.SHAPE_CYLINDER, simulation_space=hpar.SIM_WORLD)
    return ParticleSystem(emitters=[
        fx.once(fx.smoke("Flare Smoke", 1.7, 1.0, WICK_SMOKE, 0.34, 1.3, shape_extents=(r * 0.5, 1.4, r * 0.9),
                         offset=(0.0, 1.0, 0.0), min_velocity=(-0.2, 0.5, -0.2), max_velocity=(0.2, 1.4, 0.2)), 16,
                delay=0.32, spread=0.25),
        hc.wave("Flare Front", r * 0.9, 1.44 * r, WAX_HOT, 0.8, 0.55, growth=0.35, hold=0.70, end_colour=WAX_EDGE,
                count=2, spacing=0.06),
        fx.flash("Flare Light", 7.0, WAX_GOLD, 0.9, 0.4, lift=1.2),
        fx.once(fx.flames("Flare Flames", 0.85, 1.0, wax_ramp(0.95), 0.62, shape_extents=(r * 0.52, 0.3, r * 0.96),
                          offset=(0.0, 0.3, 0.0), min_velocity=(-0.3, 0.3, -0.3), max_velocity=(0.3, 6.5, 0.3),
                          drag=2.6, render_mode=hpar.RENDER_STRETCHED, length_scale=1.7, noise_amplitude=3.0,
                          **whole), 72, spread=0.26),
        fx.once(fx.flames("Flare Licks", 0.45, 1.0, wax_ramp(1.0), 0.45, shape_extents=(r * 0.55, 0.0, r * 0.9),
                          offset=(0.0, 0.2, 0.0), min_velocity=(-0.2, 0.1, -0.2), max_velocity=(0.2, 1.8, 0.2),
                          drag=1.0, render_mode=hpar.RENDER_STRETCHED, length_scale=1.6, noise_amplitude=3.0,
                          **whole), 60, spread=0.5),
        fx.once(hc.strings("Flare Wax", 0.07, 1.0, WAX, 1.0, 0.8, r * 0.5, 0.1, 0.0, trail=0.10,
                           simulation_space=hpar.SIM_WORLD, shape_extents=(r * 0.5, 0.1, r),
                           min_velocity=(-1.5, 3.0, -1.5), max_velocity=(1.5, 7.5, 1.5), gravity=(0.0, -11.0, 0.0),
                           drag=0.4, trail_segments=8), 14, spread=0.1),
        fx.once(fx.embers("Flare Embers", 0.04, WAX_HOT, 1.0, 1.15, 1.5, end_colour=WAX_GOLD, shape=hpar.SHAPE_CYLINDER,
                          shape_extents=(r * 0.5, 0.2, r), min_velocity=(-1.0, 3.0, -1.0),
                          max_velocity=(1.0, 10.0, 1.0), gravity=(0.0, -8.0, 0.0), drag=0.9), 40, spread=0.12),
    ])


def candle_burn():
    """On a target that stands in the flames, 0.8 s, up to once a second: small flames lick up the legs, a few embers
    and drops of wax jump off, one thread of smoke."""
    body = dict(shape=hpar.SHAPE_CYLINDER)
    return ParticleSystem(emitters=[
        fx.flash("Burn Light", 1.7, WAX_GOLD, 0.6, 0.25, lift=0.8),
        fx.once(fx.flames("Burn Flames", 0.34, 1.0, wax_ramp(0.9), 0.48, shape_extents=(0.28, 0.9, 0.12),
                          offset=(0.0, 0.1, 0.0), min_velocity=(-0.1, 0.6, -0.1), max_velocity=(0.1, 2.0, 0.1), **body),
                20,
                spread=0.18),
        fx.once(fx.embers("Burn Embers", 0.024, WAX_HOT, 1.0, 0.7, 1.6, end_colour=WAX_GOLD,
                          shape_extents=(0.3, 1.1, 0.1),
                          min_velocity=(-0.2, 0.8, -0.2), max_velocity=(0.2, 2.8, 0.2), gravity=(0.0, -4.0, 0.0),
                          **body), 14),
        fx.once(hc.strings("Burn Wax", 0.035, 1.0, WAX, 1.0, 0.5, 0.25, 0.7, 0.0, trail=0.07,
                           simulation_space=hpar.SIM_WORLD,
                           min_start_speed=0.5, max_start_speed=1.6, min_velocity=(0.0, 0.6, 0.0),
                           max_velocity=(0.0, 2.2, 0.0), gravity=(0.0, -9.0, 0.0), trail_segments=8), 8),
        fx.once(hc.smoke_strands("Burn Smoke", 0.10, 1.0, WICK_SMOKE, 0.26, 0.6, 0.2, 1.0, rise=1.5, trail=0.5), 4,
                delay=0.12, spread=0.08),
    ])


EFFECTS = [
    (grave_strike_windup, "Oswin_GraveStrikeWindup.hpar"),
    (grave_strike_impact, "Oswin_GraveStrikeImpact.hpar"),
    (last_vigil_cast, "Oswin_LastVigilCast.hpar"),
    (last_vigil_release, "Oswin_LastVigilRelease.hpar"),
    (candle_ground, "Oswin_CandleGround.hpar"),
    (candle_flare, "Oswin_CandleFlare.hpar"),
    (candle_burn, "Oswin_CandleBurn.hpar"),
]


if __name__ == "__main__":
    hc.main(EFFECTS)
