# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Layer prompts and mixes for the mage spell sounds.

``mage.py`` asked for whole sounds in one prompt. The model turns such a prompt into one dominant sound, however
many layers it names. Here every element of a sound has its own prompt, which excludes the others, and ``MIXES``
puts the chosen takes together. Render a mix with::

    py tools/sfx_gen/layer.py out.wav --recipe mage_layers --mix FrostArmor --layer-dir <dir>

The offsets follow the particle effect of the spell, so that what is seen and what is heard hit at the same time.
"""

from dataclasses import dataclass
from typing import Optional

PROMPT_INFLUENCE = 0.75

# eleven_text_to_sound_v2 silently fails anything longer than this; see warrior.py.
MAX_PROMPT_CHARS = 450


@dataclass(frozen=True)
class SoundSpec:
    prompt: str
    duration: float
    target_dbfs: float = -3.0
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


SOUNDS = {
    # --- Frost Armor ---------------------------------------------------------------------
    "FrostArmor_Swirl": SoundSpec(
        "Only a cold magical wind: an icy gust that spirals upward around a person, starting as a breath and rising "
        "into an airy whoosh that dissolves softly. Smooth, wide, cinematic fantasy game sound design. No impact, no "
        "chimes, no crackling, no voice, no music.",
        2.0),
    "FrostArmor_Growth": SoundSpec(
        "Only ice growing fast: hundreds of tiny ice crystals crackling and creaking as frost spreads over a surface, "
        "dense and detailed, speeding up and then stopping. Close, crisp, cinematic fantasy game sound design. No "
        "wind, no bells, no impact, no voice, no music.",
        2.0),
    "FrostArmor_Lock": SoundSpec(
        "Only plates of thick magical ice locking together: two quick solid glassy clacks followed by one firm heavy "
        "crystalline clunk with a short icy ring. Tight, weighty, cinematic fantasy game sound design. No wind, no "
        "crackling bed, no voice, no music.",
        1.2),
    "FrostArmor_Shimmer": SoundSpec(
        "Only a pure glass shimmer: high crystal tones like bowed glass and tiny ice bells blooming together into a "
        "cold, beautiful, slowly fading resonance. Magical, elegant, cinematic fantasy game sound design. No impact, "
        "no wind, no melody, no voice, no music.",
        2.5),
    "FrostArmor_Sub": SoundSpec(
        "Only a deep soft low-frequency swell: a warm sub-bass pulse that rises gently and settles, like magical "
        "energy closing around a body. Clean, round, cinematic fantasy game sound design. No click, no melody, no "
        "high frequencies, no voice, no music.",
        1.5),
}

MIXES = {
    # The wind rises with the threads, ice grows towards the clunk at 0.58 s, when the splinters reach the body,
    # and the glass rings out of it.
    "FrostArmor": {
        "target_dbfs": -3.5,
        "layers": [
            MixLayer("FrostArmor_Swirl", take=1, offset=0.0, gain_db=-4.0),
            MixLayer("FrostArmor_Growth", take=4, offset=0.03, gain_db=-4.0, length=1.2),
            MixLayer("FrostArmor_Lock", take=4, offset=0.0, gain_db=-1.0),
            MixLayer("FrostArmor_Shimmer", take=2, offset=0.52, gain_db=-11.0),
            MixLayer("FrostArmor_Sub", take=1, offset=0.0, gain_db=-11.0),
        ],
    },
}
