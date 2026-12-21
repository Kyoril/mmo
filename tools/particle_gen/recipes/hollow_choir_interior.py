# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""Low-rate looping particles for the Hollow Choir interior. Run from repo root."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import hpar


def dust(color):
    return hpar.ParticleSystem(emitters=[hpar.Emitter(
        name="Suspended ash", material_name="Particles/Particle_Glow.hmi",
        loop=True, duration=5, warmup_time=4, max_particles=48, spawn_rate=6,
        shape=hpar.SHAPE_BOX, shape_extents=(1.65, 1.2, 1.65),
        min_lifetime=3.0, max_lifetime=6.5,
        min_velocity=(-.11, .04, -.11), max_velocity=(.11, .34, .11),
        gravity=(0, 0, 0), noise_amplitude=.12, noise_frequency=.45,
        min_start_size=.036, max_start_size=.115,
        color_over_lifetime=hpar.color_curve(
            (0, (*color, 0)), (.28, (*color, .84)), (.64, (*color, .42)), (1, (*color, 0))),
    )])


if __name__ == "__main__":
    for name, tint in (("Incense", (1, .87, .57)), ("Requiem", (.43, .91, 1)),
                       ("Echo", (.81, .61, 1))):
        hpar.save(dust(tint), f"data/client/Particles/Choir_{name}.hpar")

