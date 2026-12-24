# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Sister Mereth, the Mourning Voice (Hollow Choir, boss 2). Run from the repo root::

    python tools/particle_gen/recipes/hollow_choir_mereth.py [name ...]

Art direction: a lament. Voices are faint spirits in grey blue and pale lilac, and long threads that sway like notes
that are held. A cry is a front of hairlines that leaves the chest and runs over the floor. Silence is the opposite: a
dusk over the floor in which sparks hang still, dim, and sink, and in which every line runs inwards.

==========================  ==========  ==================================================
File                        Lifetime    Kit
==========================  ==========  ==================================================
Mereth_LamentCast.hpar      one-shot    Lament CASTING (3 s, can be interrupted)
Mereth_LamentRelease.hpar   one-shot    Lament CAST_SUCCEEDED, reaches 17 units
Mereth_VoicesCast.hpar      one-shot    Mourning Voices CASTING (2 s)
Mereth_ChorusVeil.hpar      looping     Mourning Chorus AURA_IDLE on Mereth
Mereth_SilentGround.hpar    looping     Silent Place GROUND_ACTIVE (12 s, radius 4.5)
Mereth_SilentPulse.hpar     one-shot    Silent Place pulse IMPACT (every second)
==========================  ==========  ==================================================
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import hollow_choir_common as hc
from hollow_choir_common import FLAT, Burst, ParticleSystem, color_curve, hpar, rgba

VOICE_WHITE = (0.90, 0.92, 1.00)
VOICE_BLUE = (0.52, 0.68, 0.92)
VOICE_LILAC = (0.70, 0.58, 0.94)
VOICE_MIST = (0.60, 0.66, 0.84)
# What the silence does to the light.
HUSH_GLINT = (0.66, 0.70, 0.86)
HUSH_DUSK = (0.12, 0.12, 0.22)

CHEST = (0.0, 1.35, 0.0)
SILENT_RADIUS = 4.5


def sung(name, width, colour, alpha, lifetime, speed, trail=0.55, **overrides):
    """Notes: long threads that leave a point and sway to and fro on their way."""
    params = dict(shape=hpar.SHAPE_SPHERE, shape_extents=(0.12, 0.0, 0.0), offset=CHEST, min_start_speed=speed * 0.45,
                  max_start_speed=speed, min_velocity=FLAT, max_velocity=FLAT, drag=1.4, noise_amplitude=7.0,
                  noise_frequency=1.5, trail_segments=40)
    params.update(overrides)
    return fx.threads(name, width, 1.0, colour, alpha, lifetime, 0.0, 0.0, 0.0, trail, **params)


def lament_cast():
    """3 s: the lament swells. Cry after cry leaves the chest, closer and closer together and each one brighter, notes
    sway away from her with every cry, and faint spirits gather and rise around her."""
    cries = (0.0, 0.55, 1.05, 1.47, 1.82, 2.12, 2.38, 2.6, 2.78)
    soft = hc.wave("Soft Cries", 0.25, 1.2, VOICE_BLUE, 0.55, 0.7, height=1.35)
    loud = hc.wave("Loud Cries", 0.25, 1.9, VOICE_WHITE, 0.90, 0.6, height=1.35, end_colour=VOICE_LILAC)
    notes = sung("Notes", 0.040, VOICE_WHITE, 1.0, 1.15, 3.2, end_colour=VOICE_LILAC, trail=0.7)
    notes.loop = False
    notes.bursts = [Burst(t, 4 + i) for i, t in enumerate(cries)]
    notes.spawn_rate, notes.duration, notes.max_particles = 0.0, 2.85, 74
    return ParticleSystem(emitters=[
        fx.once(hc.ground_mist("Lament Mist", 1.4, 1.0, VOICE_MIST, 0.16, 1.4, 1.1), 14, spread=2.5),
        hc.beats(hc.wave("Floor Cries", 0.43, 2.6, VOICE_BLUE, 0.55, 0.9), tuple(t + 0.2 for t in cries)),
        hc.beats(soft, cries[:4]),
        hc.beats(loud, cries[4:]),
        fx.once(fx.spirits("Mourners", 0.26, 1.0, VOICE_BLUE, 0.50, 1.4, 0.75, 0.6, rise=1.3, end_colour=VOICE_LILAC,
                           trail_segments=40), 18, spread=2.7),
        notes,
        fx.once(fx.sparks("Tears", 0.034, VOICE_WHITE, 1.0, 1.2, 0.8, 1.2, min_velocity=(-0.05, 0.4, -0.05),
                          max_velocity=(0.05, 1.3, 0.05)), 34, spread=2.6),
    ])


def lament_release():
    """The cry, 1.1 s: hairline fronts race over the floor to 17 units, with threads of the voice in front of them and a
    trail of mist, spirits are blown away from her."""
    along_floor = dict(shape=hpar.SHAPE_CYLINDER, shape_extents=(0.5, 0.0, 0.1), min_velocity=FLAT, max_velocity=FLAT)
    return ParticleSystem(emitters=[
        fx.flash("Cry Light", 3.6, VOICE_LILAC, 0.8, 0.35, lift=1.3),
        fx.once(fx.mist("Cry Mist", 2.6, 1.0, VOICE_MIST, 0.20, 1.2, offset=(0.0, 0.5, 0.0), **along_floor,
                        **hc.reach(12.0, 2.6, 1.2)), 34),
        hc.wave("Cry Front", 0.9, 17.0, VOICE_WHITE, 1.0, 1.05, growth=0.5, end_colour=VOICE_BLUE, count=2,
                spacing=0.05),
        hc.wave("Cry Echo", 0.9, 14.9, VOICE_LILAC, 0.7, 1.05, delay=0.1, growth=0.5),
        hc.wave("Cry Inner Front", 0.6, 5.0, VOICE_WHITE, 0.8, 0.7, delay=0.18, count=2, spacing=0.06),
        fx.once(sung("Cry Threads", 0.075, VOICE_WHITE, 1.0, 1.0, 0.0, trail=0.26, end_colour=VOICE_BLUE,
                     min_lifetime=0.9, **dict(along_floor, offset=(0.0, 0.55, 0.0), shape_extents=(0.5, 0.9, 0.1)),
                     noise_amplitude=22.0, noise_frequency=0.8, **hc.reach(16.2, 3.0, 1.0)), 52, spread=0.05),
        fx.once(fx.spirits("Cry Spirits", 0.34, 1.0, VOICE_BLUE, 0.34, 1.1, 0.5, 1.2, rise=1.2, end_colour=VOICE_LILAC,
                           min_start_speed=4.0, max_start_speed=13.0, drag=2.0, noise_amplitude=7.0, trail_segments=40),
                18),
    ])


def voices_cast():
    """2 s: voices are called and come. Three rings leave her over the floor, threads come from all around and wind into
    her chest, spirits circle her, and at the end a brighter front runs out to 3.1."""
    call = hc.beats(hc.wave("Calling Rings", 0.3, 1.8, VOICE_BLUE, 0.8, 0.8, growth=0.5, hold=0.9), (0.0, 0.65, 1.25))
    coming = color_curve((0.0, rgba(VOICE_LILAC, 0.0)), (0.3, rgba(VOICE_LILAC, 0.8)), (0.85, rgba(VOICE_WHITE, 1.0)),
                         (1.0, rgba(VOICE_WHITE, 0.0)))
    return ParticleSystem(emitters=[
        fx.once(hc.ground_mist("Voices Mist", 1.4, 1.0, VOICE_MIST, 0.16, 1.2, 1.4), 12, spread=1.5),
        call,
        fx.once(fx.threads("Called Voices", 0.036, 1.0, VOICE_WHITE, 1.0, 0.75, 0.0, 0.0, 2.8, 0.40,
                           shape=hpar.SHAPE_SPHERE, shape_extents=(1.9, 0.0, 0.0), offset=CHEST, min_velocity=FLAT,
                           max_velocity=FLAT, attractor_position=CHEST, attractor_strength=9.0, noise_amplitude=2.5,
                           drag=0.5, min_lifetime=0.62, trail_segments=32, color_over_lifetime=coming), 62, spread=1.6),
        fx.once(fx.threads("Circling Voices", 0.26, 1.0, VOICE_BLUE, 0.50, 1.2, 0.95, 1.2, 2.2, 0.9,
                           end_colour=VOICE_LILAC, min_velocity=(-0.1, 0.4, -0.1), max_velocity=(0.1, 0.9, 0.1),
                           noise_amplitude=2.6,
                           trail_segments=40, material_name=fx.VEIL), 14, spread=1.75),
        hc.wave("Crescendo", 0.4, 3.1, VOICE_WHITE, 1.0, 0.55, delay=1.65, count=2, spacing=0.06,
                end_colour=VOICE_LILAC),
        fx.once(sung("Crescendo Notes", 0.036, VOICE_WHITE, 1.0, 0.7, 6.0, end_colour=VOICE_LILAC, trail=0.35), 22,
                delay=1.65),
    ])


def chorus_veil():
    """A veil of voices as long as the chorus sings: threads run on a shell around her body, each on a way of its own,
    faint spirits rise in it, a thin ring lies at her feet."""
    return hc.warm(ParticleSystem(emitters=[
        fx.threads("Veil Threads", 0.032, 9.0, VOICE_BLUE, 0.9, 2.2, 0.0, 0.0, 1.5, 0.75, end_colour=VOICE_LILAC,
                   shape=hpar.SHAPE_SPHERE, shape_extents=(1.05, 0.0, 0.0), offset=(0.0, 1.1, 0.0), min_velocity=FLAT,
                   max_velocity=FLAT, orbit_axis=hpar.ORBIT_PER_PARTICLE, noise_amplitude=0.0, trail_segments=32),
        fx.spirits("Veil Spirits", 0.24, 2.6, VOICE_BLUE, 0.34, 1.9, 0.75, 0.6, rise=0.7, end_colour=VOICE_LILAC,
                   noise_amplitude=1.2),
        hc.lasting_ring("Veil Ring", 1.05, VOICE_BLUE, 0.35, lines=1),
        fx.sparks("Veil Motes", 0.026, VOICE_WHITE, 0.9, 2.2, 0.95, 1.7, rate=4.0),
    ]), 3.0)


def silent_ground():
    """12 s, radius 4.5: the light goes out of the floor. A ring snaps in from outside and stands, thin rings run
    inwards without a sound, sparks hang still in the air, dim and sink."""
    r = SILENT_RADIUS
    still = color_curve((0.0, rgba(HUSH_GLINT, 0.0)), (0.12, rgba(VOICE_WHITE, 1.0)), (0.35, rgba(HUSH_GLINT, 0.7)),
                        (1.0, rgba(HUSH_DUSK, 0.0)))
    ripples = hc.wave("Inward Rings", 0.94 * r, 0.3, VOICE_LILAC, 0.5, 2.0, growth=0.5, hold=0.5, end_colour=HUSH_GLINT)
    ripples.loop = True
    ripples.bursts, ripples.spawn_rate, ripples.duration, ripples.max_particles = [], 1.1, 1.0, 5
    return ParticleSystem(emitters=[
        hc.at_once(fx.smoke("Dusk", 3.6, 9.0, HUSH_DUSK, 0.40, 3.4, shape_extents=(r * 0.52, 0.0, r * 0.62),
                            offset=(0.0, 0.10, 0.0), render_mode=hpar.RENDER_HORIZONTAL, noise_amplitude=0.0,
                            color_over_lifetime=color_curve((0.0, rgba(HUSH_DUSK, 0.0)), (0.06, rgba(HUSH_DUSK, 0.40)),
                                                            (0.6, rgba(HUSH_DUSK, 0.40)), (1.0, rgba(HUSH_DUSK, 0.0)))),
                   28),
        hc.at_once(hc.groove("Silent Groove", r, HUSH_DUSK, 10.0, lifetime=2.6, speed=2.8, trail=1.9), 20),
        hc.ring("Rim Snap", r, VOICE_WHITE, 0.8, 1.2, lines=1, swell=1.6, fade_in=0.19, fade_out=0.40,
                end_colour=VOICE_LILAC),
        hc.lasting_ring("Silent Rim", r, VOICE_LILAC, 0.70),
        hc.at_once(hc.runners("Rim Threads", r, 0.075, 9.0, VOICE_WHITE, 0.9, 2.2, -1.5, 1.1, end_colour=VOICE_LILAC),
                   14),
        ripples,
        hc.at_once(fx.sparks("Still Sparks", 0.065, VOICE_WHITE, 1.0, 3.2, r * 0.5, 1.5, rate=15.0,
                             shape_extents=(r * 0.5, 1.5, r), offset=(0.0, 0.85, 0.0), min_velocity=(0.0, -0.10, 0.0),
                             max_velocity=(0.0, 0.0, 0.0), gravity=(0.0, -0.10, 0.0), noise_amplitude=0.0,
                             color_over_lifetime=still), 34),
    ])


def silent_pulse():
    """On a target in the silence, 0.6 s, every second: a thin ring closes around the body, a few threads and sparks
    sink from it and go out."""
    closing = hc.wave("Pulse Ring", 0.74, 0.19, VOICE_LILAC, 0.8, 0.58, growth=0.5, hold=0.5, height=1.1)
    return ParticleSystem(emitters=[
        closing,
        fx.once(fx.threads("Pulse Threads", 0.030, 1.0, VOICE_WHITE, 0.8, 0.55, 0.42, 0.6, 1.2, 0.30,
                           end_colour=HUSH_GLINT, offset=(0.0, 1.1, 0.0), min_velocity=(0.0, -2.2, 0.0),
                           max_velocity=(0.0, -0.9, 0.0)), 10, spread=0.08),
        fx.once(fx.sparks("Pulse Sparks", 0.034, HUSH_GLINT, 1.0, 0.6, 0.45, 1.1, offset=(0.0, 1.1, 0.0),
                          min_velocity=(0.0, -0.9, 0.0), max_velocity=(0.0, -0.2, 0.0)), 14, spread=0.06),
    ])


EFFECTS = [
    (lament_cast, "Mereth_LamentCast.hpar"),
    (lament_release, "Mereth_LamentRelease.hpar"),
    (voices_cast, "Mereth_VoicesCast.hpar"),
    (chorus_veil, "Mereth_ChorusVeil.hpar"),
    (silent_ground, "Mereth_SilentGround.hpar"),
    (silent_pulse, "Mereth_SilentPulse.hpar"),
]


if __name__ == "__main__":
    hc.main(EFFECTS)
