# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Prompt table and layer mixes for the warrior's Spear path sounds: Spear Whirl, Impale, Spear
Storm and the Momentum proc (visualizations 158-161, ``tools/warrior_visuals/author_visuals.py``).

Generated through the ElevenLabs MCP connector (``eleven_text_to_sound_v2``, four takes per
layer); this file is the checked-in record of what was asked for and how each final sound was
assembled.

**Layered, not single-prompt** (see ``human.py``): each prompt names one element and excludes
the others, and ``tools/sfx_gen/layer.py`` mixes the finals according to ``MIXES``. Layers are
shared between finals (one sweep whoosh, one steel shimmer, one green wind gust), so the path
sounds like one fighter.

Sonic identity: **momentum.** Broad doppler sweeps and spinning-shaft whirrs, a bright steel
ring, swirling green wind; impacts are short and land on the end of the movement. Voiceless --
a grunt would clash across races and genders.

The finals were picked by the user from a reel of three mixes per ability (2026-12-09,
"balanced everywhere"). Momentum had no balanced variant (soft / bright / airy); the ruling
was the softest one, because it fires on every proc and must not tire the ear.

Generator note: some takes carry a faint 15.5-16.5 kHz whine; the chosen takes avoid the worst.

Raw takes are named ``<SoundKey>_take<n>.wav``; render every final with::

    py tools/sfx_gen/recipes/spear.py --render artifacts/spear_audition/layers
"""

import argparse
import os
import sys
from dataclasses import dataclass
from typing import Optional

PROMPT_INFLUENCE = 0.75

# eleven_text_to_sound_v2 silently fails anything longer than this; see warrior.py.
MAX_PROMPT_CHARS = 450

OUTPUT_DIR = "data/client/Sound/Spells/Warrior"


@dataclass(frozen=True)
class SoundSpec:
    prompt: str
    duration: float
    target_dbfs: float
    loop: bool = False
    prompt_influence: float = PROMPT_INFLUENCE


@dataclass(frozen=True)
class MixLayer:
    """One layer of a mix: which generated layer (and take) goes where, how loud."""

    sound: str            # key into SOUNDS
    take: int             # the chosen generation (1-4) of that layer
    offset: float = 0.0   # seconds
    gain_db: float = 0.0
    length: Optional[float] = None


_GAME = "Fantasy game warrior ability sound."

# Every layer was generated and post-processed to -3 dBFS; mixes are normalised afterwards.
SOUNDS = {
    "Spear_Whirl_Sweep": SoundSpec(
        "A long spear swung hard in a full circle around the body: one broad powerful whoosh "
        "that sweeps around and rises in pitch, a big airy wuuUUSH with a clear doppler swing, "
        "energetic and fast. Only the swinging whoosh: no impact, no metal ring, no voice, no "
        "music. " + _GAME, 2.0, -3.0),
    "Spear_Spin_Whirr": SoundSpec(
        "A heavy wooden spear shaft spun very fast like a propeller: a rhythmic whirring "
        "wom-wom-wom-wom of air chopped by a rotating polearm, accelerating and then trailing "
        "off. Only the spinning whirr: no impact, no metal ring, no voice, no music. " + _GAME,
        2.4, -3.0),
    "Steel_Shimmer": SoundSpec(
        "A polished steel spearhead flashing through the air and ringing: a bright clean "
        "metallic shing with a long shimmering high ring-out tail, crisp and sparkling. Only "
        "the metal ring: no whoosh, no impact, no voice, no music. " + _GAME, 2.0, -3.0),
    "Low_Thump": SoundSpec(
        "A heavy spear butt slammed down onto packed earth: a deep punchy low thump with a "
        "tight sub-bass kick and a short dusty rumble, quick decay. Only the thump: no whoosh, "
        "no metal ring, no voice, no music. " + _GAME, 1.4, -3.0),
    "Wind_Gust_Magic": SoundSpec(
        "A swirling magical gust of green nature wind: a rushing airy swell that spirals "
        "around with a soft tonal whistle and leafy rustle, bright and energetic, then blows "
        "away. Only the wind energy: no weapon, no impact, no voice, no music. " + _GAME,
        2.5, -3.0),
    "Thrust_Fwip": SoundSpec(
        "A spear thrust stabbing straight forward at full speed: a very short sharp "
        "air-cutting fwip, a tight high piercing swish over in a fraction of a second, crisp "
        "and aggressive. Only the thrust swish: no impact, no metal ring, no voice, no music. "
        + _GAME, 1.0, -3.0),
    "Pierce_Impact": SoundSpec(
        "A steel spear point punching through chain mail and leather armor: a sharp piercing "
        "metallic crack with a crunchy tearing bite and a short metal scrape, hard and punchy. "
        "Only the piercing hit: no whoosh, no wind, no voice, no music. " + _GAME, 1.2, -3.0),
    "Storm_Build": SoundSpec(
        "A storm of wind building up around a fighter: three quick whooshing sweeps one after "
        "another, each faster, louder and higher in pitch than the last, a rising swirling "
        "crescendo of air that surges to a peak. Only the rising wind sweeps: no final impact, "
        "no metal, no voice, no music. " + _GAME, 3.2, -3.0),
    "Heavy_Final_Impact": SoundSpec(
        "A massive spear slammed into the ground to end a combo: a huge heavy crash, a deep "
        "booming impact with a cracking stone crunch, a steel clang inside it and a rumbling "
        "sub-bass tail. Only the impact: no whoosh before it, no voice, no music. " + _GAME,
        2.5, -3.0),
    "Momentum_Whoosh": SoundSpec(
        "A short quick swoosh of air past the ear, a light fast flick of wind with a bright "
        "airy edge, clean and snappy, over very fast. Only the swoosh: no impact, no metal, no "
        "voice, no music. " + _GAME, 1.0, -3.0),
    "Wind_Whistle": SoundSpec(
        "A bright rising whistle of magical wind: a clear airy tonal sweep that climbs in "
        "pitch with a sparkling breathy shimmer, like a gust singing through reeds, short and "
        "uplifting. Only the whistle: no weapon, no impact, no voice, no music. " + _GAME,
        1.6, -3.0),
}

MIXES = {
    # The sweep carries it; the whirr under its first half, the gust spiralling with it, the
    # steel catching light a beat in, the thump where the swing completes.
    "SpearWhirl": {
        "target_dbfs": -3.0,
        "layers": [
            MixLayer("Spear_Whirl_Sweep", take=1, offset=0.0, gain_db=-1.0),
            MixLayer("Spear_Spin_Whirr", take=1, offset=0.0, gain_db=-8.0, length=1.2),
            MixLayer("Wind_Gust_Magic", take=1, offset=0.04, gain_db=-6.0),
            MixLayer("Steel_Shimmer", take=3, offset=0.16, gain_db=-7.0, length=1.3),
            MixLayer("Low_Thump", take=1, offset=0.46, gain_db=-3.0),
        ],
    },
    # The pierce lands on the fwip's peak; a second, quieter pierce take thickens the onset.
    "Impale": {
        "target_dbfs": -3.0,
        "layers": [
            MixLayer("Thrust_Fwip", take=1, offset=0.0, gain_db=-1.0),
            MixLayer("Pierce_Impact", take=3, offset=0.09, gain_db=-1.0),
            MixLayer("Pierce_Impact", take=1, offset=0.0, gain_db=-8.0),
            MixLayer("Wind_Whistle", take=4, offset=0.12, gain_db=-12.0, length=0.6),
            MixLayer("Wind_Gust_Magic", take=1, offset=0.0, gain_db=-11.0, length=0.9),
        ],
    },
    # Rising sweeps into the heavy final hit at ~1.1 s, the visual's final ring at ~0.95 s
    # plus the 150 ms kit delay.
    "SpearStorm": {
        "target_dbfs": -2.5,
        "layers": [
            MixLayer("Storm_Build", take=4, offset=0.0, gain_db=-2.0),
            MixLayer("Spear_Whirl_Sweep", take=1, offset=0.40, gain_db=-6.0),
            MixLayer("Heavy_Final_Impact", take=3, offset=1.08, gain_db=0.0),
            MixLayer("Low_Thump", take=1, offset=1.18, gain_db=-5.0),
            MixLayer("Steel_Shimmer", take=3, offset=1.18, gain_db=-8.0, length=1.2),
            MixLayer("Wind_Gust_Magic", take=3, offset=1.15, gain_db=-9.0),
        ],
    },
    # Fires on every Momentum proc: short, quiet, soft.
    "MomentumProc": {
        "target_dbfs": -6.0,
        "layers": [
            MixLayer("Momentum_Whoosh", take=1, offset=0.0, gain_db=0.0),
            MixLayer("Wind_Whistle", take=4, offset=0.02, gain_db=-13.0, length=0.35),
        ],
    },
}

FINAL_ORDER = list(MIXES)


def render(layer_dir: str, out_dir: str = OUTPUT_DIR, only=None) -> None:
    """Render every final (or ``only`` those named) from the raw layer takes."""
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
    import layer  # noqa: E402  (tools/sfx_gen/layer.py)

    os.makedirs(out_dir, exist_ok=True)
    for name, mix in MIXES.items():
        if only and name not in only:
            continue
        out = os.path.join(out_dir, name + ".wav")
        info = layer.render(layer.recipe_layers(mix, layer_dir), out, mix["target_dbfs"])
        print(f"{out}: {info}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Render the warrior Spear path sounds.")
    parser.add_argument("--render", metavar="LAYER_DIR", required=True)
    parser.add_argument("--out", default=OUTPUT_DIR)
    parser.add_argument("only", nargs="*")
    args = parser.parse_args()
    render(args.render, args.out, set(args.only))
