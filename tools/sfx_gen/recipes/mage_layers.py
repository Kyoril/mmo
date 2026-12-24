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
    reverse: bool = False   # play the (cut) layer backwards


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

    # --- Frost -------------------------------------------------------------------------------
    "FrostChannel_Air": SoundSpec(
        "Only a cold airy magical wind: a soft stream of icy air turning slowly around a hand, breathy and wide, with a "
        "faint frozen hiss. Seamless steady loop at an even level, no start and no end. Cinematic fantasy game sound "
        "design. No chimes, no crackling, no impact, no voice, no music.",
        4.0, -9.0, loop=True),
    "FrostChannel_Crystals": SoundSpec(
        "Only tiny ice crystals forming: delicate glassy ticks and soft frost crackles, close and detailed, spread evenly "
        "over time. Seamless steady loop at an even level, no start and no end. Cinematic fantasy game sound design. No "
        "wind, no bells, no impact, no voice, no music.",
        4.0, -9.0, loop=True),
    "FrostChannel_Tone": SoundSpec(
        "Only a quiet bowed-glass tone: a cold, pure, shimmering hum like a wet finger on the rim of a crystal glass, "
        "hypnotic and thin. Seamless steady loop at an even level, no start and no end. Cinematic fantasy game sound "
        "design. No wind, no melody, no attack, no voice, no music.",
        4.0, -9.0, loop=True),
    "Cast_Thump": SoundSpec(
        "Only a soft low punch: one short round sub-bass thump of magical force, clean and tight. Cinematic fantasy game "
        "sound design. No click, no high frequencies, no tail, no voice, no music.",
        0.6),
    "Impact_Sub": SoundSpec(
        "Only a deep punchy impact: one heavy sub-bass hit with a fast decay, felt more than heard. Cinematic fantasy "
        "game sound design. No click, no debris, no high frequencies, no voice, no music.",
        0.9),
    "FrostboltCast_Snap": SoundSpec(
        "Only a sharp crystalline snap: one quick brittle crack of ice as a frozen bolt is released, with a very short "
        "glassy ring. Cinematic fantasy game sound design. No whoosh, no wind, no debris, no voice, no music.",
        0.8),
    "FrostboltCast_Whoosh": SoundSpec(
        "Only a fast icy whoosh: a frozen projectile leaving the hand and flying away, airy and cutting, with a cold "
        "hissing trail that thins out. Cinematic fantasy game sound design. No impact, no chimes, no crackling, no voice, "
        "no music.",
        1.2),
    "FrostboltImpact_Crack": SoundSpec(
        "Only a hard ice crack: a bolt of solid magical ice smashing into a target and bursting, dense, crunchy and "
        "heavy, all in one moment. Cinematic fantasy game sound design. No falling shards, no wind, no bells, no voice, "
        "no music.",
        1.0),
    "FrostboltImpact_Shards": SoundSpec(
        "Only glassy ice shards scattering after a burst: many small bright fragments flying apart, bouncing and tinkling "
        "down, thinning out naturally. Cinematic fantasy game sound design. No first impact, no wind, no melody, no "
        "voice, no music.",
        1.6),
    "FrostboltImpact_Burst": SoundSpec(
        "Only a burst of freezing air: a short explosive hiss of cold vapour that blooms and dissolves quickly, soft and "
        "wide. Cinematic fantasy game sound design. No ice cracks, no chimes, no bass, no voice, no music.",
        1.4),
    "IceLanceCast_Whip": SoundSpec(
        "Only an ice whip crack: one extremely fast, thin, glassy slash through the air, razor sharp and dry. Cinematic "
        "fantasy game sound design. No bass, no debris, no wind bed, no voice, no music.",
        0.8),
    "IceLanceCast_Whistle": SoundSpec(
        "Only a thin piercing whistle of ice cutting through the air: a frozen spear racing past and vanishing in an "
        "instant. Cinematic fantasy game sound design. No impact, no crackling, no bass, no voice, no music.",
        1.0),
    "IceLanceImpact_Pierce": SoundSpec(
        "Only a piercing stab of ice: a sharp frozen spear tip punching through armour, one hard bright strike with a "
        "very short brittle crunch. Cinematic fantasy game sound design. No falling shards, no wind, no bells, no voice, "
        "no music.",
        0.8),
    "IceLanceImpact_Shatter": SoundSpec(
        "Only thick crystal ice shattering violently: one bright explosive shatter, then fine splinters raining down and "
        "dying out. Cinematic fantasy game sound design. No bass, no wind, no melody, no voice, no music.",
        1.6),
    "FrostNova_Whump": SoundSpec(
        "Only a huge muffled shockwave: one deep concussive whump of air pressure expanding outward from the centre, "
        "round and powerful. Cinematic fantasy game sound design. No crackling, no debris, no bells, no voice, no music.",
        1.5),
    "FrostNova_Freeze": SoundSpec(
        "Only the ground freezing over at high speed: a wave of ice racing outward, dense crackling, creaking and "
        "splitting, from very close to far away. Cinematic fantasy game sound design. No wind, no bells, no explosion, no "
        "voice, no music.",
        2.2),
    "FrostNova_Gust": SoundSpec(
        "Only a freezing blizzard gust: a sudden wide blast of ice wind rushing outward in all directions and fading into "
        "cold air. Cinematic fantasy game sound design. No crackling, no bells, no explosion, no voice, no music.",
        2.0),
    "FrostNova_Bells": SoundSpec(
        "Only a cold crystal resonance: a wide cluster of deep and high glass bells struck together once, icy and "
        "majestic, with a long shimmering decay. Cinematic fantasy game sound design. No wind, no melody, no debris, no "
        "voice, no music.",
        2.5),
    "Chilled_Hiss": SoundSpec(
        "Only a quick frosty hiss: a small puff of freezing air touching something warm, soft and short. Cinematic "
        "fantasy game sound design. No crackling, no chimes, no bass, no voice, no music.",
        0.9),
    "Chilled_Crackle": SoundSpec(
        "Only a small patch of frost forming: a brief soft crackle of thin ice ending in two or three tiny glassy ticks. "
        "Cinematic fantasy game sound design. No wind, no bells, no bass, no voice, no music.",
        0.9),
    "Frostburn_Draft": SoundSpec(
        "Only an eerie cold draft: hollow icy air creeping closer through a dark cave and fading away again, ghostly and "
        "thin. Cinematic fantasy game sound design. No crackling, no chimes, no impact, no voice, no music.",
        1.8),
    "Frostburn_Creep": SoundSpec(
        "Only frost creeping slowly over skin: tense, quiet, uneven crackling and thin ice straining under pressure. "
        "Cinematic fantasy game sound design. No wind, no bells, no impact, no voice, no music.",
        1.8),
    "Frostburn_Swell": SoundSpec(
        "Only an ominous cold swell: one low, dissonant, bowed-metal tone that rises slowly and sinks away, dark and "
        "frozen. Cinematic fantasy game sound design. No melody, no crackling, no impact, no voice, no music.",
        1.8),

    # --- Fire --------------------------------------------------------------------------------
    "FireChannel_Roar": SoundSpec(
        "Only a contained flame: a low roar of magical fire burning in an open hand, breathing softly, warm and full. "
        "Seamless steady loop at an even level, no start and no end. Cinematic fantasy game sound design. No crackling, "
        "no explosion, no wind chimes, no voice, no music.",
        4.0, -9.0, loop=True),
    "FireChannel_Embers": SoundSpec(
        "Only crackling embers: small hot pops and fine sizzling sparks, close and detailed, spread evenly over time. "
        "Seamless steady loop at an even level, no start and no end. Cinematic fantasy game sound design. No roar, no "
        "wind, no explosion, no voice, no music.",
        4.0, -9.0, loop=True),
    "FireballCast_Ignite": SoundSpec(
        "Only a fierce ignition: fire catching in an instant with one sharp burst of flame, bright and hot. Cinematic "
        "fantasy game sound design. No long tail, no whoosh, no bass, no voice, no music.",
        0.9),
    "FireballCast_Whoosh": SoundSpec(
        "Only a flaming projectile flying away: a roaring fiery whoosh with fluttering flames, racing from close to far. "
        "Cinematic fantasy game sound design. No explosion, no crackling bed, no impact, no voice, no music.",
        1.3),
    "FireballImpact_Blast": SoundSpec(
        "Only a fiery explosion: one dense, punchy fireball detonation, thick and warm, with a fast decay. Cinematic "
        "fantasy game sound design. No debris, no crackling, no echo, no voice, no music.",
        1.3),
    "FireballImpact_Flare": SoundSpec(
        "Only a wave of flame washing over a target: a turbulent roaring gush of fire that flares up and dies down. "
        "Cinematic fantasy game sound design. No explosion, no crackling, no bass hit, no voice, no music.",
        1.6),
    "FireballImpact_Embers": SoundSpec(
        "Only embers after an explosion: spitting, crackling and sizzling sparks that scatter and die out one by one. "
        "Cinematic fantasy game sound design. No explosion, no roar, no bass, no voice, no music.",
        1.8),
    "FireBlast_Snap": SoundSpec(
        "Only a sharp ignition snap: one hard, hot, crackling spark that sets the air on fire, extremely quick. Cinematic "
        "fantasy game sound design. No explosion, no roar, no bass, no voice, no music.",
        0.8),
    "FireBlast_Column": SoundSpec(
        "Only a column of fire erupting from the ground: a violent rising jet of flame that roars upward, tears at the "
        "air and collapses. Cinematic fantasy game sound design. No explosion, no crackling bed, no bass hit, no voice, "
        "no music.",
        1.8),
    "FireBlast_Boom": SoundSpec(
        "Only a massive low explosion: one huge rumbling sub-bass boom with a short earthy rumble afterwards. Cinematic "
        "fantasy game sound design. No crackling, no debris, no high frequencies, no voice, no music.",
        1.8),
    "FireBarrageShot_Pop": SoundSpec(
        "Only a small flame burst: one short, tight, punchy puff of fire leaving a hand. Cinematic fantasy game sound "
        "design. No tail, no crackling, no bass rumble, no voice, no music.",
        0.6),
    "FireBarrageShot_Whoosh": SoundSpec(
        "Only a small bolt of fire flying off: one quick, light, fluttering flame whoosh. Cinematic fantasy game sound "
        "design. No impact, no explosion, no crackling bed, no voice, no music.",
        0.8),
    "FireBarrageImpact_Hit": SoundSpec(
        "Only a compact fiery hit: one small tight explosion with a flash of flame and a firm thud, very short. Cinematic "
        "fantasy game sound design. No debris, no echo, no rumble, no voice, no music.",
        0.7),
    "FireBarrageImpact_Sizzle": SoundSpec(
        "Only a brief sizzle: a few hot sparks spitting and hissing out on leather armour. Cinematic fantasy game sound "
        "design. No explosion, no roar, no bass, no voice, no music.",
        0.9),

    # --- Arcane ------------------------------------------------------------------------------
    "ArcaneChannel_Hum": SoundSpec(
        "Only a warm magical energy hum: a deep, smooth, resonant tone that turns and pulses slowly, soft and mysterious. "
        "Seamless steady loop at an even level, no start and no end. Cinematic fantasy game sound design. No sparkles, no "
        "wind, no melody, no voice, no music.",
        4.0, -9.0, loop=True),
    "ArcaneChannel_Glitter": SoundSpec(
        "Only drifting magical glitter: tiny crystalline sparkles floating around a hand, soft, irregular and delicate. "
        "Seamless steady loop at an even level, no start and no end. Cinematic fantasy game sound design. No hum, no "
        "wind, no melody, no voice, no music.",
        4.0, -9.0, loop=True),
    "ArcaneIntellect_Rise": SoundSpec(
        "Only a rising magical shimmer: a bright airy sweep of light that climbs upward and opens wide at the top. "
        "Cinematic fantasy game sound design. No impact, no melody, no bass, no voice, no music.",
        1.8),
    "ArcaneIntellect_Sparkle": SoundSpec(
        "Only a cascade of fine magical sparkles: hundreds of tiny bright crystalline grains falling gently and fading. "
        "Cinematic fantasy game sound design. No whoosh, no hum, no melody, no voice, no music.",
        2.0),
    "ArcaneIntellect_Glow": SoundSpec(
        "Only a warm glowing resonance: one soft, wide, uplifting synthetic tone that swells and slowly fades, calm and "
        "wise. Cinematic fantasy game sound design. No sparkles, no melody, no impact, no voice, no music.",
        2.4),
    "Sleep_Descent": SoundSpec(
        "Only a slow descending shimmer: soft, hazy, dreamlike glass tones sinking down and growing darker. Cinematic "
        "fantasy game sound design. No impact, no bass, no melody, no voice, no music.",
        2.0),
    "Sleep_Air": SoundSpec(
        "Only a gentle airy wave: soft mist rolling in and settling down slowly, warm, smooth and drowsy. Cinematic "
        "fantasy game sound design. No tones, no sparkles, no impact, no voice, no music.",
        2.2),
    "Sleep_Hum": SoundSpec(
        "Only a lulling low tone: one warm, hypnotic, slowly wavering hum that sinks and fades out. Cinematic fantasy "
        "game sound design. No sparkles, no melody, no attack, no voice, no music.",
        2.4),
    "ArcaneDisruption_Crack": SoundSpec(
        "Only a sharp arcane crack: one electric, glassy snap of a spell breaking apart, hard and sudden. Cinematic "
        "fantasy game sound design. No tail, no bass, no whoosh, no voice, no music.",
        0.8),
    "ArcaneDisruption_Warp": SoundSpec(
        "Only a glitching warp: magical energy that stutters, bends and tears, then is cut off abruptly. Cinematic "
        "fantasy game sound design. No impact, no bass, no chimes, no voice, no music.",
        1.0),
    "ArcaneDisruption_Suck": SoundSpec(
        "Only a fast reverse whoosh: energy sucked inward into a single point and stopping dead. Cinematic fantasy game "
        "sound design. No impact, no crackling, no chimes, no voice, no music.",
        0.9),
    "ArcanePulse_Boom": SoundSpec(
        "Only a deep arcane blast: one heavy, resonant, tonal boom of pure magical energy, round and powerful. Cinematic "
        "fantasy game sound design. No crackling, no debris, no whoosh, no voice, no music.",
        1.6),
    "ArcanePulse_Wave": SoundSpec(
        "Only a wide wave of energy expanding: a shimmering tonal whoosh that spreads outward in all directions and thins "
        "out. Cinematic fantasy game sound design. No boom, no crackling, no melody, no voice, no music.",
        2.2),
    "ArcanePulse_Static": SoundSpec(
        "Only arcane static: fine electric crackles and bright sparks dancing outward and dying out. Cinematic fantasy "
        "game sound design. No boom, no whoosh, no hum, no voice, no music.",
        1.6),
    "ManastoneConjure_Swirl": SoundSpec(
        "Only magic gathering into one point: a glittering swirl of air that tightens, rises and stops. Cinematic fantasy "
        "game sound design. No impact, no bells, no bass, no voice, no music.",
        1.6),
    "ManastoneConjure_Crystal": SoundSpec(
        "Only a gem snapping into existence: one solid glassy clink that rings out clear, pure and precious. Cinematic "
        "fantasy game sound design. No whoosh, no melody, no bass, no voice, no music.",
        1.6),
    "ManastoneConjure_Glow": SoundSpec(
        "Only the gentle glow of a magic gem: one warm, humming, slightly shimmering tone that settles and fades. "
        "Cinematic fantasy game sound design. No impact, no sparkles, no melody, no voice, no music.",
        2.0),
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

    # --- Casting loops: one steady body and one moving detail on top ------------------------
    # The peak targets differ because wind is dense and embers are all peaks: this way the three are equally loud.
    "FrostChannel": {
        "target_dbfs": -12.0,
        "loop": True,
        "layers": [
            MixLayer("FrostChannel_Air", take=1, offset=0.0, gain_db=0.0),
            MixLayer("FrostChannel_Crystals", take=4, offset=0.0, gain_db=-4.0),
            MixLayer("FrostChannel_Tone", take=2, offset=0.0, gain_db=-10.0),
        ],
    },
    "FireChannel": {
        "target_dbfs": -4.0,
        "loop": True,
        "layers": [
            MixLayer("FireChannel_Roar", take=2, offset=0.0, gain_db=-8.0),
            MixLayer("FireChannel_Embers", take=4, offset=0.0, gain_db=0.0),
        ],
    },
    "ArcaneChannel": {
        "target_dbfs": -6.0,
        "loop": True,
        "layers": [
            MixLayer("ArcaneChannel_Hum", take=2, offset=0.0, gain_db=0.0),
            MixLayer("ArcaneChannel_Glitter", take=4, offset=0.0, gain_db=-5.0),
        ],
    },

    # --- Frost ------------------------------------------------------------------------------
    "FrostboltCast": {
        "target_dbfs": -4.0,
        "layers": [
            MixLayer("FrostboltCast_Snap", take=1, offset=0.0, gain_db=-1.0),
            MixLayer("FrostboltCast_Whoosh", take=3, offset=0.04, gain_db=-3.0),
            MixLayer("Cast_Thump", take=3, offset=0.08, gain_db=-4.0),
        ],
    },
    "FrostboltImpact01": {
        "target_dbfs": -3.0,
        "layers": [
            MixLayer("FrostboltImpact_Crack", take=2, offset=0.0, gain_db=0.0),
            MixLayer("FrostboltImpact_Shards", take=2, offset=0.03, gain_db=-2.0),
            MixLayer("FrostboltImpact_Burst", take=1, offset=0.0, gain_db=-6.0),
            MixLayer("Impact_Sub", take=2, offset=0.0, gain_db=-9.0),
        ],
    },
    "FrostboltImpact02": {
        "target_dbfs": -3.0,
        "layers": [
            MixLayer("FrostboltImpact_Crack", take=3, offset=0.0, gain_db=-2.0),
            MixLayer("FrostboltImpact_Shards", take=4, offset=0.03, gain_db=-1.0),
            MixLayer("FrostboltImpact_Burst", take=3, offset=0.0, gain_db=-7.0),
            MixLayer("Impact_Sub", take=1, offset=0.0, gain_db=-9.0),
        ],
    },
    # The whistle is a pure tone, so it only colours the whip.
    "IceLanceCast": {
        "target_dbfs": -4.0,
        "layers": [
            MixLayer("IceLanceCast_Whip", take=2, offset=0.0, gain_db=0.0),
            MixLayer("IceLanceCast_Whistle", take=2, offset=0.04, gain_db=-17.0, length=0.4),
            MixLayer("FrostboltCast_Whoosh", take=2, offset=0.02, gain_db=-8.0),
            MixLayer("Cast_Thump", take=2, offset=0.0, gain_db=-6.0),
        ],
    },
    "IceLanceImpact": {
        "target_dbfs": -3.0,
        "layers": [
            MixLayer("IceLanceImpact_Pierce", take=1, offset=0.0, gain_db=-3.0),
            MixLayer("IceLanceImpact_Shatter", take=4, offset=0.02, gain_db=0.0),
            MixLayer("FrostboltImpact_Shards", take=4, offset=0.05, gain_db=-6.0),
        ],
    },
    # The whump throws the front out, the ice follows it over the ground.
    "FrostNova": {
        "target_dbfs": -2.5,
        "layers": [
            MixLayer("FrostNova_Whump", take=2, offset=0.0, gain_db=-3.0),
            MixLayer("FrostNova_Freeze", take=1, offset=0.05, gain_db=0.0),
            MixLayer("FrostNova_Gust", take=4, offset=0.0, gain_db=-4.0),
            MixLayer("FrostNova_Bells", take=3, offset=0.18, gain_db=-11.0),
        ],
    },
    "Chilled": {
        "target_dbfs": -7.0,
        "layers": [
            MixLayer("Chilled_Crackle", take=2, offset=0.0, gain_db=-3.0),
            MixLayer("Chilled_Hiss", take=2, offset=0.0, gain_db=-2.0),
        ],
    },
    "Frostburn": {
        "target_dbfs": -3.0,
        "layers": [
            MixLayer("Frostburn_Creep", take=2, offset=0.0, gain_db=0.0),
            MixLayer("Frostburn_Draft", take=4, offset=0.0, gain_db=-5.0),
            MixLayer("Frostburn_Swell", take=2, offset=0.0, gain_db=-9.0),
        ],
    },

    # --- Fire -------------------------------------------------------------------------------
    "FireballCast": {
        "target_dbfs": -4.0,
        "layers": [
            MixLayer("FireballCast_Ignite", take=2, offset=0.0, gain_db=-1.0),
            MixLayer("FireballCast_Whoosh", take=3, offset=0.06, gain_db=-1.0),
            MixLayer("Cast_Thump", take=3, offset=0.08, gain_db=-6.0),
        ],
    },
    "FireballImpact01": {
        "target_dbfs": -2.5,
        "layers": [
            MixLayer("FireballImpact_Blast", take=4, offset=0.0, gain_db=0.0),
            MixLayer("FireballImpact_Flare", take=1, offset=0.04, gain_db=-2.0),
            MixLayer("FireballImpact_Embers", take=4, offset=0.1, gain_db=-3.0),
            MixLayer("Impact_Sub", take=4, offset=0.0, gain_db=-9.0),
        ],
    },
    "FireballImpact02": {
        "target_dbfs": -2.5,
        "layers": [
            MixLayer("FireballImpact_Blast", take=2, offset=0.0, gain_db=-1.0),
            MixLayer("FireballImpact_Flare", take=4, offset=0.03, gain_db=-1.0),
            MixLayer("FireballImpact_Embers", take=1, offset=0.12, gain_db=-3.0),
            MixLayer("Impact_Sub", take=3, offset=0.0, gain_db=-12.0),
        ],
    },
    "FireBlast": {
        "target_dbfs": -2.0,
        "layers": [
            MixLayer("FireBlast_Snap", take=2, offset=0.0, gain_db=-2.0),
            MixLayer("FireBlast_Column", take=2, offset=0.04, gain_db=-2.0),
            MixLayer("FireBlast_Boom", take=3, offset=0.03, gain_db=-3.0),
            MixLayer("FireballImpact_Embers", take=4, offset=0.3, gain_db=-8.0),
        ],
    },
    "FireBarrageShot": {
        "target_dbfs": -4.0,
        "layers": [
            MixLayer("FireBarrageShot_Pop", take=1, offset=0.0, gain_db=0.0),
            MixLayer("FireBarrageShot_Whoosh", take=4, offset=0.02, gain_db=-4.0),
        ],
    },
    "FireBarrageImpact": {
        "target_dbfs": -5.0,
        "layers": [
            MixLayer("FireBarrageImpact_Hit", take=1, offset=0.0, gain_db=-3.0),
            MixLayer("FireBarrageImpact_Sizzle", take=2, offset=0.02, gain_db=-3.0),
        ],
    },

    # --- Arcane -----------------------------------------------------------------------------
    # The threads wind up the body and close above the head at 0.8 s.
    "ArcaneIntellect": {
        "target_dbfs": -5.0,
        "layers": [
            MixLayer("ArcaneIntellect_Rise", take=2, offset=0.0, gain_db=-5.0),
            MixLayer("ArcaneIntellect_Glow", take=3, offset=0.0, gain_db=-3.0),
            MixLayer("ArcaneIntellect_Sparkle", take=2, offset=0.76, gain_db=-9.0),
        ],
    },
    "Sleep": {
        "target_dbfs": -5.0,
        "layers": [
            MixLayer("Sleep_Descent", take=3, offset=0.0, gain_db=-2.0),
            MixLayer("Sleep_Air", take=4, offset=0.0, gain_db=-5.0),
            MixLayer("Sleep_Hum", take=2, offset=0.0, gain_db=-8.0),
        ],
    },
    # The spell works at once, so nothing may swell up before the crack: the suck plays backwards, out of it.
    "ArcaneDisruption": {
        "target_dbfs": -3.5,
        "layers": [
            MixLayer("ArcaneDisruption_Crack", take=1, offset=0.0, gain_db=0.0),
            MixLayer("ArcaneDisruption_Warp", take=2, offset=0.0, gain_db=-4.0),
            MixLayer("ArcaneDisruption_Suck", take=1, offset=0.03, gain_db=-7.0, reverse=True),
        ],
    },
    # A blink of folding air, then the front runs out at 0.1 s.
    "ArcanePulse": {
        "target_dbfs": -2.5,
        "layers": [
            MixLayer("ArcanePulse_Boom", take=2, offset=0.08, gain_db=0.0),
            MixLayer("ArcanePulse_Wave", take=1, offset=0.05, gain_db=-5.0),
            MixLayer("ArcanePulse_Static", take=2, offset=0.12, gain_db=-14.0, length=1.0),
        ],
    },
    # The stone flashes into being at 0.72 s.
    "ManastoneConjure": {
        "target_dbfs": -4.5,
        "layers": [
            MixLayer("ManastoneConjure_Swirl", take=4, offset=0.0, gain_db=-7.0, length=0.8),
            MixLayer("ManastoneConjure_Crystal", take=1, offset=0.71, gain_db=0.0),
            MixLayer("ManastoneConjure_Glow", take=1, offset=0.68, gain_db=-3.0),
        ],
    },
}
