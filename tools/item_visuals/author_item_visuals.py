# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Author the item-use presentation: sound catalog entries, spell visualizations, and the
spell -> visualization links, in both the editor dataset and the client ClientDB copy.

    py -3.14 tools/item_visuals/author_item_visuals.py            # validate only
    py -3.14 tools/item_visuals/author_item_visuals.py --apply    # write all six files

Idempotent: sounds and visualizations have fixed ids. Every dataset is parsed, modified and
validated before any file is written. Design doc: docs/item_use_visuals.md.

Rules (validated below or in tools/tests/test_item_visual_data.py):

* Everything used standing up plays the Use clips: UseStart / UseLoop / UseEnd around a cast
  bar, UseStart + UseEnd for instant items. Food and drink do **not**: those spells seat the
  player, and a full-body one-shot would make them stand up for a second.
* No kit sets ``duration_ms`` -- it time-warps the clip.
* Only CASTING kits loop; nothing else would stop them.
* No sound on aura events: AURA_APPLIED re-fires whenever a carrier comes into view.
"""

import argparse
import shutil
import sys
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-spell-designer/scripts"))
sys.path.insert(0, str(ROOT / "tools/warrior_visuals"))
from author_visuals import load_type  # noqa: E402

OUT = ROOT / "generated/item_visuals"
SOUND_DIR = "Sound/Spells/Items/"
PARTICLE_DIR = "Particles/Items/"
PREFIX = "Item - "

CASTING, CAST, IMPACT = "2", "3", "4"

# id, name suffix, file, looped, volume, pitch_min, pitch_max
SOUND_ENTRIES = [
    (470, "Scroll Cast Loop", "ScrollCastLoop.wav", True, 0.55, 1.0, 1.0),
    (471, "Parchment", "Parchment.wav", False, 0.75, 0.95, 1.05),
    (472, "Attribute Return", "AttributeReturn.wav", False, 0.95, 1.0, 1.0),
    (473, "Sanctuary Recall", "SanctuaryRecall.wav", False, 0.90, 0.98, 1.02),
    (474, "Recipe Learned", "RecipeLearned.wav", False, 0.80, 0.98, 1.02),
    (475, "Health Potion", "HealthPotion.wav", False, 0.80, 0.97, 1.03),
    (476, "Mana Potion", "ManaPotion.wav", False, 0.80, 0.97, 1.03),
    (477, "Elixir", "Elixir.wav", False, 0.80, 0.97, 1.03),
    (478, "Windrush Potion", "WindrushPotion.wav", False, 0.80, 0.97, 1.03),
    (479, "Potion of Translucence", "TranslucencePotion.wav", False, 0.80, 0.97, 1.03),
    (480, "Manastone", "Manastone.wav", False, 0.80, 0.97, 1.03),
    (481, "Drink", "Drink.wav", False, 0.65, 0.95, 1.05),
    (482, "Eat", "Eat.wav", False, 0.65, 0.95, 1.05),
    (483, "Offer Turnip", "OfferTurnip.wav", False, 0.75, 0.95, 1.05),
    (484, "Brew Loop", "BrewLoop.wav", True, 0.60, 1.0, 1.0),
    (485, "Brew Done", "BrewDone.wav", False, 0.70, 0.95, 1.05),
]
SND = {name: sid for sid, name, *_ in SOUND_ENTRIES}

XP_LIGHT = {"r": 0.80, "g": 0.35, "b": 1.0}
HEARTH_LIGHT = {"r": 1.0, "g": 0.75, "b": 0.35}
INK_LIGHT = {"r": 1.0, "g": 0.86, "b": 0.5}
HEALTH_LIGHT = {"r": 1.0, "g": 0.30, "b": 0.32}
MANA_LIGHT = {"r": 0.30, "g": 0.58, "b": 1.0}
VIGOUR_LIGHT = {"r": 0.50, "g": 1.0, "b": 0.45}
STRENGTH_LIGHT = {"r": 1.0, "g": 0.50, "b": 0.18}
STONE_LIGHT = {"r": 0.75, "g": 0.85, "b": 1.0}
WIND_LIGHT = {"r": 0.70, "g": 1.0, "b": 0.92}

# UseStart is 0.57 s (male) / 0.50 s (female); same hand-over as the Open visualizations.
USE_HANDOVER_MS = 520
# A drink takes hold after the gulp, not while the cork still pops.
SWALLOW_MS = 600
# AttributeReturn: the first wave of points reaches the chest (item_use.RETURN_LIFE).
ABSORB_MS = 1100


def kit(scope="CASTER", loop=False, clip=None, particle=None, sound=None, bone=None, delay=0,
        light=None, tint=None):
    out = {"scope": scope, "loop": loop}
    if clip:
        out["animation_name"] = clip
    if particle:
        out["particles"] = [PARTICLE_DIR + particle + ".hpar"]
    if sound:
        out["sound_ids"] = [SND[sound]]
    if bone:
        out["attach_bone"] = bone
    if delay:
        out["delay_ms"] = delay
    if light:
        colour, intensity, range_, fade_in, fade_out = light
        out["light"] = dict(colour, intensity=intensity, range=range_, fade_in_time=fade_in,
                            fade_out_time=fade_out)
    if tint:
        r, g, b, a, ms = tint
        out["tint"] = {"r": r, "g": g, "b": b, "a": a, "duration_ms": ms}
    return out


def use_cast(particle, loop_sound, colour=None, bone=None, start_sound=None):
    """Cast bar: the hands come up, work, and hold until the cast ends."""
    return [
        kit(clip="UseStart", sound=start_sound),
        kit(clip="UseLoop", loop=True, delay=USE_HANDOVER_MS),
        kit(loop=True, particle=particle, sound=loop_sound, bone=bone,
            light=(colour, 1.2, 5.0, 0.8, 0.5) if colour else None),
    ]


def use_instant(*effects):
    return [kit(clip="UseStart"), kit(clip="UseEnd", delay=USE_HANDOVER_MS), *effects]


def potion(particle, sound, colour):
    return {CAST: use_instant(
        kit(sound=sound),
        kit(particle=particle, delay=SWALLOW_MS),
        kit(bone="spine_03", delay=SWALLOW_MS, light=(colour, 1.8, 5.0, 0.15, 0.8)))}


# id, name suffix, spell id -> expected name, kits by event
VISUALIZATIONS = [
    (170, "Tome of Rebirth", {21: "Tome of Rebirth"}, {
        CASTING: use_cast("AttributeGather", "Scroll Cast Loop", XP_LIGHT, "spine_03",
                          "Parchment"),
        CAST: [kit(clip="UseEnd"),
               kit(particle="AttributeReturn", sound="Attribute Return", bone="spine_03"),
               kit(bone="spine_03", delay=ABSORB_MS, light=(XP_LIGHT, 3.0, 8.0, 0.08, 1.0),
                   tint=(0.80, 0.40, 1.0, 0.45, 800))],
    }),
    (171, "Scroll of Sanctuary Recall", {16: "Scroll of Sanctuary Recall"}, {
        CASTING: use_cast("RecallGather", "Scroll Cast Loop", HEARTH_LIGHT,
                          start_sound="Parchment"),
        CAST: [kit(clip="UseEnd"),
               kit(particle="RecallRelease", sound="Sanctuary Recall"),
               kit(bone="spine_03", light=(HEARTH_LIGHT, 2.4, 8.0, 0.1, 1.0))],
    }),
    (172, "Recipe", {44: "Recipe: Elixir of Strength"}, {
        CASTING: use_cast("RecipeGather", "Scroll Cast Loop", start_sound="Parchment"),
        CAST: [kit(clip="UseEnd"),
               kit(particle="RecipeLearned", sound="Recipe Learned"),
               kit(bone="spine_03", light=(INK_LIGHT, 1.6, 5.0, 0.1, 0.8))],
    }),
    (173, "Health Potion", {15: "Minor Potion"},
     potion("PotionHealth", "Health Potion", HEALTH_LIGHT)),
    (174, "Mana Potion", {49: "Minor Mana Potion"},
     potion("PotionMana", "Mana Potion", MANA_LIGHT)),
    (175, "Potion of Rejuvenation", {45: "Potion of Rejuvenation"},
     potion("PotionRejuvenation", "Health Potion", VIGOUR_LIGHT)),
    (176, "Elixir of Strength", {40: "Elixir of Strength"},
     potion("ElixirStrength", "Elixir", STRENGTH_LIGHT)),
    (177, "Elixir of Defense", {41: "Elixir of Minor Defense"},
     potion("ElixirDefense", "Elixir", STONE_LIGHT)),
    (178, "Windrush Potion", {66: "Windrush Potion"},
     potion("Windrush", "Windrush Potion", WIND_LIGHT)),
    (179, "Potion of Translucence", {78: "Potion of Translucence"},
     potion("Translucence", "Potion of Translucence", STONE_LIGHT)),
    # Crushed in the hand, not drunk: no swallow delay.
    (180, "Manastone", {123: "Lesser Manastone"}, {
        CAST: use_instant(
            kit(particle="PotionMana", sound="Manastone"),
            kit(bone="spine_03", light=(MANA_LIGHT, 1.8, 5.0, 0.1, 0.8)))}),
    (181, "Drink", {59: "Drink", 60: "Drink"}, {
        CAST: [kit(particle="DrinkDrops", sound="Drink", bone="head", delay=SWALLOW_MS)]}),
    (182, "Food", {143: "Food"}, {
        CAST: [kit(particle="FoodCrumbs", sound="Eat", bone="head", delay=SWALLOW_MS)]}),
    (183, "Offer Turnip", {2008: "Offer Turnip"}, {
        CAST: use_instant(kit(particle="TurnipLeaves", sound="Offer Turnip", bone="hand_r",
                              delay=250))}),
    (184, "Alchemy", {42: "Create Elixir of Strength", 43: "Create Elixir of Minor Defense",
                      144: "Minor Potion"}, {
        CASTING: use_cast("BrewSteam", "Brew Loop", bone="hand_r"),
        CAST: [kit(clip="UseEnd", sound="Brew Done")],
    }),
]


def _require(condition, message):
    """Survives ``python -O``: these guards gate writing game data."""
    if not condition:
        raise SystemExit(message)


def upsert_sounds(dataset):
    by_id = {e.id: e for e in dataset.entry}
    for sid, suffix, filename, looped, volume, pitch_min, pitch_max in SOUND_ENTRIES:
        entry = by_id.get(sid)
        if entry is None:
            entry = dataset.entry.add()
        else:
            _require(entry.name == PREFIX + suffix, f"sound id {sid} is taken by {entry.name!r}")
        entry.Clear()
        entry.id = sid
        entry.name = PREFIX + suffix
        entry.files.append(SOUND_DIR + filename)
        entry.category = 0          # SOUND_EFFECTS
        entry.is_3d = True
        entry.looped = looped
        entry.stream = False
        entry.volume = volume
        entry.pitch_min = pitch_min
        entry.pitch_max = pitch_max
        entry.min_distance = 5.0
        entry.max_distance = 30.0
    _require(len({e.id for e in dataset.entry}) == len(dataset.entry), "duplicate sound ids")
    _require(dataset.IsInitialized(), "sounds dataset is missing required fields")


def upsert_visuals(dataset, sounds):
    from google.protobuf import json_format
    by_id = {v.id: v for v in dataset.entry}
    sound_entries = {e.id: e for e in sounds.entry}
    for vis_id, suffix, _, events in VISUALIZATIONS:
        target = by_id.get(vis_id)
        if target is None:
            target = dataset.entry.add()
        else:
            _require(target.name == PREFIX + suffix,
                     f"visualization id {vis_id} is taken by {target.name!r}")
            target.Clear()
        json_format.ParseDict({"id": vis_id, "name": PREFIX + suffix,
                               "kits_by_event": {k: {"kits": v} for k, v in events.items()}},
                              target)
        for event, kit_list in target.kits_by_event.items():
            for entry in kit_list.kits:
                _require(not entry.loop or event == int(CASTING),
                         f"{suffix}: only CASTING kits may loop")
                for sound_id in entry.sound_ids:
                    _require(sound_entries[sound_id].looped == entry.loop,
                             f"{suffix}: sound {sound_id} looped flag does not match its kit")
                for particle in entry.particles:
                    _require((ROOT / "data/client" / particle).is_file(),
                             f"{suffix}: missing particle {particle}")
    _require(len({v.id for v in dataset.entry}) == len(dataset.entry),
             "duplicate visualization ids")
    _require(dataset.IsInitialized(), "visualizations dataset is missing required fields")


def link_spells(dataset):
    by_id = {s.id: s for s in dataset.entry}
    for vis_id, _, spells, _ in VISUALIZATIONS:
        for spell_id, name in spells.items():
            spell = by_id.get(spell_id)
            _require(spell is not None, f"spell {spell_id} missing")
            _require(spell.name == name, f"spell {spell_id} is {spell.name!r}, expected {name!r}")
            spell.visualization_id = vis_id


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--apply", action="store_true")
    args = parser.parse_args()

    for _, name, filename, *_ in SOUND_ENTRIES:
        _require((ROOT / "data/client" / SOUND_DIR / filename).is_file(),
                 f"{name}: missing sound file {SOUND_DIR + filename}")

    editor = ROOT / "data/editor/data"
    client = ROOT / "data/client/ClientDB"
    schema = ROOT / "src/shared/proto_data"
    data = {}
    for filename, protos, message in (
            ("sounds.data", ["sounds.proto"], "mmo.proto.Sounds"),
            ("spell_visualizations.data", ["spell_visualizations.proto"],
             "mmo.proto.SpellVisualizations"),
            ("spells.data", ["spells.proto"], "mmo.proto.Spells")):
        blob = (editor / filename).read_bytes()
        _require(blob == (client / filename).read_bytes(),
                 f"{filename}: editor and ClientDB copies differ before the edit")
        data[filename] = load_type(schema, protos, message).FromString(blob)

    upsert_sounds(data["sounds.data"])
    upsert_visuals(data["spell_visualizations.data"], data["sounds.data"])
    link_spells(data["spells.data"])

    links = sum(len(spells) for _, _, spells, _ in VISUALIZATIONS)
    summary = f"{len(SOUND_ENTRIES)} sounds, {len(VISUALIZATIONS)} visualizations, {links} links"
    if not args.apply:
        print("validated " + summary)
        return

    backup = OUT / ("backup_" + datetime.now().strftime("%Y%m%d_%H%M%S"))
    backup.mkdir(parents=True)
    for filename, message in data.items():
        shutil.copy2(editor / filename, backup / filename)
        # One blob for both trees: the mirror tests compare bytes, and a map field has no
        # stable order between two serialisations.
        blob = message.SerializeToString()
        (editor / filename).write_bytes(blob)
        (client / filename).write_bytes(blob)
    print(f"wrote {summary} to both datasets. Backup: {backup}")


if __name__ == "__main__":
    main()
