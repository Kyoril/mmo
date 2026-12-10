# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Item-use effects: scrolls, tomes, potions, elixirs, food and drink, and the alchemy cast bar.
Run from the repo root::

    py -3 tools/particle_gen/recipes/item_use.py

Writes ``data/client/Particles/Items/*.hpar``. Wired up by ``tools/item_visuals``.

Read ``warrior_common``'s docstring for the renderer constraints (no additive blending, no
bloom). The set piece is the Tome of Rebirth, which hands the player's attribute points back:

* ``AttributeGather`` (cast bar, loops): experience-violet points collect on a sphere around
  the caster. The shell comes from *drag*: every point leaves the centre at the same speed and
  drag stops it at ``speed / drag``, where it hangs and circles. It is invisible on the way out.
* ``AttributeReturn`` (release, one-shot): a dense shell hangs for a moment, then every point
  rushes into the caster's chest. The rush is ballistic: with a start speed ``v`` and an inward
  ``radial_acceleration`` of ``2 v / life`` a point turns round at ``v * life / 4`` and is back
  at the centre exactly when it dies, accelerating all the way. The tail is the comet sprite,
  stretched along the velocity; it only fades in after the turn, when the velocity points inward.

Both sit on the chest bone, so the centre is the caster and not their feet.
"""

import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import cleric_common as cc  # noqa: E402
from cleric_auras import bloom_sigil, column_flash, fast_ring, ground_motes  # noqa: E402
from cleric_common import (  # noqa: E402
    BEAM, FEATHER, GLOW, RING, STAR, Burst, Emitter, ParticleSystem, color_curve, float_curve,
    hpar, rgba)

COMET = "Particles/Particle_Comet.hmi"
SMOKE = "Particles/Particle_Smoke.hmi"


def shown(red, green, blue):
    """Emitter colour that *appears* as the given colour in the client.

    The particle material is emissive and goes through the tone curve: measured on screen, an
    emitter value of 0.84 comes out as 0.35 and 0.46 as 0.07, so a plain gold turns orange-red
    and every hue goes neon. The curve below is that measurement read backwards. (``preview.py``
    draws the raw value, so these effects look paler there than in the game.)
    """
    return tuple(round(float(np.interp(c, (0.0, 0.07, 0.35, 0.50, 0.70, 0.85, 1.0),
                                       (0.0, 0.46, 0.84, 0.91, 0.96, 0.985, 1.0))), 3)
                 for c in (red, green, blue))


# The colours as they should look on screen. Experience violet is the XP floating text's.
XP = shown(0.60, 0.22, 1.00)
XP_HOT = shown(0.90, 0.66, 1.00)
XP_DEEP = shown(0.40, 0.10, 0.80)

HEARTH_GOLD = shown(1.00, 0.72, 0.28)
EMBER = shown(1.00, 0.48, 0.12)
SOUL_BLUE = shown(0.40, 0.74, 1.00)
INK_GOLD = shown(1.00, 0.80, 0.42)
WHITE = shown(1.00, 0.95, 0.85)

HEALTH = shown(1.00, 0.14, 0.18)
HEALTH_HOT = shown(1.00, 0.58, 0.55)
MANA = shown(0.14, 0.42, 1.00)
MANA_HOT = shown(0.60, 0.82, 1.00)
VIGOUR = shown(0.28, 0.88, 0.28)
VIGOUR_HOT = shown(0.78, 1.00, 0.58)
STRENGTH = shown(1.00, 0.34, 0.08)
STRENGTH_HOT = shown(1.00, 0.74, 0.38)
STONE = shown(0.58, 0.68, 0.82)
STONE_HOT = shown(0.88, 0.93, 1.00)
WIND = shown(0.50, 0.90, 0.82)
WIND_HOT = shown(0.88, 1.00, 0.97)
VEIL = shown(0.55, 0.64, 0.95)
VEIL_HOT = shown(0.90, 0.93, 1.00)
WATER = shown(0.42, 0.72, 1.00)
CRUMB = shown(0.55, 0.32, 0.14)
STEAM = shown(0.46, 0.58, 0.46)
LEAF = shown(0.26, 0.62, 0.14)

OUT_DIR = os.path.join(cc.ROOT, "data", "client", "Particles", "Items")

# Cast-phase effects: torn down by the visualization service when the cast ends.
LOOPING_EFFECTS = {"AttributeGather.hpar", "RecallGather.hpar", "RecipeGather.hpar",
                   "BrewSteam.hpar"}

GATHER_RADIUS = 1.45
RETURN_RADIUS = 1.75
RETURN_LIFE = 1.15      # seconds from release until the first wave reaches the chest


def emitter(name, loop=False, **kw):
    base = dict(name=name, simulation_space=hpar.SIM_LOCAL, loop=loop, gravity=(0.0, 0.0, 0.0),
                min_velocity=(0.0, 0.0, 0.0), max_velocity=(0.0, 0.0, 0.0))
    base.update(kw)
    return Emitter(**base)


# --- Tome of Rebirth ------------------------------------------------------------------------

def hovering_shell(name, colour, hot, rate, size, radius=GATHER_RADIUS, lifetime=2.4,
                   orbital=0.9, alpha=0.9, material=STAR, drag=5.0):
    """Points that appear on a sphere and circle the caster while the cast bar runs."""
    speed = radius * drag
    return emitter(
        name, loop=True, duration=1.0,
        spawn_rate=rate, max_particles=int(rate * lifetime * 1.3) + 8, bursts=[],
        shape=hpar.SHAPE_SPHERE, shape_extents=(0.05, 0.0, 0.0),
        min_lifetime=lifetime * 0.8, max_lifetime=lifetime,
        min_start_speed=speed * 0.94, max_start_speed=speed * 1.06, drag=drag,
        min_start_size=size * 0.7, max_start_size=size,
        min_start_rotation=0.0, max_start_rotation=3.14,
        min_angular_velocity=-1.2, max_angular_velocity=1.2, orbital_speed=orbital,
        render_mode=hpar.RENDER_BILLBOARD, material_name=material,
        size_over_life=float_curve((0.0, 0.2), (0.35, 1.0), (0.85, 0.9), (1.0, 0.3)),
        color_over_lifetime=color_curve(
            (0.00, rgba(hot, 0.0)), (0.16, rgba(hot, 0.0)), (0.36, rgba(hot, alpha)),
            (0.55, rgba(colour, alpha)), (0.85, rgba(colour, alpha * 0.9)),
            (1.00, rgba(colour, 0.0))))


def returning(name, count, radius, life, delay, size, colours, material,
              mode=hpar.RENDER_BILLBOARD, length=1.0):
    """One wave of points: out to ``radius`` unseen, hang, and back into the centre."""
    speed = 4.0 * radius / life
    return emitter(
        name, duration=0.10, start_delay=delay,
        spawn_rate=0.0, max_particles=count + 4, bursts=[Burst(0.0, count)],
        shape=hpar.SHAPE_SPHERE, shape_extents=(0.04, 0.0, 0.0),
        min_lifetime=life, max_lifetime=life,
        min_start_speed=speed * 0.97, max_start_speed=speed,
        radial_acceleration=-2.0 * speed / life,
        min_start_size=size * 0.7, max_start_size=size,
        min_start_rotation=0.0, max_start_rotation=3.14,
        render_mode=mode, length_scale=length, material_name=material,
        size_over_life=float_curve((0.0, 0.5), (0.35, 1.0), (0.8, 0.95), (1.0, 0.5)),
        color_over_lifetime=color_curve(*colours))


def point_wave(tag, count, delay, radius=RETURN_RADIUS):
    """Bright heads that hang on the sphere, and comets that carry the rush and the tail."""
    return [
        returning("Points " + tag, count, radius, RETURN_LIFE, delay, 0.30,
                  [(0.00, rgba(XP_HOT, 0.0)), (0.24, rgba(XP_HOT, 0.0)),
                   (0.40, rgba(XP_HOT, 1.0)), (0.62, rgba(XP, 0.95)), (0.80, rgba(XP, 0.35)),
                   (1.00, rgba(XP, 0.0))], STAR),
        returning("Comets " + tag, count, radius, RETURN_LIFE, delay, 0.17,
                  [(0.00, rgba(XP, 0.0)), (0.54, rgba(XP, 0.0)), (0.66, rgba(XP, 0.9)),
                   (0.88, rgba(XP_HOT, 1.0)), (0.96, rgba(XP_HOT, 0.8)),
                   (1.00, rgba(XP_HOT, 0.0))],
                  COMET, mode=hpar.RENDER_STRETCHED, length=4.5),
    ]


def flash(name, size, colour, alpha, lifetime, delay, material=GLOW, start=0.4, end=1.2):
    return emitter(
        name, duration=0.05, start_delay=delay, spawn_rate=0.0, max_particles=2,
        bursts=[Burst(0.0, 1)], shape=hpar.SHAPE_POINT,
        min_lifetime=lifetime, max_lifetime=lifetime,
        min_start_size=size, max_start_size=size, min_start_rotation=0.0,
        max_start_rotation=6.28, render_mode=hpar.RENDER_BILLBOARD, material_name=material,
        size_over_life=float_curve((0.0, start), (0.3, 1.0), (1.0, end)),
        color_over_lifetime=color_curve(
            (0.00, rgba(colour, 0.0)), (0.12, rgba(colour, alpha)),
            (0.45, rgba(colour, alpha * 0.6)), (1.00, rgba(colour, 0.0))))


def attribute_gather():
    return ParticleSystem(emitters=[
        hovering_shell("Gathering Points", XP, XP_HOT, rate=20.0, size=0.28),
        hovering_shell("Point Halos", XP, XP, rate=8.0, size=0.42, alpha=0.16, material=GLOW),
        hovering_shell("Dust", XP_DEEP, XP, rate=18.0, size=0.10, radius=1.25, orbital=1.5,
                       alpha=0.8, material=GLOW),
    ])


def attribute_return():
    waves = []
    for tag, count, delay in (("A", 26, 0.0), ("B", 22, 0.13), ("C", 18, 0.26)):
        waves += point_wave(tag, count, delay)
    # The cast's shell is torn down on the release frame, and the waves need a third of a second
    # to get out to the sphere. These stand in for it, drifting outward into the new shell.
    held = emitter(
        "Held Points", duration=0.05, spawn_rate=0.0, max_particles=34, bursts=[Burst(0.0, 30)],
        shape=hpar.SHAPE_SPHERE, shape_extents=(GATHER_RADIUS * 1.05, 0.0, 0.0),
        min_lifetime=0.40, max_lifetime=0.60, min_start_speed=0.3, max_start_speed=0.8,
        min_start_size=0.20, max_start_size=0.28, min_start_rotation=0.0, max_start_rotation=3.14,
        render_mode=hpar.RENDER_BILLBOARD, material_name=STAR,
        size_over_life=float_curve((0.0, 1.0), (1.0, 0.8)),
        color_over_lifetime=color_curve((0.00, rgba(XP, 0.9)), (0.55, rgba(XP_HOT, 0.9)),
                                        (1.00, rgba(XP, 0.0))))
    return ParticleSystem(emitters=[held] + waves + [
        flash("Absorb Glow", 1.7, XP, 0.50, 0.75, RETURN_LIFE - 0.12),
        flash("Absorb Rays", 1.9, XP_HOT, 0.60, 0.50, RETURN_LIFE - 0.04, material=cc.RAYS),
        flash("Absorb Ring", 2.6, XP, 0.55, 0.55, RETURN_LIFE + 0.02, material=RING, start=0.2),
        rising("Afterglow", XP, XP_HOT, count=20, radius=0.4, rise=1.3, size=0.16,
               lifetime=1.1, alpha=0.8, delay=RETURN_LIFE + 0.1),
    ])


# --- Shared pieces ----------------------------------------------------------------------------

def rising(name, colour, hot, **kw):
    return cc.rising_motes(name, colour=colour, hot=hot, **kw)


def swirl(name, colour, hot, count=36, radius=0.55, rise=2.2, size=0.14, orbital=5.0,
          lifetime=0.95, alpha=0.6, length=4.0, delay=0.0):
    """A ribbon of streaks winding up around the body, ground to head."""
    return emitter(
        name, duration=0.45, start_delay=delay, spawn_rate=0.0, max_particles=count + 8,
        bursts=[Burst(0.0, count // 3), Burst(0.18, count // 3), Burst(0.36, count // 3)],
        shape=hpar.SHAPE_BOX, shape_extents=(radius * 2.0, 0.2, radius * 2.0),
        min_lifetime=lifetime * 0.7, max_lifetime=lifetime,
        min_velocity=(0.0, rise * 0.7, 0.0), max_velocity=(0.0, rise * 1.3, 0.0),
        min_start_size=size * 0.6, max_start_size=size, orbital_speed=orbital,
        render_mode=hpar.RENDER_STRETCHED, length_scale=length, material_name=BEAM,
        size_over_life=float_curve((0.0, 0.5), (0.3, 1.0), (1.0, 0.4)),
        color_over_lifetime=color_curve(
            (0.00, rgba(hot, 0.0)), (0.18, rgba(hot, alpha)), (0.6, rgba(colour, alpha * 0.8)),
            (1.00, rgba(colour, 0.0))))


def potion(colour, hot, ring_out=True, extra=()):
    """The drink taking hold: warmth in the body, streaks winding up, sparkles lifting off."""
    ring = (fast_ring("Ring", 0.6, 2.6, colour, alpha=0.55, lifetime=0.7) if ring_out else
            fast_ring("Ring", 3.0, 0.7, colour, alpha=0.6, lifetime=0.7))
    return ParticleSystem(emitters=[
        ring,
        swirl("Swirl", colour, hot),
        ground_motes("Sparkles", colour=colour, hot=hot, count=34, radius=0.60, rise=3.2,
                     size=0.30, alpha=0.95, lifetime=1.35, orbital=1.4),
        *extra])


# --- Scrolls ----------------------------------------------------------------------------------

def ground_rise_loop(name, colour, hot, rate, radius, rise, size, orbital=0.8, alpha=0.75,
                     lifetime=1.8, material=STAR):
    return emitter(
        name, loop=True, duration=1.0, spawn_rate=rate,
        max_particles=int(rate * lifetime * 1.3) + 8, bursts=[],
        shape=hpar.SHAPE_BOX, shape_extents=(radius * 2.0, 0.2, radius * 2.0),
        min_lifetime=lifetime * 0.7, max_lifetime=lifetime,
        min_velocity=(-0.05, rise * 0.6, -0.05), max_velocity=(0.05, rise, 0.05),
        min_start_size=size * 0.5, max_start_size=size, min_start_rotation=0.0,
        max_start_rotation=3.14, min_angular_velocity=-1.2, max_angular_velocity=1.2,
        orbital_speed=orbital, render_mode=hpar.RENDER_BILLBOARD, material_name=material,
        size_over_life=float_curve((0.0, 0.3), (0.25, 1.0), (1.0, 0.4)),
        color_over_lifetime=color_curve(
            (0.00, rgba(hot, 0.0)), (0.20, rgba(hot, alpha)), (0.6, rgba(colour, alpha * 0.85)),
            (1.00, rgba(colour, 0.0))))


def sigil_loop(name, size, colour, alpha, spin, lifetime=3.0):
    """A ground circle that breathes while the cast runs: overlapping copies crossfade."""
    sigil = cc.ground_sigil(name, size=size, colour=colour, alpha=alpha, lifetime=lifetime,
                            spin=spin)
    sigil.loop = True
    sigil.duration = lifetime * 0.5
    sigil.max_particles = 4
    sigil.size_over_life = float_curve((0.0, 0.94), (0.5, 1.0), (1.0, 1.04))
    sigil.color_over_lifetime = color_curve(
        (0.00, rgba(colour, 0.0)), (0.35, rgba(colour, alpha)), (0.65, rgba(colour, alpha)),
        (1.00, rgba(colour, 0.0)))
    return sigil


def recall_gather():
    return ParticleSystem(emitters=[
        sigil_loop("Recall Sigil", 3.2, HEARTH_GOLD, 0.45, 0.5),
        ground_rise_loop("Embers", EMBER, WHITE, rate=15.0, radius=1.2, rise=1.5, size=0.22),
        ground_rise_loop("Soul Motes", SOUL_BLUE, WHITE, rate=8.0, radius=0.8, rise=1.9,
                         size=0.18, orbital=1.8),
    ])


def recall_release():
    """Same hearth palette as binding (bind_spell.py): this is the way back to that bond."""
    return ParticleSystem(emitters=[
        bloom_sigil("Recall Sigil", size=3.6, colour=HEARTH_GOLD, alpha=0.6, lifetime=1.3,
                    spin=1.4),
        fast_ring("Departure Ring", 0.7, 4.2, HEARTH_GOLD, alpha=0.6, lifetime=0.7),
        column_flash("Light Column", colour=HEARTH_GOLD, hot=WHITE, count=36, speed=7.0,
                     alpha=0.42),
        swirl("Soul Swirl", SOUL_BLUE, WHITE, count=30, radius=0.7, rise=2.6, orbital=6.0),
        ground_motes("Embers", colour=EMBER, hot=WHITE, count=34, radius=1.1, rise=3.0,
                     alpha=0.85),
    ])


def recipe_gather():
    return ParticleSystem(emitters=[
        ground_rise_loop("Ink Motes", INK_GOLD, WHITE, rate=12.0, radius=0.6, rise=1.3,
                         size=0.18, orbital=1.4)])


def recipe_learned():
    return ParticleSystem(emitters=[
        fast_ring("Knowledge Ring", 0.6, 2.4, INK_GOLD, alpha=0.5, lifetime=0.7),
        swirl("Ink Swirl", INK_GOLD, WHITE, count=24),
        ground_motes("Knowledge Motes", colour=INK_GOLD, hot=WHITE, count=26, radius=0.6,
                     rise=2.3, size=0.26, alpha=0.9),
    ])


# --- Potions and elixirs -----------------------------------------------------------------------

def windrush():
    return ParticleSystem(emitters=[
        fast_ring("Gust Ring", 0.6, 3.4, WIND, alpha=0.55, lifetime=0.55),
        swirl("Gust", WIND, WIND_HOT, count=42, radius=0.75, rise=1.4, size=0.12, orbital=10.0,
              lifetime=0.9, alpha=0.6, length=6.0),
        emitter("Feathers", duration=0.1, spawn_rate=0.0, max_particles=14,
                bursts=[Burst(0.0, 10)], shape=hpar.SHAPE_BOX, shape_extents=(1.0, 1.2, 1.0),
                min_lifetime=0.9, max_lifetime=1.3, min_velocity=(0.0, 0.8, 0.0),
                max_velocity=(0.0, 1.8, 0.0), min_start_size=0.16, max_start_size=0.26,
                min_start_rotation=0.0, max_start_rotation=6.28, min_angular_velocity=-2.5,
                max_angular_velocity=2.5, orbital_speed=5.0,
                render_mode=hpar.RENDER_BILLBOARD, material_name=FEATHER,
                color_over_lifetime=color_curve(
                    (0.0, rgba(WIND_HOT, 0.0)), (0.2, rgba(WIND_HOT, 0.8)),
                    (0.7, rgba(WIND, 0.6)), (1.0, rgba(WIND, 0.0)))),
    ])


def translucence():
    """The body thins out: pale mist leaves it while glints drift off in every direction."""
    return ParticleSystem(emitters=[
        fast_ring("Veil Ring", 2.8, 0.6, VEIL, alpha=0.5, lifetime=0.8),
        emitter("Veil Mist", duration=0.4, spawn_rate=0.0, max_particles=24,
                bursts=[Burst(0.0, 8), Burst(0.15, 7), Burst(0.3, 5)],
                shape=hpar.SHAPE_BOX, shape_extents=(0.5, 1.4, 0.5),
                min_lifetime=0.8, max_lifetime=1.3, min_velocity=(-0.25, 0.9, -0.25),
                max_velocity=(0.25, 1.6, 0.25), min_start_size=0.6, max_start_size=1.0,
                min_start_rotation=0.0, max_start_rotation=6.28, min_angular_velocity=-0.6,
                max_angular_velocity=0.6, orbital_speed=0.8,
                render_mode=hpar.RENDER_BILLBOARD, material_name=SMOKE,
                size_over_life=float_curve((0.0, 0.6), (1.0, 1.5)),
                color_over_lifetime=color_curve(
                    (0.0, rgba(VEIL, 0.0)), (0.2, rgba(VEIL, 0.30)),
                    (0.6, rgba(VEIL, 0.16)), (1.0, rgba(VEIL, 0.0)))),
        ground_motes("Glints", colour=VEIL, hot=VEIL_HOT, count=30, radius=0.6, rise=2.0,
                     size=0.22, alpha=0.9, orbital=1.6),
    ])


# --- Food, drink, turnip, alchemy -----------------------------------------------------------------

def droplets(name, colour, count, size, speed, material=GLOW, alpha=0.9, bursts=(0.0, 0.45, 0.9)):
    """Little bits falling from the mouth or hand. Attached to the head or hand bone."""
    return emitter(
        name, duration=max(bursts) + 0.05, spawn_rate=0.0,
        max_particles=count * len(bursts) + 4, bursts=[Burst(t, count) for t in bursts],
        shape=hpar.SHAPE_SPHERE, shape_extents=(0.05, 0.0, 0.0), simulation_space=hpar.SIM_WORLD,
        min_lifetime=0.35, max_lifetime=0.6, min_velocity=(-speed, 0.1, -speed),
        max_velocity=(speed, speed * 1.2, speed), min_start_size=size * 0.6, max_start_size=size,
        min_start_rotation=0.0, max_start_rotation=6.28, gravity=(0.0, -5.0, 0.0), drag=0.5,
        render_mode=hpar.RENDER_BILLBOARD, material_name=material,
        color_over_lifetime=color_curve(
            (0.0, rgba(colour, 0.0)), (0.08, rgba(colour, alpha)), (0.7, rgba(colour, alpha)),
            (1.0, rgba(colour, 0.0))))


def brew_steam():
    return ParticleSystem(emitters=[
        emitter("Steam", loop=True, duration=1.0, spawn_rate=7.0, max_particles=20, bursts=[],
                shape=hpar.SHAPE_SPHERE, shape_extents=(0.08, 0.0, 0.0),
                simulation_space=hpar.SIM_WORLD, min_lifetime=0.9, max_lifetime=1.4,
                min_velocity=(-0.08, 0.45, -0.08), max_velocity=(0.08, 0.8, 0.08),
                min_start_size=0.22, max_start_size=0.36, min_start_rotation=0.0,
                max_start_rotation=6.28, min_angular_velocity=-0.7, max_angular_velocity=0.7,
                render_mode=hpar.RENDER_BILLBOARD, material_name=SMOKE,
                size_over_life=float_curve((0.0, 0.5), (1.0, 1.7)),
                color_over_lifetime=color_curve(
                    (0.0, rgba(STEAM, 0.0)), (0.2, rgba(STEAM, 0.16)),
                    (0.6, rgba(STEAM, 0.09)), (1.0, rgba(STEAM, 0.0)))),
        emitter("Bubbles", loop=True, duration=1.0, spawn_rate=6.0, max_particles=12, bursts=[],
                shape=hpar.SHAPE_SPHERE, shape_extents=(0.10, 0.0, 0.0),
                simulation_space=hpar.SIM_WORLD, min_lifetime=0.5, max_lifetime=0.9,
                min_velocity=(-0.1, 0.4, -0.1), max_velocity=(0.1, 0.9, 0.1),
                min_start_size=0.05, max_start_size=0.11,
                render_mode=hpar.RENDER_BILLBOARD, material_name=RING,
                color_over_lifetime=color_curve(
                    (0.0, rgba(VIGOUR, 0.0)), (0.2, rgba(VIGOUR, 0.9)),
                    (0.8, rgba(VIGOUR_HOT, 0.8)), (1.0, rgba(VIGOUR_HOT, 0.0)))),
    ])


def build_all():
    return {
        "AttributeGather.hpar": attribute_gather(),
        "AttributeReturn.hpar": attribute_return(),
        "RecallGather.hpar": recall_gather(),
        "RecallRelease.hpar": recall_release(),
        "RecipeGather.hpar": recipe_gather(),
        "RecipeLearned.hpar": recipe_learned(),
        "PotionHealth.hpar": potion(HEALTH, HEALTH_HOT),
        "PotionMana.hpar": potion(MANA, MANA_HOT, ring_out=False),
        "PotionRejuvenation.hpar": potion(VIGOUR, VIGOUR_HOT, extra=[
            swirl("Health Swirl", HEALTH, HEALTH_HOT, count=18, radius=0.7, delay=0.2)]),
        "ElixirStrength.hpar": potion(STRENGTH, STRENGTH_HOT, extra=[
            column_flash("Surge", colour=STRENGTH, hot=STRENGTH_HOT, count=20, alpha=0.32)]),
        "ElixirDefense.hpar": potion(STONE, STONE_HOT, ring_out=False, extra=[
            fast_ring("Outer Ring", 4.0, 1.0, STONE, alpha=0.5, lifetime=0.8, delay=0.12)]),
        "Windrush.hpar": windrush(),
        "Translucence.hpar": translucence(),
        "DrinkDrops.hpar": ParticleSystem(emitters=[droplets("Drops", WATER, 5, 0.07, 0.5)]),
        "FoodCrumbs.hpar": ParticleSystem(emitters=[
            droplets("Crumbs", CRUMB, 5, 0.06, 0.45, bursts=(0.0, 0.5, 1.0))]),
        "TurnipLeaves.hpar": ParticleSystem(emitters=[
            droplets("Leaves", LEAF, 9, 0.14, 0.7, material=FEATHER, bursts=(0.0, 0.12))]),
        "BrewSteam.hpar": brew_steam(),
    }


if __name__ == "__main__":
    os.makedirs(OUT_DIR, exist_ok=True)
    for filename, system in build_all().items():
        path = os.path.join(OUT_DIR, filename)
        hpar.save(system, path)
        print("wrote %s (%d emitters, %d bytes)"
              % (path, len(system.emitters), os.path.getsize(path)))
