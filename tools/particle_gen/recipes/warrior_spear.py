# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
The Spear path. Run from the repo root::

    python tools/particle_gen/recipes/warrior_spear.py

Writes six systems into ``data/client/Particles/Warrior/``. The path lives on momentum: the edge of the spear is a line
of steel, and what it leaves behind is wind. The wind is pale jade, drawn as thin threads that run after the blade,
never as clouds of colour. It carries dust and a few torn leaves.

======================  =============  =============================================================
File                    Attach         Notes
======================  =============  =============================================================
SpearWhirl.hpar         caster         one turn of the spear at 6.5 yards, 1.4 s
ImpaleThrust.hpar       caster         a thrust 8 yards forward, 0.8 s
ImpaleImpact.hpar       spine_03       on everybody the thrust runs through, 0.6 s
SpearStorm.hpar         caster         three turns, each faster, and a last blow at 0.95 s, 2.2 s
MomentumProc.hpar       caster         a stack of Momentum is won, 0.6 s
MomentumAura.hpar       caster         looping while Momentum lasts, about 25 particles
======================  =============  =============================================================

Seen from above the spear turns counter-clockwise, which is a negative ``orbital_speed``. ``fx.sweep`` turns the same
way. Local forward is +X (``GameUnitC::GetForwardVector``).
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import warrior_common as wc
from warrior_common import FRONT, Burst, ParticleSystem, hpar

LEAF = (0.46, 0.60, 0.26)
# A yard is a unit. The spear's point at the end of a thrust, seen from the caster's feet.
POINT = (8.0, 1.15, 0.0)


def gusts(name, count, width, radius, turn, lifetime, delay=0.0, spread=0.0, height=1.6, trail=0.28, **overrides):
    """Threads of wind that run after the blade on its circle and drift outwards."""
    params = dict(shape_extents=(radius, height, radius * 0.35), min_velocity=(0.0, 0.1, 0.0),
                  max_velocity=(0.0, 1.0, 0.0), radial_acceleration=2.0, drag=0.5, noise_amplitude=1.2,
                  trail_segments=24)
    params.update(overrides)
    return fx.once(fx.threads(name, width, 1.0, wc.WIND, 0.9, lifetime, radius, height, -turn, trail=trail,
                              end_colour=wc.WIND_DEEP, **params), count, delay, spread)


def leaves(name, count, radius, turn, lifetime, delay=0.0, spread=0.2):
    """Torn leaves that the wind takes along."""
    return fx.once(fx.splinters(name, 0.17, LEAF, 1.0, lifetime, radius, 0.6, thickness=radius * 0.6, glint=0.0,
                                spin=5.0, min_velocity=(0.0, 1.0, 0.0), max_velocity=(0.0, 3.6, 0.0),
                                gravity=(0.0, -2.2, 0.0), orbital_speed=-turn, noise_amplitude=2.0, drag=0.7,
                                length_scale=1.0, material_name=fx.LEAF), count, delay, spread)


def spear_whirl():
    """The spear is swung once around the body: two bright arcs run through the circle one above the other, threads of
    wind chase them, dust is swept outwards."""
    return ParticleSystem(emitters=[
        wc.pressed_dust("Whirl Dust", 34, 3.8, 5.0, alpha=0.14, lifetime=1.2, delay=0.06, radius=1.6,
                        orbital_speed=-1.0, simulation_space=hpar.SIM_LOCAL),
        fx.sweep("Whirl Arc", 6.5, wc.STEEL, 1.0, 0.55, turns=1.15, height=0.95),
        fx.sweep("Whirl Echo", 5.4, wc.WIND, 0.75, 0.62, turns=1.2, height=1.35, delay=0.05),
        fx.ground_front("Whirl Front", 3.0, 16.0, wc.WIND_DEEP, 0.55, 0.55),
        gusts("Whirl Gusts", 32, 0.055, 4.4, 8.5, 0.75, spread=0.18, shape_extents=(4.4, 1.7, 2.8)),
        leaves("Whirl Leaves", 10, 4.0, 3.0, 1.2, delay=0.05),
        wc.struck_sparks("Whirl Glints", 30, 5.0, width=0.04, lifetime=0.5, colour=wc.STEEL, end_colour=wc.WIND_DEEP,
                         shape=hpar.SHAPE_CYLINDER, shape_extents=(5.8, 1.0, 1.0), delay=0.08),
    ])


def impale_thrust():
    """The spear shoots forward: a sheaf of hairlines of steel, there and gone, wind torn along beside it, dust
    dragged along the line, and at its end the point flashes."""
    def shot(name, count, width, speed, colour, end_colour, lifetime, side, trail, **overrides):
        params = dict(simulation_space=hpar.SIM_LOCAL, shape_extents=(0.14, 0.0, 0.0), offset=(0.6, 1.15, 0.0),
                      min_velocity=(speed * 0.6, -side, -side), max_velocity=(speed, side, side),
                      gravity=fx.STILL, drag=3.0, noise_amplitude=0.0, trail_segments=16)
        params.update(overrides)
        return fx.once(fx.embers(name, width, colour, 1.0, lifetime, 0.0, trail=trail, end_colour=end_colour,
                                 **params), count)

    return ParticleSystem(emitters=[
        wc.pressed_dust("Thrust Dust", 20, 2.8, 1.0, alpha=0.13, lifetime=0.9, delay=0.11, shape=hpar.SHAPE_BOX,
                        shape_extents=(6.5, 0.2, 0.5), offset=(4.2, 0.35, 0.0), min_velocity=(1.0, 0.1, -0.7),
                        max_velocity=(5.0, 0.5, 0.7), min_start_speed=0.0, max_start_speed=0.0),
        shot("Thrust Shaft", 2, 0.13, 68.0, wc.STEEL, wc.STEEL_SHADE, 0.18, 0.1, 0.10,
             min_velocity=(62.0, -0.1, -0.1)),
        shot("Thrust Lines", 22, 0.04, 66.0, wc.STEEL, wc.WIND, 0.24, 2.2, 0.09),
        shot("Thrust Wind", 16, 0.045, 34.0, wc.WIND, wc.WIND_DEEP, 0.5, 2.5, 0.16, noise_amplitude=40.0,
             noise_frequency=1.6),
        fx.glare("Thrust Point", 1.5, wc.STEEL, 1.0, 0.14, delay=0.10, offset=POINT),
        fx.flash("Thrust Light", 2.6, wc.WIND_DEEP, 0.5, 0.18, delay=0.09, offset=POINT),
        wc.struck_sparks("Thrust Sparks", 22, 7.0, colour=wc.STEEL, end_colour=wc.WIND_DEEP, delay=0.10,
                         offset=POINT, simulation_space=hpar.SIM_LOCAL, min_velocity=(2.0, -1.0, -1.0),
                         max_velocity=(11.0, 2.0, 1.0)),
    ])


def impale_impact():
    """The point goes in and out again: a narrow, hard glare, one thin cut, steel sparks, blood that is pulled along,
    and the wind of the thrust closes behind it."""
    return ParticleSystem(emitters=[
        fx.flash("Pierce Light", 1.9, wc.WIND_DEEP, 0.7, 0.2, offset=FRONT),
        fx.slash("Pierce Cut", 1.25, wc.STEEL, 1.0, 0.18, offset=FRONT),
        fx.glare("Pierce Glare", 1.15, wc.STEEL, 1.0, 0.11, offset=FRONT),
        wc.struck_sparks("Pierce Sparks", 20, 9.0, colour=wc.STEEL, end_colour=wc.WIND_DEEP, offset=FRONT),
        fx.once(fx.threads("Pierce Wind", 0.024, 1.0, wc.WIND, 0.9, 0.45, 0.0, 0.0, 14.0, trail=0.16,
                           end_colour=wc.WIND_DEEP, orbit_axis=hpar.ORBIT_PER_PARTICLE, shape=hpar.SHAPE_SPHERE,
                           shape_extents=(0.42, 0.0, 0.0), radial_acceleration=5.0, noise_amplitude=0.0, **wc.EVEN),
                9),
        fx.blood("Pierce Blood", 14, 5.0, width=0.055, lifetime=0.5, colour=wc.WOUND, noise_amplitude=5.0, drag=2.0,
                 offset=FRONT),
    ])


def spear_storm():
    """The spear turns three times, faster and wider every time, and the wind rises with it until it stands around the
    warrior as a whirl of threads and leaves. Then the last blow: one arc through everything, a front, sparks, dust."""
    last = 0.95
    turns = fx.sweep("Storm Arcs", 5.6, wc.STEEL, 0.95, 0.46, turns=1.25, height=1.0)
    turns.bursts = [Burst(0.0, 1), Burst(0.24, 1), Burst(0.46, 1), Burst(0.62, 1)]
    turns.duration, turns.max_particles = 0.7, 6
    turns.min_start_size, turns.max_start_size = 4.4 * 2.5, 6.3 * 2.5
    turns.max_start_rotation = 6.28
    dust = wc.pressed_dust("Storm Dust", 16, 3.8, 5.5, alpha=0.15, lifetime=1.2, spread=0.95, radius=1.4, rise=1.6,
                           orbital_speed=-1.2, simulation_space=hpar.SIM_LOCAL)
    dust.bursts = [Burst(last, 18)]
    dust.duration, dust.max_particles, dust.spawn_rate = 1.0, 40, 16.0
    return ParticleSystem(emitters=[
        dust,
        turns,
        fx.sweep("Storm Last Arc", 6.8, wc.STEEL, 0.85, 0.42, turns=1.3, height=0.9, delay=last - 0.05, count=2),
        gusts("Storm Whirl", 54, 0.055, 2.9, 7.5, 1.0, spread=0.95, height=1.2, trail=0.34, max_velocity=(0.0, 3.4, 0.0),
              shape_extents=(2.9, 1.2, 4.0), radial_acceleration=1.0),
        leaves("Storm Leaves", 18, 3.2, 3.6, 1.5, delay=0.15, spread=0.7),
        fx.ground_front("Storm Front", 2.0, 17.5, wc.WIND, 0.85, 0.5, delay=last),
        wc.struck_sparks("Storm Sparks", 36, 17.0, width=0.05, lifetime=0.65, trail=0.07, colour=wc.STEEL,
                         end_colour=wc.WIND_DEEP, delay=last, shape=hpar.SHAPE_CYLINDER, shape_extents=(0.8, 1.2, 0.6),
                         min_velocity=(0.0, 0.5, 0.0), max_velocity=(0.0, 5.0, 0.0)),
    ])


def momentum_proc():
    """The swing carries on: two quick arcs around the body, one above the other, and threads of wind that whip up
    after them."""
    return ParticleSystem(emitters=[
        fx.sweep("Proc Arc", 1.1, wc.WIND, 0.9, 0.34, turns=1.4, height=0.8),
        fx.sweep("Proc High Arc", 0.85, wc.STEEL, 0.75, 0.32, turns=1.4, height=1.35, delay=0.06),
        gusts("Proc Gusts", 12, 0.03, 0.7, 13.0, 0.5, height=0.7, trail=0.2, min_velocity=(0.0, 1.2, 0.0),
              max_velocity=(0.0, 3.4, 0.0), radial_acceleration=0.0),
        fx.ground_front("Proc Front", 0.9, 3.4, wc.WIND_DEEP, 0.6, 0.34),
    ])


def momentum_aura():
    """While Momentum lasts a light wind keeps circling the legs: a few long threads, a breath of haze, motes of
    light. Calm, because it is on for minutes."""
    system = ParticleSystem(emitters=[
        fx.threads("Momentum Wind", 0.022, 4.2, wc.WIND, 0.75, lifetime=1.7, radius=0.62, height=0.9,
                   orbital_speed=-3.4, trail=0.55, end_colour=wc.WIND_DEEP, trail_segments=28,
                   min_velocity=(0.0, 0.05, 0.0), max_velocity=(0.0, 0.45, 0.0), noise_amplitude=0.5),
        fx.mist("Momentum Haze", 0.8, 2.2, wc.WIND_DEEP, 0.09, lifetime=1.8, shape_extents=(0.45, 0.3, 0.3),
                orbital_speed=-1.6, min_velocity=(0.0, 0.05, 0.0), max_velocity=(0.0, 0.25, 0.0)),
        fx.sparks("Momentum Motes", 0.016, wc.WIND, 0.8, rate=7.0, lifetime=1.6, radius=0.6, height=1.0,
                  orbital_speed=-2.2, min_velocity=(0.0, 0.1, 0.0), max_velocity=(0.0, 0.6, 0.0)),
    ])
    for emitter in system.emitters:
        emitter.warmup_time = 1.6
    return system


EFFECTS = [
    (spear_whirl, "SpearWhirl.hpar"),
    (impale_thrust, "ImpaleThrust.hpar"),
    (impale_impact, "ImpaleImpact.hpar"),
    (spear_storm, "SpearStorm.hpar"),
    (momentum_proc, "MomentumProc.hpar"),
    (momentum_aura, "MomentumAura.hpar"),
]


def main():
    for build, filename in EFFECTS:
        wc.write(build(), filename)


if __name__ == "__main__":
    main()
