# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Item-use effects: potions, elixirs, scrolls, tomes, food and drink, and the alchemy cast bar.
Run from the repo root::

    py -3 tools/particle_gen/recipes/item_use.py

Writes ``data/client/Particles/Items/*.hpar``. Wired up by ``tools/item_visuals``, described in
``docs/item_use_visuals.md``.

The idea: small and tactile. What is swallowed shows up in the body. A few drops fall from the mouth, threads in
the colour of the drink run up the body, bubbles rise from it. Scrolls and tomes gather first (threads are drawn
inwards from a wide circle, something is written or a circle turns on the ground) and let go on release.

The set piece is the Tome of Rebirth, which hands the player's attribute points back:

* ``AttributeGather`` (cast bar, loops): points of experience violet collect on a sphere around the caster. The shell
  comes from *drag*: every point leaves the centre at the same speed and drag stops it at ``speed / drag``, where it
  hangs and circles. It is invisible on the way out.
* ``AttributeReturn`` (release, one-shot): a dense shell hangs for a moment, then every point rushes into the
  caster's chest. The rush is ballistic: with a start speed ``v`` and an inward ``radial_acceleration`` of
  ``2 v / life`` a point turns round at ``v * life / 4`` and is back at the centre exactly when it dies, accelerating
  all the way. It only fades in after the turn, so its ribbon points outwards, away from the chest.

Axes. An effect on the feet has +Y up and looks along +X. The bones ``head`` and ``spine_03`` have their own axes:
+X is up and -Y is the front, and a hand turns with the animation. Effects on a bone therefore rise and fall through
``gravity`` in world space, which knows no bone, and use shapes that look the same from every side.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import hpar
from hpar import Burst, ParticleSystem, color_curve, float_curve

# The colours as they look on screen: the deep tone of the drink and its light.
RUBY, ROSE = (0.84, 0.07, 0.17), (1.00, 0.50, 0.54)
SAPPHIRE, ICE = (0.14, 0.36, 0.96), (0.62, 0.85, 1.00)
COPPER, EMBER, SPARK_GOLD = (0.86, 0.32, 0.12), (1.00, 0.52, 0.16), (1.00, 0.80, 0.46)
STEEL, STEEL_LIGHT, STEEL_MIST = (0.38, 0.52, 0.72), (0.76, 0.87, 1.00), (0.55, 0.64, 0.76)
WIND, WIND_LIGHT = (0.50, 0.80, 0.80), (0.86, 0.98, 0.97)
VEIL, VEIL_LIGHT = (0.52, 0.60, 0.92), (0.86, 0.90, 1.00)
HEARTH, HEARTH_LIGHT = (1.00, 0.60, 0.20), (1.00, 0.83, 0.52)
SOUL, SOUL_LIGHT = (0.32, 0.62, 1.00), (0.70, 0.88, 1.00)
INK, INK_LIGHT = (0.96, 0.62, 0.24), (1.00, 0.86, 0.58)
# Experience violet is the colour of the floating experience text.
XP_DEEP, XP, XP_LIGHT = (0.42, 0.18, 0.92), (0.62, 0.34, 1.00), (0.90, 0.72, 1.00)
HERB, HERB_LIGHT = (0.34, 0.72, 0.28), (0.74, 0.96, 0.56)
WATER = (0.66, 0.84, 1.00)
STEAM = (0.80, 0.84, 0.86)
GREEN_STEAM = (0.60, 0.74, 0.58)
DUST = (0.58, 0.56, 0.53)
CRUST, CRUMB = (0.62, 0.42, 0.24), (0.92, 0.80, 0.60)
TURNIP_GREEN = (0.46, 0.60, 0.28)

GATHER_RADIUS = 1.45
RETURN_RADIUS = 1.75
RETURN_LIFE = 1.15      # seconds from release until the first wave reaches the chest

FLAT = (0.0, 0.0, 0.0)
BALL = dict(shape=hpar.SHAPE_SPHERE)
MOUTH = (0.17, 1.62, 0.0)           # from the feet
MOUTH_ON_HEAD = (0.01, -0.13, 0.0)  # from the head bone
CHEST = (0.0, 1.25, 0.0)


def up(low, high, side=0.0):
    """Velocity range that rises, with a little play to the sides."""
    return dict(min_velocity=(-side, low, -side), max_velocity=(side, high, side))


# --- Shared pieces ------------------------------------------------------------------------------

def drops(name, count, size, colour, lifetime=0.55, speed=0.5, bursts=(0.0,), **overrides):
    """Drops that spill and fall. In world space, so that they fall from any bone."""
    params = dict(simulation_space=hpar.SIM_WORLD, shape_extents=(0.035, 0.0, 0.0), min_velocity=FLAT,
                  max_velocity=FLAT, min_start_speed=speed * 0.2, max_start_speed=speed, gravity=(0.0, -4.5, 0.0),
                  noise_amplitude=0.0, drag=0.4, material_name=fx.DROP, render_mode=hpar.RENDER_STRETCHED,
                  length_scale=1.35, size_over_life=float_curve((0.0, 0.8), (0.3, 1.0), (1.0, 0.7)),
                  color_over_lifetime=color_curve((0.0, colour + (0.0,)), (0.08, colour + (0.95,)),
                                                  (0.7, colour + (0.85,)), (1.0, colour + (0.0,))), **BALL)
    params.update(overrides)
    emitter = fx.once(fx.sparks(name, size, colour, 1.0, lifetime, 0.0, 0.0, **params), count)
    return in_bites(emitter, count, bursts)


def in_bites(emitter, count, bursts):
    """Repeats the burst of a one-shot: a sip or a bite at every moment in ``bursts``."""
    emitter.bursts = [Burst(moment, count) for moment in bursts]
    emitter.duration = max(bursts) + 0.05
    emitter.max_particles = count * len(bursts) + 2
    return emitter


def climb(name, width, count, colour, end_colour, turn, radius=0.42, rise=(1.3, 2.3), lifetime=1.15, trail=0.45,
          alpha=1.0, delay=0.0, spread=0.35, **overrides):
    """Threads that wind up the body from the feet to the head."""
    params = dict(up(*rise), drag=0.7, noise_amplitude=0.8, trail_segments=32, radial_acceleration=-0.25)
    params.update(overrides)
    return fx.once(fx.threads(name, width, 1.0, colour, alpha, lifetime, radius, 0.35, turn, trail,
                              end_colour=end_colour, **params), count, delay, spread)


def funnel(speed_in, rise, drag=8.0):
    """Forces that carry a circling thread inwards and up. An orbit turns the place of a particle but not its
    velocity, so a pull has to be renewed all the time: strong drag, and forces that keep pushing against it."""
    return dict(radial_acceleration=-speed_in * drag, gravity=(0.0, rise * drag, 0.0), drag=drag,
                noise_amplitude=0.7 * drag, noise_frequency=1.2, min_velocity=(0.0, 0.0, 0.0),
                max_velocity=(0.0, rise, 0.0))


def warm(system, seconds=0.8):
    """Lets a cast bar start with threads already in the air, and a lasting circle right at the start of the cast."""
    for emitter in system.emitters:
        # A circle comes only every other second. This is just before the first one.
        emitter.warmup_time = max(seconds, 0.98 / emitter.spawn_rate)
    return system


def wrap(name, width, rate, colour, alpha, lifetime, radius, turn, trail, end_colour, **overrides):
    """Threads that wrap a ball from all sides."""
    return fx.threads(name, width, rate, colour, alpha, lifetime, 0.0, 0.0, turn, trail, end_colour=end_colour,
                      orbit_axis=hpar.ORBIT_PER_PARTICLE, shape_extents=(radius, 0.0, 0.0), min_velocity=FLAT,
                      max_velocity=FLAT, **BALL, **overrides)


def warmth(name, size, colour, alpha, moments, lifetime=0.5, offset=CHEST):
    """Light that swells in the chest, once for every moment in ``moments``."""
    emitter = fx.flash(name, size, colour, alpha, lifetime, offset=offset)
    emitter.bursts = [Burst(moment, 1) for moment in moments]
    emitter.duration = max(moments) + 0.05
    emitter.max_particles = len(moments) + 1
    emitter.size_over_life = float_curve((0.0, 0.6), (0.3, 1.0), (1.0, 1.15))
    emitter.color_over_lifetime = color_curve((0.0, colour + (0.0,)), (0.25, colour + (alpha,)),
                                              (0.55, colour + (alpha * 0.55,)), (1.0, colour + (0.0,)))
    return emitter


def fizz(name, count, colour, size=0.05, delay=0.1, lifetime=1.15):
    """Small bubbles that rise from the body and burst above the shoulders."""
    return fx.once(fx.bubbles(name, size, colour, 0.9, lifetime, 0.36, 1.2, **up(0.35, 0.95, 0.05)), count, delay, 0.5)


def glitter(name, count, colour, size=0.022, delay=0.15, lifetime=1.1, height=1.6, rise=(0.2, 0.9), **overrides):
    """Points of light around the body."""
    return fx.once(fx.sparks(name, size, colour, 1.0, lifetime, 0.42, height, orbital_speed=1.2, **up(*rise, 0.05),
                             **overrides), count, delay, 0.5)


def ribbon_veil(name, count, colour, alpha, turn, width=0.2, **overrides):
    """The wide, barely visible veil around climbing threads."""
    return climb(name, width, count, colour, colour, turn, alpha=alpha, trail=0.5, trail_segments=48,
                 material_name=fx.VEIL, **overrides)


# --- Potions ------------------------------------------------------------------------------------

def potion_health():
    """Ruby threads wind up the body close to it and turn rose, bubbles fizz, and the chest glows twice like a
    heartbeat."""
    return ParticleSystem(emitters=[
        drops("Spilled Drops", 6, 0.034, RUBY, offset=MOUTH),
        warmth("Heartbeat", 1.3, RUBY, 0.5, (0.22, 0.48)),
        ribbon_veil("Veil", 5, RUBY, 0.34, 5.5),
        climb("Threads", 0.034, 11, ROSE, RUBY, 6.5),
        climb("Fine Threads", 0.018, 9, ROSE, RUBY, -8.0, radius=0.46, rise=(1.4, 2.6), trail=0.35, delay=0.08),
        fizz("Bubbles", 18, ROSE),
        glitter("Sparks", 34, ROSE),
    ])


def potion_mana():
    """Threads of deep blue gather from a wide circle on the ground, close in around the body like a whirlpool and
    run out above the head as ice-blue light."""
    whirl = dict(funnel(2.0, 2.9), radius=1.05)
    return ParticleSystem(emitters=[
        drops("Spilled Drops", 6, 0.034, SAPPHIRE, offset=MOUTH),
        warmth("Glow", 1.4, SAPPHIRE, 0.5, (0.5,), lifetime=0.8),
        ribbon_veil("Veil", 5, SAPPHIRE, 0.32, 5.8, **whirl),
        climb("Threads", 0.034, 13, ICE, SAPPHIRE, 6.6, lifetime=1.25, trail=0.42, **whirl),
        climb("Fine Threads", 0.018, 10, ICE, SAPPHIRE, 8.0, lifetime=1.15, trail=0.34, delay=0.1, **whirl),
        fizz("Bubbles", 18, ICE),
        glitter("Sparks", 34, ICE),
    ])


def potion_rejuvenation():
    """Ruby and blue wind up the body in opposite directions and weave a net around it."""
    weave = dict(radius=0.46, rise=(1.3, 2.2), lifetime=1.25, trail=0.55, spread=0.4)
    return ParticleSystem(emitters=[
        drops("Spilled Drops", 6, 0.034, (0.62, 0.20, 0.72), offset=MOUTH),
        warmth("Glow", 1.3, (0.62, 0.26, 0.80), 0.45, (0.25, 0.55)),
        climb("Health Threads", 0.034, 11, ROSE, RUBY, 6.0, **weave),
        climb("Mana Threads", 0.034, 11, ICE, SAPPHIRE, -6.0, **weave),
        fizz("Health Bubbles", 11, ROSE),
        fizz("Mana Bubbles", 11, ICE, delay=0.2),
        glitter("Sparks", 34, (1.00, 0.84, 0.96)),
    ])


# --- Elixirs ------------------------------------------------------------------------------------

def elixir_strength():
    """Copper threads coil tightly around the body like glowing wire, embers rise along it, break out of the chest
    and float away for a while. ~2.4 s."""
    return ParticleSystem(emitters=[
        drops("Spilled Drops", 6, 0.034, COPPER, offset=MOUTH),
        warmth("Forge Glow", 1.5, COPPER, 0.5, (0.2, 0.62), lifetime=0.8),
        climb("Coils", 0.038, 11, EMBER, COPPER, 9.0, radius=0.40, rise=(0.9, 1.7), lifetime=1.6, trail=0.5,
              spread=0.6),
        climb("Fine Coils", 0.02, 9, SPARK_GOLD, COPPER, 11.0, radius=0.46, rise=(1.0, 2.0), lifetime=1.4, trail=0.35,
              delay=0.15, spread=0.7),
        fx.once(fx.embers("Rising Embers", 0.024, SPARK_GOLD, 1.0, 0.8, 0.0, end_colour=COPPER, trail=0.16,
                          gravity=(0.0, 1.6, 0.0), drag=1.0, noise_amplitude=4.0, noise_frequency=1.8,
                          shape=hpar.SHAPE_CYLINDER, shape_extents=(0.36, 1.35, 0.15), **up(0.5, 1.3, 0.1)), 30, 0.25, 0.9),
        fx.once(fx.embers("Struck Embers", 0.022, SPARK_GOLD, 1.0, 0.75, 3.6, end_colour=COPPER, offset=CHEST,
                          gravity=(0.0, -2.0, 0.0), drag=2.2, trail=0.10), 26, 0.62),
        glitter("Floating Embers", 40, EMBER, size=0.024, delay=0.5, lifetime=1.7, rise=(0.25, 0.75)),
    ])


def elixir_defense():
    """A thin shell of steel-blue threads closes around the whole body at once, hardens with a glint of small plates
    and fades. ~2.3 s."""
    def shell(name, width, count, turn, radius, alpha, delay):
        return climb(name, width, count, STEEL_LIGHT, STEEL, turn, radius=radius, rise=(-0.22, 0.22), lifetime=1.75,
                     trail=0.6, alpha=alpha, delay=delay, spread=0.4, shape_extents=(radius, 1.85, 0.06),
                     radial_acceleration=0.0, noise_amplitude=0.15, drag=0.9)

    return ParticleSystem(emitters=[
        drops("Spilled Drops", 6, 0.034, STEEL_LIGHT, offset=MOUTH),
        fx.ground_front("Closing Front", 3.6, 1.6, STEEL_LIGHT, 0.6, 0.6),
        shell("Shell Threads", 0.03, 18, 3.2, 0.62, 1.0, 0.05),
        shell("Shell Counter Threads", 0.02, 18, -3.8, 0.66, 0.95, 0.15),
        fx.once(fx.splinters("Plates", 0.07, STEEL_LIGHT, 1.0, 1.3, 0.62, 1.75, thickness=0.12, glint=0.85, spin=2.0,
                             length_scale=1.2, orbital_speed=0.7, noise_amplitude=0.1), 34, 0.45, 0.35),
        fx.once(fx.mist("Cold Iron Air", 1.0, 1.0, STEEL_MIST, 0.12, 1.5, shape_extents=(0.4, 1.2, 0.2),
                        orbital_speed=0.7), 9, 0.1, 0.4),
        warmth("Hardening Glint", 1.5, STEEL, 0.4, (0.6,), lifetime=0.7, offset=(0.0, 1.05, 0.0)),
    ])


# --- Special potions ------------------------------------------------------------------------------

def windrush():
    """A gust runs through the drinker from the front: hairline streams race past the body and curl around the
    legs, dust is swept off the ground, a few small feathers go along."""
    return ParticleSystem(emitters=[
        # The effect looks along +X, so the wind blows towards -X.
        fx.once(fx.embers("Streams", 0.024, WIND_LIGHT, 0.95, 0.62, 0.0, trail=0.26, end_colour=WIND,
                          simulation_space=hpar.SIM_LOCAL, shape=hpar.SHAPE_BOX, shape_extents=(0.6, 1.7, 0.95),
                          offset=(1.15, 0.95, 0.0), min_velocity=(-7.5, -0.2, -0.3), max_velocity=(-4.5, 0.5, 0.3),
                          gravity=FLAT, drag=0.9, noise_amplitude=15.0, noise_frequency=1.3, trail_segments=24), 42,
                spread=0.6),
        climb("Whirl", 0.026, 8, WIND_LIGHT, WIND, 10.0, radius=0.5, rise=(0.6, 2.4), lifetime=0.95, trail=0.32,
              spread=0.45, alpha=0.95, noise_amplitude=3.0),
        climb("Low Whirl", 0.016, 7, WIND_LIGHT, WIND, 12.0, radius=0.7, rise=(0.1, 0.9), lifetime=0.8, trail=0.26,
              delay=0.05, spread=0.5, alpha=0.8, noise_amplitude=3.0),
        ribbon_veil("Veil", 5, WIND, 0.24, 7.0, radius=0.55, rise=(0.7, 2.0)),
        fx.once(fx.dust("Swept Dust", 0.85, 1.0, DUST, 0.2, 0.9, shape=hpar.SHAPE_CYLINDER,
                        shape_extents=(0.4, 0.15, 0.3), min_start_speed=0.5, max_start_speed=1.6, drag=2.0,
                        min_velocity=(-2.6, 0.05, -0.2), max_velocity=(-0.8, 0.35, 0.2)), 16, spread=0.35),
        fx.once(fx.feathers("Feathers", 0.13, WIND_LIGHT, 0.9, 1.3, 0.5, 1.0, orbital_speed=5.0, **up(0.5, 1.3, 0.1)),
                4, 0.1, 0.2),
    ])


def translucence():
    """The outline dissolves: pale hairlines unravel upwards from the whole body and waver, thin mist follows them,
    and what is left glints for a moment."""
    return ParticleSystem(emitters=[
        drops("Spilled Drops", 5, 0.03, VEIL_LIGHT, offset=MOUTH),
        fx.once(fx.threads("Outline", 0.024, 1.0, VEIL_LIGHT, 0.9, 1.3, 0.30, 1.5, 0.7, 0.6, end_colour=VEIL,
                           noise_amplitude=1.5, noise_frequency=2.4, drag=0.5, trail_segments=32,
                           shape_extents=(0.30, 1.5, 0.1), **up(0.45, 1.25)), 32, 0.0, 0.6),
        fx.once(fx.threads("Unwound Veil", 0.26, 1.0, VEIL, 0.34, 1.3, 0.30, 1.4, 0.8, 0.7, trail_segments=48,
                           material_name=fx.VEIL, noise_amplitude=1.2, noise_frequency=1.4, drag=0.5,
                           **up(0.4, 1.0)), 9, 0.05, 0.5),
        fx.once(fx.mist("Pale Mist", 1.15, 1.0, VEIL_LIGHT, 0.17, 1.4, shape_extents=(0.25, 1.6, 0.2),
                        min_start_speed=0.05, max_start_speed=0.35, drag=1.0, orbital_speed=0.4, **up(0.1, 0.5)), 20,
                0.1, 0.5),
        fx.once(fx.splinters("Glints", 0.028, VEIL_LIGHT, 1.0, 1.2, 0.36, 1.7, thickness=0.25, glint=0.85, spin=5.0,
                             **up(0.1, 0.5, 0.1)), 36, 0.25, 0.6),
    ])


# --- Food, drink and what is done by hand ---------------------------------------------------------

def breath(name, size, count, colour, alpha, lifetime, bursts, offset):
    """A wisp of steam. It rises through gravity in world space, because the bone's axes point elsewhere."""
    return in_bites(fx.once(fx.mist(name, size, 1.0, colour, alpha, lifetime, simulation_space=hpar.SIM_WORLD,
                                    shape_extents=(0.05, 0.0, 0.0), gravity=(0.0, 0.7, 0.0), drag=1.6, offset=offset,
                                    noise_amplitude=0.5, noise_frequency=2.0, **BALL), count), count, bursts)


def drink_drops():
    """On the head while seated, a sip every 0.45 s: drops fall from the chin, a thin wisp of steam."""
    sips = (0.0, 0.45, 0.9)
    return ParticleSystem(emitters=[
        drops("Drops", 6, 0.034, WATER, speed=0.55, bursts=sips, offset=MOUTH_ON_HEAD),
        drops("Fine Drops", 7, 0.018, WATER, lifetime=0.45, speed=0.9, bursts=sips, offset=MOUTH_ON_HEAD),
        breath("Steam", 0.28, 2, STEAM, 0.16, 1.1, sips, MOUTH_ON_HEAD),
    ])


def food_crumbs():
    """On the head while seated, a bite every 0.5 s: crumbs of crust and white bread, a wisp of steam."""
    bites = (0.0, 0.5, 1.0)

    def crumbs(name, size, count, colour, speed):
        return in_bites(fx.chips(name, size, count, colour, speed, 0.7, offset=MOUTH_ON_HEAD, gravity=(0.0, -5.0, 0.0),
                                 shape_extents=(0.035, 0.0, 0.0), min_velocity=FLAT, max_velocity=FLAT,
                                 length_scale=1.0), count, bites)

    return ParticleSystem(emitters=[
        crumbs("Crust", 0.05, 6, CRUST, 0.6),
        crumbs("Crumbs", 0.03, 8, CRUMB, 0.75),
        breath("Steam", 0.26, 1, STEAM, 0.13, 1.1, bites, MOUTH_ON_HEAD),
    ])


def turnip_leaves():
    """On the right hand: the green of the turnip is shaken, small leaves come off and tumble down with a little
    earth."""
    shakes = (0.0, 0.12, 0.26)
    leaves = fx.chips("Leaves", 0.085, 5, TURNIP_GREEN, 1.3, 1.1, gravity=(0.0, -2.2, 0.0), drag=1.6,
                      min_velocity=(-0.3, -0.3, -0.3), max_velocity=(0.3, 0.3, 0.3), noise_amplitude=1.6,
                      noise_frequency=1.6, length_scale=1.0, material_name=fx.LEAF)
    leaves.min_angular_velocity, leaves.max_angular_velocity, leaves.glint = -5.0, 5.0, 0.0
    earth = fx.chips("Earth", 0.018, 6, (0.34, 0.24, 0.16), 0.9, 0.6, min_velocity=FLAT, max_velocity=FLAT,
                     length_scale=1.0)
    return ParticleSystem(emitters=[in_bites(leaves, 5, shakes), in_bites(earth, 6, shakes)])


def brew_steam():
    """On the right hand while alchemy is at work: green steam curls up, bubbles rise and burst, a drop falls now and
    then. Loops, ~30 live."""
    rising = dict(simulation_space=hpar.SIM_WORLD, shape_extents=(0.07, 0.0, 0.0), **BALL)
    return ParticleSystem(emitters=[
        fx.mist("Steam", 0.42, 8.0, GREEN_STEAM, 0.30, 1.5, gravity=(0.0, 0.9, 0.0), drag=1.4, noise_amplitude=0.6,
                noise_frequency=2.0, **rising),
        fx.threads("Curls", 0.02, 2.4, HERB_LIGHT, 0.65, 1.4, 0.0, 0.0, 0.0, 0.7, end_colour=HERB, trail_segments=32,
                   gravity=(0.0, 1.3, 0.0), drag=1.8, noise_amplitude=0.7, noise_frequency=5.0,
                   **dict(rising, min_velocity=FLAT, max_velocity=FLAT)),
        fx.bubbles("Bubbles", 0.045, HERB_LIGHT, 0.95, 0.95, 0.0, 0.0, 9.0, gravity=(0.0, 1.0, 0.0), drag=1.6,
                   **dict(rising, min_velocity=(-0.12, -0.12, -0.12), max_velocity=(0.12, 0.12, 0.12))),
        fx.sparks("Glimmer", 0.014, HERB_LIGHT, 0.9, 0.9, 0.0, 0.0, 7.0, gravity=(0.0, 0.8, 0.0), drag=1.4, **rising),
    ])


# --- Scrolls and recipes ----------------------------------------------------------------------------

def drawn_in(name, width, rate, colour, end_colour, turn, radius, speed_in, rise, lifetime=1.5):
    """Threads that start on a wide circle and are drawn inwards to the body and up."""
    return fx.threads(name, width, rate, colour, 0.95, lifetime, radius, 0.15, turn, 0.6, end_colour=end_colour,
                      trail_segments=32, **funnel(speed_in, rise, 6.0))


def recall_gather():
    """Scroll of Sanctuary Recall, cast bar: a circle turns on the ground, threads of hearth light are drawn in from
    around it and rise, a few of soul blue wind between them. Loops, ~50 live."""
    return warm(ParticleSystem(emitters=[
        fx.lasting_sigil("Circle", 3.0, HEARTH_LIGHT, 0.8, spin=0.25, period=3.0),
        drawn_in("Hearth Threads", 0.032, 10.0, HEARTH_LIGHT, HEARTH, 2.2, 1.6, 1.7, 2.1),
        drawn_in("Soul Threads", 0.022, 5.0, SOUL_LIGHT, SOUL, -3.0, 1.0, 1.0, 2.6),
        fx.shafts("Hearth Light", 0.55, 1.7, 3.0, HEARTH_LIGHT, 0.16, 1.6, radius=0.75),
        fx.sparks("Embers", 0.024, HEARTH_LIGHT, 1.0, 1.6, 0.95, 0.3, 15.0, orbital_speed=0.8, **up(0.4, 1.2, 0.05)),
    ]))


def recall_release():
    """The scroll takes hold: threads of hearth and soul light shoot up around the body in a column, a thin front
    runs out over the ground, the circle flares and goes out."""
    column = dict(radius=0.55, lifetime=0.95, spread=0.25, drag=0.3)
    return ParticleSystem(emitters=[
        fx.sigil("Circle", 3.2, HEARTH_LIGHT, 0.85, 1.3, spin=1.1, grow=0.94),
        fx.ground_front("Departure Front", 1.2, 6.5, HEARTH_LIGHT, 0.75, 0.55),
        climb("Hearth Column", 0.042, 20, HEARTH_LIGHT, HEARTH, 5.5, rise=(2.4, 5.0), trail=0.4, **column),
        climb("Soul Column", 0.026, 14, SOUL_LIGHT, SOUL, -7.0, rise=(2.2, 4.6), trail=0.34, delay=0.06, **column),
        fx.once(fx.shafts("Light", 0.5, 4.2, 1.0, HEARTH_LIGHT, 0.36, 0.8, radius=0.35), 7, spread=0.2),
        fx.once(fx.sparks("Embers", 0.028, HEARTH_LIGHT, 1.0, 1.25, 0.8, 0.5, orbital_speed=1.5, **up(0.8, 3.0, 0.1)),
                54, spread=0.4),
        fx.flash("Flare", 2.4, HEARTH, 0.6, 0.4, lift=1.0),
    ])


def script_ring(name, size, colour, alpha, lifetime, height, spin, delay=0.0, grow=0.85):
    """A ring of handwriting that lies in the air around the reader."""
    ring = fx.sigil(name, size, colour, alpha, lifetime, delay, spin, grow, fx.SCRIPT)
    ring.offset = (0.0, height, 0.0)
    return ring


def recipe_gather():
    """Recipe, cast bar: a ring of handwriting turns slowly around the reader's feet, a small one hangs in front of
    the hands like a page, and thin strokes of light and gold dust run from the ground to it. Loops, ~40 live."""
    page = fx.lasting_sigil("Page", 0.55, INK_LIGHT, 0.75, spin=0.25, material=fx.SCRIPT, period=3.2)
    page.render_mode, page.offset = hpar.RENDER_BILLBOARD, (0.55, 1.2, 0.0)
    return warm(ParticleSystem(emitters=[
        fx.lasting_sigil("Written Lines", 1.9, INK_LIGHT, 0.7, spin=0.3, material=fx.SCRIPT, period=3.2),
        page,
        drawn_in("Pen Strokes", 0.018, 6.0, INK_LIGHT, INK, 2.4, 0.85, 1.0, 1.7, lifetime=1.3),
        fx.sparks("Gold Dust", 0.016, INK_LIGHT, 1.0, 1.6, 0.5, 1.2, 14.0, orbital_speed=0.6, **up(0.05, 0.4, 0.04)),
    ]))


def recipe_learned():
    """The recipe sinks in: the ring of handwriting rises from the ground around the reader and closes, strokes of
    light run up to the head, gold dust falls."""
    rising = script_ring("Written Lines", 1.9, INK_LIGHT, 0.95, 1.0, 0.05, -1.4, grow=1.0)
    rising.min_velocity = rising.max_velocity = (0.0, 1.55, 0.0)
    rising.size_over_life = float_curve((0.0, 1.0), (0.45, 0.8), (1.0, 0.32))
    return ParticleSystem(emitters=[
        rising,
        climb("Pen Strokes", 0.024, 12, INK_LIGHT, INK, 5.0, radius=0.42, rise=(1.2, 2.2), lifetime=1.1,
              noise_amplitude=5.0, noise_frequency=3.5),
        warmth("Understood", 0.9, INK_LIGHT, 0.4, (0.8,), lifetime=0.6, offset=(0.0, 1.72, 0.0)),
        glitter("Gold Dust", 60, INK_LIGHT, size=0.018, delay=0.3, lifetime=1.3, height=1.9, rise=(-0.5, 0.2)),
    ])


# --- Tome of Rebirth --------------------------------------------------------------------------------

def hovering(emitter, radius, drag=5.0):
    """Sends the particles of a loop out to a sphere where they hang. They stay invisible on the way."""
    speed = radius * drag
    emitter.shape, emitter.shape_extents = hpar.SHAPE_SPHERE, (0.05, 0.0, 0.0)
    emitter.min_start_speed, emitter.max_start_speed, emitter.drag = speed * 0.94, speed * 1.06, drag
    return emitter


def violet(shown, alpha=1.0):
    """The colour curve of a point that only appears after ``shown`` of its life and twinkles."""
    return color_curve((0.0, XP + (0.0,)), (shown, XP + (0.0,)), (shown + 0.14, XP_LIGHT + (alpha,)),
                       (0.6, XP + (alpha * 0.55,)), (0.8, XP + (alpha,)), (1.0, XP_DEEP + (0.0,)))


def attribute_gather():
    """Cast bar, on the chest: points of light collect on a sphere around the caster and circle there, threads are
    drawn in from outside, and a circle of hairlines turns at chest height. Loops, ~80 live, most of them dots."""
    around = dict(simulation_space=hpar.SIM_WORLD)
    sigil = fx.lasting_sigil("Circle", GATHER_RADIUS * 2.0, XP, 0.8, spin=0.3, period=3.0)
    sigil.offset = FLAT
    return warm(ParticleSystem(emitters=[
        sigil,
        hovering(fx.sparks("Points", 0.07, XP, 1.0, 2.4, 0.0, 0.0, 17.0, orbital_speed=0.9,
                           min_velocity=FLAT, max_velocity=FLAT, noise_amplitude=0.2,
                           color_over_lifetime=violet(0.16), **around), GATHER_RADIUS),
        hovering(fx.threads("Point Trails", 0.026, 9.0, XP_LIGHT, 0.9, 2.4, 0.0, 0.0, 1.5, 0.45,
                            min_velocity=FLAT, max_velocity=FLAT, noise_amplitude=0.3, trail_segments=32,
                            color_over_lifetime=violet(0.3, 0.9), **around), GATHER_RADIUS * 0.95),
        wrap("Drawn Threads", 0.02, 6.0, XP_LIGHT, 0.8, 1.3, 1.9, 1.6, 0.5, XP_DEEP, radial_acceleration=-1.8,
             trail_segments=32),
        fx.sparks("Violet Dust", 0.022, XP_LIGHT, 0.9, 1.8, 0.0, 0.0, 14.0, shape_extents=(1.2, 0.0, 0.0),
                  orbital_speed=0.6, min_velocity=FLAT, max_velocity=FLAT, **around, **BALL),
    ]), 0.6)


def returning(emitter, radius, life):
    """Out to ``radius`` unseen, hang, and back into the centre when ``life`` is over."""
    speed = 4.0 * radius / life
    emitter.shape, emitter.shape_extents = hpar.SHAPE_SPHERE, (0.04, 0.0, 0.0)
    emitter.min_lifetime = emitter.max_lifetime = life
    emitter.min_start_speed, emitter.max_start_speed = speed * 0.97, speed
    emitter.radial_acceleration = -2.0 * speed / life
    emitter.min_velocity = emitter.max_velocity = FLAT
    emitter.drag = emitter.noise_amplitude = 0.0
    # Bends the way back into a curve. Much more and the points miss the centre.
    emitter.orbit_axis, emitter.orbital_speed = hpar.ORBIT_PER_PARTICLE, 1.4
    return emitter


def attribute_return():
    """Release, on the chest: the points hang around the caster for a moment, rush into the chest in three waves with
    ribbons behind them, and the chest answers with a front, a burst of threads and light."""
    waves = Burst(0.0, 20), Burst(0.13, 16), Burst(0.26, 12)

    def wave(emitter):
        emitter = returning(emitter, RETURN_RADIUS, RETURN_LIFE)
        emitter.loop, emitter.spawn_rate, emitter.bursts, emitter.duration = False, 0.0, list(waves), 0.31
        emitter.max_particles = sum(burst.count for burst in waves) + 2
        return emitter

    hanging = color_curve((0.0, XP + (0.0,)), (0.24, XP + (0.0,)), (0.40, XP + (1.0,)), (0.80, XP + (0.9,)),
                          (0.96, XP_LIGHT + (1.0,)), (1.0, XP_LIGHT + (0.0,)))
    rushing = color_curve((0.0, XP + (0.0,)), (0.56, XP + (0.0,)), (0.68, XP + (0.9,)), (0.88, XP_LIGHT + (1.0,)),
                          (0.97, XP_LIGHT + (0.8,)), (1.0, XP_LIGHT + (0.0,)))
    # The cast's shell is torn down on the release frame, and the waves need a third of a second to get out to the
    # sphere. These stand in for it.
    held = fx.once(fx.sparks("Held Points", 0.07, XP, 1.0, 0.6, 0.0, 0.0, shape_extents=(GATHER_RADIUS, 0.0, 0.0),
                             min_velocity=FLAT, max_velocity=FLAT, min_start_speed=0.3, max_start_speed=0.8,
                             color_over_lifetime=color_curve((0.0, XP + (0.9,)), (0.55, XP + (1.0,)),
                                                             (1.0, XP + (0.0,))), **BALL), 30)
    return ParticleSystem(emitters=[
        held,
        wave(fx.sparks("Points", 0.08, XP, 1.0, RETURN_LIFE, 0.0, 0.0, color_over_lifetime=hanging)),
        wave(fx.threads("Rushing Ribbons", 0.045, 1.0, XP_LIGHT, 1.0, RETURN_LIFE, 0.0, 0.0, 0.0, 0.22,
                        trail_segments=16, color_over_lifetime=rushing)),
        fx.flash("Absorb Light", 2.2, XP, 0.7, 0.6, delay=RETURN_LIFE - 0.05),
        fx.front("Absorb Front", 0.6, 3.0, XP_LIGHT, 0.45, 0.35, delay=RETURN_LIFE),
        fx.once(wrap("Absorb Threads", 0.03, 1.0, XP_LIGHT, 1.0, 0.9, 0.35, 9.0, 0.35, XP_DEEP,
                     radial_acceleration=1.6, trail_segments=32), 14, RETURN_LIFE - 0.05, 0.12),
        # Rises through gravity in world space: the chest bone's axes point elsewhere.
        fx.once(fx.threads("Rising Threads", 0.03, 1.0, XP_LIGHT, 1.0, 1.1, 0.0, 0.0, 5.0, 0.45, end_colour=XP_DEEP,
                           simulation_space=hpar.SIM_WORLD, shape_extents=(0.55, 0.0, 0.0), min_velocity=FLAT,
                           max_velocity=FLAT, gravity=(0.0, 4.5, 0.0), drag=1.2, trail_segments=32, **BALL), 14,
                RETURN_LIFE + 0.02, 0.2),
    ])


EFFECTS = [
    (attribute_gather, "AttributeGather.hpar"),
    (attribute_return, "AttributeReturn.hpar"),
    (recall_gather, "RecallGather.hpar"),
    (recall_release, "RecallRelease.hpar"),
    (recipe_gather, "RecipeGather.hpar"),
    (recipe_learned, "RecipeLearned.hpar"),
    (potion_health, "PotionHealth.hpar"),
    (potion_mana, "PotionMana.hpar"),
    (potion_rejuvenation, "PotionRejuvenation.hpar"),
    (elixir_strength, "ElixirStrength.hpar"),
    (elixir_defense, "ElixirDefense.hpar"),
    (windrush, "Windrush.hpar"),
    (translucence, "Translucence.hpar"),
    (drink_drops, "DrinkDrops.hpar"),
    (food_crumbs, "FoodCrumbs.hpar"),
    (turnip_leaves, "TurnipLeaves.hpar"),
    (brew_steam, "BrewSteam.hpar"),
]


def main():
    for build, filename in EFFECTS:
        fx.write(build(), "Items", filename)


if __name__ == "__main__":
    main()
