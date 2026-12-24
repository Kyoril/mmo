# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Scout self-buffs: Evasive Step, Smoke and Mirrors, Sprint, Fever Pitch, Steady Hand. Run from the repo root::

    py -3.14 tools/particle_gen/recipes/scout_utility.py [names without ending]

Writes ten systems into ``data/client/Particles/Scout/``. Palette and helpers: ``scout_common``.

Each buff has a one-shot **activation**, played with the sound of the ability, and a quiet looping **idle** that is torn
down when the aura ends. The idles run on a character who fights or runs: a handful of particles, nothing above the
head that could be taken for a debuff.

* Evasion is **smoke**: torn charcoal wisps that take the light of the scene, with thin violet threads inside them where
  the body was. Real mirrors, tumbling slivers that flash when they face the viewer, belong to Smoke and Mirrors only.
* Speed is **wind**: hairlines that mark the way of the body through the world, so they stream backwards when the scout
  runs and all but vanish when he stands. Dust jumps up at the heels.
* Energy is **amber**: threads and sparks that run up the body.
* Focus is **steel**: one light that runs along the edge of the weapon.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import scout_common as sc
from scout_common import (
    BALL, BLADE, DUST, ENERGY, ENERGY_DEEP, ENERGY_HOT, FLAT, SHADOW, SHADOW_DEEP, SHADOW_DIM, SMOKE, SMOKE_DARK, STEEL,
    STEEL_DIM, STEEL_HOT, WIND, WIND_DEEP, ParticleSystem, along_blade, hpar, steel_sparks, thrown, warm, wrap)

# Smoke and wind stay where they were made.
LEFT_BEHIND = dict(simulation_space=hpar.SIM_WORLD, shape=hpar.SHAPE_CYLINDER)


# --- Evasive Step ------------------------------------------------------------------------------------

def evasive_step_burst():
    """At the scout's feet, ~1 s: torn smoke is kicked out low over the ground, and where the body was threads of shadow
    are pulled apart sideways."""
    low = dict(shape_extents=(0.25, 0.10, 0.2), drag=3.2, orbital_speed=0.9, min_velocity=FLAT, **LEFT_BEHIND)
    return ParticleSystem(emitters=[
        fx.once(fx.smoke("Step Smoke Body", 1.3, 1.0, SMOKE_DARK, 0.55, 1.0, min_start_speed=0.8, max_start_speed=3.6,
                         max_velocity=(0.0, 0.3, 0.0), **low), 16, spread=0.06),
        fx.once(fx.smoke("Step Smoke", 1.4, 1.0, SMOKE, 0.75, 1.0, min_start_speed=1.2, max_start_speed=4.6,
                         max_velocity=(0.0, 0.5, 0.0), **low), 16, spread=0.08),
        fx.once(fx.smoke("Step Shadow", 1.0, 1.0, SMOKE, 0.5, 0.8, shape_extents=(0.18, 1.4, 0.2),
                         orbital_speed=2.2, min_velocity=(0.0, 0.1, 0.0), max_velocity=(0.0, 0.7, 0.0),
                         **LEFT_BEHIND), 10, spread=0.1),
        fx.once(fx.threads("Step Threads", 0.028, 1.0, SHADOW, 1.0, 0.65, 0.30, 1.6, 7.0, trail=0.24,
                           end_colour=SHADOW_DEEP, radial_acceleration=5.0, noise_amplitude=3.0,
                           simulation_space=hpar.SIM_WORLD), 14, spread=0.1),
        fx.once(fx.threads("Step Veil", 0.30, 1.0, SHADOW_DEEP, 0.40, 0.7, 0.30, 1.4, 5.0, trail=0.32,
                           trail_segments=32, radial_acceleration=3.0, material_name=fx.VEIL,
                           simulation_space=hpar.SIM_WORLD), 6, spread=0.08),
    ])


def evasive_step_aura():
    """Idle while the scout evades, 8 s, origin at the feet: small wisps of smoke and threads of shadow peel off the body
    and stay behind it. Steady state ~11."""
    return warm(ParticleSystem(emitters=[
        fx.smoke("Shadow Smoke", 0.95, 7.0, SMOKE, 0.42, 1.2, shape_extents=(0.26, 0.9, 0.2),
                 min_velocity=(-0.1, 0.05, -0.1), max_velocity=(0.1, 0.4, 0.1), **LEFT_BEHIND),
        fx.flight("Shadow Threads", 0.022, 5.0, SHADOW, 0.95, radius=0.0, orbital_speed=3.4, trail=0.34, lifetime=0.9,
                  end_colour=SHADOW_DEEP, orbit_axis=hpar.ORBIT_UP, shape=hpar.SHAPE_CYLINDER,
                  shape_extents=(0.38, 1.6, 0.12), noise_amplitude=0.8, noise_frequency=1.6, drag=0.8),
    ]), 1.2)


# --- Smoke and Mirrors -------------------------------------------------------------------------------

def smoke_bomb():
    """At the scout's feet, ~2 s: a hard little flash, smoke bursts out flat over the ground, then rises on all sides and
    closes over the body. Threads of shadow wind inside it and slivers of mirror flash. The one big moment of the class."""
    # The smoke rises at arm's length: right on the body it would fade out, because it is soft where it touches things.
    around = dict(orbital_speed=0.9, radial_acceleration=-0.1, drag=1.5, noise_amplitude=0.6, **LEFT_BEHIND)
    return ParticleSystem(emitters=[
        fx.glare("Bomb Glare", 0.8, STEEL_HOT, 0.9, 0.11, offset=(0.0, 0.25, 0.0)),
        fx.once(fx.smoke("Bomb Ground Smoke", 2.1, 1.0, SMOKE, 0.60, 1.8, shape_extents=(0.35, 0.25, 0.3),
                         min_start_speed=1.8, max_start_speed=8.5, drag=3.0, radial_acceleration=-1.4,
                         orbital_speed=0.5, noise_amplitude=0.7, min_velocity=FLAT, max_velocity=(0.0, 0.7, 0.0),
                         **LEFT_BEHIND), 30, spread=0.08),
        fx.once(fx.smoke("Bomb Rising Body", 1.7, 1.0, SMOKE_DARK, 0.55, 1.4, shape_extents=(0.70, 1.1, 0.2),
                         min_velocity=(0.0, 0.3, 0.0), max_velocity=(0.0, 1.8, 0.0),
                         **around), 22, delay=0.05, spread=0.20),
        # Seen from above, as in the game, only smoke that is higher than the head closes over the body.
        fx.once(fx.smoke("Bomb Closing Smoke", 1.5, 1.0, SMOKE, 0.45, 1.3, shape_extents=(0.68, 1.1, 0.2),
                         offset=(0.0, 1.0, 0.0), min_velocity=(0.0, 0.1, 0.0), max_velocity=(0.0, 1.1, 0.0),
                         **around), 20, delay=0.16, spread=0.22),
        fx.once(fx.mist("Bomb Shadow", 1.7, 1.0, SHADOW_DIM, 0.22, 1.4, shape_extents=(0.9, 1.6, 0.3),
                        min_start_rotation=0.0, max_start_rotation=6.28, min_velocity=FLAT,
                        max_velocity=(0.0, 0.8, 0.0), **around), 9, delay=0.15, spread=0.30),
        fx.once(fx.threads("Bomb Threads", 0.030, 1.0, SHADOW, 1.0, 1.1, 0.95, 1.7, 4.5, trail=0.34,
                           end_colour=SHADOW_DEEP, noise_amplitude=2.0, radial_acceleration=-0.8), 9, delay=0.15,
                spread=0.4),
        fx.once(fx.splinters("Bomb Mirrors", 0.10, STEEL_HOT, 1.0, 0.9, 1.05, 1.9, thickness=0.5, spin=9.0, glint=0.9,
                             orbital_speed=1.2, offset=(0.0, 0.15, 0.0)), 18, delay=0.12, spread=0.6),
    ])


def smoke_mirrors_aura():
    """Idle while Smoke and Mirrors lasts, 10 s, origin at the feet: thin smoke turns around the body, and now and then a
    sliver of mirror flashes in it. Steady state ~18."""
    return warm(ParticleSystem(emitters=[
        fx.smoke("Mirror Smoke", 1.15, 4.5, SMOKE, 0.40, 1.9, shape=hpar.SHAPE_CYLINDER, shape_extents=(0.42, 1.3, 0.2),
                 orbital_speed=1.3, min_velocity=FLAT, max_velocity=(0.0, 0.25, 0.0)),
        fx.threads("Mirror Threads", 0.018, 1.8, SHADOW, 0.8, 1.8, 0.48, 1.5, 2.6, trail=0.55, end_colour=SHADOW_DEEP),
        fx.splinters("Mirrors", 0.075, STEEL_HOT, 1.0, 1.6, 0.52, 1.7, rate=6.0, thickness=0.25, spin=5.0, glint=0.95,
                     orbital_speed=1.0),
    ]), 1.9)


# --- Sprint --------------------------------------------------------------------------------------------

def sprint_burst():
    """At the scout's feet, ~0.8 s: he pushes off. Dust and grit jump up at the heels, wind whips around the legs and is
    drawn up the body."""
    return ParticleSystem(emitters=[
        fx.once(fx.dust("Kick Dust", 0.75, 1.0, DUST, 0.42, 0.9, shape_extents=(0.2, 0.05, 0.2), min_start_speed=0.8,
                        max_start_speed=3.4, drag=3.4, min_velocity=FLAT, max_velocity=(0.0, 0.7, 0.0),
                        **LEFT_BEHIND), 18),
        fx.chips("Kick Grit", 0.035, 16, DUST, 2.8, lifetime=0.55, offset=(0.0, 0.05, 0.0)),
        fx.ground_front("Kick Front", 0.4, 2.2, WIND_DEEP, 0.22, 0.36),
        fx.once(fx.threads("Kick Wind", 0.026, 1.0, WIND, 0.9, 0.55, 0.42, 0.7, 9.0, trail=0.20, end_colour=WIND_DEEP,
                           min_velocity=(0.0, 0.8, 0.0), max_velocity=(0.0, 3.2, 0.0), drag=1.8), 13, spread=0.12),
        fx.once(fx.threads("Kick Veil", 0.22, 1.0, WIND_DEEP, 0.22, 0.5, 0.45, 0.5, 7.0, trail=0.24, trail_segments=32,
                           min_velocity=(0.0, 0.8, 0.0), max_velocity=(0.0, 2.2, 0.0), material_name=fx.VEIL), 4,
                spread=0.08),
    ])


def sprint_aura():
    """Idle while the scout sprints, 15 s, origin at the feet: hairlines of wind mark the way of the body through the
    world and stream backwards from it, dust jumps up at the heels. Steady state ~16."""
    return ParticleSystem(emitters=[
        fx.flight("Sprint Wind", 0.022, 11.0, WIND, 0.75, radius=0.0, orbital_speed=1.6, trail=0.24, lifetime=0.75,
                  end_colour=WIND_DEEP, orbit_axis=hpar.ORBIT_UP, shape=hpar.SHAPE_CYLINDER,
                  shape_extents=(0.36, 1.65, 0.2), noise_amplitude=1.0, noise_frequency=1.2, drag=0.8),
        fx.dust("Sprint Dust", 0.48, 9.0, DUST, 0.36, 0.8, shape_extents=(0.12, 0.05, 0.2),
                min_velocity=(-0.25, 0.15, -0.25), max_velocity=(0.25, 0.7, 0.25), drag=1.6, **LEFT_BEHIND),
        fx.splinters("Sprint Grit", 0.026, DUST, 1.0, 0.5, 0.12, 0.0, rate=7.0, glint=0.2, spin=12.0,
                     simulation_space=hpar.SIM_WORLD, min_velocity=(-0.7, 0.8, -0.7), max_velocity=(0.7, 2.0, 0.7),
                     gravity=(0.0, -8.0, 0.0), material_name=fx.CHIP),
    ])


# --- Fever Pitch ----------------------------------------------------------------------------------------

def fever_pitch_burst():
    """On the scout, origin at the feet, ~1 s: the pulse races. Amber threads shoot up the body in both directions, a
    second beat follows, embers jump off the shoulders."""
    def surge(name, width, count, colour, end_colour, turn, delay):
        return fx.once(fx.threads(name, width, 1.0, colour, 1.0, 0.62, 0.46, 0.25, turn, trail=0.26,
                                  end_colour=end_colour,
                                  min_velocity=(0.0, 2.6, 0.0), max_velocity=(0.0, 5.2, 0.0), drag=1.6,
                                  trail_segments=32), count, delay=delay, spread=0.10)

    return ParticleSystem(emitters=[
        fx.flash("Fever Light", 1.9, ENERGY, 0.22, 0.45, lift=1.1, delay=0.08),
        fx.ground_front("Fever Front", 0.4, 2.4, ENERGY, 0.35, 0.40),
        surge("Fever Threads", 0.034, 11, ENERGY_HOT, ENERGY, 7.5, 0.0),
        surge("Fever Counter Threads", 0.024, 11, ENERGY, ENERGY_DEEP, -8.5, 0.16),
        fx.once(fx.sparks("Fever Sparks", 0.026, ENERGY_HOT, 1.0, 0.8, 0.40, 1.5, min_velocity=(0.0, 0.4, 0.0),
                          max_velocity=(0.0, 2.2, 0.0), orbital_speed=2.0), 40, delay=0.08, spread=0.25),
        fx.once(fx.embers("Fever Embers", 0.026, ENERGY_HOT, 1.0, 0.55, 5.0, trail=0.09, end_colour=ENERGY_DEEP,
                          gravity=(0.0, -3.0, 0.0), drag=2.4, offset=(0.0, 1.35, 0.0),
                          shape_extents=(0.2, 0.0, 0.0)), 18, delay=0.18, spread=0.06),
    ])


def fever_pitch_aura():
    """Idle while Fever Pitch lasts, 15 s, origin at the feet: a few amber threads climb the body, sparks rise off it.
    Steady state ~15."""
    return warm(ParticleSystem(emitters=[
        fx.threads("Fever Threads", 0.022, 2.6, ENERGY_HOT, 0.9, 1.3, 0.40, 0.6, 3.8, trail=0.42,
                   end_colour=ENERGY_DEEP,
                   min_velocity=(0.0, 0.7, 0.0), max_velocity=(0.0, 1.5, 0.0), drag=0.4, trail_segments=32),
        fx.sparks("Fever Sparks", 0.020, ENERGY_HOT, 1.0, 1.2, 0.36, 1.2, rate=12.0, min_velocity=(0.0, 0.3, 0.0),
                  max_velocity=(0.0, 1.0, 0.0), orbital_speed=0.9),
    ]), 1.4)


# --- Steady Hand ----------------------------------------------------------------------------------------

def edge_light(name, width, colour, speed, lifetime, trail, end_colour, **overrides):
    """A light that runs along the edge of the weapon in ``hand_r``, from the hand to the tip."""
    params = dict(simulation_space=hpar.SIM_LOCAL, shape=hpar.SHAPE_POINT, gravity=FLAT, drag=0.4, noise_amplitude=0.0,
                  offset=along_blade(0.02), min_start_size=width)
    params.update(thrown(BLADE, speed, speed * 1.04, 0.0))
    params.update(overrides)
    return fx.embers(name, width, colour, 1.0, lifetime, 0.0, trail=trail, end_colour=end_colour, **params)


def steady_hand_focus():
    """On ``hand_r``, ~0.7 s: a held breath. Fine silver is drawn in to the weapon and comes to rest on it, then one cold
    light runs along the edge."""
    blade = dict(offset=along_blade(0.25))
    return ParticleSystem(emitters=[
        fx.once(fx.sparks("Focus Gather", 0.016, STEEL_HOT, 1.0, 0.45, 0.0, 0.0, shape_extents=(0.75, 0.0, 0.0),
                          min_start_speed=-1.8, max_start_speed=-0.9, orbital_speed=1.5, noise_amplitude=0.2,
                          **BALL, **blade), 34, spread=0.10),
        fx.once(wrap("Focus Threads", 0.020, 1.0, STEEL, 1.0, 0.42, 0.34, 7.5, 0.15, end_colour=STEEL_DIM,
                     radial_acceleration=-5.0, **blade), 9, spread=0.10),
        fx.once(edge_light("Focus Edge", 0.060, STEEL_HOT, 2.4, 0.30, 0.13, STEEL), 1, delay=0.30),
        fx.flash("Focus Light", 0.6, STEEL, 0.28, 0.32, delay=0.32, **blade),
        fx.glare("Focus Tip", 0.17, STEEL_HOT, 0.8, 0.14, delay=0.50, offset=along_blade(0.55)),
        steel_sparks("Focus Sparks", 7, 2.2, width=0.016, lifetime=0.26, delay=0.50, gravity=(0.0, -2.0, 0.0),
                     offset=along_blade(0.55)),
    ])


def steady_hand_aura():
    """Idle on ``hand_r`` until the next technique, up to 20 s: every second a cold light runs along the edge, a little
    silver glitters on it. Steady state ~4."""
    return warm(ParticleSystem(emitters=[
        edge_light("Steady Edge", 0.040, STEEL_HOT, 1.1, 0.55, 0.24, STEEL, rate=1.5),
        fx.sparks("Steady Glitter", 0.016, STEEL_HOT, 1.0, 0.7, 0.0, 0.0, rate=6.0, shape=hpar.SHAPE_BOX,
                  shape_extents=(0.05, 0.05, 0.50), offset=along_blade(0.28), min_velocity=FLAT, max_velocity=FLAT,
                  noise_amplitude=0.1),
    ]), 1.4)


EFFECTS = [
    (evasive_step_burst, "EvasiveStepBurst.hpar"),
    (evasive_step_aura, "EvasiveStepAura.hpar"),
    (smoke_bomb, "SmokeBomb.hpar"),
    (smoke_mirrors_aura, "SmokeMirrorsAura.hpar"),
    (sprint_burst, "SprintBurst.hpar"),
    (sprint_aura, "SprintAura.hpar"),
    (fever_pitch_burst, "FeverPitchBurst.hpar"),
    (fever_pitch_aura, "FeverPitchAura.hpar"),
    (steady_hand_focus, "SteadyHandFocus.hpar"),
    (steady_hand_aura, "SteadyHandAura.hpar"),
]


if __name__ == "__main__":
    sc.write_all(EFFECTS, set(sys.argv[1:]))
