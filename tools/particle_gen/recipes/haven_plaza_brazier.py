# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Recipe for ``data/client/Particles/Haven_BrazierFlame.hpar`` -- the calm fire in the brazier at the centre of Haven's
plaza, where the character selection gathers the heroes.

Run from the repo root::

    python tools/particle_gen/recipes/haven_plaza_brazier.py

Placed by ``Models/Haven/Props/Haven_PlazaBrazier.hwmo`` at scale 1 on the coal bed of ``SM_hc_Brazier_B``: the bowl is
2.1 m wide with its rim 0.96 m above the ground, and the effect sits at y = 0.78, so the fire grows out of the bowl.

It burns with the simulated flames of the campfires (``campfire.py``): one fire in the middle, lower ones around it.
Embers wind upwards on the hot air, and a thin line of smoke marks the plaza from afar. About 110 live particles.
"""

import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))

import fx_common as fx  # noqa: E402
import hpar  # noqa: E402
from campfire import HEAT, SMOKE_GREY, SMOKE_LIT, SMOKE_STREAM, embers, flame_cards, looping, rgba  # noqa: E402
from hpar import ParticleSystem, color_curve, float_curve  # noqa: E402


def build():
    return ParticleSystem(emitters=[
        flame_cards("Fire", 1.9, 1.1, 0.06, offset=(0.0, 0.88, 0.0)),
        flame_cards("Low Fires", 1.25, 1.9, 0.48, offset=(0.0, 0.55, 0.0)),
        fx.halo("Coals", 1.3, 5.0, HEAT, 0.26, 0.9, shape=hpar.SHAPE_CYLINDER, shape_extents=(0.4, 0.05, 0.4),
                offset=(0.0, 0.2, 0.0), warmup_time=1.0),
        fx.halo("Heat Glow", 3.2, 1.6, HEAT, 0.09, 1.9, offset=(0.0, 0.7, 0.0), warmup_time=2.0),
        # Fibrous wisps that all start alike, so that they read as one thin stream.
        looping("Smoke", 4.0, 7.0, 7.0, 0.08,
                min_lifetime=6.0,
                min_velocity=(-0.12, 0.85, -0.05), max_velocity=(-0.08, 0.98, 0.0),
                min_start_size=0.20, max_start_size=0.34,
                gravity=(0.070, 0.0, 0.020), noise_amplitude=0.10, noise_frequency=0.45,
                sprite_sheet_columns=4, sprite_sheet_rows=1, sprite_animation=hpar.SPRITE_RANDOM_STATIC,
                render_mode=hpar.RENDER_STRETCHED, length_scale=3.0, material_name=SMOKE_STREAM,
                offset=(0.0, 0.9, 0.0),
                size_over_life=float_curve((0.0, 0.8), (0.3, 1.5), (1.0, 3.2)),
                color_over_lifetime=color_curve(
                    (0.00, rgba(SMOKE_LIT, 0.0)), (0.12, rgba(SMOKE_LIT, 0.0)), (0.25, rgba(SMOKE_LIT, 0.08)),
                    (0.50, rgba(SMOKE_GREY, 0.08)), (1.00, rgba(SMOKE_GREY, 0.0)))),
        embers("Embers", 0.026, 8.0, 3.6, 0.45, 1.3),
        embers("Fine Embers", 0.014, 14.0, 2.6, 0.55, 1.6),
    ])


if __name__ == "__main__":
    fx.write(build(), "", "Haven_BrazierFlame.hpar")
