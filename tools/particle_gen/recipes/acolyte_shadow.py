# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Shadow school acolyte effects. Run from the repo root::

    py -3.14 tools/particle_gen/recipes/acolyte_shadow.py

Writes eleven systems into ``data/client/Particles/Acolyte/``. Read ``acolyte_common``'s docstring first.

Art direction: a hole in the light with something moving inside. Smoke and strands of darkness lie in front of a
violet glow and cut shapes out of it, violet threads crawl between them, pale lilac is kept for single points. Shadow
gathers inwards and escapes upwards, it never sprays like fire or shatters like ice.

==========================  ============  ==========  =======================================
File                        Attach        Lifetime    Notes
==========================  ============  ==========  =======================================
ShadowHandChannel.hpar      hand_r        looping     torn down at cast end
ShadowRelease.hpar          hand_r        one-shot    the bolt leaves the hand
ShadowboltTrail.hpar        projectile    looping     node flies at 20 u/s
ShadowboltImpact.hpar       spine_03      one-shot    origin = target torso
VeilBurst.hpar              feet          one-shot    shadows wrap up the body
VeilAura.hpar               feet          looping     30 min on every acolyte: the sparsest loop
UmbralBloom.hpar            feet          one-shot    nova, radius 8
GloamingProc.hpar           hand_r        one-shot    the next Shadowbolt is instant
GloamingAura.hpar           hand_r        looping     while that waits, up to 10 s
VoidResurgenceBurst.hpar    feet          one-shot    souls are drawn into the caster after a kill
VoidResurgenceAura.hpar     feet          looping     15 s
==========================  ============  ==========  =======================================

A bone turns what is attached to it, so effects on a hand have no direction of their own: they wrap the hand from all
sides, and what falls or rises does so in world space.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import acolyte_common as ac
import fx_common as fx
from acolyte_common import (
    AROUND, BALL, HAZE, INK, STILL, UMBRA, VOID, VOID_DEEP, VOID_HOT, ParticleSystem, gloom, hpar, motes, strands, warm,
    whips, wrap)

CHEST = (0.0, 1.2, 0.0)


# --- Shadowbolt ------------------------------------------------------------------------------

def shadow_hand_channel():
    """Darkness gathers in the hand: a knot of black strands and violet threads around a small dark heart with a
    lilac point in it, dust falls into it from around, smoke seeps off."""
    return warm(ParticleSystem(emitters=[
        fx.halo("Channel Light", 1.0, 8.0, VOID_DEEP, 0.8, lifetime=0.5),
        fx.smoke("Channel Smoke", 0.46, 11.0, UMBRA, 0.8, lifetime=1.0, simulation_space=hpar.SIM_WORLD,
                 shape_extents=(0.12, 0.0, 0.0), min_velocity=(-0.1, 0.1, -0.1), max_velocity=(0.1, 0.5, 0.1), **BALL),
        fx.smoke("Channel Heart", 0.36, 11.0, UMBRA, 1.0, lifetime=0.5, shape_extents=(0.05, 0.0, 0.0),
                 min_angular_velocity=-3.0, max_angular_velocity=3.0, **BALL),
        wrap("Channel Strands", 0.075, 9.0, INK, 1.0, 0.8, 0.26, 7.0, 0.34, material_name=fx.BLOOD),
        wrap("Channel Threads", 0.022, 12.0, VOID, 1.0, 0.75, 0.24, 8.5, 0.3, VOID_DEEP),
        wrap("Channel Counter Threads", 0.014, 10.0, VOID, 0.8, 0.6, 0.18, -11.0, 0.2, VOID_DEEP),
        fx.core("Channel Core", 0.06, 12.0, VOID_HOT, 0.8, lifetime=0.25),
        fx.sparks("Channel Gather", 0.014, VOID_HOT, 0.9, rate=24.0, lifetime=0.55, radius=0.0, height=0.0,
                  shape_extents=(0.55, 0.0, 0.0), radial_acceleration=-3.4, orbital_speed=5.0, min_velocity=STILL,
                  max_velocity=STILL, **BALL),
    ]), 0.9)


def shadow_release():
    """The bolt tears itself out of the hand, ~0.4 s: the knot flies apart, a puff of darkness stays behind."""
    return ParticleSystem(emitters=[
        fx.flash("Release Light", 1.3, VOID, 0.8, 0.2),
        fx.once(fx.smoke("Release Smoke", 0.5, 1.0, UMBRA, 0.7, lifetime=0.5, simulation_space=hpar.SIM_WORLD,
                         shape_extents=(0.08, 0.0, 0.0), min_start_speed=0.3, max_start_speed=1.4, drag=3.0,
                         **BALL), 7),
        fx.flash("Release Flash", 0.3, VOID_HOT, 1.0, 0.09, material=fx.SPARK),
        fx.once(wrap("Release Threads", 0.026, 1.0, VOID, 1.0, 0.36, 0.2, 15.0, 0.14, VOID_DEEP,
                     radial_acceleration=9.0), 9),
        whips("Release Whips", 0.02, 12, 6.0, VOID_HOT, VOID, 0.36, 0.09),
    ])


def shadowbolt_trail():
    """The bolt in flight (20 u/s): a ball of darkness with a lilac heart that drags black strands and violet threads
    behind it in long spirals. Smoke stays in the air, small spirits tear loose and curl away. Steady state ~107."""
    return ParticleSystem(emitters=[
        fx.halo("Bolt Light", 1.9, 16.0, VOID_DEEP, 0.5, lifetime=0.25),
        fx.mist("Bolt Haze", 1.1, 40.0, HAZE, 0.2, lifetime=0.7, simulation_space=hpar.SIM_WORLD,
                shape_extents=(0.12, 0.0, 0.0), min_velocity=(-0.3, -0.1, -0.3), max_velocity=(0.3, 0.5, 0.3), **BALL),
        fx.flight("Bolt Veil", 0.7, 12.0, VOID_DEEP, 0.5, radius=0.08, orbital_speed=12.0, trail=0.24,
                  trail_segments=32, material_name=fx.VEIL),
        gloom("Bolt Wake", 1.1, 44.0, UMBRA, 0.4, lifetime=0.8, simulation_space=hpar.SIM_WORLD,
              shape_extents=(0.12, 0.0, 0.0), min_velocity=(-0.4, -0.2, -0.4), max_velocity=(0.4, 0.5, 0.4), **BALL),
        fx.smoke("Bolt Ball", 0.66, 80.0, INK, 1.0, lifetime=0.25, shape_extents=(0.09, 0.0, 0.0),
                 min_angular_velocity=-7.0, max_angular_velocity=7.0, **BALL),
        fx.flight("Bolt Strands", 0.15, 16.0, INK, 1.0, radius=0.2, orbital_speed=20.0, trail=0.26,
                  trail_segments=40, material_name=fx.BLOOD),
        fx.flight("Bolt Threads", 0.045, 18.0, VOID, 1.0, radius=0.28, orbital_speed=26.0, trail=0.3,
                  end_colour=VOID_DEEP, trail_segments=40),
        fx.flight("Bolt Fine Threads", 0.024, 14.0, VOID, 0.8, radius=0.38, orbital_speed=-18.0, trail=0.22,
                  end_colour=VOID_DEEP, trail_segments=32),
        fx.core("Bolt Core", 0.11, 22.0, VOID_HOT, 0.8, lifetime=0.15),
        fx.embers("Bolt Spirits", 0.03, VOID, 1.0, rate=30.0, lifetime=0.7, speed=1.8, trail=0.2, end_colour=VOID_DEEP,
                  inherit_velocity=0.15, gravity=(0.0, 0.8, 0.0), noise_amplitude=12.0, noise_frequency=1.6,
                  trail_segments=16),
    ])


def shadowbolt_impact():
    """At the target's torso, ~1 s: a blink of violet that darkness swallows at once. The smoke tears open around the
    chest, threads whip out of it and curl, thin spirits escape upwards, dust sinks."""
    cloud = dict(simulation_space=hpar.SIM_WORLD, shape_extents=(0.2, 0.0, 0.0), min_start_speed=0.7,
                 max_start_speed=3.4, drag=3.2, gravity=(0.0, 0.5, 0.0), **BALL)
    return ParticleSystem(emitters=[
        fx.flash("Impact Light", 3.0, VOID, 1.0, 0.34),
        fx.once(fx.mist("Impact Haze", 1.3, 1.0, HAZE, 0.4, lifetime=0.95, **cloud), 12, delay=0.02),
        fx.once(fx.smoke("Impact Smoke", 1.05, 1.0, UMBRA, 0.85, lifetime=0.95, **cloud), 16, delay=0.02),
        fx.flash("Impact Flash", 0.8, VOID_HOT, 1.0, 0.11, material=fx.SPARK),
        whips("Impact Threads", 0.034, 28, 8.0, VOID_HOT, VOID, 0.55, 0.15, noise=16.0, orbital_speed=7.0,
              orbit_axis=hpar.ORBIT_PER_PARTICLE, simulation_space=hpar.SIM_LOCAL),
        fx.once(wrap("Impact Spirits", 0.03, 1.0, VOID, 1.0, 0.95, 0.35, 6.0, 0.34, VOID_DEEP,
                     gravity=(0.0, 1.8, 0.0), noise_amplitude=2.5), 9, delay=0.05, spread=0.12),
        motes("Impact Dust", 0.022, 30, VOID_HOT, 1.05, 0.2, simulation_space=hpar.SIM_WORLD, min_start_speed=0.6,
              max_start_speed=4.2, drag=3.0, gravity=(0.0, -0.8, 0.0)),
    ])


# --- Veil of Shadows -------------------------------------------------------------------------

def veil_burst():
    """Shadows creep in over the ground, climb the body and close over the shoulders, ~1.5 s."""
    return ParticleSystem(emitters=[
        fx.once(fx.mist("Veil Haze", 1.2, 1.0, HAZE, 0.38, lifetime=1.1, shape_extents=(0.35, 0.5, 0.2),
                        min_velocity=(0.0, 0.8, 0.0), max_velocity=(0.0, 2.0, 0.0), orbital_speed=2.0, drag=1.0,
                        **AROUND), 11, delay=0.15, spread=0.3),
        # Thrown inwards and stopped by drag: the darkness comes to rest at the feet.
        fx.once(gloom("Veil Ground Smoke", 1.7, 1.0, UMBRA, 0.5, lifetime=1.2, shape_extents=(1.7, 0.3, 0.4),
                      min_start_speed=-4.6, max_start_speed=-2.6, drag=2.6, **AROUND), 24, spread=0.15),
        fx.once(fx.smoke("Veil Shroud", 0.9, 1.0, UMBRA, 0.7, lifetime=1.0, shape_extents=(0.45, 0.4, 0.2),
                         min_velocity=(0.0, 1.2, 0.0), max_velocity=(0.0, 2.6, 0.0), orbital_speed=2.6, drag=1.0,
                         **AROUND), 13, delay=0.2, spread=0.3),
        fx.once(strands("Veil Strands", 0.13, 1.0, INK, 1.1, 0.56, 0.2, 5.5, trail=0.55,
                        min_velocity=(0.0, 1.8, 0.0), max_velocity=(0.0, 3.0, 0.0), drag=0.8), 10, delay=0.1,
                spread=0.35),
        fx.once(fx.threads("Veil Threads", 0.03, 1.0, VOID, 1.0, lifetime=1.1, radius=0.52, height=0.2,
                           orbital_speed=6.0, trail=0.5, end_colour=VOID_DEEP, min_velocity=(0.0, 1.8, 0.0),
                           max_velocity=(0.0, 3.2, 0.0), drag=0.8, trail_segments=32), 12, delay=0.1, spread=0.4),
        fx.flash("Veil Light", 2.0, VOID, 0.5, 0.5, lift=1.45, delay=0.7),
        motes("Veil Close", 0.022, 26, VOID_HOT, 0.8, 0.4, delay=0.75, spread=0.2, offset=(0.0, 1.55, 0.0),
              gravity=(0.0, -0.5, 0.0), orbital_speed=2.0),
    ])


def veil_aura():
    """The veil while it lasts: now and then a wisp of smoke and a dim thread slip off the body. ~7 live particles,
    because every acolyte in view wears it for half an hour."""
    return warm(ParticleSystem(emitters=[
        fx.smoke("Veil Smoke", 0.75, 1.5, UMBRA, 0.42, lifetime=2.4, shape_extents=(0.3, 1.3, 0.2),
                 min_velocity=(0.0, 0.05, 0.0), max_velocity=(0.0, 0.25, 0.0), orbital_speed=0.5, **AROUND),
        fx.threads("Veil Threads", 0.018, 1.1, VOID, 0.75, lifetime=2.4, radius=0.42, height=1.3, orbital_speed=1.8,
                   trail=0.9, end_colour=VOID_DEEP),
        fx.sparks("Veil Motes", 0.014, VOID_HOT, 0.8, rate=1.6, lifetime=1.6, radius=0.42, height=1.7),
    ]), 2.6)


# --- Umbral Bloom ----------------------------------------------------------------------------

def umbral_bloom():
    """A flower of darkness opens around the caster, radius 8, ~1.5 s: smoke and a violet haze roll out over the ground,
    black and violet ribbons race through them, all turning the same way like petals, behind a thin uneven front."""
    def petals(name, width, count, speed, colour, end_colour, trail, turn, **overrides):
        return whips(name, width, count, speed, colour, end_colour, 1.0, trail, delay=0.05, noise=2.0,
                     simulation_space=hpar.SIM_LOCAL, shape_extents=(0.5, 0.5, 0.3), min_start_speed=speed * 0.45,
                     drag=2.0, noise_frequency=0.5, orbital_speed=turn, trail_segments=32, **AROUND, **overrides)

    rolling = dict(shape_extents=(0.8, 0.35, 0.5), min_start_speed=3.0, max_start_speed=14.0, drag=2.1,
                   orbital_speed=1.2, **AROUND)
    return ParticleSystem(emitters=[
        fx.flash("Bloom Light", 5.5, VOID, 1.0, 0.42, lift=0.9),
        fx.ground_front("Bloom Front", 1.4, 20.0, VOID, 0.6, 0.75),
        fx.once(fx.mist("Bloom Haze", 3.8, 1.0, HAZE, 0.32, lifetime=1.4, **rolling), 26, delay=0.03),
        fx.once(gloom("Bloom Smoke", 3.8, 1.0, UMBRA, 0.55, lifetime=1.4, **rolling), 34, delay=0.03),
        petals("Bloom Strands", 0.26, 22, 21.0, INK, INK, 0.4, 2.4, material_name=fx.BLOOD),
        petals("Bloom Threads", 0.07, 32, 23.0, VOID, VOID_DEEP, 0.34, 2.2),
        fx.once(fx.sparks("Bloom Dust", 0.04, VOID_HOT, 1.0, lifetime=1.2, radius=0.0, height=0.0,
                          shape_extents=(3.6, 1.4, 7.0), gravity=(0.0, 0.3, 0.0), orbital_speed=0.6), 30, delay=0.16,
                spread=0.2),
    ])


# --- Gloaming Trance -------------------------------------------------------------------------

def gloaming_proc():
    """The trance takes the hand, ~0.7 s: darkness snaps shut around it, then violet threads run over it."""
    return ParticleSystem(emitters=[
        fx.flash("Proc Light", 1.5, VOID, 0.9, 0.35, delay=0.1),
        fx.once(fx.smoke("Proc Smoke", 0.45, 1.0, UMBRA, 0.75, lifetime=0.65, shape_extents=(0.45, 0.0, 0.0),
                         min_start_speed=-3.0, max_start_speed=-1.6, drag=3.0, **BALL), 9),
        fx.once(wrap("Proc Strands", 0.06, 1.0, INK, 1.0, 0.6, 0.3, 11.0, 0.24, radial_acceleration=-2.0,
                     material_name=fx.BLOOD), 6),
        fx.once(wrap("Proc Threads", 0.026, 1.0, VOID, 1.0, 0.6, 0.3, 12.0, 0.22, VOID_DEEP,
                     radial_acceleration=-1.5), 10, delay=0.06, spread=0.08),
        fx.flash("Proc Flash", 0.3, VOID_HOT, 1.0, 0.12, delay=0.12, material=fx.SPARK),
        motes("Proc Motes", 0.016, 18, VOID_HOT, 0.6, 0.12, delay=0.12, min_start_speed=0.4, max_start_speed=2.0,
              drag=3.0),
    ])


def gloaming_aura():
    """While the trance waits, the hand smoulders: smoke rises off it, a few slow threads crawl around it."""
    return warm(ParticleSystem(emitters=[
        fx.halo("Trance Light", 0.75, 5.0, VOID_DEEP, 0.4, lifetime=0.7),
        fx.smoke("Trance Smoke", 0.32, 5.0, UMBRA, 0.6, lifetime=0.9, simulation_space=hpar.SIM_WORLD,
                 shape_extents=(0.07, 0.0, 0.0), min_velocity=(-0.05, 0.25, -0.05), max_velocity=(0.05, 0.6, 0.05),
                 **BALL),
        wrap("Trance Threads", 0.018, 8.0, VOID, 1.0, 1.0, 0.18, 5.0, 0.4, VOID_DEEP),
        fx.sparks("Trance Motes", 0.013, VOID_HOT, 0.9, rate=6.0, lifetime=0.9, radius=0.0, height=0.0,
                  simulation_space=hpar.SIM_WORLD, shape_extents=(0.12, 0.0, 0.0), min_velocity=(-0.05, 0.1, -0.05),
                  max_velocity=(0.05, 0.4, 0.05), **BALL),
    ]), 1.0)


# --- Void Resurgence -------------------------------------------------------------------------

def void_resurgence_burst():
    """What is left of the slain is drawn into the caster, ~1.4 s: threads, smoke and dust fall in from all around,
    faster and faster, the chest swallows them and answers with a dull violet pulse."""
    # Drag limits the speed, so what arrives circles at the chest instead of shooting through it.
    drawn_in = dict(radial_acceleration=-20.0, drag=4.0, offset=CHEST)
    return ParticleSystem(emitters=[
        fx.once(fx.smoke("Soul Smoke", 0.9, 1.0, UMBRA, 0.8, lifetime=0.8, shape_extents=(1.7, 0.0, 0.0),
                         orbital_speed=1.0, **BALL, **drawn_in), 14, spread=0.35),
        fx.once(wrap("Soul Threads", 0.034, 1.0, VOID, 1.0, 0.9, 2.1, 1.6, 0.3, VOID, **drawn_in), 20, spread=0.45),
        fx.once(wrap("Soul Spirits", 0.13, 1.0, VOID_DEEP, 0.6, 0.9, 2.0, 1.4, 0.38, material_name=fx.VEIL,
                     **drawn_in), 10, spread=0.4),
        motes("Soul Dust", 0.022, 44, VOID_HOT, 0.8, 2.1, spread=0.4, orbital_speed=1.4, noise_amplitude=0.4,
              **drawn_in),
        fx.flash("Swallow Light", 2.6, VOID, 0.8, 0.55, delay=0.62, offset=CHEST),
        whips("Swallow Threads", 0.022, 16, 4.5, VOID_HOT, VOID, 0.55, 0.14, delay=0.78,
              simulation_space=hpar.SIM_LOCAL, orbital_speed=6.0, orbit_axis=hpar.ORBIT_PER_PARTICLE, offset=CHEST),
    ])


def void_resurgence_aura():
    """15 s of borrowed life: a few threads climb the body and dust rises off it. ~16 live particles."""
    return warm(ParticleSystem(emitters=[
        fx.smoke("Life Smoke", 0.7, 1.5, UMBRA, 0.4, lifetime=1.8, shape_extents=(0.3, 0.9, 0.2),
                 min_velocity=(0.0, 0.3, 0.0), max_velocity=(0.0, 0.6, 0.0), **AROUND),
        fx.threads("Life Threads", 0.02, 2.6, VOID, 0.9, lifetime=1.7, radius=0.42, height=0.7, orbital_speed=2.6,
                   trail=0.6, end_colour=VOID_DEEP, min_velocity=(0.0, 0.45, 0.0), max_velocity=(0.0, 0.9, 0.0)),
        fx.sparks("Life Dust", 0.015, VOID_HOT, 0.9, rate=9.0, lifetime=1.4, radius=0.42, height=1.4,
                  min_velocity=(0.0, 0.25, 0.0), max_velocity=(0.0, 0.7, 0.0)),
    ]), 2.0)


EFFECTS = {
    "ShadowHandChannel.hpar": shadow_hand_channel,
    "ShadowRelease.hpar": shadow_release,
    "ShadowboltTrail.hpar": shadowbolt_trail,
    "ShadowboltImpact.hpar": shadowbolt_impact,
    "VeilBurst.hpar": veil_burst,
    "VeilAura.hpar": veil_aura,
    "UmbralBloom.hpar": umbral_bloom,
    "GloamingProc.hpar": gloaming_proc,
    "GloamingAura.hpar": gloaming_aura,
    "VoidResurgenceBurst.hpar": void_resurgence_burst,
    "VoidResurgenceAura.hpar": void_resurgence_aura,
}


if __name__ == "__main__":
    ac.main(EFFECTS)
