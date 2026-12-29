# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Recipe for ``data/client/Particles/Hearth_Fire.hpar`` and ``Chimney_Smoke.hpar``: the fire in a fireplace and the
smoke on the chimney above it.

Run from the repo root::

    python tools/particle_gen/recipes/hearth_and_chimney.py

Placed into the buildings by ``data/world/kits/hearths.json`` (``mmo_edit --apply-prop-kit``), see ``docs/inns.md``.

``Hearth_Fire`` is the campfire made for a hearth: lower, wider than deep, and without a plume, because the smoke goes
up the flue. The origin is the top of the embers. The fire is about 1.1 m high and 0.9 m wide (local x), 0.4 m deep.
The particles live in local space, so the fire turns with the building. ``Hearth_Fire_Large`` is the same fire for the
big hearths of Oakenshire, whose logs alone are a metre high.

``Chimney_Smoke`` is one thin stream of long wisps that starts at the mouth of the chimney (origin) and drifts away
with the same light wind as the smoke of the campfires. A town shows many of them at once, so it stays below 70
particles.
"""

import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))

import hpar  # noqa: E402
from hpar import ParticleSystem, color_curve, float_curve  # noqa: E402
import fx_common as fx  # noqa: E402
from campfire import (FIRE_LICK, HEAT, SMOKE_GREY, SMOKE_STREAM, embers, flame_cards, flame_ramp, looping,  # noqa: E402
                      rgba)

SMOKE_WARM = (0.88, 0.84, 0.80)


def local(emitter):
    """Particles that move with the building instead of the world."""
    emitter.simulation_space = hpar.SIM_LOCAL
    return emitter


def build_hearth(k=1.0):
    """``k`` scales the fire. A scaled mesh ref would move the particles apart without making them larger."""
    licks = local(looping(
        "Hearth Licks", 13.0, 0.95, 1.2, 0.0,
        min_lifetime=0.45,
        min_velocity=(-0.06 * k, 0.25 * k, -0.03 * k), max_velocity=(0.06 * k, 0.70 * k, 0.03 * k),
        min_start_size=0.16 * k, max_start_size=0.32 * k,
        gravity=(0.0, 0.45, 0.0), noise_amplitude=0.40, noise_frequency=1.7,
        sprite_sheet_columns=4, sprite_sheet_rows=1, sprite_animation=hpar.SPRITE_RANDOM_STATIC,
        render_mode=hpar.RENDER_STRETCHED, length_scale=2.0, material_name=FIRE_LICK,
        size_over_life=float_curve((0.0, 0.5), (0.22, 1.0), (0.7, 0.8), (1.0, 0.4)),
        color_over_lifetime=flame_ramp(0.42)))
    licks.shape = hpar.SHAPE_BOX
    licks.shape_extents = (0.36 * k, 0.03, 0.12 * k)

    # Two bodies side by side: a hearth fire is wide, a single card would look like a candle
    left = local(flame_cards("Hearth Body Left", 1.05 * k, 0.8, offset=(-0.20 * k, 0.42 * k, 0.0)))
    right = local(flame_cards("Hearth Body Right", 1.25 * k, 0.8, offset=(0.16 * k, 0.50 * k, 0.04)))

    sparks = local(embers("Hearth Embers", 0.018, 5.0, 1.5, 0.28 * k, 0.9 * k))
    sparks.offset = (0.0, 0.1, 0.0)

    return ParticleSystem(emitters=[
        licks, left, right,
        fx.halo("Hearth Bed", 1.0 * k, 4.0, HEAT, 0.26, 0.9, shape=hpar.SHAPE_BOX, shape_extents=(0.3, 0.05, 0.1),
                offset=(0.0, 0.10, 0.0), warmup_time=1.0),
        fx.halo("Hearth Glow", 2.4 * k, 1.6, HEAT, 0.08, 1.9, offset=(0.0, 0.45, 0.0), warmup_time=2.0),
        sparks])


def build_chimney():
    return ParticleSystem(emitters=[
        looping("Chimney Smoke", 5.0, 10.0, 10.0, 0.12,
                min_lifetime=8.6,
                min_velocity=(-0.10, 0.75, -0.05), max_velocity=(-0.05, 0.92, 0.01),
                min_start_size=0.34, max_start_size=0.52,
                gravity=(0.085, 0.0, 0.024), noise_amplitude=0.10, noise_frequency=0.40,
                sprite_sheet_columns=4, sprite_sheet_rows=1, sprite_animation=hpar.SPRITE_RANDOM_STATIC,
                render_mode=hpar.RENDER_STRETCHED, length_scale=3.0, material_name=SMOKE_STREAM,
                size_over_life=float_curve((0.0, 0.8), (0.3, 1.6), (1.0, 3.8)),
                color_over_lifetime=color_curve(
                    (0.00, rgba(SMOKE_WARM, 0.0)),
                    (0.06, rgba(SMOKE_WARM, 0.26)),
                    (0.30, rgba(SMOKE_GREY, 0.27)),
                    (0.65, rgba(SMOKE_GREY, 0.16)),
                    (1.00, rgba(SMOKE_GREY, 0.0))))])


def main():
    fx.write(build_hearth(), "", "Hearth_Fire.hpar")
    fx.write(build_hearth(1.5), "", "Hearth_Fire_Large.hpar")
    fx.write(build_chimney(), "", "Chimney_Smoke.hpar")


if __name__ == "__main__":
    main()
