# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Recipes for the looping ambient effects of the valley's old-magic places and beings.

Run from the repo root::

    python tools/particle_gen/recipes/old_magic_places.py

Writes three effects to ``data/client/Particles/OldMagic/``:

* ``FairyRing_Motes.hpar`` -- slow pale-green lights hovering low over the mushroom ring under
  the oak in the River Meadows. Small and sparse: by day they are hardly there, at night they
  are what marks the ring.
* ``Spring_Glow.hpar`` -- the faint blue-white shimmer over the spring basin at the waterfall:
  a soft sheet of light on the water and a few beads rising out of it.
* ``Wisp.hpar`` -- a will-o'-wisp: a small bright core, a soft halo and a few motes left
  behind. ``SIM_LOCAL`` core and halo so the light stays one body while the creature moves,
  ``SIM_WORLD`` motes so they trail.

The first two are placed as particle-system mesh references of small world models
(``data/world/props/old_magic_*.json``, scale 1, so the numbers are world units). The wisp is
played by the idle kit of the wisp's aura visualization.

All emitters loop. The engine has no additive blending or bloom: peak alphas stay low and the
lights of the world models carry the brightness.
"""

import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))

import hpar  # noqa: E402
from hpar import Emitter, ParticleSystem, color_curve, float_curve  # noqa: E402

GLOW = "Particles/Particle_Glow.hmi"
WISP = "Particles/Particle_Wisp.hmi"

# Particle colour renders redder in game than on paper (see haven_plaza_brazier.py), so the
# greens and blues below keep their red channel low.
FAIRY = (0.80, 0.96, 0.70)
FAIRY_PALE = (0.94, 1.00, 0.82)
SPRING = (0.70, 0.94, 1.00)
SPRING_PALE = (0.84, 0.96, 1.00)
WISP_CORE = (0.88, 1.00, 0.96)
WISP_BODY = (0.52, 0.94, 0.88)


def rgba(rgb, a):
    return (rgb[0], rgb[1], rgb[2], a)


def budget(rate, max_lifetime, margin=1.3):
    """max_particles that can never truncate a continuous emitter."""
    return int(rate * max_lifetime * margin) + 4


def flicker(rgb, peak):
    """Fades in, breathes twice, fades out."""
    return color_curve(
        (0.00, rgba(rgb, 0.0)),
        (0.15, rgba(rgb, peak)),
        (0.35, rgba(rgb, peak * 0.45)),
        (0.55, rgba(rgb, peak)),
        (0.78, rgba(rgb, peak * 0.5)),
        (1.00, rgba(rgb, 0.0)),
    )


def fairy_ring():
    emitters = []

    # Lights: a handful of slow points drifting inside the ring, knee to chest high.
    rate, life = 1.6, 7.0
    emitters.append(Emitter(
        name="Ring Lights",
        simulation_space=hpar.SIM_WORLD,
        loop=True, duration=4.0, warmup_time=7.0,
        spawn_rate=rate, max_particles=budget(rate, life),
        shape=hpar.SHAPE_BOX, shape_extents=(3.6, 1.0, 3.6),
        min_lifetime=4.5, max_lifetime=life,
        min_velocity=(-0.06, -0.02, -0.06), max_velocity=(0.06, 0.08, 0.06),
        min_start_size=0.05, max_start_size=0.10,
        gravity=(0.0, 0.0, 0.0), drag=0.2,
        orbital_speed=0.12,
        noise_amplitude=0.22, noise_frequency=0.5,
        render_mode=hpar.RENDER_BILLBOARD,
        material_name=GLOW,
        color_over_lifetime=flicker(FAIRY_PALE, 0.9),
    ))

    # Halos: each light's soft surround, larger and much fainter.
    rate, life = 1.0, 6.0
    emitters.append(Emitter(
        name="Halos",
        simulation_space=hpar.SIM_WORLD,
        loop=True, duration=4.0, warmup_time=6.0,
        spawn_rate=rate, max_particles=budget(rate, life),
        shape=hpar.SHAPE_BOX, shape_extents=(3.4, 0.8, 3.4),
        min_lifetime=4.0, max_lifetime=life,
        min_velocity=(-0.04, 0.0, -0.04), max_velocity=(0.04, 0.05, 0.04),
        min_start_size=0.30, max_start_size=0.50,
        gravity=(0.0, 0.0, 0.0),
        noise_amplitude=0.12, noise_frequency=0.4,
        render_mode=hpar.RENDER_BILLBOARD,
        material_name=GLOW,
        color_over_lifetime=color_curve(
            (0.0, rgba(FAIRY, 0.0)), (0.4, rgba(FAIRY, 0.06)), (1.0, rgba(FAIRY, 0.0))),
    ))

    # Dust: tiny sparks close to the ground, the "something lives here" layer.
    rate, life = 5.0, 3.5
    emitters.append(Emitter(
        name="Ground Dust",
        simulation_space=hpar.SIM_WORLD,
        loop=True, duration=4.0, warmup_time=3.5,
        spawn_rate=rate, max_particles=budget(rate, life),
        shape=hpar.SHAPE_BOX, shape_extents=(4.0, 0.3, 4.0),
        min_lifetime=2.0, max_lifetime=life,
        min_velocity=(-0.03, 0.03, -0.03), max_velocity=(0.03, 0.14, 0.03),
        min_start_size=0.02, max_start_size=0.04,
        gravity=(0.0, 0.0, 0.0),
        noise_amplitude=0.15, noise_frequency=1.2,
        render_mode=hpar.RENDER_BILLBOARD,
        material_name=GLOW,
        color_over_lifetime=flicker(FAIRY_PALE, 0.8),
    ))
    return ParticleSystem(emitters=emitters)


def spring_glow():
    emitters = []

    # Sheet: flat discs of light lying on the water.
    rate, life = 1.2, 4.5
    emitters.append(Emitter(
        name="Water Sheet",
        simulation_space=hpar.SIM_WORLD,
        loop=True, duration=4.0, warmup_time=4.5,
        spawn_rate=rate, max_particles=budget(rate, life),
        shape=hpar.SHAPE_BOX, shape_extents=(1.4, 0.0, 1.4),
        min_lifetime=3.0, max_lifetime=life,
        min_velocity=(0.0, 0.0, 0.0), max_velocity=(0.0, 0.0, 0.0),
        min_start_size=0.9, max_start_size=1.4,
        gravity=(0.0, 0.0, 0.0),
        render_mode=hpar.RENDER_HORIZONTAL,
        material_name=GLOW,
        size_over_life=float_curve((0.0, 0.7), (1.0, 1.2)),
        color_over_lifetime=color_curve(
            (0.0, rgba(SPRING, 0.0)), (0.4, rgba(SPRING, 0.025)), (1.0, rgba(SPRING, 0.0))),
    ))

    # Beads: small lights rising slowly out of the water and fading at head height.
    rate, life = 3.0, 4.0
    emitters.append(Emitter(
        name="Rising Beads",
        simulation_space=hpar.SIM_WORLD,
        loop=True, duration=4.0, warmup_time=4.0,
        spawn_rate=rate, max_particles=budget(rate, life),
        shape=hpar.SHAPE_BOX, shape_extents=(1.8, 0.05, 1.8),
        min_lifetime=2.4, max_lifetime=life,
        min_velocity=(-0.02, 0.18, -0.02), max_velocity=(0.02, 0.42, 0.02),
        min_start_size=0.035, max_start_size=0.075,
        gravity=(0.0, 0.0, 0.0), drag=0.1,
        noise_amplitude=0.12, noise_frequency=0.9,
        render_mode=hpar.RENDER_BILLBOARD,
        material_name=GLOW,
        size_over_life=float_curve((0.0, 1.0), (1.0, 0.4)),
        color_over_lifetime=color_curve(
            (0.0, rgba(SPRING_PALE, 0.0)), (0.12, rgba(SPRING_PALE, 0.9)),
            (0.6, rgba(SPRING, 0.6)), (1.0, rgba(SPRING, 0.0))),
    ))

    # Haze: a faint standing glow over the basin.
    rate, life = 0.8, 5.0
    emitters.append(Emitter(
        name="Haze",
        simulation_space=hpar.SIM_WORLD,
        loop=True, duration=4.0, warmup_time=5.0,
        spawn_rate=rate, max_particles=budget(rate, life),
        shape=hpar.SHAPE_BOX, shape_extents=(1.2, 0.2, 1.2),
        min_lifetime=3.5, max_lifetime=life,
        min_velocity=(0.0, 0.03, 0.0), max_velocity=(0.0, 0.10, 0.0),
        min_start_size=1.4, max_start_size=2.0,
        gravity=(0.0, 0.0, 0.0),
        render_mode=hpar.RENDER_BILLBOARD,
        material_name=GLOW,
        color_over_lifetime=color_curve(
            (0.0, rgba(SPRING, 0.0)), (0.5, rgba(SPRING, 0.02)), (1.0, rgba(SPRING, 0.0))),
    ))
    return ParticleSystem(emitters=emitters)


def wisp():
    emitters = []

    # Core: the small bright body. Local space, so it stays one light while the wisp moves.
    rate, life = 7.0, 0.7
    emitters.append(Emitter(
        name="Core",
        simulation_space=hpar.SIM_LOCAL,
        loop=True, duration=2.0, warmup_time=0.7,
        spawn_rate=rate, max_particles=budget(rate, life),
        shape=hpar.SHAPE_SPHERE, shape_extents=(0.03, 0.0, 0.0),
        min_lifetime=0.45, max_lifetime=life,
        min_velocity=(0.0, 0.0, 0.0), max_velocity=(0.0, 0.0, 0.0),
        min_start_size=0.20, max_start_size=0.30,
        gravity=(0.0, 0.0, 0.0),
        render_mode=hpar.RENDER_BILLBOARD,
        material_name=GLOW,
        size_over_life=float_curve((0.0, 0.8), (0.5, 1.1), (1.0, 0.8)),
        color_over_lifetime=color_curve(
            (0.0, rgba(WISP_CORE, 0.0)), (0.35, rgba(WISP_CORE, 0.75)), (1.0, rgba(WISP_CORE, 0.0))),
    ))

    # Halo: the soft body around it.
    rate, life = 3.0, 1.4
    emitters.append(Emitter(
        name="Halo",
        simulation_space=hpar.SIM_LOCAL,
        loop=True, duration=2.0, warmup_time=1.4,
        spawn_rate=rate, max_particles=budget(rate, life),
        shape=hpar.SHAPE_SPHERE, shape_extents=(0.05, 0.0, 0.0),
        min_lifetime=0.9, max_lifetime=life,
        min_velocity=(0.0, 0.0, 0.0), max_velocity=(0.0, 0.0, 0.0),
        min_start_size=0.7, max_start_size=1.0,
        gravity=(0.0, 0.0, 0.0),
        render_mode=hpar.RENDER_BILLBOARD,
        material_name=GLOW,
        size_over_life=float_curve((0.0, 0.8), (0.5, 1.15), (1.0, 0.85)),
        color_over_lifetime=color_curve(
            (0.0, rgba(WISP_BODY, 0.0)), (0.4, rgba(WISP_BODY, 0.24)), (1.0, rgba(WISP_BODY, 0.0))),
    ))

    # Flame: wisp-shaped tongues licking up out of the core.
    rate, life = 5.0, 0.9
    emitters.append(Emitter(
        name="Tongues",
        simulation_space=hpar.SIM_LOCAL,
        loop=True, duration=2.0, warmup_time=0.9,
        spawn_rate=rate, max_particles=budget(rate, life),
        shape=hpar.SHAPE_SPHERE, shape_extents=(0.05, 0.0, 0.0),
        min_lifetime=0.5, max_lifetime=life,
        min_velocity=(-0.03, 0.18, -0.03), max_velocity=(0.03, 0.38, 0.03),
        min_start_size=0.16, max_start_size=0.26,
        min_start_rotation=-0.3, max_start_rotation=0.3,
        gravity=(0.0, 0.0, 0.0),
        noise_amplitude=0.2, noise_frequency=1.6,
        render_mode=hpar.RENDER_BILLBOARD,
        material_name=WISP,
        size_over_life=float_curve((0.0, 0.7), (0.4, 1.0), (1.0, 0.4)),
        color_over_lifetime=color_curve(
            (0.0, rgba(WISP_CORE, 0.0)), (0.25, rgba(WISP_BODY, 0.55)), (1.0, rgba(WISP_BODY, 0.0))),
    ))

    # Motes: left behind in the world when it drifts.
    rate, life = 4.0, 2.4
    emitters.append(Emitter(
        name="Trailing Motes",
        simulation_space=hpar.SIM_WORLD,
        loop=True, duration=2.0, warmup_time=2.4,
        spawn_rate=rate, max_particles=budget(rate, life),
        shape=hpar.SHAPE_SPHERE, shape_extents=(0.14, 0.0, 0.0),
        min_lifetime=1.2, max_lifetime=life,
        min_velocity=(-0.05, -0.12, -0.05), max_velocity=(0.05, 0.04, 0.05),
        min_start_size=0.025, max_start_size=0.05,
        gravity=(0.0, -0.05, 0.0), drag=0.3,
        noise_amplitude=0.15, noise_frequency=1.3,
        render_mode=hpar.RENDER_BILLBOARD,
        material_name=GLOW,
        color_over_lifetime=color_curve(
            (0.0, rgba(WISP_CORE, 0.0)), (0.15, rgba(WISP_CORE, 0.9)), (1.0, rgba(WISP_BODY, 0.0))),
    ))
    return ParticleSystem(emitters=emitters)


EFFECTS = {
    "FairyRing_Motes": fairy_ring,
    "Spring_Glow": spring_glow,
    "Wisp": wisp,
}


def main():
    out_dir = sys.argv[1] if len(sys.argv) > 1 else os.path.join("data", "client", "Particles", "OldMagic")
    os.makedirs(out_dir, exist_ok=True)
    for name, build in EFFECTS.items():
        path = os.path.join(out_dir, name + ".hpar")
        hpar.save(build(), path)
        print("wrote", path)


if __name__ == "__main__":
    main()
