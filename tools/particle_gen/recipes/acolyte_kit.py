# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Curses, the drain, summons, the field of rot and the pet's effects of the acolyte. Run from the repo root::

    py -3.14 tools/particle_gen/recipes/acolyte_kit.py

Writes twenty systems into ``data/client/Particles/Acolyte/``. Read ``acolyte_common``'s docstring first.

Several curses can lie on one target, so each has its own place and its own movement: Frailty sags down from the
shoulders like ash, the Mire holds the feet, the plague swarms around the whole body, the Tangled Tongue is a tight
knot at the head. The void circle is drawn for summons and for nothing else.

==========================  ============  ==========  =======================================
File                        Attach        Lifetime    Notes
==========================  ============  ==========  =======================================
FrailtyApply.hpar           spine_03      one-shot    shadow
FrailtyAura.hpar            feet          looping     shadow
MireApply.hpar              feet          one-shot    blight
MireAura.hpar               feet          looping     blight, also Creeping Rot
PlagueApply.hpar            spine_03      one-shot    blight
PlagueAura.hpar             feet          looping     blight
TongueAura.hpar             feet          looping     shadow
DrainChannel.hpar           hand_r        looping     Drain Essence, on the caster
DrainBeamMotes.hpar         spine_03      one-shot    Drain Essence, each tick on the target
RotFieldGround.hpar         ground        looping     radius 8, as long as the field lies
RotFieldTick.hpar           spine_03      one-shot    each tick, and once when the field ends
GloomlingSummon.hpar        feet          one-shot    Call Gloomlings, Gloom Tether
BroodSummon.hpar            feet          one-shot    Brood Horror, the biggest of the summons
DusklingSummonCircle.hpar   feet          looping     Summon Duskling cast bar
DusklingSummonBurst.hpar    feet          one-shot    the Duskling steps out
WailBurst.hpar              feet          one-shot    dread, radius 8
RootTendrils.hpar           feet          one-shot    dread, holds as long as the root of 2 s
HealingBlight.hpar          feet          looping     Lingering Dread
EmpowerAura.hpar            feet          looping     on the pet, which is low and small
SharedNightHeal.hpar        spine_03      one-shot    on the pet
==========================  ============  ==========  =======================================
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import acolyte_common as ac
import fx_common as fx
from acolyte_common import (
    AROUND, BALL, BLIGHT, BLIGHT_DEEP, BLIGHT_HOT, DREAD, DREAD_DEEP, DREAD_HAZE, DREAD_HOT, DREAD_SMOKE, HAZE, INK,
    MURK, SICK, SINEW, SKULL, SLIME, STILL, UMBRA, VOID, VOID_DEEP, VOID_HOT, ParticleSystem, gloom, hpar, motes, plume,
    roots, shroud, splash, strands, warm, whips, wrap)

ASH = (0.62, 0.52, 0.78)          # the life that Frailty takes, violet gone grey
ASH_DEEP = (0.36, 0.28, 0.52)
SOUR = (0.66, 0.40, 0.42)         # Lingering Dread, rose gone stale
EARTH = (0.30, 0.25, 0.21)


# --- Curses ----------------------------------------------------------------------------------

def frailty_apply():
    """Strength is pulled off the target's shoulders, ~1.2 s: grey violet threads slide down the body, veils sag after
    them and ash falls."""
    return ParticleSystem(emitters=[
        fx.flash("Frailty Light", 2.0, VOID_DEEP, 0.7, 0.45),
        fx.once(fx.mist("Frailty Haze", 1.0, 1.0, HAZE, 0.32, lifetime=1.1, shape_extents=(0.35, 0.4, 0.2),
                        min_velocity=(0.0, -1.2, 0.0), max_velocity=(0.0, -0.3, 0.0), drag=1.0, **AROUND), 8),
        fx.once(gloom("Frailty Smoke", 0.9, 1.0, UMBRA, 0.7, lifetime=1.1, shape_extents=(0.35, 0.5, 0.2),
                      min_velocity=(0.0, -1.6, 0.0), max_velocity=(0.0, -0.4, 0.0), drag=1.0, **AROUND), 12,
                spread=0.1),
        fx.once(fx.threads("Frailty Threads", 0.03, 1.0, ASH, 1.0, lifetime=1.0, radius=0.42, height=0.5,
                           orbital_speed=-2.2, trail=0.5, end_colour=ASH_DEEP, min_velocity=(0.0, -1.9, 0.0),
                           max_velocity=(0.0, -0.8, 0.0), drag=0.9), 14, spread=0.2),
        fx.once(fx.sparks("Frailty Ash", 0.022, ASH, 1.0, lifetime=1.2, radius=0.45, height=0.7,
                          min_velocity=(-0.1, -1.0, -0.1), max_velocity=(0.1, -0.3, 0.1)), 26, spread=0.2),
    ])


def frailty_aura():
    """The curse while it lasts: grey violet threads slide slowly from the shoulders to the hips and ash trickles off.
    ~18 live particles."""
    return warm(ParticleSystem(emitters=[
        fx.mist("Weak Haze", 0.7, 2.2, ASH_DEEP, 0.24, lifetime=2.0, shape_extents=(0.32, 0.5, 0.2),
                offset=(0.0, 1.0, 0.0), min_velocity=(0.0, -0.4, 0.0), max_velocity=(0.0, -0.15, 0.0), **AROUND),
        fx.threads("Weak Threads", 0.024, 3.4, ASH, 0.95, lifetime=1.9, radius=0.38, height=0.35, orbital_speed=-1.0,
                   trail=0.8, end_colour=ASH_DEEP, offset=(0.0, 1.25, 0.0), min_velocity=(0.0, -0.7, 0.0),
                   max_velocity=(0.0, -0.35, 0.0), drag=0.1, noise_amplitude=0.4),
        fx.sparks("Weak Ash", 0.017, ASH, 0.9, rate=7.0, lifetime=1.6, radius=0.4, height=0.6, offset=(0.0, 0.9, 0.0),
                  min_velocity=(-0.05, -0.55, -0.05), max_velocity=(0.05, -0.2, 0.05)),
    ]), 2.0)


def mire_apply():
    """The ground turns to bog under the target, ~1.4 s: a dull ring runs out, black slime climbs the legs, bubbles
    rise and mud splashes."""
    return ParticleSystem(emitters=[
        fx.flash("Bog Light", 2.4, BLIGHT_DEEP, 0.7, 0.5, lift=0.25),
        fx.ground_front("Bog Front", 0.6, 3.4, BLIGHT_DEEP, 0.5, 0.6),
        fx.once(gloom("Bog Murk", 1.4, 1.0, MURK, 0.7, lifetime=1.4, shape_extents=(0.7, 0.2, 0.9), min_start_speed=0.2,
                      max_start_speed=1.2, drag=1.6, **AROUND), 16, spread=0.15),
        roots("Bog Slime", 0.16, 9, SLIME, 1.2, 0.42, 0.8, turn=2.6),
        fx.once(fx.threads("Bog Threads", 0.03, 1.0, BLIGHT, 1.0, lifetime=1.2, radius=0.75, height=0.12,
                           orbital_speed=1.6, trail=0.6, end_colour=BLIGHT_DEEP, shape_extents=(0.75, 0.12, 0.8),
                           radial_acceleration=-0.6, noise_amplitude=3.0), 10, spread=0.25),
        splash("Bog Splash", 0.035, 14, 2.6, 0.5, offset=(0.0, 0.15, 0.0)),
        fx.once(fx.bubbles("Bog Bubbles", 0.07, BLIGHT, 0.8, 0.9, radius=0.6, height=0.1), 12, delay=0.1, spread=0.35),
    ])


def mire_aura():
    """The bog holds the feet: slime winds slowly around the ankles, green threads crawl over the ground and a bubble
    bursts now and then. ~19 live particles."""
    return warm(ParticleSystem(emitters=[
        fx.mist("Mire Mist", 1.0, 3.6, SICK, 0.2, lifetime=2.4, shape_extents=(0.45, 0.12, 0.5), orbital_speed=0.3,
                min_velocity=STILL, max_velocity=(0.0, 0.08, 0.0), **AROUND),
        strands("Mire Slime", 0.12, 3.0, SLIME, 2.2, 0.3, 0.45, 1.5, trail=1.0),
        fx.threads("Mire Threads", 0.024, 2.6, BLIGHT, 0.95, lifetime=2.0, radius=0.55, height=0.1, orbital_speed=1.1,
                   trail=0.8, end_colour=BLIGHT_DEEP, shape_extents=(0.5, 0.1, 0.5), noise_amplitude=2.0,
                   min_velocity=STILL, max_velocity=(0.0, 0.1, 0.0)),
        fx.bubbles("Mire Bubbles", 0.055, BLIGHT, 0.8, 1.1, radius=0.5, height=0.08, rate=2.5),
    ]), 2.4)


def plague_apply():
    """A cloud of spores breaks open on the target, ~1.2 s: a sick mist rolls out and hundreds of grains seem to swarm
    in it, turning around the body."""
    return ParticleSystem(emitters=[
        fx.flash("Spore Light", 2.0, BLIGHT, 0.6, 0.4),
        fx.once(fx.mist("Spore Mist", 1.2, 1.0, SICK, 0.42, lifetime=1.2, simulation_space=hpar.SIM_WORLD,
                        shape_extents=(0.2, 0.0, 0.0), min_start_speed=0.5, max_start_speed=2.4, drag=2.4, **BALL), 14),
        fx.once(fx.smoke("Spore Murk", 0.9, 1.0, MURK, 0.6, lifetime=1.1, simulation_space=hpar.SIM_WORLD,
                         shape_extents=(0.2, 0.0, 0.0), min_start_speed=0.4, max_start_speed=2.0, drag=2.4, **BALL), 8),
        motes("Spore Swarm", 0.026, 60, BLIGHT, 1.15, 0.25, min_start_speed=0.5, max_start_speed=4.2, drag=3.0,
              orbital_speed=2.4, noise_amplitude=3.0),
        whips("Spore Threads", 0.022, 14, 4.5, BLIGHT_HOT, BLIGHT_DEEP, 0.6, 0.14, noise=12.0),
    ])


def plague_aura():
    """The plague keeps its victim company: a loose swarm of spores drifts around the whole body in a thin sick mist.
    ~27 live particles."""
    return warm(ParticleSystem(emitters=[
        fx.mist("Plague Mist", 1.0, 2.2, SICK, 0.16, lifetime=2.4, shape_extents=(0.35, 1.3, 0.3), orbital_speed=0.5,
                **AROUND),
        fx.sparks("Plague Swarm", 0.022, BLIGHT, 0.95, rate=13.0, lifetime=1.9, radius=0.5, height=1.5,
                  orbital_speed=1.3, noise_amplitude=2.4, noise_frequency=1.2),
        fx.threads("Plague Threads", 0.015, 1.5, BLIGHT, 0.8, lifetime=1.6, radius=0.48, height=1.3, orbital_speed=1.8,
                   trail=0.45, end_colour=BLIGHT_DEEP, noise_amplitude=2.5),
    ]), 2.4)


def tongue_aura():
    """Words are tied into a knot: lilac threads run in tight loops around the head, a thin ring of handwriting turns
    with them and black strands pull it shut. ~13 live particles."""
    head = (0.0, 1.78, 0.0)
    words = fx.lasting_sigil("Tongue Words", 1.0, VOID, 0.6, spin=-0.8, material=fx.SCRIPT, period=3.0)
    words.offset = head
    return warm(ParticleSystem(emitters=[
        words,
        strands("Tongue Strands", 0.05, 3.0, INK, 1.0, 0.27, 0.14, -4.5, trail=0.5, offset=(0.0, 1.68, 0.0)),
        fx.threads("Tongue Threads", 0.018, 5.0, VOID, 1.0, lifetime=1.1, radius=0.27, height=0.18, orbital_speed=5.0,
                   trail=0.36, end_colour=VOID_DEEP, offset=(0.0, 1.66, 0.0), noise_amplitude=0.8, noise_frequency=3.0),
        fx.sparks("Tongue Dust", 0.013, VOID_HOT, 0.8, rate=4.0, lifetime=1.2, radius=0.32, height=0.3,
                  offset=(0.0, 1.6, 0.0)),
    ]), 1.5)


# --- Drain Essence ---------------------------------------------------------------------------

def drain_channel():
    """The hand drinks: long threads and dust fall into it from the air around, faster and faster, into a dark heart
    with a lilac point."""
    drawn_in = dict(radial_acceleration=-9.0, drag=3.0)
    return warm(ParticleSystem(emitters=[
        fx.halo("Drain Light", 0.9, 8.0, VOID_DEEP, 0.7, lifetime=0.5),
        fx.smoke("Drain Heart", 0.38, 11.0, UMBRA, 1.0, lifetime=0.5, shape_extents=(0.05, 0.0, 0.0),
                 min_angular_velocity=-3.0, max_angular_velocity=3.0, **BALL),
        wrap("Drain Strands", 0.06, 7.0, INK, 1.0, 0.8, 0.65, 2.6, 0.32, material_name=fx.BLOOD, **drawn_in),
        wrap("Drain Threads", 0.02, 16.0, VOID, 1.0, 0.8, 0.7, 2.4, 0.26, VOID, **drawn_in),
        fx.core("Drain Core", 0.06, 12.0, VOID_HOT, 0.8, lifetime=0.25),
        fx.sparks("Drain Dust", 0.015, VOID_HOT, 1.0, rate=26.0, lifetime=0.8, radius=0.0, height=0.0,
                  shape_extents=(0.75, 0.0, 0.0), orbital_speed=2.4, min_velocity=STILL, max_velocity=STILL,
                  noise_amplitude=0.3, **BALL, **drawn_in),
    ]), 0.9)


def drain_beam_motes():
    """Each tick tears essence out of the victim's chest, ~0.8 s: long threads come loose, curl and fade upwards, dust
    follows them. Under 45 particles, it repeats."""
    return ParticleSystem(emitters=[
        fx.flash("Tear Light", 1.3, VOID_DEEP, 0.7, 0.35),
        fx.once(fx.smoke("Tear Smoke", 0.65, 1.0, UMBRA, 0.7, lifetime=0.8, simulation_space=hpar.SIM_WORLD,
                         shape_extents=(0.2, 0.0, 0.0), min_start_speed=0.3, max_start_speed=1.4, drag=2.0,
                         gravity=(0.0, 1.2, 0.0), **BALL), 6),
        fx.once(wrap("Tear Threads", 0.026, 1.0, VOID_HOT, 1.0, 0.8, 0.22, 4.0, 0.34, VOID_DEEP,
                     simulation_space=hpar.SIM_WORLD, min_start_speed=0.8, max_start_speed=2.6, drag=1.2,
                     gravity=(0.0, 1.8, 0.0), noise_amplitude=3.0), 9, spread=0.15),
        motes("Tear Dust", 0.018, 18, VOID_HOT, 0.8, 0.25, spread=0.1, simulation_space=hpar.SIM_WORLD,
              min_start_speed=0.4, max_start_speed=2.0, drag=1.6, gravity=(0.0, 1.6, 0.0)),
    ])


# --- Rot Field -------------------------------------------------------------------------------

def rot_field_ground():
    """The ground rots, radius 8, for as long as the field lies: murk and a sick mist creep over it, slime reaches up
    and sinks back, green threads crawl between, small bubbles rise. A frayed ring marks where it ends."""
    everywhere = dict(shape_extents=(4.0, 0.1, 7.4), **AROUND)
    creep = dict(min_velocity=(-0.2, 0.0, -0.2), max_velocity=(0.2, 0.08, 0.2), orbital_speed=0.08)
    return warm(ParticleSystem(emitters=[
        fx.lasting_sigil("Field Edge", 19.5, BLIGHT_DEEP, 0.4, spin=0.05, material=fx.RING, period=5.0),
        fx.mist("Field Mist", 4.4, 10.0, SICK, 0.3, lifetime=3.6, **everywhere, **creep),
        gloom("Field Murk", 4.4, 8.0, MURK, 0.42, lifetime=3.6, **everywhere, **creep),
        strands("Field Slime", 0.20, 7.0, SLIME, 1.9, 4.0, 0.02, 0.25, trail=1.3, shape_extents=(4.0, 0.02, 7.0),
                min_velocity=(-0.2, 1.0, -0.2), max_velocity=(0.2, 1.9, 0.2), gravity=(0.0, -1.6, 0.0), drag=0.0,
                noise_amplitude=2.2, noise_frequency=1.1),
        fx.threads("Field Threads", 0.05, 16.0, BLIGHT, 0.95, lifetime=2.2, radius=4.0, height=0.1, orbital_speed=0.28,
                   trail=0.8, end_colour=BLIGHT_DEEP, shape_extents=(4.0, 0.1, 7.4), min_velocity=(-0.5, 0.0, -0.5),
                   max_velocity=(0.5, 0.08, 0.5), noise_amplitude=2.6, noise_frequency=0.7, trail_segments=32),
        fx.bubbles("Field Bubbles", 0.15, BLIGHT, 0.85, 1.3, radius=4.0, height=0.1, rate=18.0,
                   shape_extents=(4.0, 0.1, 7.4)),
    ]), 3.6)


def rot_field_tick():
    """The field bites, ~0.6 s: a few strings of acid leap off, murk puffs up. Under 30 particles, it repeats."""
    return ParticleSystem(emitters=[
        fx.flash("Bite Light", 1.1, BLIGHT, 0.6, 0.3),
        fx.once(fx.smoke("Bite Murk", 0.6, 1.0, MURK, 0.65, lifetime=0.65, simulation_space=hpar.SIM_WORLD,
                         shape_extents=(0.2, 0.0, 0.0), min_start_speed=0.3, max_start_speed=1.2, drag=2.4, **BALL), 5),
        splash("Bite Splash", 0.034, 14, 2.8, 0.5),
        motes("Bite Spores", 0.018, 8, BLIGHT, 0.6, 0.2, simulation_space=hpar.SIM_WORLD, min_start_speed=0.3,
              max_start_speed=1.6, drag=2.0),
    ])


# --- Summons ---------------------------------------------------------------------------------

def summon(size, circle_life, smoke_count, strand_count, thread_count, reach):
    """What all summons share, scaled by the ``size`` of the circle: it draws itself on the ground, darkness wells up
    out of it, strands and threads climb the rising smoke to about ``reach``."""
    radius = size * 0.36
    rise = dict(min_velocity=(0.0, reach * 0.3, 0.0), max_velocity=(0.0, reach * 1.05, 0.0), drag=0.7)
    return [
        fx.sigil("Summon Circle", size, VOID, 0.95, circle_life, spin=0.35, material=fx.VOID_CIRCLE),
        fx.flash("Summon Light", size * 1.3, VOID, 0.75, 0.6, lift=reach * 0.3, delay=0.22),
        fx.once(fx.mist("Summon Haze", size * 0.42, 1.0, HAZE, 0.36, lifetime=1.2,
                        shape_extents=(radius * 0.6, 0.3, radius), orbital_speed=1.0, **AROUND, **rise),
                smoke_count // 2, delay=0.15, spread=0.4),
        fx.once(plume("Summon Smoke", size * 0.42, 1.0, UMBRA, 0.65, lifetime=1.2,
                      shape_extents=(radius * 0.6, 0.3, radius), orbital_speed=1.2, **AROUND, **rise),
                smoke_count, delay=0.12, spread=0.45),
        fx.once(strands("Summon Strands", 0.045 * size ** 0.8, 1.0, INK, 1.15, radius, 0.05, 1.8, trail=0.7,
                        radial_acceleration=-0.8, **rise), strand_count, delay=0.18, spread=0.4),
        fx.once(fx.threads("Summon Threads", 0.014 * size ** 0.8, 1.0, VOID, 1.0, lifetime=1.1, radius=radius,
                           height=0.05, orbital_speed=2.4, trail=0.5, noise_amplitude=1.6, end_colour=VOID_DEEP,
                           trail_segments=32, radial_acceleration=-0.8, **rise), thread_count, delay=0.2, spread=0.45),
    ]


def gloomling_summon():
    """Two or three small shades slip through, ~1.4 s: a small circle, a low well of smoke, spirits that dart out over
    the ground."""
    return ParticleSystem(emitters=[
        *summon(2.8, 1.2, 14, 8, 12, 1.6),
        whips("Gloomling Spirits", 0.03, 14, 5.0, VOID_HOT, VOID_DEEP, 0.75, 0.24, delay=0.35, spread=0.15, noise=12.0,
              shape_extents=(0.6, 0.15, 0.2), min_start_speed=1.5, simulation_space=hpar.SIM_LOCAL, orbital_speed=2.0,
              **AROUND),
    ])


def brood_summon():
    """The horror breaks through, ~1.9 s: a circle as wide as a room, a pillar of smoke, thick black limbs that reach
    out of the ground, and dust that is thrown up."""
    return ParticleSystem(emitters=[
        *summon(6.0, 1.8, 26, 14, 20, 3.4),
        fx.once(fx.sparks("Brood Dust", 0.035, VOID_HOT, 1.0, lifetime=1.2, radius=1.6, height=0.4,
                          min_velocity=(-0.4, 0.8, -0.4), max_velocity=(0.4, 3.6, 0.4), drag=1.4), 30, delay=0.3,
                spread=0.4),
    ])


def duskling_summon_burst():
    """The Duskling steps out, ~1.3 s: the circle of the cast flares and breaks, darkness wells up and threads are
    flung away from it."""
    return ParticleSystem(emitters=[
        *summon(3.2, 1.0, 18, 10, 14, 2.0),
        whips("Duskling Threads", 0.03, 20, 6.0, VOID_HOT, VOID, 0.65, 0.18, delay=0.3, noise=8.0,
              shape_extents=(0.7, 0.4, 0.2), min_start_speed=2.0, simulation_space=hpar.SIM_LOCAL, orbital_speed=3.0,
              **AROUND),
    ])


def duskling_summon_circle():
    """While the Duskling is called: the circle turns on the ground, smoke creeps along its rim, strands grow out of
    it and threads are drawn in to the middle. ~44 live particles."""
    return warm(ParticleSystem(emitters=[
        fx.lasting_sigil("Call Circle", 3.0, VOID, 0.9, spin=0.3, material=fx.VOID_CIRCLE, period=4.0),
        fx.mist("Call Haze", 0.95, 5.0, HAZE, 0.24, lifetime=1.8, shape_extents=(1.25, 0.15, 0.4), orbital_speed=0.5,
                **AROUND),
        gloom("Call Smoke", 1.0, 7.0, UMBRA, 0.6, lifetime=1.8, shape_extents=(1.3, 0.15, 0.4), orbital_speed=0.6,
              min_velocity=(0.0, 0.05, 0.0), max_velocity=(0.0, 0.3, 0.0), **AROUND),
        strands("Call Strands", 0.10, 4.0, INK, 1.5, 1.25, 0.05, 1.4, trail=0.8, min_velocity=(0.0, 0.3, 0.0),
                max_velocity=(0.0, 0.9, 0.0), radial_acceleration=-0.5),
        fx.threads("Call Threads", 0.026, 7.0, VOID, 1.0, lifetime=1.5, radius=1.3, height=0.1, orbital_speed=1.6,
                   trail=0.6, end_colour=VOID_DEEP, min_velocity=(0.0, 0.15, 0.0), max_velocity=(0.0, 0.8, 0.0),
                   radial_acceleration=-0.8),
        fx.sparks("Call Dust", 0.018, VOID_HOT, 0.9, rate=9.0, lifetime=1.4, radius=1.0, height=0.2,
                  min_velocity=(0.0, 0.2, 0.0), max_velocity=(0.0, 0.9, 0.0)),
    ]), 2.0)


# --- Dread -----------------------------------------------------------------------------------

def wail_burst():
    """The lost scream, radius 8, ~1.4 s: a front runs out, threads shiver after it over low black smoke, and one great
    face hangs above the caster for a moment."""
    rolling = dict(shape_extents=(0.7, 0.35, 0.5), min_start_speed=3.0, max_start_speed=14.0, drag=2.1, **AROUND)
    return ParticleSystem(emitters=[
        fx.flash("Wail Light", 4.5, DREAD_DEEP, 1.0, 0.45, lift=1.2),
        fx.ground_front("Wail Front", 1.2, 20.0, DREAD, 0.6, 0.65),
        fx.once(fx.mist("Wail Haze", 3.4, 1.0, DREAD_HAZE, 0.3, lifetime=1.3, **rolling), 16, delay=0.03),
        fx.once(gloom("Wail Smoke", 3.6, 1.0, DREAD_SMOKE, 0.55, lifetime=1.3, **rolling), 28, delay=0.03),
        whips("Wail Threads", 0.06, 40, 21.0, DREAD_HOT, DREAD_DEEP, 0.85, 0.22, delay=0.04, spread=0.2, noise=20.0,
              noise_frequency=1.2, simulation_space=hpar.SIM_LOCAL, shape_extents=(0.5, 0.9, 0.3), min_start_speed=9.0,
              drag=2.2, trail_segments=32, offset=(0.0, 0.3, 0.0), **AROUND),
        shroud("Wail Shroud", 1.6, offset=(0.0, 2.8, 0.0), delay=0.04),
        fx.skull("Wail Face", 1.6, SKULL, 0.6, 1.05, offset=(0.0, 2.7, 0.0), rise=0.4, delay=0.1),
    ])


def root_tendrils():
    """Black sinew breaks out of the ground and closes around the legs, ~2.1 s, as long as the root holds. Rose threads
    run up along it, smoke lies at the feet."""
    return ParticleSystem(emitters=[
        fx.flash("Grip Light", 2.0, DREAD_DEEP, 0.8, 0.5, lift=0.3),
        fx.once(fx.mist("Grip Haze", 1.1, 1.0, DREAD_HAZE, 0.5, lifetime=2.0, shape_extents=(0.35, 0.6, 0.3),
                        orbital_speed=-0.4, **AROUND), 10, spread=0.5),
        fx.once(gloom("Grip Smoke", 1.3, 1.0, DREAD_SMOKE, 0.65, lifetime=1.9, shape_extents=(0.55, 0.15, 0.6),
                      orbital_speed=-0.4, **AROUND), 14, spread=0.4),
        roots("Grip Sinews", 0.22, 16, SINEW, 1.8, 0.5, 1.2, turn=-1.3, spread=0.25),
        fx.once(fx.threads("Grip Threads", 0.026, 1.0, DREAD, 1.0, lifetime=1.3, radius=0.44, height=0.1,
                           orbital_speed=-2.6, trail=0.6, end_colour=DREAD_DEEP, min_velocity=(0.0, 0.4, 0.0),
                           max_velocity=(0.0, 0.9, 0.0)), 12, delay=0.15, spread=0.7),
        fx.chips("Grip Earth", 0.035, 14, EARTH, 2.2, shape_extents=(0.45, 0.02, 0.2), **AROUND),
    ])


def healing_blight():
    """Lingering Dread, a curse on healing: stale rose threads sink around the chest and grains trickle down. Sparse,
    ~30 live particles."""
    return warm(ParticleSystem(emitters=[
        fx.mist("Stale Haze", 0.75, 3.2, DREAD_HAZE, 0.42, lifetime=1.9, shape_extents=(0.3, 0.6, 0.2),
                offset=(0.0, 0.8, 0.0), min_velocity=(0.0, -0.25, 0.0), max_velocity=(0.0, -0.05, 0.0), **AROUND),
        fx.threads("Stale Threads", 0.028, 5.0, SOUR, 1.0, lifetime=1.8, radius=0.38, height=0.4, orbital_speed=2.0,
                   trail=0.6, end_colour=DREAD_DEEP, offset=(0.0, 1.0, 0.0), min_velocity=(0.0, -0.3, 0.0),
                   max_velocity=(0.0, -0.1, 0.0)),
        fx.sparks("Stale Grains", 0.022, SOUR, 1.0, rate=9.0, lifetime=1.6, radius=0.4, height=0.9,
                  offset=(0.0, 0.5, 0.0), min_velocity=(-0.05, -0.4, -0.05), max_velocity=(0.05, -0.1, 0.05)),
    ]), 1.9)


# --- The pet ---------------------------------------------------------------------------------

def empower_aura():
    """The Duskling is filled with shadow: dark flames of smoke lick up its body, violet threads wind through them.
    ~21 live particles, no higher than its back."""
    return warm(ParticleSystem(emitters=[
        fx.mist("Power Haze", 0.7, 3.0, HAZE, 0.26, lifetime=1.1, shape_extents=(0.35, 0.4, 0.3),
                min_velocity=(0.0, 0.3, 0.0), max_velocity=(0.0, 0.7, 0.0), **AROUND),
        fx.smoke("Power Smoke", 0.6, 5.0, UMBRA, 0.65, lifetime=1.1, shape_extents=(0.35, 0.4, 0.3),
                 min_velocity=(0.0, 0.4, 0.0), max_velocity=(0.0, 1.0, 0.0), **AROUND),
        fx.threads("Power Threads", 0.026, 6.0, VOID, 1.0, lifetime=1.2, radius=0.48, height=0.4, orbital_speed=3.2,
                   trail=0.5, end_colour=VOID_DEEP, min_velocity=(0.0, 0.3, 0.0), max_velocity=(0.0, 0.8, 0.0)),
        fx.sparks("Power Dust", 0.018, VOID_HOT, 0.95, rate=9.0, lifetime=1.0, radius=0.45, height=0.6,
                  min_velocity=(0.0, 0.3, 0.0), max_velocity=(0.0, 1.1, 0.0)),
    ]), 1.2)


def shared_night_heal():
    """The night flows into the pet, ~0.8 s: violet threads and dust fall into its chest, which takes them with a soft
    pulse."""
    drawn_in = dict(radial_acceleration=-16.0, drag=4.0)
    return ParticleSystem(emitters=[
        fx.once(wrap("Night Threads", 0.026, 1.0, VOID, 1.0, 0.75, 1.1, 2.2, 0.28, VOID_HOT, **drawn_in), 10,
                spread=0.18),
        motes("Night Dust", 0.018, 20, VOID_HOT, 0.7, 1.1, spread=0.2, orbital_speed=1.8, **drawn_in),
        fx.flash("Night Light", 1.5, VOID, 0.6, 0.45, delay=0.35),
    ])


EFFECTS = {
    "FrailtyApply.hpar": frailty_apply,
    "FrailtyAura.hpar": frailty_aura,
    "MireApply.hpar": mire_apply,
    "MireAura.hpar": mire_aura,
    "PlagueApply.hpar": plague_apply,
    "PlagueAura.hpar": plague_aura,
    "TongueAura.hpar": tongue_aura,
    "DrainChannel.hpar": drain_channel,
    "DrainBeamMotes.hpar": drain_beam_motes,
    "RotFieldGround.hpar": rot_field_ground,
    "RotFieldTick.hpar": rot_field_tick,
    "GloomlingSummon.hpar": gloomling_summon,
    "BroodSummon.hpar": brood_summon,
    "DusklingSummonCircle.hpar": duskling_summon_circle,
    "DusklingSummonBurst.hpar": duskling_summon_burst,
    "WailBurst.hpar": wail_burst,
    "RootTendrils.hpar": root_tendrils,
    "HealingBlight.hpar": healing_blight,
    "EmpowerAura.hpar": empower_aura,
    "SharedNightHeal.hpar": shared_night_heal,
}


if __name__ == "__main__":
    ac.main(EFFECTS)
