# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Recipes of the user interface sounds (2026-12-25), see docs/ui-sounds.md.

The user picked direction C of three auditions: wood, leather and paper as the body, a quiet glass or bell note on top.
Every prompt renders one sound (four takes, ElevenLabs eleven_text_to_sound_v3), ``build_ui_sounds.py`` shapes and
layers them:

    py -3.14 tools/sfx_gen/build_ui_sounds.py <folder with SoundKey_take<n>.mp3>

What the takes taught:

* "soft", "gentle", "muted" and "velvet" come back nearly silent. Ask for "close-mic, clearly audible" and make it
  quiet in the catalog.
* A prompt for two kalimba notes returns one. The pairs of FRIEND_ONLINE and FRIEND_OFFLINE are one clean take played
  at two pitches.
* The small hand bell, the glass bell and the treasure chime sound an octave too high for an interface; they are pitched
  down by half.
* Everything with a note stays in C major, so that sounds that meet do not rub.
"""

from dataclasses import dataclass
from typing import Optional

from recipes.human import SoundSpec

_CLEAR = ", close-mic, clearly audible, short"


def _spec(prompt, duration, influence=0.7):
    return SoundSpec(prompt, duration=duration, target_dbfs=-3.0, prompt_influence=influence)


SOUNDS = {
    # The audition.
    "Wood_Hover": _spec("Single very soft fingertip tap on smooth felt-covered wood, muted, warm, tiny, short", 0.5),
    "Wood_Click": _spec("Single soft click of a small polished wooden latch, rounded warm knock, muted, clean, short", 0.5),
    "Wood_WindowOpen": _spec("Leather-bound book cover opening gently, soft leather creak and a smooth airy page swish, "
                             "warm, clean, short", 0.8),
    "Wood_ItemDrop": _spec("Small leather pouch set down on a wooden table, single soft rounded thud, muted, warm, short", 0.6),
    "Glass_Hover": _spec("Single tiny soft glass chime touched lightly, delicate high note, gentle, very short decay", 0.5),
    "Glass_Click": _spec("Single celesta note played softly with a felt mallet, warm rounded bell tone, clean, short decay", 0.6),
    "Glass_WindowOpen": _spec("Soft rising glass wind chime shimmer, gentle airy sparkle, delicate, warm, clean, short", 0.8),
    "Glass_Gem": _spec("Glass gem placed on a wooden tray, one rounded clear clink with a warm body" + _CLEAR, 0.6),
    # The full set.
    "WindowHide": _spec("Small wooden box lid closed by hand, one rounded padded wooden tap, warm" + _CLEAR, 0.6),
    "BagShow": _spec("Leather satchel flap opened, supple leather creak and a small cloth rustle, warm" + _CLEAR, 0.8),
    "BagHide": _spec("Leather satchel flap falling shut, one rounded leather pat, warm" + _CLEAR, 0.6),
    "BookShow": _spec("One thick old parchment page turned in a large book, smooth papery sweep, warm" + _CLEAR, 0.8),
    "BookHide": _spec("Leather-bound book closed by hand, one rounded padded thump with a short page rustle, warm" + _CLEAR, 0.7),
    "MapShow": _spec("Large parchment map unrolled across a wooden table, smooth papery sweep, warm" + _CLEAR, 1.0),
    "MapHide": _spec("Parchment map rolled up quickly, short papery curl ending in a small tap, warm" + _CLEAR, 0.7),
    "LootShow": _spec("Small leather drawstring pouch pulled open, leather rustle with a few coins shifting inside, warm" + _CLEAR, 0.8),
    "LootHide": _spec("Leather drawstring pouch pulled shut with one quick cord zip, warm" + _CLEAR, 0.6),
    "Dialog": _spec("Single small brass hand bell note, warm and round with a short clean decay, close-mic, clearly audible", 1.0),
    "ItemPickup": _spec("Small leather item picked up quickly from a wooden table, one short leather rustle, warm" + _CLEAR, 0.5),
    "SpellPickup": _spec("Single thick parchment card lifted with a quick papery flick" + _CLEAR, 0.5),
    "SpellDrop": _spec("Single thick card placed on a wooden table, one rounded tap, warm" + _CLEAR, 0.5),
    "LootItem": _spec("Small item dropped into a leather pouch, one rounded leather thud with a tiny metal clink, warm" + _CLEAR, 0.6),
    "LootRare": _spec("Fantasy treasure chime, three rising glass bell notes with a warm short shimmer, clean, close-mic, "
                      "clearly audible", 1.5, 0.6),
    "Online": _spec("Two quick kalimba notes rising, warm wooden thumb piano, friendly, clean" + _CLEAR, 0.9),
    "Invite": _spec("Short harp motif of three warm plucked notes rising, inviting, medieval lute-harp, clean, close-mic, "
                    "clearly audible", 1.4, 0.6),
    "Whisper": _spec("Single round glass bell note with a short airy breath behind it, clean" + _CLEAR, 0.8),
    "EnterWorld": _spec("Fantasy world entrance, warm orchestral swell with a low bell strike, harp glissando and airy "
                        "shimmer, opening up, ending in a gentle fade", 3.5, 0.5),
    "Error": _spec("Two quick low knocks on a hollow wooden block, dull and rounded, denied, warm" + _CLEAR, 0.6),
}


@dataclass(frozen=True)
class UiLayer:
    """One take in a sound: normalized, band limited, cut at its onset, then placed at ``at`` with ``gain_db``."""

    sound: str
    take: int
    gain_db: float = 0.0
    at: float = 0.0                  # seconds
    pitch: float = 1.0               # playback speed, 0.5 is an octave down and twice as long
    length: Optional[float] = None   # seconds after the onset
    tail_ms: float = 60.0            # fade at the end
    onset: float = 0.12              # the layer starts where its envelope passes this share of its maximum
    highpass: float = 90.0
    lowpass: float = 9000.0


def _glass_window(gain_db, pitch=1.0, at=0.06):
    """The shimmer over everything that opens. It makes the different windows one family."""
    return UiLayer("Glass_WindowOpen", 3, gain_db, at, pitch, onset=0.05, tail_ms=300, lowpass=5000)


def _glass_note(gain_db, pitch=1.0, at=0.006, length=0.42):
    return UiLayer("Glass_Click", 1, gain_db, at, pitch, length, tail_ms=200, onset=0.3)


def _kalimba(gain_db, pitch, at=0.0, length=0.6):
    """Take 4 is one clean B4; 1.335 makes it E5, 0.891 A4, 1.782 A5."""
    return UiLayer("Online", 4, gain_db, at, pitch, length, tail_ms=250, lowpass=7000)


_WOOD_HOVER = dict(highpass=150)

# Name of the sound (UI_<name> in the catalog): its variants, each a list of layers. The game picks one at random.
MIXES = {
    # Approved in the audition.
    "BUTTON_HOVER": [[UiLayer("Wood_Hover", 2, **_WOOD_HOVER),
                      UiLayer("Glass_Hover", 2, -13, 0.004, 0.896, 0.3, 150, lowpass=6000)]],
    "BUTTON_CLICK": [[UiLayer("Wood_Click", 3, onset=0.4, highpass=120, lowpass=6000), _glass_note(-8)]],
    "WINDOW_SHOW": [[UiLayer("Wood_WindowOpen", 4, highpass=120, lowpass=7000), _glass_window(-11)]],
    "ITEM_DROP": [[UiLayer("Wood_ItemDrop", 3, length=0.3, highpass=70, lowpass=5000),
                   UiLayer("Wood_Hover", 2, -5, 0.002, highpass=250, lowpass=5000),
                   UiLayer("Glass_Gem", 1, -5, 0.004, lowpass=6000)]],

    "BUTTON_HOVEREND": [[UiLayer("Wood_Hover", 2, pitch=0.75, length=0.16, highpass=130, lowpass=3500)]],
    "SLOT_HOVER": [[UiLayer("Wood_Hover", 2, pitch=0.89, length=0.18, highpass=150, lowpass=5000)]],
    "SLOT_CLICK": [[UiLayer("BagHide", 1, highpass=120, lowpass=5000), UiLayer("Wood_Hover", 2, -8, 0.004, highpass=250)]],

    "WINDOW_HIDE": [[UiLayer("WindowHide", 4, highpass=120, lowpass=6000), _glass_note(-13, 0.749, 0.012)]],
    "BAG_SHOW": [[UiLayer("BagShow", 3, onset=0.2, lowpass=7000), _glass_window(-17, 0.89)]],
    "BAG_HIDE": [[UiLayer("BagHide", 2, highpass=100, lowpass=5000), UiLayer("Wood_Hover", 2, -12, 0.004, highpass=250)]],
    "BOOK_SHOW": [[UiLayer("BookShow", 3, onset=0.3, highpass=120, lowpass=6500), _glass_window(-17)],
                  [UiLayer("BookShow", 4, onset=0.3, highpass=120, lowpass=6500), _glass_window(-17)]],
    "BOOK_HIDE": [[UiLayer("BookHide", take, highpass=130, lowpass=7000), UiLayer("Wood_Hover", 2, -6, 0.004, highpass=250)]
                  for take in (1, 3)],
    "MAP_SHOW": [[UiLayer("MapShow", 1, onset=0.45, length=0.6, tail_ms=200, highpass=120, lowpass=6500), _glass_window(-17, 0.89, 0.1)]],
    "MAP_HIDE": [[UiLayer("MapHide", 3, onset=0.25, highpass=120, lowpass=5500)]],
    "LOOT_SHOW": [[UiLayer("BagShow", 4, onset=0.2, length=0.4, lowpass=7000),
                   UiLayer("LootShow", 1, -5, onset=0.2, highpass=200, lowpass=7000), _glass_window(-17)]],
    "LOOT_HIDE": [[UiLayer("LootHide", 1, -3, onset=0.2, lowpass=6000), UiLayer("BagHide", 4, 0, 0.24, highpass=100)]],
    "DIALOG_SHOW": [[UiLayer("WindowHide", 1, -5, highpass=120, lowpass=6000),
                     UiLayer("Dialog", 3, 0, 0.01, 0.5, 1.1, 500, lowpass=5000)]],
    "DIALOG_HIDE": [[UiLayer("WindowHide", 4, pitch=0.9, highpass=120, lowpass=5000),
                     UiLayer("Dialog", 3, -13, 0.01, 0.42, 0.5, 350, lowpass=4000)]],

    "ITEM_PICKUP": [[UiLayer("ItemPickup", 2, onset=0.3, length=0.25, highpass=120, lowpass=6000),
                     UiLayer("Glass_Gem", 1, -14, 0.02, 1.12, lowpass=6000)],
                    [UiLayer("ItemPickup", 3, onset=0.3, length=0.25, highpass=160, lowpass=6000),
                     UiLayer("Glass_Gem", 1, -11, 0.02, 1.12, lowpass=6000)]],
    "SPELL_PICKUP": [[UiLayer("SpellPickup", 2, highpass=120, lowpass=8000),
                      UiLayer("Glass_Hover", 2, -9, 0.03, 1.0, 0.35, 180, lowpass=6000)]],
    "SPELL_DROP": [[UiLayer("SpellDrop", 3, onset=0.4, highpass=110, lowpass=7000), _glass_note(-8, 1.122)]],

    "LOOT_ITEM": [[UiLayer("LootItem", take, highpass=80, lowpass=7000), UiLayer("Glass_Gem", 1, -9, 0.02, pitch, lowpass=6000)]
                  for take, pitch in ((2, 1.0), (1, 0.944), (4, 1.06))],
    "LOOT_ITEM_RARE": [[UiLayer("LootItem", 2, -5, highpass=80, lowpass=7000),
                        UiLayer("LootRare", 3, 0, 0.04, 0.5, 2.0, 900, lowpass=6500)]],

    "FRIEND_ONLINE": [[_kalimba(-2, 0.891), _kalimba(0, 1.335, 0.13, 0.7),
                       UiLayer("Whisper", 2, -16, 0.13, 0.5, 0.8, 400, lowpass=5000)]],
    "FRIEND_OFFLINE": [[_kalimba(-2, 1.335), _kalimba(0, 0.891, 0.14, 0.7)]],
    "INVITE": [[UiLayer("Invite", 4, highpass=100, lowpass=8000, tail_ms=300),
                UiLayer("Dialog", 3, -14, 0.5, 0.5, 0.9, 500, lowpass=5000)]],
    "WHISPER": [[_kalimba(0, 1.782, length=0.5), UiLayer("Whisper", 2, -7, 0.004, 0.5, 0.8, 400, lowpass=5000)]],
    "ENTER_WORLD": [[UiLayer("EnterWorld", 3, onset=0.05, highpass=40, lowpass=12000, tail_ms=700)]],
    "ERROR": [[UiLayer("Error", 3, highpass=110, lowpass=3500)]],
}
