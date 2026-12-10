# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Prompt table and layer mixes for the item-use sounds (docs/item_use_visuals.md).

Generated through the ElevenLabs MCP connector (``eleven_text_to_sound_v2``); layered like
``human.py``: one prompt is one element, and ``tools/sfx_gen/layer.py`` combines them.

The Tome of Rebirth's release is cut to the picture: the points hang on their sphere for half a
second and reach the chest 1.15 s after the release. The generated in-rush takes all peaked too
early, so the swell is the crystal chord of the bloom played *backwards*, ending exactly where
the same chord then rings out forwards.

``LOOPS`` are single takes used as they are; trimming or mixing would break their seam.
"""

from dataclasses import dataclass
from typing import Optional

PROMPT_INFLUENCE = 0.8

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
    reverse: bool = False


SOUNDS = {
    "Scroll_Cast_Loop": SoundSpec(
        "Ancient arcane magic slowly waking from an enchanted scroll: a warm mystical hum that "
        "breathes in slow swells, with soft glittering crystalline sparkles circling around it. "
        "Seamless sustained loop, steady with no start or end. No voice, no music, no drums. "
        "Fantasy game spell sound.",
        duration=5.0, target_dbfs=-9.0, loop=True, prompt_influence=0.75),
    "Parchment": SoundSpec(
        "A thick old parchment scroll being unrolled with one quick crisp crackling paper "
        "rustle. Clearly audible and close. Only the paper: no magic, no voice, no music. "
        "Fantasy game item sound.",
        duration=1.2),
    "Rebirth_Inrush": SoundSpec(
        "Magical energy being sucked inward from all sides: a reversed airy whoosh of many "
        "glittering particles that starts soft, accelerates and swells louder, then snaps shut "
        "at its loudest point. Only the inward whoosh: no bells, no drums, no voice, no music. "
        "Fantasy game spell sound.",
        duration=1.6),
    "Rebirth_Bloom": SoundSpec(
        "A rewarding magical bloom: one bright crystal bell chord struck at the start, ringing "
        "out with a long shimmering glassy tail. Uplifting, pure and clear, like experience "
        "points being gained. Only the crystal chord: no whoosh, no drums, no voice, no melody. "
        "Fantasy game sound.",
        duration=2.5),
    "Soft_Impact": SoundSpec(
        "A single deep soft magical thump, energy absorbed into a body: a round warm sub-bass "
        "pulse with a short airy decay. Only the low pulse: no bells, no metal, no voice, no "
        "music. Fantasy game spell impact.",
        duration=1.2),
    "Recall_Whoosh": SoundSpec(
        "A magical teleport: a warm airy whoosh of light that rises quickly, whisks a traveller "
        "away and dissolves into a soft golden shimmer. No voice, no drums, no music. Fantasy "
        "game teleport spell sound.",
        duration=2.0),
    "Cork_Pop": SoundSpec(
        "A small cork popping out of a little glass potion bottle: one crisp hollow pop with a "
        "tiny glass ring. Clearly audible. Only the cork: no liquid, no voice, no music. "
        "Fantasy game item sound.",
        duration=0.7),
    "Gulp": SoundSpec(
        "Someone drinking from a small bottle: two or three quick liquid gulps with a light "
        "slosh in the glass. Clearly audible and close. Only the drinking: no speaking, no "
        "sigh, no burp, no music. Fantasy game item sound.",
        duration=1.3),
    "Potion_Shimmer": SoundSpec(
        "A soothing restorative magic shimmer: warm soft chimes gently rising with a velvety "
        "glow of air, then fading. Comforting and short. No voice, no choir, no drums, no "
        "music. Fantasy game healing potion sound.",
        duration=1.8),
    "Mana_Shimmer": SoundSpec(
        "Arcane mana flowing back into a mage: a cool watery electric shimmer with glassy "
        "ripples that rises and fades. Cool and crystalline. No voice, no drums, no music. "
        "Fantasy game mana restore sound.",
        duration=1.8),
    "Buff_Surge": SoundSpec(
        "A strengthening elixir taking hold: a short powerful upward surge of warm energy with "
        "a low resonant swell and a firm end. No voice, no drums, no bells, no music. Fantasy "
        "game buff sound.",
        duration=1.6),
    "Wind_Gust": SoundSpec(
        "A quick swirling gust of magical wind spinning around a person and rushing away, light "
        "and fast. Only the wind: no voice, no bells, no drums, no music. Fantasy game speed "
        "buff sound.",
        duration=1.5),
    "Vanish": SoundSpec(
        "A person turning invisible: a soft glassy warble that bends downward in pitch and "
        "dissolves into thin air. Mysterious and delicate. No voice, no drums, no music. "
        "Fantasy game invisibility sound.",
        duration=1.6),
    "Eat_Bite": SoundSpec(
        "Someone taking a bite of tough dried food and chewing it a few times: a tearing bite, "
        "then short crunchy munching. Clearly audible and close. Only the eating: no speaking, "
        "no slurping, no music. Fantasy game item sound.",
        duration=1.8),
    "Leaf_Rustle": SoundSpec(
        "Pulling a fresh turnip with leafy greens out of a cloth sack: a quick fabric rustle "
        "and crisp leaves shaking. Clearly audible. No voice, no animals, no music. Fantasy "
        "game item sound.",
        duration=1.0),
    "Brew_Loop": SoundSpec(
        "An alchemist mixing a potion: thick liquid bubbling in a glass flask, a glass rod "
        "stirring and clinking softly against the rim. Clearly audible. Seamless steady loop "
        "with no start or end. No voice, no music. Fantasy game crafting sound.",
        duration=5.0, target_dbfs=-9.0, loop=True, prompt_influence=0.75),
}

ABSORB = 1.15   # item_use.RETURN_LIFE in tools/particle_gen/recipes
SWALLOW = 0.6   # SWALLOW_MS in tools/item_visuals/author_item_visuals.py

MIXES = {
    "Parchment": {"target_dbfs": -4.0, "layers": [MixLayer("Parchment", take=1)]},
    "AttributeReturn": {"target_dbfs": -2.0, "layers": [
        MixLayer("Rebirth_Bloom", take=3, offset=ABSORB - 1.1, gain_db=-5.0, length=1.1,
                 reverse=True),
        MixLayer("Rebirth_Inrush", take=3, offset=0.60, gain_db=-4.0),
        MixLayer("Soft_Impact", take=1, offset=ABSORB, gain_db=-4.0),
        MixLayer("Rebirth_Bloom", take=2, offset=ABSORB, gain_db=-2.0),
    ]},
    "SanctuaryRecall": {"target_dbfs": -3.0, "layers": [
        MixLayer("Recall_Whoosh", take=2),
        MixLayer("Soft_Impact", take=1, offset=0.05, gain_db=-7.0),
        MixLayer("Rebirth_Bloom", take=4, offset=0.25, gain_db=-10.0),
    ]},
    "RecipeLearned": {"target_dbfs": -4.0, "layers": [
        MixLayer("Parchment", take=1, gain_db=-3.0),
        MixLayer("Rebirth_Bloom", take=3, offset=0.25, gain_db=-5.0),
    ]},
    "HealthPotion": {"target_dbfs": -4.0, "layers": [
        MixLayer("Cork_Pop", take=2, gain_db=-3.0),
        MixLayer("Gulp", take=3, offset=0.18, gain_db=-1.0),
        MixLayer("Potion_Shimmer", take=1, offset=SWALLOW, gain_db=-6.0),
    ]},
    "ManaPotion": {"target_dbfs": -4.0, "layers": [
        MixLayer("Cork_Pop", take=2, gain_db=-3.0),
        MixLayer("Gulp", take=3, offset=0.18, gain_db=-1.0),
        MixLayer("Mana_Shimmer", take=2, offset=SWALLOW, gain_db=-7.0),
    ]},
    "Elixir": {"target_dbfs": -4.0, "layers": [
        MixLayer("Cork_Pop", take=2, gain_db=-3.0),
        MixLayer("Gulp", take=3, offset=0.18, gain_db=-1.0),
        MixLayer("Buff_Surge", take=2, offset=SWALLOW, gain_db=-4.0),
        MixLayer("Potion_Shimmer", take=4, offset=SWALLOW, gain_db=-9.0),
    ]},
    "WindrushPotion": {"target_dbfs": -4.0, "layers": [
        MixLayer("Cork_Pop", take=2, gain_db=-3.0),
        MixLayer("Gulp", take=3, offset=0.18, gain_db=-1.0),
        MixLayer("Wind_Gust", take=2, offset=SWALLOW - 0.1, gain_db=-2.0),
    ]},
    "TranslucencePotion": {"target_dbfs": -4.0, "layers": [
        MixLayer("Cork_Pop", take=2, gain_db=-3.0),
        MixLayer("Gulp", take=3, offset=0.18, gain_db=-1.0),
        MixLayer("Vanish", take=2, offset=SWALLOW, gain_db=-3.0),
        MixLayer("Mana_Shimmer", take=4, offset=SWALLOW, gain_db=-13.0),
    ]},
    "Manastone": {"target_dbfs": -4.0, "layers": [
        MixLayer("Cork_Pop", take=1, gain_db=-4.0),
        MixLayer("Mana_Shimmer", take=1, offset=0.04, gain_db=-3.0),
    ]},
    "Drink": {"target_dbfs": -5.0, "layers": [
        MixLayer("Gulp", take=3), MixLayer("Gulp", take=2, offset=0.75)]},
    "Eat": {"target_dbfs": -5.0, "layers": [
        MixLayer("Eat_Bite", take=2), MixLayer("Eat_Bite", take=4, offset=0.95, length=0.7)]},
    "OfferTurnip": {"target_dbfs": -5.0, "layers": [MixLayer("Leaf_Rustle", take=2)]},
    "BrewDone": {"target_dbfs": -5.0, "layers": [
        MixLayer("Cork_Pop", take=4), MixLayer("Potion_Shimmer", take=4, offset=0.08,
                                               gain_db=-12.0)]},
}

LOOPS = {"ScrollCastLoop": ("Scroll_Cast_Loop", 3), "BrewLoop": ("Brew_Loop", 4)}
