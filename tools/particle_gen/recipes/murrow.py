# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Murrow, Queen of the Gale (unit 232): the rare world boss on the Gale Eyrie above Briarwatch.

    Murrow_TalonsWindup.hpar      caster (feet)   1.5 s     casting; cone of 100 deg x 12 on local +X
    Murrow_TalonsRake.hpar        caster (feet)   one-shot  the rake through the cone
    Murrow_WingbeatWindup.hpar    caster (feet)   2.0 s     casting; air drawn in to the wings, rim at 12
    Murrow_WingbeatNova.hpar      caster (feet)   one-shot  the beat, out to 12
    Murrow_DowndraftGround.hpar   ground          2.0 s     warning; turning air, rim at 4
    Murrow_DowndraftBurst.hpar    ground          one-shot  the column comes down
    Murrow_DowndraftHit.hpar      target          one-shot  hit on a player

The idea: wind made visible. Long hairlines are the air, dust shows how it presses on the ground, dark feathers are
the bird. Nothing is a solid coloured disc.

These are boss mechanics, so the edge of every area is drawn exactly, without drag that depends on the frame rate:

* a rim is a ring sprite (its line lies at ``RING_LINE`` of its size) with threads that circle on the same radius,
* the edges of the cone are threads at constant speed that end at its reach,
* the arc at the front of the cone is a throw: launched at one corner of the cone and pulled back by a constant force
  it draws a parabola through both corners and the middle, which stays within 0.15 units of the arc.

The boss is a crow at scale 13, and an effect on a unit inherits the scale of its scene node. Everything here is
authored at real size; ``fit`` divides what the engine multiplies again.
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import hpar
from hpar import Burst, ParticleSystem, color_curve, float_curve

BOSS_SCALE = 13.0
CONE_HALF = math.radians(50.0)
CONE_REACH = 12.0
CONE_INSCRIBED = math.sin(CONE_HALF) / (1.0 + math.sin(CONE_HALF))  # largest circle in the cone, share of its reach
NOVA_RADIUS = 12.0
DOWNDRAFT_RADIUS = 4.0
RING_LINE = 0.4           # radius of the line of the ring sprite as a share of its size
FRAME = 1.0 / 60.0

WHITE = (0.94, 0.98, 1.00)
SKY = (0.66, 0.80, 0.94)
DEEP = (0.42, 0.56, 0.74)
SHADOW = (0.10, 0.12, 0.16)
PLUMAGE = (0.27, 0.23, 0.21)
DUST = (0.60, 0.58, 0.55)
STONE = (0.55, 0.52, 0.47)

FLAT = (0.0, 0.0, 0.0)
# A flat disc whose particles are thrown outwards along the ground.
DISC = dict(shape=hpar.SHAPE_CONE)


def fit(system, scale=BOSS_SCALE):
    """Undoes the scale of the unit the effect hangs on. The engine scales places and speeds (a local emitter for as
    long as it lives, a world emitter when a particle spawns), but neither sprites nor the width of ribbons."""
    def div(vector):
        return tuple(value / scale for value in vector)

    for emitter in system.emitters:
        emitter.shape_extents, emitter.offset = div(emitter.shape_extents), div(emitter.offset)
        emitter.min_velocity, emitter.max_velocity = div(emitter.min_velocity), div(emitter.max_velocity)
        emitter.min_start_speed /= scale
        emitter.max_start_speed /= scale
        if emitter.simulation_space == hpar.SIM_LOCAL:
            emitter.gravity = div(emitter.gravity)
            emitter.radial_acceleration /= scale
            # Turbulence is looked up by place, so its pattern has to shrink along.
            emitter.noise_amplitude /= scale
            emitter.noise_frequency *= scale
    return system


# --- Pieces -------------------------------------------------------------------------------------

def held(colour, alpha, end_colour=None, rise=0.08, fall=0.9):
    """Comes up quickly, stays, and goes at the very end: the colour curve of everything that marks an edge."""
    end_colour = end_colour or colour
    return color_curve((0.0, colour + (0.0,)), (rise, colour + (alpha,)), (fall, end_colour + (alpha,)),
                       (1.0, end_colour + (0.0,)))


def streaming(emitter, duration, delay=0.0):
    """Turns a loop into a one-shot that spawns for ``duration`` seconds."""
    emitter.loop = False
    emitter.start_delay = delay
    emitter.duration = duration
    emitter.max_particles = int(emitter.spawn_rate * emitter.max_lifetime * 1.3) + 4
    return emitter


def rim_line(name, radius, lifetime, rise, spin):
    """The ring on the ground that marks the reach of an area for ``lifetime`` seconds and gets brighter. Any more alpha
    and the lines of the picture run together into a band."""
    ring = fx.sigil(name, radius / RING_LINE, SKY, 1.0, lifetime, spin=spin, material=fx.RING)
    ring.size_over_life = float_curve((0.0, 1.0), (1.0, 1.0))
    ring.color_over_lifetime = color_curve((0.0, SKY + (0.0,)), (rise, SKY + (0.5,)), (0.92, WHITE + (0.75,)),
                                           (1.0, WHITE + (0.0,)))
    return ring


def rim_threads(name, radius, lifetime, count, width, turn, trail):
    """Hairlines of wind that circle exactly on the rim."""
    return fx.once(fx.threads(name, width, 1.0, SKY, 1.0, lifetime, radius, 0.22, turn, trail,
                              shape_extents=(radius, 0.22, 0.0), min_lifetime=lifetime * 0.97, min_velocity=FLAT,
                              max_velocity=(0.0, 0.05, 0.0), noise_amplitude=0.0, trail_segments=32,
                              color_over_lifetime=held(SKY, 1.0, WHITE)), count)


def wave(name, radius, colour, alpha, lifetime, growth, delay=0.0):
    """A front that runs out over the ground. ``growth`` is its radius over its life as a share of ``radius``."""
    emitter = fx.ground_front(name, 1.0, 2.0, colour, alpha, lifetime, delay)
    emitter.min_start_size = emitter.max_start_size = radius / RING_LINE
    emitter.size_over_life = float_curve(*growth)
    return emitter


def plumes(name, count, size, lifetime, speed, lift, **overrides):
    """Dark feathers torn loose. They tumble, sail and sink."""
    params = dict(simulation_space=hpar.SIM_WORLD, shape_extents=(0.0, 0.0, 1.0), min_start_speed=speed * 0.3,
                  max_start_speed=speed, min_velocity=(0.0, lift * 0.3, 0.0), max_velocity=(0.0, lift, 0.0),
                  gravity=(0.0, -1.1, 0.0), drag=1.7, noise_amplitude=2.4, noise_frequency=0.8, **DISC)
    params.update(overrides)
    return fx.once(fx.feathers(name, size, PLUMAGE, 1.0, lifetime, 0.0, 0.0, **params), count)


def curling(name, width, colour, count, start, speed, turn, lifetime=0.7, drag=2.6, delay=0.0):
    """Gusts that race outwards over the ground from anywhere within ``start`` and bend on their way."""
    return fx.once(fx.embers(name, width, colour, 1.0, lifetime, speed, trail=0.2, end_colour=DEEP,
                             simulation_space=hpar.SIM_LOCAL, gravity=FLAT, drag=drag, orbital_speed=turn,
                             shape_extents=(0.0, 0.0, start), min_velocity=(0.0, 0.2, 0.0), max_velocity=(0.0, 2.6, 0.0),
                             noise_amplitude=6.0, noise_frequency=0.4, trail_segments=16, **DISC), count, delay, 0.1)


def corner_throw(radius, sweep):
    """Start, speed and force of a throw that draws the arc of the cone at ``radius`` within ``sweep`` seconds."""
    x, z = radius * math.cos(CONE_HALF), radius * math.sin(CONE_HALF)
    sagitta = radius - x
    force = 8.0 * sagitta / sweep ** 2
    # Half a frame of the force makes up for the engine's step by step motion.
    return (x, z), (4.0 * sagitta / sweep + 0.5 * force * FRAME, 2.0 * z / sweep), force


def arc(emitter, radius, sweep, side, height=0.12, drop=0.0):
    """Sends ribbons along the arc of the cone at ``radius``, starting at the corner on ``side`` (+1 or -1)."""
    (x, z), (speed_x, speed_z), force = corner_throw(radius, sweep)
    emitter.simulation_space = hpar.SIM_LOCAL
    emitter.shape, emitter.shape_extents = hpar.SHAPE_POINT, FLAT
    emitter.offset = (x, height, side * z)
    emitter.min_velocity = emitter.max_velocity = (speed_x, -drop / sweep, -side * speed_z)
    emitter.gravity = (-force, 0.0, 0.0)
    emitter.drag = emitter.noise_amplitude = emitter.orbital_speed = 0.0
    emitter.min_start_speed = emitter.max_start_speed = 0.0
    emitter.min_lifetime = emitter.max_lifetime = sweep
    return emitter


def in_cone(emitter, speed, share=1.0):
    """Throws particles out along the ground so that they fan out inside the cone: a push along +X plus a kick in any
    direction that is smaller by the sine of the cone's half angle."""
    kick = speed * math.sin(CONE_HALF) * share
    low, high = emitter.min_velocity, emitter.max_velocity
    emitter.simulation_space = hpar.SIM_WORLD
    emitter.shape, emitter.shape_extents = hpar.SHAPE_CONE, (0.0, 0.0, 0.05)
    emitter.min_velocity, emitter.max_velocity = (speed, low[1], 0.0), (speed, high[1], 0.0)
    emitter.min_start_speed, emitter.max_start_speed = kick * 0.15, kick
    return emitter


def rushing(emitter, forward):
    """Lets a stream come up all over the cone and rush ``forward`` units towards its front."""
    # The largest circle that touches both edges and still leaves room for the way ahead.
    middle = (CONE_REACH - forward) / (1.0 + math.sin(CONE_HALF))
    low, high, speed = emitter.min_velocity, emitter.max_velocity, forward / emitter.max_lifetime
    emitter.shape, emitter.shape_extents = hpar.SHAPE_CONE, (0.0, 0.0, middle * math.sin(CONE_HALF))
    emitter.offset = (middle, emitter.offset[1], 0.0)
    emitter.min_velocity, emitter.max_velocity = (speed * 0.7, low[1], 0.0), (speed, high[1], 0.0)
    return emitter


def torn_along(emitter, across):
    """Lets a burst come out of the ground all over the cone and fly the way the talons go, from +Z to -Z."""
    low, high = emitter.min_velocity, emitter.max_velocity
    emitter.simulation_space = hpar.SIM_WORLD
    emitter.shape, emitter.shape_extents = hpar.SHAPE_CONE, (0.0, 0.0, CONE_REACH * CONE_INSCRIBED * 0.95)
    emitter.offset = (CONE_REACH * (1.0 - CONE_INSCRIBED), 0.15, 0.8)
    emitter.min_velocity, emitter.max_velocity = (-0.5, low[1], -across), (2.0, high[1], -across * 0.35)
    emitter.min_start_speed, emitter.max_start_speed = 0.0, 0.8
    return emitter


def parked(distance, drag):
    """Launch speed that comes to rest ``distance`` away under ``drag``."""
    return distance * drag / (1.0 - drag * FRAME)


# --- Rending Talons -------------------------------------------------------------------------------

def talons_windup():
    """The cone draws itself on the ground: hairlines race out along both edges, then the front closes from both
    corners, and wind and dust rush forward between them. The edges thicken in the last half second."""
    cast, reach_time, closing, sweep = 1.5, 0.7, 0.47, 0.75
    speed = CONE_REACH / reach_time

    def edge(name, side):
        velocity = (speed * math.cos(CONE_HALF), 0.02, side * speed * math.sin(CONE_HALF))
        emitter = streaming(fx.threads(name, 0.13, 30.0, WHITE, 1.0, reach_time, 0.0, 0.0, 0.0, 0.32, shape=hpar.SHAPE_POINT,
                                       min_lifetime=reach_time * 0.93, offset=(0.0, 0.12, 0.0), min_velocity=velocity,
                                       max_velocity=velocity, noise_amplitude=0.0, drag=0.0,
                                       color_over_lifetime=held(WHITE, 1.0, SKY, 0.08, 0.8)), cast)
        emitter.bursts = [Burst(0.85 + 0.05 * step, 2) for step in range(13)]
        emitter.max_particles += 26
        return emitter

    def front(name, side):
        # Its particles live shorter than it has to stand after the cast, so it spawns a little longer.
        return arc(streaming(fx.threads(name, 0.13, 30.0, SKY, 1.0, sweep, 0.0, 0.0, 0.0, 0.26,
                                        color_over_lifetime=held(SKY, 0.9, WHITE, 0.06, 0.93)), 1.4, closing),
                   CONE_REACH, sweep, side)

    wind = streaming(rushing(fx.threads("Cone Wind", 0.07, 60.0, SKY, 0.7, 0.6, 0.0, 0.0, 0.0, 0.26, end_colour=DEEP,
                                        min_velocity=FLAT, max_velocity=(0.0, 0.3, 0.0), offset=(0.0, 0.15, 0.0),
                                        noise_amplitude=3.0, noise_frequency=0.4, drag=0.0), 4.0), cast)
    dust = streaming(rushing(fx.dust("Cone Dust", 2.4, 34.0, DUST, 0.15, 1.0, offset=(0.0, 0.25, 0.0), noise_amplitude=0.0,
                                     drag=0.0, min_velocity=FLAT, max_velocity=(0.0, 0.3, 0.0)), 2.5), cast)
    return fit(ParticleSystem(emitters=[
        dust, wind, front("Front L", 1), front("Front R", -1), edge("Edge L", 1), edge("Edge R", -1),
    ]))


def talons_rake():
    """Four talons rip through the cone from one side to the other: parallel hairline cuts that come down from above.
    Blood, stone and wind fly the same way behind them, torn dust rolls after and a few feathers sink."""
    def talon(name, radius, delay):
        emitter = fx.once(fx.threads(name, 0.34, 1.0, WHITE, 1.0, 0.26, 0.0, 0.0, 0.0, 0.24, trail_segments=24,
                                     color_over_lifetime=color_curve(
                                         (0.0, WHITE + (0.0,)), (0.08, WHITE + (1.0,)), (0.7, SKY + (1.0,)),
                                         (1.0, DEEP + (0.0,)))), 2, delay)
        arc(emitter, radius, 0.26, 1, 1.5, 1.2)
        # A bundle of strokes that follow each other, so that the cut stands for a moment.
        emitter.shape, emitter.shape_extents = hpar.SHAPE_BOX, (0.35, 0.3, 0.35)
        emitter.bursts = [Burst(0.0, 2), Burst(0.05, 1), Burst(0.11, 1)]
        emitter.duration, emitter.max_particles = 0.15, 5
        return emitter

    middle = parked(CONE_REACH / (1.0 + math.sin(CONE_HALF)), 3.0) * 0.98
    torn = in_cone(fx.once(fx.dust("Torn Ground", 2.3, 1.0, DUST, 0.26, 1.3, drag=3.0, noise_amplitude=0.8,
                                   noise_frequency=0.7, min_velocity=(0.0, 0.4, 0.0), max_velocity=(0.0, 2.4, 0.0)), 46),
                   middle)
    stones = torn_along(fx.chips("Stone Chips", 0.17, 34, STONE, 1.0, 0.9, 0.06, gravity=(0.0, -12.0, 0.0), drag=0.8,
                                 min_velocity=(0.0, 2.5, 0.0), max_velocity=(0.0, 7.0, 0.0)), 6.0)
    blood = torn_along(fx.blood("Blood", 28, 1.0, 0.16, 0.65, drag=0.8, trail=0.16, delay=0.08,
                                min_velocity=(0.0, 1.5, 0.0), max_velocity=(0.0, 5.0, 0.0)), 12.0)
    gust = torn_along(fx.once(fx.embers("Talon Wind", 0.06, SKY, 0.9, 0.42, 1.0, trail=0.16, end_colour=DEEP, gravity=FLAT,
                                        drag=2.0, noise_amplitude=4.0, noise_frequency=0.5, trail_segments=16,
                                        min_velocity=(0.0, 0.1, 0.0), max_velocity=(0.0, 1.6, 0.0)), 34, 0.04, 0.12), 20.0)
    loose = in_cone(plumes("Loose Feathers", 12, 0.5, 2.3, 1.0, 5.0), 7.0, 0.95)
    return fit(ParticleSystem(emitters=[
        torn, talon("Talon 1", 11.4, 0.0), talon("Talon 2", 9.0, 0.015), talon("Talon 3", 6.6, 0.03),
        talon("Talon 4", 4.2, 0.045), gust, stones, blood, loose,
    ]))


# --- Wingbeat -------------------------------------------------------------------------------------

def wingbeat_windup():
    """The air is drawn in over the ground towards the wings while a ring of hairlines stands at the reach of the
    beat; it gets brighter until the wings come down."""
    cast = 2.0
    drawn = streaming(fx.embers("Drawn Air", 0.085, SKY, 0.9, 0.75, 1.0, rate=75.0, trail=0.3, end_colour=WHITE,
                                simulation_space=hpar.SIM_LOCAL, shape_extents=(0.0, 0.0, NOVA_RADIUS),
                                min_start_speed=-13.0, max_start_speed=-9.0, min_velocity=(0.0, 0.3, 0.0),
                                max_velocity=(0.0, 1.8, 0.0), gravity=FLAT, drag=0.8, orbital_speed=0.7,
                                noise_amplitude=2.0, noise_frequency=0.4, trail_segments=24, **DISC), 1.7)
    dust = streaming(fx.dust("Drawn Dust", 2.4, 30.0, DUST, 0.17, 1.2, shape_extents=(0.0, 0.0, NOVA_RADIUS * 0.9),
                             min_start_speed=-6.0, max_start_speed=-3.5, min_velocity=(0.0, 0.2, 0.0),
                             max_velocity=(0.0, 0.7, 0.0), drag=0.9, orbital_speed=0.6, **DISC), 1.6)
    lifted = plumes("Lifted Feathers", 9, 0.5, 1.9, 1.5, 1.6, shape_extents=(0.0, 0.0, 6.0), gravity=(0.0, 0.5, 0.0),
                    simulation_space=hpar.SIM_LOCAL, orbital_speed=0.8)
    return fit(ParticleSystem(emitters=[
        rim_line("Reach", NOVA_RADIUS, cast, 0.12, 0.04), dust, drawn,
        rim_threads("Reach Wind", NOVA_RADIUS, cast, 60, 0.13, 0.42, 0.55), lifted,
    ]))


def wingbeat_nova():
    """The wings come down: two thin fronts run out to the reach, gusts race along the ground behind them, a wall of
    dust rolls to the edge and feathers whirl up."""
    growth = ((0.0, 0.08), (0.35, 0.8), (1.0, 1.08))
    edge = parked(NOVA_RADIUS, 3.2)
    wall = fx.once(fx.dust("Dust Wall", 2.9, 1.0, DUST, 0.26, 1.4, simulation_space=hpar.SIM_WORLD,
                           shape_extents=(0.0, 0.0, 0.8), min_start_speed=edge * 0.8, max_start_speed=edge, drag=3.2,
                           min_velocity=(0.0, 0.4, 0.0), max_velocity=(0.0, 2.8, 0.0), noise_amplitude=0.6, **DISC), 76)
    air = fx.once(fx.mist("Pressed Air", 3.0, 1.0, SKY, 0.09, 1.0, simulation_space=hpar.SIM_WORLD,
                          shape_extents=(0.0, 0.0, 0.8), min_start_speed=edge * 0.35, max_start_speed=edge * 0.95, drag=3.2,
                          min_velocity=(0.0, 0.2, 0.0), max_velocity=(0.0, 1.4, 0.0), **DISC), 44)
    # Two streams that bend against each other. Straight, they would be the rays of a star.
    gusts = [curling("Gust L", 0.10, WHITE, 44, 2.5, 34.0, 1.5), curling("Gust R", 0.07, SKY, 44, 2.5, 30.0, -1.1)]
    return fit(ParticleSystem(emitters=[
        wave("Beat Front", NOVA_RADIUS, WHITE, 0.8, 0.6, growth),
        wave("Beat Echo", NOVA_RADIUS, DEEP, 0.7, 0.6, growth, 0.10),
        wall, air, *gusts, plumes("Feathers", 32, 0.6, 2.4, 17.0, 7.0),
        fx.flash("Beat Light", 9.0, SKY, 0.45, 0.3, lift=2.0),
    ]))


# --- Downdraft ------------------------------------------------------------------------------------

def downdraft_ground():
    """The warning on the ground: a ring of hairlines at the edge, air and dust that turn inside it ever denser, and
    torn shadow from what is coming down."""
    radius, warning = DOWNDRAFT_RADIUS, 2.0
    shade = fx.once(fx.smoke("Shade", 4.2, 1.0, SHADOW, 0.6, warning, shape=hpar.SHAPE_CYLINDER,
                             shape_extents=(1.3, 0.05, 1.6), min_lifetime=warning * 0.95, orbital_speed=0.9,
                             min_angular_velocity=-1.0, max_angular_velocity=-0.6, noise_amplitude=0.0,
                             offset=(0.0, 0.05, 0.0), render_mode=hpar.RENDER_HORIZONTAL,
                             size_over_life=float_curve((0.0, 0.85), (1.0, 1.0)),
                             color_over_lifetime=color_curve((0.0, SHADOW + (0.0,)), (0.2, SHADOW + (0.4,)),
                                                             (0.92, SHADOW + (0.65,)), (1.0, SHADOW + (0.0,)))), 9)
    air = streaming(fx.threads("Turning Air", 0.05, 42.0, SKY, 1.0, 0.75, 0.0, 0.0, 4.6, 0.32, end_colour=WHITE,
                               shape_extents=(0.0, 0.0, radius * 0.95), min_velocity=(0.0, 0.1, 0.0),
                               max_velocity=(0.0, 1.4, 0.0), radial_acceleration=-1.0, noise_amplitude=0.6,
                               trail_segments=32, **DISC), 1.5)
    dust = streaming(fx.dust("Turning Dust", 1.5, 20.0, DUST, 0.2, 0.9, shape_extents=(0.0, 0.0, radius * 0.85),
                             min_velocity=(0.0, 0.1, 0.0), max_velocity=(0.0, 0.5, 0.0), orbital_speed=2.8, **DISC), 1.4)
    return ParticleSystem(emitters=[
        shade, rim_line("Rim", radius, warning, 0.08, 0.8), dust, air,
        rim_threads("Rim Wind", radius, warning, 26, 0.07, 1.5, 0.42),
    ])


def downdraft_burst():
    """The column comes down: hairlines and pale shafts slam into the ground, a front jumps out over the edge, dust and
    gusts are pressed outwards and feathers sink after."""
    radius = DOWNDRAFT_RADIUS
    column = fx.once(fx.threads("Falling Air", 0.09, 1.0, WHITE, 1.0, 0.24, 0.0, 0.0, 0.0, 0.12, end_colour=SKY,
                                shape=hpar.SHAPE_BOX, shape_extents=(radius, 9.0, radius),
                                offset=(0.0, 5.5, 0.0), min_velocity=(0.0, -46.0, 0.0), max_velocity=(0.0, -32.0, 0.0),
                                noise_amplitude=0.0, drag=0.0, trail_segments=12), 56, spread=0.12)
    edge = parked(radius * 1.25, 3.4)
    dust = fx.once(fx.dust("Slam Dust", 1.9, 1.0, DUST, 0.28, 1.2, simulation_space=hpar.SIM_WORLD,
                           shape_extents=(0.0, 0.0, 0.8), min_start_speed=edge * 0.4, max_start_speed=edge, drag=3.4,
                           min_velocity=(0.0, 0.5, 0.0), max_velocity=(0.0, 3.4, 0.0), **DISC), 44)
    gust = curling("Slam Gust", 0.055, SKY, 44, 2.0, 19.0, 2.6, 0.5, 4.2, 0.03)
    return ParticleSystem(emitters=[
        wave("Slam Front", radius, WHITE, 0.8, 0.5, ((0.0, 0.3), (0.35, 1.0), (1.0, 1.35))), dust,
        fx.once(fx.shafts("Pressure", 1.3, 9.0, 1.0, SKY, 0.32, 0.4, radius=1.5), 9, spread=0.06), column, gust,
        plumes("Feathers", 11, 0.34, 2.2, 7.0, 5.0),
    ])


def downdraft_hit():
    """On a player who stood under it: the wind tears down around the body, sprays off, draws a little blood and
    leaves a few small feathers."""
    chest = dict(offset=(0.0, 1.15, 0.0))
    return ParticleSystem(emitters=[
        fx.flash("Hit Light", 1.5, SKY, 0.5, 0.18, **chest), fx.slash("Wind Cuts", 1.5, WHITE, 0.95, 0.24, count=2, **chest),
        fx.once(fx.threads("Tearing Wind", 0.04, 1.0, WHITE, 1.0, 0.42, 0.5, 0.65, 9.0, 0.16, end_colour=DEEP,
                           offset=(0.0, 1.35, 0.0), min_velocity=(0.0, -3.4, 0.0), max_velocity=(0.0, -1.8, 0.0), drag=0.4,
                           trail_segments=32), 11, spread=0.06),
        fx.once(fx.embers("Hit Gust", 0.026, WHITE, 1.0, 0.4, 5.0, end_colour=DEEP, gravity=(0.0, -9.0, 0.0), drag=2.4,
                          noise_amplitude=9.0, noise_frequency=1.6, trail=0.08,
                          shape_extents=(0.35, 0.0, 0.0), **chest), 16),
        fx.blood("Blood", 7, 3.4, 0.06, 0.5, delay=0.03, **chest),
        plumes("Hit Feathers", 4, 0.2, 1.7, 2.2, 1.2, shape=hpar.SHAPE_SPHERE, shape_extents=(0.2, 0.0, 0.0), **chest),
    ])


EFFECTS = [
    (talons_windup, "Murrow_TalonsWindup.hpar"),
    (talons_rake, "Murrow_TalonsRake.hpar"),
    (wingbeat_windup, "Murrow_WingbeatWindup.hpar"),
    (wingbeat_nova, "Murrow_WingbeatNova.hpar"),
    (downdraft_ground, "Murrow_DowndraftGround.hpar"),
    (downdraft_burst, "Murrow_DowndraftBurst.hpar"),
    (downdraft_hit, "Murrow_DowndraftHit.hpar"),
]


def main():
    for build, filename in EFFECTS:
        fx.write(build(), "Murrow", filename)


if __name__ == "__main__":
    main()
