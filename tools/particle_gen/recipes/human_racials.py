# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
The human racial, *Call of the Watch*. Run from the repo root::

    python tools/particle_gen/recipes/human_racials.py

Writes two systems into ``data/client/Particles/Human/``, both one-shots. It is a call to duty, not a miracle: a horn is
blown and the sound itself runs over the ground. Warm gold with an edge of cold steel, for the Watch and the Crown. No
circles of signs, no shafts of light, those belong to the cleric.

===============================  ======================  ========================================
File                             Attach                  Notes
===============================  ======================  ========================================
CallOfTheWatchActivate.hpar      caster                  party radius 30, 1.6 s
CallOfTheWatchApply.hpar         every ally in range     small and quiet, 1.1 s
===============================  ======================  ========================================
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_common as fx
import warrior_common as wc
from warrior_common import ParticleSystem


def call_of_the_watch_activate():
    """The horn is blown: two fronts of sound run out one after the other, gold and steel, and drag streaks and dust
    along. Around the caster wide bands of warm light rise like banners, with embers between them."""
    return ParticleSystem(emitters=[
        wc.pressed_dust("Watch Dust", 30, 3.6, 6.5, alpha=0.15, lifetime=1.3, radius=0.8, material_name=fx.MIST),
        fx.ground_front("Watch Front", 1.6, 30.0, wc.GOLD, 0.75, 0.85),
        fx.ground_front("Watch Steel Front", 1.4, 20.0, wc.STEEL_SHADE, 0.65, 0.95, delay=0.18),
        wc.racing_threads("Watch Streaks", 34, 0.05, 9.0, wc.GOLD, wc.GOLD_DEEP, lifetime=0.8, turn=0.6, trail=0.2),
        wc.rising_veils("Watch Banners", 11, 0.13, wc.GOLD, wc.GOLD, 0.85, 1.4, 0.75, 2.8, 2.6, trail=0.7,
                        spread=0.4),
        wc.rising_embers("Watch Embers", 44, 0.028, wc.GOLD, wc.GOLD_DEEP, 1.3, 0.9, 1.0, 3.6, spread=0.5),
        fx.flash("Watch Light", 4.6, wc.GOLD, 0.6, 0.6, lift=1.2),
    ])


def call_of_the_watch_apply():
    """The call arrives: a narrow gold front at the feet, a few warm threads that wind up once around the body, embers
    that pass the face and go out."""
    return ParticleSystem(emitters=[
        fx.ground_front("Heard Front", 0.6, 3.6, wc.GOLD, 0.6, 0.5),
        wc.rising_threads("Heard Threads", 5, 0.028, wc.GOLD, wc.GOLD_DEEP, 0.9, 0.52, 5.0, 2.7, trail=0.36, spread=0.2),
        wc.rising_threads("Heard Counter Threads", 5, 0.02, wc.GOLD, wc.GOLD_DEEP, 0.85, 0.42, -6.0, 3.0, trail=0.3,
                          spread=0.25),
        wc.rising_embers("Heard Embers", 16, 0.02, wc.GOLD, wc.GOLD_DEEP, 0.95, 0.45, 0.9, 2.4, spread=0.3),
        fx.flash("Heard Light", 2.2, wc.GOLD, 0.25, 0.5, lift=1.0),
    ])


EFFECTS = [
    (call_of_the_watch_activate, "CallOfTheWatchActivate.hpar"),
    (call_of_the_watch_apply, "CallOfTheWatchApply.hpar"),
]


def main():
    for build, filename in EFFECTS:
        fx.write(build(), "Human", filename)


if __name__ == "__main__":
    main()
