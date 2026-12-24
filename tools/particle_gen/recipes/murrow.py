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

Look: pale sky blue, white and slate feathers. Wind is drawn as dust, streaks and feathers that
turn, never as a solid coloured disc.

The boss is a crow at scale 8.5, and an effect on a unit inherits the scale of its scene node.
Everything here is authored at real size; ``fit`` divides what the engine multiplies again.
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import hollow_choir_oswin as ho
import hpar
from warrior_common import BEAM, GLOW, RING, ROOT, Burst, ParticleSystem, color_curve, float_curve, rgba

BOSS_SCALE = 8.5
CONE_HALF = math.radians(50.0)
CONE_REACH = 12.0
NOVA_RADIUS = 12.0
DOWNDRAFT_RADIUS = 4.0
RING_BAND = 0.62          # visible band of the ring sprite as a share of its quad

FEATHER = "Particles/Particle_Feather.hmi"
WHITE = (0.96, 0.99, 1.00)
SKY = (0.62, 0.83, 1.00)
DEEP = (0.30, 0.50, 0.78)
SLATE = (0.24, 0.27, 0.34)
DUST = (0.66, 0.64, 0.58)

OUT_DIR = os.path.join(ROOT, "data", "client", "Particles", "Murrow")
_e, _park, _fade, _wedge = ho._e, ho._park, ho._fade, ho._wedge_burst


def fit(system, scale=BOSS_SCALE):
    """Undo the scale of the unit the effect hangs on (particle_emitter.cpp: a local emitter is
    transformed as a whole, a world emitter only when a particle spawns)."""
    def div(v):
        return tuple(a / scale for a in v)
    for e in system.emitters:
        e.shape_extents = div(e.shape_extents)
        e.min_velocity, e.max_velocity = div(e.min_velocity), div(e.max_velocity)
        e.min_start_speed /= scale
        e.max_start_speed /= scale
        if e.simulation_space == hpar.SIM_LOCAL:
            e.min_start_size /= scale
            e.max_start_size /= scale
            e.gravity = div(e.gravity)
            e.radial_acceleration /= scale
            e.attractor_position = div(e.attractor_position)
            e.noise_amplitude /= scale
    return system


def _rim(name, radius, count, life, size, alpha, delay=0.0):
    """Small glows parked on a circle: the readable edge of an area."""
    drag = 6.0
    v = _park(radius, drag)
    return _e(name=name, bursts=[Burst(0.0, count)], start_delay=delay,
              shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.0, 0.3),
              min_start_speed=v * 0.985, max_start_speed=v * 1.0,
              min_velocity=(0.0, 0.05, 0.0), max_velocity=(0.0, 0.25, 0.0), drag=drag,
              min_lifetime=life * 0.97, max_lifetime=life,
              min_start_size=size * 0.8, max_start_size=size,
              size_over_life=float_curve((0.0, 0.7), (0.4, 1.0), (1.0, 1.1)),
              color_over_lifetime=color_curve(
                  (0.00, rgba(SKY, 0.0)), (0.16, rgba(SKY, 0.0)), (0.32, rgba(SKY, alpha * 0.7)),
                  (0.90, rgba(WHITE, alpha)), (1.00, rgba(WHITE, 0.0))))


def _streaks(name, count, colour, alpha, length=5.0, **kw):
    params = dict(name=name, simulation_space=hpar.SIM_WORLD, bursts=[Burst(0.0, count)],
                  min_lifetime=0.35, max_lifetime=0.7, min_start_size=0.10, max_start_size=0.20,
                  render_mode=hpar.RENDER_STRETCHED, length_scale=length, material_name=BEAM, drag=1.8,
                  size_over_life=float_curve((0.0, 1.0), (1.0, 0.4)),
                  color_over_lifetime=color_curve((0.0, rgba(WHITE, alpha)), (0.4, rgba(colour, alpha * 0.8)),
                                                  (1.0, rgba(colour, 0.0))))
    params.update(kw)
    return _e(**params)


def _feathers(name, count, **kw):
    params = dict(name=name, simulation_space=hpar.SIM_WORLD, bursts=[Burst(0.0, count)],
                  min_lifetime=1.2, max_lifetime=2.4, min_start_size=0.35, max_start_size=0.75,
                  min_angular_velocity=-3.5, max_angular_velocity=3.5, material_name=FEATHER,
                  gravity=(0.0, -1.1, 0.0), drag=1.7, noise_amplitude=2.4, noise_frequency=0.8,
                  size_over_life=float_curve((0.0, 0.8), (0.2, 1.0), (1.0, 0.9)),
                  color_over_lifetime=color_curve((0.0, rgba(SLATE, 0.0)), (0.08, rgba(SLATE, 0.95)),
                                                  (0.75, rgba(SLATE, 0.85)), (1.0, rgba(SLATE, 0.0))))
    params.update(kw)
    return _e(**params)


# ------------------------------------------------------------------------------ Rending Talons

def talons_windup():
    life, speed = 0.7, CONE_REACH / 0.7
    edges = []
    for side, label in ((+1, "L"), (-1, "R")):
        vx, vz = speed * math.cos(CONE_HALF), side * speed * math.sin(CONE_HALF)
        for late in (False, True):
            edges.append(_e(name=("Edge Surge " if late else "Edge ") + label,
                            start_delay=0.85 if late else 0.0, duration=0.65 if late else 1.5,
                            spawn_rate=46.0 if late else 38.0, min_lifetime=life * 0.93, max_lifetime=life,
                            min_velocity=(vx, 0.06, vz), max_velocity=(vx, 0.12, vz),
                            min_start_size=0.17, max_start_size=0.28 if late else 0.22,
                            render_mode=hpar.RENDER_STRETCHED, length_scale=5.0, material_name=BEAM,
                            color_over_lifetime=color_curve(
                                (0.0, rgba(WHITE, 0.0)), (0.08, rgba(WHITE, 1.0)),
                                (0.6, rgba(SKY, 0.9)), (1.0, rgba(SKY, 0.0)))))
    # Front arc at the reach of the talons, swept to both sides from the middle.
    drag, arc_life, seen = 5.0, 1.15, 0.42
    omega, launch, v = ho._solve_arc(CONE_REACH, CONE_HALF, drag, arc_life, seen)
    vx, vz = v * math.cos(launch), v * math.sin(launch)
    arc = _e(name="Front Arc L", duration=1.5, spawn_rate=64.0, min_lifetime=arc_life, max_lifetime=arc_life,
             min_velocity=(vx, 0.2, vz), max_velocity=(vx, 0.4, vz), min_start_size=0.6, max_start_size=0.95,
             drag=drag, orbital_speed=omega,
             color_over_lifetime=color_curve((0.0, rgba(WHITE, 0.0)), (seen, rgba(WHITE, 0.0)),
                                             (seen + 0.06, rgba(SKY, 0.55)), (0.8, rgba(SKY, 0.5)),
                                             (1.0, rgba(SKY, 0.0))))
    # Floor tint filling the wedge.
    fan_life, fan_drag = 1.1, 2.6
    fan = ho._solve_fan(CONE_HALF, fan_life, fan_drag)
    (unit,) = ho._sim(1.0, 0.0, fan_drag, fan, [fan_life * 0.8])
    reach = math.hypot(unit[0], unit[1])
    floor = _e(name="Wedge Floor L", duration=1.5, spawn_rate=38.0, min_lifetime=fan_life * 0.97, max_lifetime=fan_life,
               min_velocity=(1.0 / reach, 0.02, 0.0), max_velocity=(CONE_REACH * 0.88 / reach, 0.04, 0.0),
               min_start_size=2.0, max_start_size=3.2, drag=fan_drag, orbital_speed=fan,
               render_mode=hpar.RENDER_HORIZONTAL,
               color_over_lifetime=color_curve((0.0, rgba(DEEP, 0.0)), (0.08, rgba(DEEP, 0.20)),
                                               (0.88, rgba(DEEP, 0.20)), (1.0, rgba(DEEP, 0.0))))
    return fit(ParticleSystem(emitters=[floor, ho._mirror_z(floor, "Wedge Floor R"), arc,
                                        ho._mirror_z(arc, "Front Arc R")] + edges))


def talons_rake():
    sin_half = math.sin(CONE_HALF)
    # Three claw tracks tearing through the wedge, one after the other.
    tracks = []
    for n, angle in enumerate((-26.0, 0.0, 26.0)):
        a, s = math.radians(angle), 34.0
        tracks.append(_e(name="Claw Track %d" % (n + 1), start_delay=0.03 * n, duration=0.16, spawn_rate=230.0,
                         min_lifetime=0.26, max_lifetime=0.29,
                         min_velocity=(s * math.cos(a), 0.6, s * math.sin(a)),
                         max_velocity=(s * math.cos(a), 1.0, s * math.sin(a)),
                         min_start_size=0.34, max_start_size=0.5,
                         render_mode=hpar.RENDER_STRETCHED, length_scale=7.0, material_name=BEAM,
                         color_over_lifetime=color_curve((0.0, rgba(WHITE, 0.0)), (0.1, rgba(WHITE, 1.0)),
                                                         (0.7, rgba(SKY, 0.9)), (1.0, rgba(DEEP, 0.0)))))
    centre = _park(CONE_REACH / (1.0 + sin_half), 3.0) * 0.98
    dust = _wedge("Torn Ground", 60, centre, centre * sin_half, 3.0,
                  min_velocity=(centre, 0.4, 0.0), max_velocity=(centre, 2.6, 0.0),
                  min_start_speed=centre * sin_half * 0.2, min_lifetime=0.7, max_lifetime=1.2,
                  min_start_size=1.1, max_start_size=2.0, noise_amplitude=0.8, noise_frequency=0.7,
                  size_over_life=float_curve((0.0, 0.4), (0.35, 1.0), (1.0, 1.6)),
                  color_over_lifetime=_fade(DUST, 0.40, peak=0.1, hold=0.4))
    chips = _wedge("Stone Chips", 40, 10.0, 10.0 * sin_half * 0.95, 1.2,
                   min_velocity=(10.0, 2.0, 0.0), max_velocity=(10.0, 6.5, 0.0),
                   min_lifetime=0.5, max_lifetime=0.9, min_start_size=0.10, max_start_size=0.18,
                   gravity=(0.0, -12.0, 0.0), render_mode=hpar.RENDER_STRETCHED, length_scale=3.0, material_name=BEAM,
                   color_over_lifetime=color_curve((0.0, rgba(DUST, 1.0)), (0.7, rgba(DUST, 0.9)), (1.0, rgba(DUST, 0.0))))
    feathers = _wedge("Loose Feathers", 14, 7.0, 5.0, 1.8, min_velocity=(7.0, 2.0, 0.0), max_velocity=(7.0, 5.0, 0.0))
    look = _feathers("x", 1)
    for k in ("min_lifetime", "max_lifetime", "min_start_size", "max_start_size", "min_angular_velocity",
              "max_angular_velocity", "material_name", "gravity", "noise_amplitude", "noise_frequency",
              "size_over_life", "color_over_lifetime"):
        setattr(feathers, k, getattr(look, k))
    return fit(ParticleSystem(emitters=[dust] + tracks + [chips, feathers]))


# ------------------------------------------------------------------------------------ Wingbeat

def wingbeat_windup():
    # Air drawn in along the ground towards the wings, so the danger and its reach read early.
    drawn = _e(name="Drawn Air", duration=1.7, spawn_rate=95.0, shape=hpar.SHAPE_CONE,
               shape_extents=(0.0, 0.0, NOVA_RADIUS), min_velocity=(0.0, 0.4, 0.0), max_velocity=(0.0, 1.6, 0.0),
               min_start_speed=-12.0, max_start_speed=-8.0, drag=0.8, orbital_speed=0.7,
               min_lifetime=0.5, max_lifetime=0.75, min_start_size=0.14, max_start_size=0.24,
               render_mode=hpar.RENDER_STRETCHED, length_scale=6.0, material_name=BEAM,
               color_over_lifetime=_fade(SKY, 0.75, peak=0.25, hold=0.6, end=WHITE))
    dust = _e(name="Drawn Dust", duration=1.6, spawn_rate=34.0, shape=hpar.SHAPE_CONE,
              shape_extents=(0.0, 0.0, NOVA_RADIUS * 0.9), min_velocity=(0.0, 0.2, 0.0), max_velocity=(0.0, 0.7, 0.0),
              min_start_speed=-6.0, max_start_speed=-3.5, drag=0.9, orbital_speed=0.6,
              min_lifetime=0.8, max_lifetime=1.2, min_start_size=1.2, max_start_size=2.2,
              color_over_lifetime=_fade(DUST, 0.24, peak=0.3, hold=0.6))
    ring = _e(name="Reach", bursts=[Burst(0.0, 1)], max_particles=2, min_lifetime=2.0, max_lifetime=2.0,
              min_velocity=(0.0, 0.03, 0.0), max_velocity=(0.0, 0.03, 0.0),
              min_start_size=NOVA_RADIUS / 0.31, max_start_size=NOVA_RADIUS / 0.31,
              render_mode=hpar.RENDER_HORIZONTAL, material_name=RING,
              color_over_lifetime=color_curve((0.0, rgba(SKY, 0.0)), (0.12, rgba(SKY, 0.32)),
                                              (0.9, rgba(WHITE, 0.55)), (1.0, rgba(WHITE, 0.0))))
    return fit(ParticleSystem(emitters=[ring, dust, drawn, _rim("Reach Beads", NOVA_RADIUS, 170, 2.0, 0.5, 0.9)]))


def wingbeat_nova():
    end = NOVA_RADIUS / 0.31
    rings = []
    for n, (delay, alpha, colour) in enumerate(((0.0, 0.85, SKY), (0.10, 0.6, DEEP))):
        rings.append(_e(name="Beat Ring %d" % (n + 1), start_delay=delay, bursts=[Burst(0.0, 1)], max_particles=2,
                        min_lifetime=0.6, max_lifetime=0.6, min_velocity=(0.0, 0.05, 0.0), max_velocity=(0.0, 0.05, 0.0),
                        min_start_size=end, max_start_size=end, render_mode=hpar.RENDER_HORIZONTAL, material_name=RING,
                        size_over_life=float_curve((0.0, 0.08), (0.35, 0.8), (1.0, 1.08)),
                        color_over_lifetime=color_curve((0.0, rgba(WHITE, 0.0)), (0.08, rgba(WHITE, alpha)),
                                                        (0.45, rgba(colour, alpha * 0.75)), (1.0, rgba(colour, 0.0)))))
    v = _park(NOVA_RADIUS, 3.2)
    wall = _e(name="Dust Wall", simulation_space=hpar.SIM_WORLD, bursts=[Burst(0.0, 90)], shape=hpar.SHAPE_CONE,
              shape_extents=(0.0, 0.0, 0.8), min_start_speed=v * 0.8, max_start_speed=v, drag=3.2,
              min_velocity=(0.0, 0.4, 0.0), max_velocity=(0.0, 2.8, 0.0), min_lifetime=0.8, max_lifetime=1.4,
              min_start_size=1.4, max_start_size=2.6,
              size_over_life=float_curve((0.0, 0.4), (0.4, 1.0), (1.0, 1.6)),
              color_over_lifetime=_fade(DUST, 0.38, peak=0.12, hold=0.45))
    gust = _streaks("Gust", 110, SKY, 0.85, length=8.0, shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.0, 1.0),
                    min_start_speed=16.0, max_start_speed=34.0, min_velocity=(0.0, 0.3, 0.0), max_velocity=(0.0, 4.0, 0.0),
                    drag=2.6, min_start_size=0.14, max_start_size=0.26)
    feathers = _feathers("Feathers", 38, shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.0, 1.0),
                         min_start_speed=6.0, max_start_speed=17.0, min_velocity=(0.0, 2.0, 0.0), max_velocity=(0.0, 7.0, 0.0))
    return fit(ParticleSystem(emitters=rings + [wall, gust, feathers]))


# ----------------------------------------------------------------------------------- Downdraft

def downdraft_ground():
    r, life = DOWNDRAFT_RADIUS, 2.0
    shade = _e(name="Shade", bursts=[Burst(0.0, 1)], max_particles=2, min_lifetime=life, max_lifetime=life,
               min_velocity=(0.0, 0.015, 0.0), max_velocity=(0.0, 0.015, 0.0), min_start_size=r * 2.3, max_start_size=r * 2.3,
               render_mode=hpar.RENDER_HORIZONTAL,
               color_over_lifetime=color_curve((0.0, rgba(SLATE, 0.0)), (0.2, rgba(SLATE, 0.34)),
                                               (0.92, rgba(SLATE, 0.5)), (1.0, rgba(SLATE, 0.0))))
    ring = _e(name="Rim", bursts=[Burst(0.0, 1)], max_particles=2, min_lifetime=life, max_lifetime=life,
              min_velocity=(0.0, 0.03, 0.0), max_velocity=(0.0, 0.03, 0.0), min_start_size=r / 0.31, max_start_size=r / 0.31,
              min_angular_velocity=0.8, max_angular_velocity=0.8, render_mode=hpar.RENDER_HORIZONTAL, material_name=RING,
              color_over_lifetime=color_curve((0.0, rgba(SKY, 0.0)), (0.08, rgba(SKY, 0.45)),
                                              (0.92, rgba(WHITE, 0.75)), (1.0, rgba(WHITE, 0.0))))
    # Turning air: streaks and dust on an orbit inside the rim.
    swirl = _e(name="Turning Air", duration=1.6, spawn_rate=95.0, shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.0, r * 0.95),
               min_velocity=(0.0, 0.2, 0.0), max_velocity=(0.0, 1.4, 0.0), orbital_speed=4.6, radial_acceleration=-1.0,
               min_lifetime=0.4, max_lifetime=0.65, min_start_size=0.10, max_start_size=0.18,
               render_mode=hpar.RENDER_STRETCHED, length_scale=6.0, material_name=BEAM,
               color_over_lifetime=_fade(SKY, 0.85, peak=0.25, hold=0.65, end=WHITE))
    dust = _e(name="Turning Dust", duration=1.4, spawn_rate=26.0, shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.0, r * 0.85),
              min_velocity=(0.0, 0.1, 0.0), max_velocity=(0.0, 0.5, 0.0), orbital_speed=2.8,
              min_lifetime=0.6, max_lifetime=0.9, min_start_size=0.8, max_start_size=1.5,
              color_over_lifetime=_fade(DUST, 0.28, peak=0.3, hold=0.65))
    return ParticleSystem(emitters=[shade, ring, dust, swirl, _rim("Rim Beads", r, 120, life, 0.42, 1.0)])


def downdraft_burst():
    r = DOWNDRAFT_RADIUS
    column = _streaks("Falling Air", 90, SKY, 0.95, length=10.0, shape=hpar.SHAPE_BOX, shape_extents=(r * 0.6, 0.0, r * 0.6),
                      min_velocity=(0.0, 26.0, 0.0), max_velocity=(0.0, 40.0, 0.0), gravity=(0.0, -20.0, 0.0),
                      drag=5.0, min_lifetime=0.22, max_lifetime=0.4, min_start_size=0.2, max_start_size=0.36)
    ring = _e(name="Slam Ring", bursts=[Burst(0.0, 1)], max_particles=2, min_lifetime=0.5, max_lifetime=0.5,
              min_velocity=(0.0, 0.05, 0.0), max_velocity=(0.0, 0.05, 0.0), min_start_size=r / 0.31, max_start_size=r / 0.31,
              render_mode=hpar.RENDER_HORIZONTAL, material_name=RING,
              size_over_life=float_curve((0.0, 0.3), (0.35, 1.0), (1.0, 1.35)),
              color_over_lifetime=color_curve((0.0, rgba(WHITE, 0.0)), (0.08, rgba(WHITE, 0.95)),
                                              (0.5, rgba(SKY, 0.6)), (1.0, rgba(SKY, 0.0))))
    v = _park(r * 1.25, 3.4)
    dust = _e(name="Slam Dust", simulation_space=hpar.SIM_WORLD, bursts=[Burst(0.0, 54)], shape=hpar.SHAPE_CONE,
              shape_extents=(0.0, 0.0, 0.8), min_start_speed=v * 0.4, max_start_speed=v, drag=3.4,
              min_velocity=(0.0, 0.5, 0.0), max_velocity=(0.0, 3.4, 0.0), min_lifetime=0.7, max_lifetime=1.2,
              min_start_size=0.9, max_start_size=1.7, size_over_life=float_curve((0.0, 0.4), (0.4, 1.0), (1.0, 1.6)),
              color_over_lifetime=_fade(DUST, 0.42, peak=0.1, hold=0.45))
    feathers = _feathers("Feathers", 12, shape=hpar.SHAPE_CONE, shape_extents=(0.0, 0.0, 1.0), min_start_speed=2.0,
                         max_start_speed=7.0, min_velocity=(0.0, 2.0, 0.0), max_velocity=(0.0, 5.0, 0.0),
                         min_start_size=0.25, max_start_size=0.45)
    return ParticleSystem(emitters=[ring, dust, column, feathers])


def downdraft_hit():
    burst = _streaks("Hit Gust", 26, SKY, 0.95, shape=hpar.SHAPE_SPHERE, shape_extents=(0.15, 0.0, 0.0), min_start_speed=3.0,
                     max_start_speed=8.0, min_lifetime=0.2, max_lifetime=0.4, min_start_size=0.07, max_start_size=0.13)
    feathers = _feathers("Hit Feathers", 4, shape=hpar.SHAPE_SPHERE, shape_extents=(0.2, 0.0, 0.0), min_start_speed=1.0,
                         max_start_speed=3.0, min_start_size=0.16, max_start_size=0.28)
    return ParticleSystem(emitters=[ho._flash("Hit Flash", 1.4, WHITE, alpha=0.55, lifetime=0.16), burst, feathers])


EFFECTS = [
    (talons_windup, "Murrow_TalonsWindup.hpar"),
    (talons_rake, "Murrow_TalonsRake.hpar"),
    (wingbeat_windup, "Murrow_WingbeatWindup.hpar"),
    (wingbeat_nova, "Murrow_WingbeatNova.hpar"),
    (downdraft_ground, "Murrow_DowndraftGround.hpar"),
    (downdraft_burst, "Murrow_DowndraftBurst.hpar"),
    (downdraft_hit, "Murrow_DowndraftHit.hpar"),
]


if __name__ == "__main__":
    os.makedirs(OUT_DIR, exist_ok=True)
    for build, filename in EFFECTS:
        system = build()
        path = os.path.join(OUT_DIR, filename)
        hpar.save(system, path)
        print("%s: %d emitters, %d bytes" % (filename, len(system.emitters), os.path.getsize(path)))
