# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Cantor Veyr, the choir master (Hollow Choir, last boss). Run from the repo root::

    python tools/particle_gen/recipes/hollow_choir_veyr.py [name ...]

Art direction: resonance made visible, cold white over violet. A tone is never one front but several hairlines close
behind each other, each at a speed of its own, so that they cross and beat against each other. What holds still
trembles: threads vibrate like struck strings. The colour stays one and the same; tension shows as brightness and pace,
since a change between two colours reads as a flicker.

==============================  ==========  ==============================================
File                            Lifetime    Kit
==============================  ==========  ==============================================
Veyr_DissonanceGround.hpar      2.0 s       Dissonance GROUND_ACTIVE, radius 4.0
Veyr_DissonanceWave.hpar        one-shot    Dissonance GROUND_EXPIRED, 4.0 to 7.2 units
Veyr_DissonanceHit.hpar         one-shot    Dissonance IMPACT, target
Veyr_DirgeChannel.hpar          looping     Dirge CHANNELING, hits every second, 6 units
Veyr_ChoirRisesCast.hpar        one-shot    The Choir Rises CASTING (2 s)
Veyr_ChoirRisesRelease.hpar     one-shot    The Choir Rises CAST_SUCCEEDED
Veyr_ResonanceAura.hpar         looping     Resonance AURA_IDLE
==============================  ==========  ==============================================
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import hollow_choir_common as hc
from hollow_choir_common import FLAT, Burst, ParticleSystem, color_curve, hpar, rgba

TONE_WHITE = (0.93, 0.92, 1.00)
TONE_PALE = (0.82, 0.76, 1.00)
TONE_VIOLET = (0.66, 0.54, 1.00)
TONE_DEEP = (0.42, 0.32, 0.88)
TONE_MIST = (0.50, 0.42, 0.82)
# The dark line below a rim.
SHADE = (0.09, 0.06, 0.18)

DISSONANCE_RADIUS = 4.0


def struck(name, width, rate, colour, alpha, lifetime, radius, height, trail=0.35, turn=0.0, **overrides):
    """Threads that vibrate like a struck string: they hardly travel, but shake hard and fast."""
    params = dict(shape_extents=(radius * 0.5, height, radius), noise_amplitude=70.0, noise_frequency=4.5, drag=6.0,
                  trail_segments=40, end_colour=TONE_VIOLET)
    params.update(overrides)
    return fx.threads(name, width, rate, colour, alpha, lifetime, radius, height, turn, trail, **params)


def dissonance_ground():
    """2.0 s warning, radius 4.0: a violet rim that stands from the first moment and grows brighter. Pairs of hairlines
    run from it to the middle, each sooner after the last, strings tremble over the floor, more and more of them."""
    r = DISSONANCE_RADIUS
    tension = color_curve((0.0, rgba(TONE_VIOLET, 0.0)), (0.04, rgba(TONE_VIOLET, 0.75)),
                          (0.45, rgba(TONE_VIOLET, 0.70)), (0.75, rgba(TONE_VIOLET, 0.90)),
                          (0.96, rgba(TONE_VIOLET, 1.0)), (1.0, rgba(TONE_VIOLET, 0.0)))
    rim = hc.ring("Dissonance Rim", r, TONE_VIOLET, 0.8, 2.05, lines=3, spin=0.25)
    rim.color_over_lifetime = tension
    inwards = hc.wave("Inward Tones", r, 0.22 * r, TONE_PALE, 0.65, 0.57, growth=0.5, hold=0.5, detune=0.07,
                      end_colour=TONE_VIOLET)
    strings = struck("Trembling Strings", 0.050, 1.0, TONE_WHITE, 0.9, 0.55, r * 0.9, 0.5, offset=(0.0, 0.35, 0.0))
    strings.loop = False
    strings.bursts = [Burst(0.1 * i, 1 + i // 4) for i in range(17)]
    strings.spawn_rate, strings.duration, strings.max_particles = 0.0, 1.65, 50
    return ParticleSystem(emitters=[
        fx.once(hc.ground_mist("Dissonance Mist", 1.9, 1.0, TONE_MIST, 0.20, 1.3, r * 0.9), 24, delay=0.1, spread=1.0),
        fx.once(hc.groove("Dissonance Groove", r, SHADE, 1.0, speed=4.0), 46, spread=0.70),
        rim,
        hc.beats(inwards, (0.0, 0.32, 0.58, 0.80, 0.98, 1.13, 1.25, 1.35), count=2),
        fx.once(hc.runners("Rim Strings", r, 0.080, 1.0, TONE_WHITE, 1.0, 0.8, 4.0, 0.40, end_colour=TONE_VIOLET,
                           noise_amplitude=26.0, noise_frequency=4.0, drag=6.0), 40, spread=1.35),
        strings,
        fx.once(fx.sparks("Rim Sparks", 0.050, TONE_WHITE, 1.0, 0.7, r, 0.35, shape_extents=(r, 0.35, 0.1),
                          offset=(0.0, 0.2, 0.0)), 54, spread=1.4),
    ])


def dissonance_wave():
    """The tone breaks loose, 1.1 s: three groups of hairlines run from the zone out to 7.2 and through each other, over
    the whole zone strings are torn upwards, sparks and a violet haze stay behind."""
    r = DISSONANCE_RADIUS
    return ParticleSystem(emitters=[
        fx.once(hc.ground_mist("Wave Haze", 2.2, 1.0, TONE_MIST, 0.26, 1.1, r, height=0.6,
                               max_velocity=(0.0, 0.9, 0.0)), 24, spread=0.12),
        hc.wave("Wave Front", r, 7.2, TONE_WHITE, 0.85, 0.85, end_colour=TONE_VIOLET, count=2, spacing=0.03,
                detune=0.02),
        hc.wave("Wave Second", r * 0.9, 6.4, TONE_VIOLET, 0.9, 0.80, delay=0.09, count=2, spacing=0.03, detune=0.03),
        hc.wave("Wave Third", r * 0.8, 5.6, TONE_VIOLET, 0.7, 0.70, delay=0.17, count=2, spacing=0.03, detune=0.04),
        fx.flash("Wave Light", 7.5, TONE_VIOLET, 0.8, 0.32, lift=0.9),
        fx.once(struck("Torn Strings", 0.065, 1.0, TONE_WHITE, 1.0, 0.75, r * 0.95, 0.3, trail=0.32,
                       noise_amplitude=90.0, min_velocity=(-0.5, 6.0, -0.5), max_velocity=(0.5, 26.0, 0.5), drag=5.0),
                54, spread=0.10),
        fx.once(fx.sparks("Wave Sparks", 0.045, TONE_WHITE, 1.0, 1.1, r, 1.2, shape_extents=(r * 0.55, 1.2, r * 1.1),
                          offset=(0.0, 0.6, 0.0), min_velocity=(-0.4, 0.4, -0.4), max_velocity=(0.4, 2.2, 0.4)), 34,
                spread=0.2),
    ])


def dissonance_hit():
    """On the target, 0.6 s: three hairline fronts cross each other in front of the chest, strings shake out of the
    body, sparks fly off."""
    chest = (0.0, 1.2, 0.0)
    tones = fx.front("Hit Tones", 0.6, 2.0, TONE_PALE, 0.65, 0.32)
    tones.offset = chest
    tones.bursts = [Burst(0.05 * i, 1) for i in range(3)]
    tones.duration, tones.max_particles, tones.min_start_size = 0.15, 4, 0.45
    return ParticleSystem(emitters=[
        fx.flash("Hit Light", 1.8, TONE_VIOLET, 0.8, 0.22, offset=chest),
        fx.glare("Hit Glare", 1.1, TONE_WHITE, 0.8, 0.12, offset=chest),
        tones,
        fx.once(struck("Hit Strings", 0.034, 1.0, TONE_WHITE, 1.0, 0.48, 0.0, 0.0, trail=0.22, shape=hpar.SHAPE_SPHERE,
                       shape_extents=(0.25, 0.0, 0.0), offset=chest, min_velocity=FLAT, max_velocity=FLAT,
                       min_start_speed=3.0, max_start_speed=7.0, noise_amplitude=50.0), 24),
        fx.once(fx.embers("Hit Sparks", 0.026, TONE_WHITE, 1.0, 0.5, 4.5, end_colour=TONE_VIOLET, offset=chest,
                          gravity=(0.0, -3.0, 0.0)), 14),
    ])


def dirge_channel():
    """As long as the dirge is sung: every second a group of hairlines runs over the floor to 6.0, voices wind up around
    him, strings tremble in a crown above his head."""
    beat = hc.wave("Dirge Front", 0.5, 6.0, TONE_PALE, 0.85, 0.85, end_colour=TONE_VIOLET, count=3, spacing=0.04)
    echo = hc.wave("Dirge Echo", 0.4, 4.0, TONE_VIOLET, 0.8, 0.70, count=2, spacing=0.05)
    echo.bursts = [Burst(0.10, 1), Burst(0.15, 1)]
    for emitter in (beat, echo):
        emitter.loop = True
        emitter.duration = 1.0
        emitter.max_particles = 8
    return hc.warm(ParticleSystem(emitters=[
        hc.ground_mist("Dirge Mist", 1.3, 7.0, TONE_MIST, 0.18, 1.5, 1.4),
        beat,
        echo,
        fx.threads("Dirge Voices", 0.040, 13.0, TONE_WHITE, 0.9, 1.7, 0.95, 0.4, 2.6, 0.55, end_colour=TONE_VIOLET,
                   min_velocity=(0.0, 1.0, 0.0), max_velocity=(0.0, 1.9, 0.0), drag=0.0, noise_amplitude=3.0,
                   noise_frequency=3.0, offset=(0.0, 0.3, 0.0), trail_segments=32),
        struck("Dirge Crown", 0.034, 16.0, TONE_WHITE, 0.95, 0.65, 0.45, 0.1, offset=(0.0, 2.55, 0.0),
               shape_extents=(0.42, 0.1, 0.1), turn=3.0, noise_amplitude=45.0),
        fx.sparks("Dirge Motes", 0.030, TONE_WHITE, 1.0, 1.4, 0.9, 1.9, rate=9.0, max_velocity=(0.05, 0.9, 0.05)),
    ]), 1.0)


def choir_rises_cast():
    """2 s: the choir is called up. Threads come from all around and wind into a knot above his head, a ring draws in on
    the floor, strings rise from it."""
    above = (0.0, 2.3, 0.0)
    gathering = color_curve((0.0, rgba(TONE_VIOLET, 0.0)), (0.3, rgba(TONE_VIOLET, 0.8)), (0.85, rgba(TONE_WHITE, 1.0)),
                            (1.0, rgba(TONE_WHITE, 0.0)))
    closing = hc.wave("Choir Ring", 2.4, 0.9, TONE_VIOLET, 0.9, 1.9, growth=0.5, hold=0.5, count=3, spacing=0.05,
                      detune=0.03, end_colour=TONE_WHITE)
    knot = fx.threads("Choir Knot", 0.040, 1.0, TONE_WHITE, 1.0, 0.7, 0.0, 0.0, 7.0, 0.42, end_colour=TONE_VIOLET,
                      shape=hpar.SHAPE_SPHERE, shape_extents=(0.32, 0.0, 0.0), offset=above, min_velocity=FLAT,
                      max_velocity=FLAT, orbit_axis=hpar.ORBIT_PER_PARTICLE, noise_amplitude=0.0, trail_segments=32)
    return ParticleSystem(emitters=[
        fx.once(hc.ground_mist("Choir Mist", 1.3, 1.0, TONE_MIST, 0.18, 1.2, 1.5), 12, spread=1.6),
        closing,
        fx.once(knot, 26, delay=0.45, spread=1.1),
        fx.once(fx.threads("Choir Gathering", 0.036, 1.0, TONE_WHITE, 1.0, 0.75, 0.0, 0.0, 3.2, 0.36,
                           shape=hpar.SHAPE_SPHERE, shape_extents=(1.7, 0.0, 0.0), offset=above, min_velocity=FLAT,
                           max_velocity=FLAT, attractor_position=above, attractor_strength=8.0, drag=0.4,
                           noise_amplitude=1.5, min_lifetime=0.62, trail_segments=32, color_over_lifetime=gathering),
                48, spread=1.6),
        fx.once(struck("Rising Strings", 0.044, 1.0, TONE_WHITE, 0.9, 0.85, 1.4, 0.1, min_velocity=(-0.2, 3.0, -0.2),
                       max_velocity=(0.2, 8.0, 0.2), drag=2.5, noise_amplitude=30.0), 32, delay=0.2, spread=1.55),
    ])


def choir_rises_release():
    """The choir answers, 1.1 s: two groups of hairlines run out to 5.0 and 3.6, strings and spirits shoot up in a wide
    crown, sparks sink after them."""
    out = dict(shape=hpar.SHAPE_CYLINDER, shape_extents=(0.3, 0.3, 0.2))
    return ParticleSystem(emitters=[
        fx.flash("Rise Light", 4.0, TONE_VIOLET, 0.85, 0.35, lift=1.3),
        hc.wave("Rise Front", 0.5, 5.0, TONE_WHITE, 0.85, 0.70, end_colour=TONE_VIOLET, count=2, spacing=0.04),
        hc.wave("Rise Second", 0.5, 3.6, TONE_VIOLET, 0.9, 0.60, delay=0.10, count=2, spacing=0.04),
        fx.once(struck("Rise Strings", 0.050, 1.0, TONE_WHITE, 1.0, 0.85, 0.0, 0.0, trail=0.36, min_start_speed=1.0,
                       max_start_speed=9.0, min_velocity=(0.0, 5.0, 0.0), max_velocity=(0.0, 17.0, 0.0), drag=3.2,
                       noise_amplitude=50.0, **out), 40, spread=0.06),
        fx.once(fx.spirits("Rise Voices", 0.30, 1.0, TONE_VIOLET, 0.42, 1.0, 0.4, 0.5, rise=6.0, end_colour=TONE_DEEP,
                           min_start_speed=1.5, max_start_speed=5.0, drag=2.0, noise_amplitude=6.0, trail_segments=40),
                14, spread=0.06),
        fx.once(fx.sparks("Rise Sparks", 0.034, TONE_WHITE, 1.0, 1.0, 1.4, 1.8, offset=(0.0, 1.4, 0.0),
                          shape_extents=(1.2, 1.8, 2.2), min_velocity=(-0.1, -0.5, -0.1), max_velocity=(0.1, 0.3, 0.1)),
                30, delay=0.1, spread=0.3),
    ])


def resonance_aura():
    """Two strings tuned a little apart circle him at chest height in opposite directions and tremble when they meet; a
    few sparks jump from them."""
    chest = dict(height=1.25, trail_segments=40, noise_amplitude=7.0, noise_frequency=4.0, drag=5.0,
                 end_colour=TONE_VIOLET)
    return hc.warm(ParticleSystem(emitters=[
        hc.runners("Low String", 1.15, 0.036, 4.5, TONE_VIOLET, 0.95, 1.8, 1.9, 0.85, **chest),
        hc.runners("High String", 0.95, 0.030, 4.5, TONE_WHITE, 0.90, 1.8, -2.1, 0.75, **chest),
        fx.sparks("Resonance Sparks", 0.028, TONE_WHITE, 0.9, 1.6, 1.05, 0.5, rate=5.0, offset=(0.0, 1.0, 0.0)),
    ]), 3.0)


EFFECTS = [
    (dissonance_ground, "Veyr_DissonanceGround.hpar"),
    (dissonance_wave, "Veyr_DissonanceWave.hpar"),
    (dissonance_hit, "Veyr_DissonanceHit.hpar"),
    (dirge_channel, "Veyr_DirgeChannel.hpar"),
    (choir_rises_cast, "Veyr_ChoirRisesCast.hpar"),
    (choir_rises_release, "Veyr_ChoirRisesRelease.hpar"),
    (resonance_aura, "Veyr_ResonanceAura.hpar"),
]


if __name__ == "__main__":
    hc.main(EFFECTS)
