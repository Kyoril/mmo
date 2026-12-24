# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Blight and dread school acolyte effects. Run from the repo root::

    py -3.14 tools/particle_gen/recipes/acolyte_blight_dread.py

Writes ten systems into ``data/client/Particles/Acolyte/``. Read ``acolyte_common``'s docstring first.

**Blight** (Corrupting Touch, Leeching Rot) is wet and heavy. Everything in it runs, drips or swells: strings of acid
that fall, small bubbles, threads that crawl slowly over a body, a sick mist that sinks. Nothing flashes for long.

**Dread** (Fear, Embrace of Dread) is a presence. Black red smoke with dull rose threads that shiver, and for the
fear spells one face of vapour that looms up out of it and is gone.

==========================  ============  ==========  =======================================
File                        Attach        Lifetime    Notes
==========================  ============  ==========  =======================================
BlightHandChannel.hpar      hand_r        looping     Corrupting Touch and Rot Field cast bar
CorruptionApply.hpar        spine_03      one-shot    the curse lands
CorruptionAura.hpar         feet          looping     12 to 16 s on the victim
CorruptionTick.hpar         spine_03      one-shot    each damage tick, every 2 to 3 s
LeechingRotHeal.hpar        spine_03      one-shot    the caster is healed by each tick
DreadHandChannel.hpar       hand_r        looping     Fear cast bar
FearApply.hpar              head          one-shot    fear takes hold
FearAura.hpar               feet          looping     over the head of whoever flees
EmbraceBurst.hpar           feet          one-shot    the acolyte becomes an avatar of dread
EmbraceAura.hpar            feet          looping     20 s
==========================  ============  ==========  =======================================
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import acolyte_common as ac
import fx_common as fx
from acolyte_common import (
    AROUND, BALL, BLIGHT, BLIGHT_DEEP, BLIGHT_HOT, DREAD, DREAD_DEEP, DREAD_HAZE, DREAD_HOT, DREAD_SMOKE, MURK, SICK,
    SINEW, SKULL, SLIME, STILL, ParticleSystem, drops, face, gloom, hpar, motes, plume, shroud, splash, strands, warm,
    whips, wrap)


# --- Blight ----------------------------------------------------------------------------------

def blight_hand_channel():
    """Rot festers in the hand: slimy strands and slow threads crawl around it, bubbles swell and burst, drops fall
    from it and a sick mist sinks."""
    return warm(ParticleSystem(emitters=[
        fx.halo("Rot Light", 0.85, 7.0, BLIGHT_DEEP, 0.55, lifetime=0.55),
        fx.mist("Rot Mist", 0.45, 9.0, SICK, 0.26, lifetime=1.0, simulation_space=hpar.SIM_WORLD,
                shape_extents=(0.1, 0.0, 0.0), min_velocity=(-0.1, -0.5, -0.1), max_velocity=(0.1, -0.1, 0.1), **BALL),
        fx.smoke("Rot Murk", 0.42, 11.0, MURK, 0.95, lifetime=0.7, shape_extents=(0.08, 0.0, 0.0), **BALL),
        wrap("Rot Strands", 0.07, 7.0, SLIME, 1.0, 1.1, 0.2, 4.0, 0.5, material_name=fx.BLOOD),
        wrap("Rot Threads", 0.022, 9.0, BLIGHT, 1.0, 1.0, 0.2, 5.0, 0.4, BLIGHT_DEEP),
        fx.bubbles("Rot Bubbles", 0.045, BLIGHT, 0.75, 0.7, radius=0.0, height=0.0, rate=10.0,
                   simulation_space=hpar.SIM_WORLD, shape_extents=(0.17, 0.0, 0.0), **BALL),
        drops("Rot Drops", 0.03, 8.0, BLIGHT, 1.0, 0.6, shape_extents=(0.1, 0.0, 0.0), **BALL),
    ]), 1.1)


def corruption_apply():
    """The curse lands at the target's torso, ~1.2 s: strings of acid splash off and fall, murk spreads, slow green
    threads close around the chest and bubbles rise from it."""
    return ParticleSystem(emitters=[
        fx.flash("Curse Light", 2.0, BLIGHT, 0.85, 0.4),
        fx.once(fx.mist("Curse Mist", 1.0, 1.0, SICK, 0.36, lifetime=1.1, shape_extents=(0.25, 0.0, 0.0),
                        simulation_space=hpar.SIM_WORLD, min_start_speed=0.4, max_start_speed=1.8, drag=2.4,
                        gravity=(0.0, -0.5, 0.0), **BALL), 9),
        fx.once(fx.smoke("Curse Murk", 0.9, 1.0, MURK, 0.75, lifetime=1.1, shape_extents=(0.25, 0.0, 0.0),
                         simulation_space=hpar.SIM_WORLD, min_start_speed=0.4, max_start_speed=2.0, drag=2.6,
                         gravity=(0.0, -0.4, 0.0), **BALL), 11),
        splash("Curse Splash", 0.04, 22, 4.2, 0.6, noise_amplitude=8.0),
        fx.once(wrap("Curse Threads", 0.03, 1.0, BLIGHT, 1.0, 1.1, 0.38, 4.5, 0.55, BLIGHT_DEEP,
                     radial_acceleration=-0.4), 9, spread=0.12),
        fx.once(fx.bubbles("Curse Bubbles", 0.06, BLIGHT, 0.8, 1.0, radius=0.38, height=0.8,
                           offset=(0.0, -0.4, 0.0)), 14, delay=0.1, spread=0.25),
    ])


def corruption_aura():
    """The rot while it eats, 12 to 16 s: murk hangs around the body, acid runs down it in slow threads and drips off,
    a bubble rises now and then. ~15 live particles."""
    return warm(ParticleSystem(emitters=[
        fx.mist("Rot Haze", 0.95, 2.4, SICK, 0.17, lifetime=2.4, shape_extents=(0.3, 1.1, 0.2),
                min_velocity=(0.0, -0.2, 0.0), max_velocity=(0.0, -0.05, 0.0), orbital_speed=0.4, **AROUND),
        fx.threads("Rot Runs", 0.024, 3.0, BLIGHT, 1.0, lifetime=1.7, radius=0.34, height=0.7, orbital_speed=1.1,
                   trail=0.8, end_colour=BLIGHT_DEEP, offset=(0.0, 0.9, 0.0), min_velocity=(0.0, -0.75, 0.0),
                   max_velocity=(0.0, -0.3, 0.0), drag=0.0),
        fx.bubbles("Rot Bubbles", 0.06, BLIGHT, 0.95, 1.3, radius=0.38, height=1.2, rate=3.5),
        drops("Rot Drops", 0.035, 5.0, BLIGHT, 0.95, 0.6, shape_extents=(0.32, 0.8, 0.15), offset=(0.0, 0.6, 0.0),
              **AROUND),
    ]), 2.4)


def corruption_tick():
    """One bite of the rot, ~0.6 s: a dull pulse, a few drops burst off, a puff of murk."""
    return ParticleSystem(emitters=[
        fx.flash("Tick Light", 1.1, BLIGHT, 0.6, 0.3),
        fx.once(fx.smoke("Tick Murk", 0.6, 1.0, MURK, 0.65, lifetime=0.65, shape_extents=(0.2, 0.0, 0.0),
                         simulation_space=hpar.SIM_WORLD, min_start_speed=0.3, max_start_speed=1.2, drag=2.4,
                         **BALL), 5),
        splash("Tick Splash", 0.032, 11, 3.2, 0.5),
        fx.once(fx.bubbles("Tick Bubbles", 0.06, BLIGHT, 0.95, 0.55, radius=0.3, height=0.5,
                           offset=(0.0, -0.2, 0.0)), 6, spread=0.1),
    ])


def leeching_rot_heal():
    """What a tick has eaten arrives in the acolyte, ~0.7 s: a few green threads fall into the chest and go out."""
    drawn_in = dict(radial_acceleration=-16.0, drag=4.0)
    return ParticleSystem(emitters=[
        fx.once(wrap("Leech Threads", 0.022, 1.0, BLIGHT, 1.0, 0.65, 0.95, 2.4, 0.26, BLIGHT_HOT, **drawn_in), 7,
                spread=0.15),
        motes("Leech Dust", 0.018, 14, BLIGHT_HOT, 0.6, 0.95, spread=0.15, orbital_speed=2.0, **drawn_in),
        fx.flash("Leech Light", 1.2, BLIGHT, 0.5, 0.35, delay=0.32),
    ])


# --- Dread -----------------------------------------------------------------------------------

def dread_hand_channel():
    """Terror gathers in the hand: black smoke boils around it, rose threads shiver through it, and a small face
    presses out of the vapour for a moment, again and again."""
    return warm(ParticleSystem(emitters=[
        fx.halo("Terror Light", 0.95, 8.0, DREAD_DEEP, 0.6, lifetime=0.5),
        fx.smoke("Terror Smoke", 0.48, 13.0, DREAD_SMOKE, 0.85, lifetime=0.9, simulation_space=hpar.SIM_WORLD,
                 shape_extents=(0.12, 0.0, 0.0), min_velocity=(-0.1, 0.1, -0.1), max_velocity=(0.1, 0.6, 0.1), **BALL),
        face("Terror Face", 0.34, 0.45, 1.9, 1.3),
        wrap("Terror Strands", 0.07, 8.0, SINEW, 1.0, 0.75, 0.26, -7.0, 0.32, material_name=fx.BLOOD),
        wrap("Terror Threads", 0.02, 12.0, DREAD, 1.0, 0.7, 0.24, -9.0, 0.26, DREAD_DEEP, noise_amplitude=3.0,
             noise_frequency=5.0),
        fx.sparks("Terror Gather", 0.014, DREAD_HOT, 0.9, rate=22.0, lifetime=0.55, radius=0.0, height=0.0,
                  shape_extents=(0.55, 0.0, 0.0), radial_acceleration=-3.4, orbital_speed=-5.0, min_velocity=STILL,
                  max_velocity=STILL, **BALL),
    ]), 0.9)


def fear_apply():
    """At the victim's head, ~1.2 s: black smoke bursts out of it, a face of vapour looms up and dissolves above, and
    everything else flees: threads that jerk away in all directions."""
    return ParticleSystem(emitters=[
        fx.flash("Fear Light", 2.2, DREAD_DEEP, 0.9, 0.45),
        fx.once(fx.smoke("Fear Smoke", 0.95, 1.0, DREAD_SMOKE, 0.8, lifetime=1.1, shape_extents=(0.28, 0.0, 0.0),
                         offset=(0.0, 0.25, 0.0),
                         simulation_space=hpar.SIM_WORLD, min_start_speed=0.5, max_start_speed=2.4, drag=2.6,
                         gravity=(0.0, 1.2, 0.0), **BALL), 14),
        fx.skull("Fear Face", 0.8, SKULL, 0.6, 1.0, offset=(0.0, 0.3, 0.0), rise=0.35, delay=0.08),
        fx.once(fx.mist("Fear Haze", 0.8, 1.0, DREAD_HAZE, 0.3, lifetime=1.0, shape_extents=(0.25, 0.0, 0.0),
                        offset=(0.0, 0.3, 0.0), gravity=(0.0, 0.8, 0.0), **BALL), 7, delay=0.05, spread=0.15),
        whips("Fear Threads", 0.028, 24, 7.5, DREAD_HOT, DREAD, 0.6, 0.13, noise=22.0, noise_frequency=2.4,
              simulation_space=hpar.SIM_LOCAL, orbital_speed=-6.0, orbit_axis=hpar.ORBIT_PER_PARTICLE),
        fx.once(wrap("Fear Spirits", 0.026, 1.0, DREAD, 1.0, 0.95, 0.3, -5.5, 0.4, DREAD_DEEP, gravity=(0.0, 2.6, 0.0),
                     noise_amplitude=5.0), 8, delay=0.05, spread=0.15),
    ])


def fear_aura():
    """While the victim flees: smoke streams off its head and shoulders, threads tremble around the head and every few
    seconds the face appears above it, faint and small. ~18 live particles."""
    return warm(ParticleSystem(emitters=[
        fx.smoke("Flight Smoke", 0.65, 6.0, DREAD_SMOKE, 0.6, lifetime=1.1, simulation_space=hpar.SIM_WORLD,
                 shape_extents=(0.2, 0.7, 0.2), offset=(0.0, 1.2, 0.0), min_velocity=(-0.1, 0.1, -0.1),
                 max_velocity=(0.1, 0.5, 0.1), **AROUND),
        face("Flight Face", 0.42, 0.5, 3.2, 2.0, offset=(0.0, 2.22, 0.0)),
        fx.threads("Flight Threads", 0.02, 5.0, DREAD, 1.0, lifetime=1.2, radius=0.3, height=0.35, orbital_speed=-4.0,
                   trail=0.4, end_colour=DREAD_DEEP, offset=(0.0, 1.75, 0.0), noise_amplitude=2.5, noise_frequency=4.0),
        fx.sparks("Flight Dust", 0.014, DREAD_HOT, 0.9, rate=7.0, lifetime=1.2, radius=0.4, height=1.3,
                  offset=(0.0, 0.6, 0.0), simulation_space=hpar.SIM_WORLD),
    ]), 1.2)


def embrace_burst():
    """The acolyte becomes an avatar of dread, ~1.8 s: darkness is sucked in over the ground, breaks out of it as a
    column of smoke, strands and crimson threads that winds up the body, and a great face opens above it."""
    return ParticleSystem(emitters=[
        fx.once(gloom("Avatar Ground Smoke", 2.0, 1.0, DREAD_SMOKE, 0.6, lifetime=1.3, shape_extents=(2.6, 0.3, 0.5),
                      min_start_speed=-6.5, max_start_speed=-3.5, drag=2.4, **AROUND), 24, spread=0.12),
        fx.flash("Avatar Light", 4.6, DREAD_DEEP, 1.0, 0.8, lift=1.1, delay=0.26),
        fx.once(plume("Avatar Column", 1.25, 1.0, DREAD_SMOKE, 0.75, lifetime=1.2, shape_extents=(0.45, 0.3, 0.3),
                         min_velocity=(0.0, 1.2, 0.0), max_velocity=(0.0, 3.8, 0.0), orbital_speed=-2.6, drag=1.0,
                         **AROUND), 22, delay=0.26, spread=0.3),
        fx.once(strands("Avatar Strands", 0.17, 1.0, SINEW, 1.15, 0.68, 0.1, -5.5, trail=0.6, drag=0.6,
                        min_velocity=(0.0, 1.8, 0.0), max_velocity=(0.0, 3.6, 0.0)), 14, delay=0.24, spread=0.35),
        fx.once(fx.threads("Avatar Threads", 0.036, 1.0, DREAD_HOT, 1.0, lifetime=1.15, radius=0.62, height=0.1,
                           orbital_speed=-6.5, trail=0.45, end_colour=DREAD_DEEP, min_velocity=(0.0, 1.8, 0.0),
                           max_velocity=(0.0, 4.0, 0.0), drag=0.6, trail_segments=32), 20, delay=0.26, spread=0.4),
        shroud("Avatar Shroud", 1.35, offset=(0.0, 2.5, 0.0), delay=0.55),
        fx.skull("Avatar Face", 1.35, SKULL, 0.55, 1.15, offset=(0.0, 2.45, 0.0), rise=0.25, delay=0.6),
    ])


def embrace_aura():
    """20 s as an avatar of dread: smoke smoulders up the body, crimson threads and black strands wind around it.
    ~22 live particles."""
    return warm(ParticleSystem(emitters=[
        fx.mist("Avatar Haze", 1.1, 4.0, DREAD_HAZE, 0.45, lifetime=1.6, shape_extents=(0.3, 1.2, 0.2),
                min_velocity=(0.0, 0.2, 0.0), max_velocity=(0.0, 0.6, 0.0), orbital_speed=-0.6, **AROUND),
        fx.smoke("Avatar Smoke", 0.85, 5.0, DREAD_SMOKE, 0.62, lifetime=1.3, shape_extents=(0.32, 1.1, 0.2),
                 min_velocity=(0.0, 0.35, 0.0), max_velocity=(0.0, 0.9, 0.0), orbital_speed=-0.8, **AROUND),
        strands("Avatar Strands", 0.10, 2.6, SINEW, 1.7, 0.48, 0.9, -2.6, trail=0.7, min_velocity=(0.0, 0.25, 0.0),
                max_velocity=(0.0, 0.7, 0.0)),
        fx.threads("Avatar Threads", 0.026, 6.0, DREAD, 1.0, lifetime=1.6, radius=0.46, height=0.9, orbital_speed=-3.0,
                   trail=0.6, end_colour=DREAD_DEEP, min_velocity=(0.0, 0.3, 0.0), max_velocity=(0.0, 0.9, 0.0)),
    ]), 1.8)


EFFECTS = {
    "BlightHandChannel.hpar": blight_hand_channel,
    "CorruptionApply.hpar": corruption_apply,
    "CorruptionAura.hpar": corruption_aura,
    "CorruptionTick.hpar": corruption_tick,
    "LeechingRotHeal.hpar": leeching_rot_heal,
    "DreadHandChannel.hpar": dread_hand_channel,
    "FearApply.hpar": fear_apply,
    "FearAura.hpar": fear_aura,
    "EmbraceBurst.hpar": embrace_burst,
    "EmbraceAura.hpar": embrace_aura,
}


if __name__ == "__main__":
    ac.main(EFFECTS)
