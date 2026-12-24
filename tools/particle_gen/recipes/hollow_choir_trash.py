# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Effects of the lesser enemies of the Hollow Choir. Run from the repo root::

    python tools/particle_gen/recipes/hollow_choir_trash.py

``Candlebearer_WaxPool.hpar``: Spilled Wax GROUND_ACTIVE (6 s, radius 2.2), the pool of burning wax a candle bearer
leaves where it falls. Same wax and same flames as Brother Oswin's.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import hollow_choir_common as hc
from hollow_choir_common import FLAT, SOOT, WAX, WAX_GOLD, WAX_HOT, WICK_SMOKE, ParticleSystem, candles, hpar

MOLTEN = (0.94, 0.70, 0.36)
POOL_RADIUS = 2.2


def wax_pool():
    """Radius 2.2: strings of molten wax creep over the floor, small flames dance on it and stand along its edge, embers
    rise, thin smoke drifts off."""
    r = POOL_RADIUS
    wax = hc.strings("Molten Wax", 0.30, 14.0, MOLTEN, 1.0, 3.0, r, 0.02, 0.45, trail=2.4, end_colour=WAX,
                     shape_extents=(r * 0.5, 0.02, r * 0.88), offset=(0.0, 0.08, 0.0), min_velocity=FLAT,
                     max_velocity=FLAT, noise_amplitude=0.3, noise_frequency=1.6, drag=1.5, trail_segments=48)
    return ParticleSystem(emitters=[
        hc.at_once(hc.groove("Pool Soot", r, SOOT, 7.0, lifetime=2.2, speed=2.0, trail=1.6), 13),
        hc.at_once(wax, 30),
        hc.lasting_ring("Pool Rim", r, WAX_GOLD, 0.75),
        hc.at_once(candles("Rim Flames", 0.34, 26.0, r, thickness=0.10), 9),
        hc.at_once(candles("Pool Flames", 0.42, 32.0, r * 0.5, lifetime=0.6, thickness=r * 0.85), 12),
        hc.smoke_strands("Pool Smoke", 0.11, 5.0, WICK_SMOKE, 0.40, 1.6, r * 0.5, 0.2, rise=1.0,
                         shape_extents=(r * 0.5, 0.2, r * 0.8)),
        fx.embers("Pool Embers", 0.030, WAX_HOT, 1.0, 1.1, 0.3, rate=11.0, trail=0.14, end_colour=WAX_GOLD,
                  shape=hpar.SHAPE_CYLINDER, shape_extents=(r * 0.5, 0.1, r), gravity=(0.0, 1.8, 0.0),
                  noise_amplitude=4.0),
    ])


if __name__ == "__main__":
    hc.main([(wax_pool, "Candlebearer_WaxPool.hpar")])
