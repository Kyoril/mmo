# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Scout weapon techniques: strike impacts, the bleed, the stun, the throwing knife and the hunter's mark. Run from the
repo root::

    py -3.14 tools/particle_gen/recipes/scout_strikes.py [names without ending]

Writes thirteen systems into ``data/client/Particles/Scout/``. Palette and helpers: ``scout_common``.

Every strike is a hairline of cold silver that is there at once and breaks up, blood that is thrown along the cut, and a
few steel sparks. They must stay distinguishable at a glance, so each has a signature of its own:

* Wounding Strike: one long cut from shoulder to hip, and the most blood.
* Ruthless Strike: a heavy double edge with a glare, and the most light.
* Quick Cut: a stab, a short needle of light, hardly any blood.
* Twin Slash: two crossed cuts, one after the other.
* Counterstrike (``scout_trickster``): a violet cut out of smoke.

The cut faces the camera while the blood flies in the space of the body, so the two agree for someone who stands in
front of the target, which is where the scout stands.
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import scout_common as sc
from scout_common import (
    BALL, BLOOD, BLOOD_DARK, BROW, CHEST, FLAT, MARK, MARK_DEEP, MARK_HOT, STEEL, STEEL_DIM, STEEL_HOT, STUN, STUN_DEEP,
    STUN_HOT,
    ParticleSystem, blood_mist, drops, hpar, on_body, steel_sparks, thrown, warm, wrap)

# From the upper left of the picture to the lower right, and the mirrored cut.
DOWN_RIGHT = on_body(0.85, -0.35, 0.35)
DOWN_LEFT = on_body(-0.85, -0.35, 0.35)


# --- Strike impacts --------------------------------------------------------------------------

def beside(left, up):
    """A point in front of the chest, as seen from the target."""
    return tuple(c + d for c, d in zip(CHEST, on_body(left, up, 0.0)))


def wounding_strike_impact():
    """In front of the target's chest, ~0.6 s: one long cut from shoulder to hip. Strings of blood are thrown along it,
    drops fall after them."""
    return ParticleSystem(emitters=[
        fx.flash("Cut Light", 1.0, STEEL, 0.6, 0.12, offset=CHEST),
        blood_mist("Cut Blood Mist", 5, size=0.5, delay=0.03, offset=CHEST, **thrown(DOWN_RIGHT, 0.3, 1.4, 0.2)),
        fx.blood("Cut Blood", 14, 1.4, width=0.075, lifetime=0.48, colour=BLOOD, delay=0.03, offset=CHEST,
                 **thrown(DOWN_RIGHT, 0.4, 4.4, 0.7)),
        drops("Cut Drops", 13, size=0.045, speed=1.2, delay=0.03, offset=CHEST, **thrown(DOWN_RIGHT, 0.2, 3.2, 0.8)),
        fx.slash("Cut", 1.55, STEEL, 0.95, lifetime=0.26, roll=(0.72, 0.92), offset=CHEST),
        steel_sparks("Cut Sparks", 9, 5.0, offset=CHEST, **thrown(DOWN_RIGHT, 1.0, 5.0, 0.6)),
    ])


def ruthless_strike_impact():
    """In front of the target's chest, ~0.7 s: the finisher. A steep, heavy double edge with a glare, a burst of steel
    and a deep wound."""
    return ParticleSystem(emitters=[
        fx.flash("Hit Light", 1.5, STEEL, 0.55, 0.16, offset=CHEST),
        fx.glare("Hit Glare", 0.70, STEEL_HOT, 0.9, 0.12, offset=CHEST),
        blood_mist("Hit Blood Mist", 6, size=0.6, lifetime=0.55, delay=0.04, offset=CHEST),
        fx.blood("Hit Blood", 18, 3.2, width=0.085, lifetime=0.55, colour=BLOOD, delay=0.04, offset=CHEST,
                 **thrown(DOWN_LEFT, 0.0, 3.4, 1.0)),
        fx.slash("Heavy Cut", 1.85, STEEL, 1.0, lifetime=0.32, roll=(5.62, 5.72), offset=CHEST),
        fx.slash("Heavy Cut Edge", 1.45, STEEL_DIM, 0.9, lifetime=0.40, roll=(5.50, 5.60), delay=0.05,
                 offset=beside(0.13, 0.0)),
        steel_sparks("Hit Sparks", 20, 1.6, width=0.026, lifetime=0.34, offset=CHEST,
                     **thrown(DOWN_LEFT, 1.0, 9.0, 1.3)),
    ])


def quick_cut_impact():
    """In front of the target's chest, ~0.35 s: a stab. A needle of light runs through the body and is gone. Off the
    global cooldown and lands between other techniques, so it stays the smallest of them."""
    path = on_body(0.93, -0.36, -0.1)
    needle = dict(shape=hpar.SHAPE_POINT, simulation_space=hpar.SIM_LOCAL, noise_amplitude=0.0, gravity=FLAT, drag=9.0,
                  offset=beside(-0.45, 0.20))
    return ParticleSystem(emitters=[
        fx.flash("Stab Light", 0.75, STEEL, 0.7, 0.12, delay=0.02, offset=CHEST),
        fx.once(fx.embers("Stab Needle", 0.085, STEEL_HOT, 1.0, 0.22, 0.0, trail=0.085, end_colour=STEEL,
                          min_start_size=0.085, **thrown(path, 12.0, 12.0, 0.0), **needle), 1),
        fx.once(fx.embers("Stab Edges", 0.026, STEEL, 1.0, 0.24, 0.0, trail=0.07, end_colour=STEEL_DIM,
                          **thrown(path, 8.5, 11.0, 0.12), **needle), 3, delay=0.02),
        fx.glare("Stab Point", 0.34, STEEL_HOT, 1.0, 0.09, delay=0.03, offset=CHEST),
        steel_sparks("Stab Sparks", 8, 3.0, width=0.018, lifetime=0.22, delay=0.04, offset=CHEST,
                     **thrown(on_body(0.93, -0.36, 0.1), 0.8, 4.0, 0.5)),
        fx.blood("Stab Blood", 6, 0.8, width=0.058, lifetime=0.34, colour=BLOOD, delay=0.04, offset=CHEST,
                 **thrown(on_body(0.8, 0.0, 0.4), 0.6, 2.6, 0.4)),
    ])


def twin_slash_impact():
    """In front of the target's chest, ~0.7 s: two crossed cuts, the second a beat after the first, blood along both."""
    beat = 0.09
    return ParticleSystem(emitters=[
        fx.flash("Cross Light", 1.1, STEEL, 0.7, 0.12, delay=beat, offset=CHEST),
        fx.blood("First Blood", 10, 1.2, width=0.07, lifetime=0.45, colour=BLOOD, delay=0.02, offset=CHEST,
                 **thrown(DOWN_RIGHT, 0.4, 4.0, 0.6)),
        fx.blood("Second Blood", 10, 1.2, width=0.07, lifetime=0.45, colour=BLOOD, delay=beat + 0.02, offset=CHEST,
                 **thrown(DOWN_LEFT, 0.4, 4.0, 0.6)),
        drops("Cross Drops", 10, size=0.042, speed=2.4, delay=beat, offset=CHEST),
        fx.slash("First Cut", 1.35, STEEL, 0.95, lifetime=0.28, roll=(0.78, 0.92), offset=CHEST),
        fx.slash("Second Cut", 1.35, STEEL, 0.95, lifetime=0.28, roll=(5.36, 5.50), delay=beat, offset=CHEST),
        steel_sparks("Cross Sparks", 14, 6.0, delay=beat, offset=CHEST),
    ])


# --- Wounded, the bleed ------------------------------------------------------------------------

def wounded_bleed():
    """Aura idle on a bleeding target for 6 s, at its chest: thin strings and single drops come out all around the wound
    and fall. Steady state ~9."""
    around = dict(shape_extents=(0.28, 0.0, 0.0), offset=on_body(0.0, -0.14, 0.22))
    return ParticleSystem(emitters=[
        fx.embers("Bleed Strings", 0.066, BLOOD, 1.0, 0.6, 0.3, rate=9.0, trail=0.15, end_colour=BLOOD_DARK,
                  gravity=(0.0, -5.0, 0.0), noise_amplitude=0.4, drag=0.8, material_name=fx.BLOOD, **around),
        fx.sparks("Bleed Drops", 0.046, BLOOD, 1.0, 0.65, 0.0, 0.0, rate=9.0, simulation_space=hpar.SIM_WORLD,
                  gravity=(0.0, -6.0, 0.0), noise_amplitude=0.0, drag=0.4, color_over_lifetime=sc.DROP_LIFE,
                  material_name=fx.BLOOD_DROP, **BALL, **around),
    ])


def wounded_tick():
    """In front of the target's chest with every tick of the bleed, ~0.4 s: a short spurt."""
    return ParticleSystem(emitters=[
        blood_mist("Tick Mist", 3, size=0.34, alpha=0.30, lifetime=0.36, offset=CHEST),
        fx.blood("Tick Spurt", 9, 0.9, width=0.065, lifetime=0.38, colour=BLOOD, offset=CHEST,
                 **thrown(on_body(0.45, 0.45, 0.5), 0.6, 2.6, 0.5)),
        drops("Tick Drops", 7, size=0.044, speed=1.6, lifetime=0.4, offset=CHEST),
    ])


# --- Knockout, the stun ------------------------------------------------------------------------

def knockout_impact():
    """At the target's brow, ~0.5 s: the pommel. A hard glare, pale gold streaks that burst off the skull and curl, and
    a thin front."""
    front = fx.front("Blow Front", 0.3, 1.1, STUN, 0.4, 0.22)
    front.offset = BROW
    return ParticleSystem(emitters=[
        fx.flash("Blow Light", 1.1, STUN, 0.45, 0.16, offset=BROW),
        fx.glare("Blow Glare", 0.50, STUN_HOT, 0.9, 0.11, offset=BROW),
        front,
        fx.once(fx.embers("Blow Streaks", 0.028, STUN_HOT, 1.0, 0.40, 1.6, trail=0.075, end_colour=STUN_DEEP,
                          gravity=(0.0, -2.0, 0.0), drag=5.0, noise_amplitude=9.0, noise_frequency=2.2, offset=BROW,
                          **thrown(on_body(0.85, 0.45, 0.4), 1.0, 9.0, 1.4)), 22),
        fx.once(fx.sparks("Blow Dust", 0.020, STUN_HOT, 1.0, 0.6, 0.0, 0.0, simulation_space=hpar.SIM_WORLD,
                          shape_extents=(0.15, 0.0, 0.0), min_start_speed=0.4, max_start_speed=2.4, drag=3.5,
                          gravity=(0.0, -0.8, 0.0), offset=BROW, **BALL), 18),
    ])


def orbit(centre, radius, period, rise, roll, sloppy=0.06):
    """A thin, tilted ring around ``centre``. The usual orbit is always level, so this one is a real one: everything
    starts at the same point of the ring with the speed that keeps it on it, and is pulled to the middle. ``rise`` and
    ``roll`` (radians) tilt the ring in both directions, ``sloppy`` makes it wobble."""
    outwards = (math.cos(rise), math.sin(rise), 0.0)
    along = (-math.sin(rise) * math.sin(roll), math.cos(rise) * math.sin(roll), math.cos(roll))
    speed = 2.0 * math.pi * radius / period
    return dict(shape=hpar.SHAPE_POINT, offset=tuple(c + radius * o for c, o in zip(centre, outwards)),
                attractor_position=tuple(-radius * o for o in outwards), attractor_strength=speed * speed / radius,
                min_velocity=tuple(speed * a - sloppy for a in along),
                max_velocity=tuple(speed * a + sloppy for a in along),
                orbital_speed=0.0, noise_amplitude=0.0, drag=0.0)


def stun_stars():
    """Aura idle on a stunned target for 6 s, origin at its feet: two thin, tilted orbits of pale gold around the top of
    the head, threads and sparks that sway against each other. Steady state ~21."""
    middle = (0.0, 1.94, 0.0)
    wide = orbit(middle, 0.33, 1.5, 0.30, 0.10)
    narrow = orbit(middle, 0.26, -1.25, -0.10, 0.42)
    return warm(ParticleSystem(emitters=[
        fx.threads("Daze Threads", 0.026, 1.7, STUN_HOT, 0.95, 2.3, 0.0, 0.0, trail=0.62, end_colour=STUN,
                   trail_segments=40, **wide),
        fx.threads("Daze Counter Threads", 0.014, 1.2, STUN, 0.7, 1.9, 0.0, 0.0, trail=0.38, end_colour=STUN_DEEP,
                   trail_segments=32, **narrow),
        fx.sparks("Daze Sparks", 0.034, STUN_HOT, 1.0, 1.9, 0.0, 0.0, rate=7.0, **wide),
        fx.sparks("Daze Dust", 0.018, STUN, 0.9, 1.1, 0.26, 0.1, rate=5.0, offset=middle, gravity=(0.0, -0.5, 0.0),
                  min_velocity=(0.0, -0.1, 0.0), max_velocity=(0.0, 0.05, 0.0)),
    ]), 2.5)


# --- Throwing Knife ------------------------------------------------------------------------------

def throw_release():
    """On ``hand_r`` as the knife leaves it, ~0.25 s: two thin arcs of air whip around the hand."""
    return ParticleSystem(emitters=[
        fx.flash("Release Light", 0.5, STEEL, 0.6, 0.10),
        fx.once(wrap("Release Threads", 0.022, 1.0, STEEL_HOT, 0.9, 0.24, 0.20, 22.0, 0.10, end_colour=STEEL_DIM,
                     radial_acceleration=6.0), 5),
        steel_sparks("Release Sparks", 6, 3.5, width=0.016, lifetime=0.2, gravity=FLAT, drag=5.0),
    ])


def throwing_knife_trail():
    """On the knife (15 units per second): one blade that tumbles and flashes, the circles its edge cuts into the air,
    and a hairline of silver behind it. Steady state ~19."""
    # Always one blade: the next one, in another position, fades in while the last one fades out.
    blade = fx.splinters("Knife Blade", 0.20, STEEL, 1.0, 0.25, 0.0, 0.0, rate=5.0, glint=0.45, spin=34.0,
                         shape=hpar.SHAPE_POINT, min_start_size=0.20, min_lifetime=0.25, noise_amplitude=0.0,
                         length_scale=1.9,
                         color_over_lifetime=sc.color_curve((0.0, STEEL + (0.0,)), (0.2, STEEL + (1.0,)),
                                                            (0.8, STEEL + (1.0,)), (1.0, STEEL + (0.0,))))
    return ParticleSystem(emitters=[
        fx.halo("Knife Light", 0.42, 12.0, STEEL, 0.22, 0.25),
        fx.flight("Knife Line", 0.034, 16.0, STEEL, 0.7, radius=0.015, orbital_speed=0.0, trail=0.13,
                  end_colour=STEEL_DIM, trail_segments=8),
        fx.flight("Knife Edge", 0.022, 14.0, STEEL_HOT, 1.0, radius=0.12, orbital_speed=42.0, trail=0.12,
                  end_colour=STEEL, trail_segments=40),
        blade,
        fx.sparks("Knife Dust", 0.016, STEEL_HOT, 0.9, 0.35, 0.0, 0.0, rate=26.0, simulation_space=hpar.SIM_WORLD,
                  shape_extents=(0.05, 0.0, 0.0), **BALL),
    ])


def throwing_knife_impact():
    """In front of the target's chest, ~0.45 s: the knife sinks in. A small glare, sparks that jump back out of the
    wound, a little blood."""
    return ParticleSystem(emitters=[
        fx.flash("Knife Light", 0.7, STEEL, 0.45, 0.12, offset=CHEST),
        fx.glare("Knife Glare", 0.32, STEEL_HOT, 0.9, 0.10, offset=CHEST),
        steel_sparks("Knife Sparks", 13, 0.8, lifetime=0.30, offset=CHEST,
                     **thrown(on_body(0.35, 0.6, 0.7), 1.0, 5.0, 0.9)),
        fx.blood("Knife Blood", 9, 1.4, width=0.065, lifetime=0.42, colour=BLOOD, delay=0.02, offset=CHEST,
                 **thrown(on_body(0.0, 0.3, 0.8), 0.3, 2.0, 0.9)),
        drops("Knife Drops", 6, size=0.038, speed=1.6, delay=0.02, offset=CHEST),
    ])


# --- Mark Weakness -------------------------------------------------------------------------------

def reticle(emitter, height):
    """Lifts a mark off the ground and turns it to the camera."""
    emitter.render_mode = hpar.RENDER_BILLBOARD
    emitter.offset = (0.0, height, 0.0)
    return emitter


def mark_weakness_apply():
    """On the marked target, origin at its feet, ~0.8 s: crimson threads close in from around, the mark tightens in
    front of the chest and locks."""
    mark = reticle(fx.sigil("Mark", 0.80, MARK, 1.0, 0.75, delay=0.08, spin=-1.0, material=fx.MARK), 1.25)
    mark.size_over_life = sc.float_curve((0.0, 1.9), (0.28, 1.0), (0.36, 1.07), (1.0, 1.0))
    return ParticleSystem(emitters=[
        fx.once(fx.sparks("Mark Gather", 0.022, MARK_HOT, 1.0, 0.42, 1.0, 1.7, min_start_speed=-3.4,
                          max_start_speed=-2.0, noise_amplitude=0.4), 34, spread=0.08),
        fx.once(fx.threads("Mark Threads", 0.028, 1.0, MARK, 1.0, 0.42, 1.05, 1.5, 3.2, trail=0.16,
                           end_colour=MARK_DEEP, min_start_speed=-3.6, max_start_speed=-2.6), 10, spread=0.08),
        fx.sigil("Mark Ground", 1.6, MARK_DEEP, 0.7, 0.8, delay=0.05, spin=-0.8, grow=1.35, material=fx.MARK),
        mark,
        fx.flash("Mark Light", 1.3, MARK, 0.7, 0.28, lift=1.25, delay=0.28),
        fx.flash("Mark Point", 0.14, MARK_HOT, 1.0, 0.22, lift=1.25, delay=0.28, material=fx.SPARK),
    ])


def mark_weakness_aura():
    """Aura idle on the marked target for 10 s, origin at its feet: a small mark hangs above the head and turns slowly,
    a fainter one lies at the feet. Steady state ~8."""
    # The mark looks the same after a quarter turn. With this spin the two copies that overlap always coincide.
    period = 6.0
    spin = 3.1416 / period
    return warm(ParticleSystem(emitters=[
        fx.lasting_sigil("Mark Ground", 1.35, MARK_DEEP, 0.42, spin=-spin, material=fx.MARK, period=period),
        reticle(fx.lasting_sigil("Mark Above", 0.46, MARK, 0.85, spin=spin, material=fx.MARK, period=period), 2.25),
        fx.sparks("Mark Embers", 0.016, MARK_HOT, 0.8, 1.8, 0.32, 1.6, rate=2.5, min_velocity=(0.0, -0.25, 0.0),
                  max_velocity=(0.0, -0.08, 0.0)),
    ]), 6.0)


EFFECTS = [
    (wounding_strike_impact, "WoundingStrikeImpact.hpar"),
    (ruthless_strike_impact, "RuthlessStrikeImpact.hpar"),
    (quick_cut_impact, "QuickCutImpact.hpar"),
    (twin_slash_impact, "TwinSlashImpact.hpar"),
    (wounded_bleed, "WoundedBleed.hpar"),
    (wounded_tick, "WoundedTick.hpar"),
    (knockout_impact, "KnockoutImpact.hpar"),
    (stun_stars, "StunStars.hpar"),
    (throw_release, "ThrowRelease.hpar"),
    (throwing_knife_trail, "ThrowingKnifeTrail.hpar"),
    (throwing_knife_impact, "ThrowingKnifeImpact.hpar"),
    (mark_weakness_apply, "MarkWeaknessApply.hpar"),
    (mark_weakness_aura, "MarkWeaknessAura.hpar"),
]


if __name__ == "__main__":
    sc.write_all(EFFECTS, set(sys.argv[1:]))
