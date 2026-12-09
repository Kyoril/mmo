# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Author the warrior spell visualization kits (entries 26-39, Spear path 158-161).

Writes both the editor dataset and the client ClientDB copy. Only ``spell_visualizations.data``
and (for the Spear path's catalog entries) ``sounds.data`` are touched, in both trees; ``spells.data`` is never opened or written by this script, so each
spell's own ``visualization_id`` must already point at the ids authored here (see ``mapping``
below, which exists to check that link, not to change it).

    python tools/warrior_visuals/author_visuals.py            # validate only
    python tools/warrior_visuals/author_visuals.py --apply    # write both datasets

Design notes that are easy to undo by accident:

* No kit sets ``duration_ms``. ApplyAnimationToActor turns it into
  ``playRate = clipLength / duration``, so a guessed value time-warps the clip -- the
  previous pass ran every warrior animation 1.4x to 1.8x too fast.
* Kits use ``sound_ids`` (catalog entries) and leave ``sounds`` empty. Setting both would
  double-trigger.
* Caster-side delays come from measured clip lengths: CastRelease 0.63 s, Attack_1H_01/02
  0.97 s, UnarmedAttack01 0.70 s.
"""

import argparse
import json
import shutil
import subprocess
import sys
import tempfile
from datetime import datetime
from pathlib import Path

from google.protobuf import descriptor_pb2, descriptor_pool, json_format, message_factory

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-spell-designer/scripts"))
from spell_catalog_lib import load_catalogs  # noqa: E402
from proto_runtime import find_protoc  # noqa: E402

OUT = ROOT / "generated/warrior_visuals"
PARTICLE_DIR = "Particles/Warrior/"

# Event ids: 3 = CAST_SUCCEEDED, 4 = IMPACT, 5 = AURA_APPLIED, 8 = AURA_IDLE.
CAST, IMPACT, AURA, AURA_IDLE = "3", "4", "5", "8"


def _require(condition, message):
    """Like assert, but survives ``python -O`` -- these guards gate writing game data, so
    they must not disappear when assertions are stripped."""
    if not condition:
        raise SystemExit(message)


def anim(name, sound=None):
    """A caster kit that plays a clip at its native rate."""
    kit = {"scope": "CASTER", "loop": False, "animation_name": name}
    if sound:
        kit["sound_ids"] = [sound]
    return kit


def anim_at(name, delay):
    """A clip queued ``delay`` ms after the cast, e.g. the second swing of a combo."""
    kit = anim(name)
    kit["delay_ms"] = delay
    return kit


def fx(particle, sound=None, scope="CASTER", bone=None, delay=0):
    kit = {"scope": scope, "loop": False, "particles": [PARTICLE_DIR + particle + ".hpar"]}
    if sound:
        kit["sound_ids"] = [sound]
    if bone:
        kit["attach_bone"] = bone
    if delay:
        kit["delay_ms"] = delay
    return kit


# The Spear path's sound catalog entries (Sound/Spells/Warrior/, recipe
# tools/sfx_gen/recipes/spear.py): (id, name, file, volume, pitch_min, pitch_max). Same
# category and 3D distances as the warrior's other ability sounds (ids 21-33). The Momentum
# proc fires often, so it sits low and varies its pitch more.
SOUND_DIR = "Sound/Spells/Warrior/"
SPEAR_SOUNDS = [
    (454, "Warrior - Spear Whirl", "SpearWhirl.wav", 0.90, 0.96, 1.04),
    (455, "Warrior - Impale", "Impale.wav", 0.90, 0.95, 1.05),
    (456, "Warrior - Spear Storm", "SpearStorm.wav", 1.00, 0.98, 1.02),
    (457, "Warrior - Momentum", "MomentumProc.wav", 0.70, 0.94, 1.06),
]
SPEAR_SND = {name[len("Warrior - "):]: sid for sid, name, *_ in SPEAR_SOUNDS}


def upsert_sounds(dataset):
    by_id = {e.id: e for e in dataset.entry}
    for sid, name, filename, volume, pitch_min, pitch_max in SPEAR_SOUNDS:
        _require((ROOT / "data/client" / SOUND_DIR / filename).is_file(),
                 f"{name}: missing sound file {SOUND_DIR + filename}")
        entry = by_id.get(sid)
        if entry is None:
            entry = dataset.entry.add()
        else:
            _require(entry.name == name, f"sound id {sid} is taken by {entry.name!r}")
        entry.Clear()
        entry.id = sid
        entry.name = name
        entry.files.append(SOUND_DIR + filename)
        entry.category = 0          # SOUND_EFFECTS
        entry.is_3d = True
        entry.looped = False
        entry.stream = False
        entry.volume = volume
        entry.pitch_min = pitch_min
        entry.pitch_max = pitch_max
        entry.min_distance = 5.0
        entry.max_distance = 30.0
    _require(len({e.id for e in dataset.entry}) == len(dataset.entry), "duplicate sound ids")
    _require(dataset.IsInitialized(), "sounds dataset is missing required fields")


def definitions():
    """(visualization name suffix, spell ids, kits_by_event)."""
    return [
        ("Strike", [8, 71], {
            IMPACT: {"kits": [fx("SteelImpact", 21, "TARGET", "spine_03")]}}),
        ("Battlecry", [9], {
            CAST: {"kits": [anim("CastRelease"), fx("RallyBurst", 29, delay=150)]},
            AURA: {"kits": [fx("RallyBurst", scope="TARGET")]}}),
        ("Rend", [19], {
            CAST: {"kits": [anim("Attack_1H_01")]},
            IMPACT: {"kits": [fx("BloodImpact", 22, "TARGET", "spine_03")]}}),
        ("Charge", [48], {
            CAST: {"kits": [fx("ChargeDust", 27)]}}),
        ("Execute", [50], {
            CAST: {"kits": [anim("Attack_1H_02")]},
            IMPACT: {"kits": [fx("HeavyImpact", 23, "TARGET", "spine_03")]}}),
        ("Bloodrush", [62], {
            CAST: {"kits": [fx("RageBurst", 30)]}}),
        ("Crippling Strike", [69], {
            CAST: {"kits": [anim("Attack_1H_01")]},
            IMPACT: {"kits": [fx("BloodImpact", 22, "TARGET", "foot_l")]}}),
        ("Skullbash", [70], {
            CAST: {"kits": [anim("UnarmedAttack01")]},
            IMPACT: {"kits": [fx("SteelImpact", 24, "TARGET", "head")]}}),
        # No ground-slam clip exists on the Human rig; CastRelease's downward outward
        # gesture reads closer to a ground slam than UnarmedAttack01's jab. Its release
        # beat lands ~40% into the 0.63 s clip, hence the 260 ms delay.
        ("Shockwave", [122], {
            CAST: {"kits": [anim("CastRelease"), fx("ShockwaveDust", 28, delay=260)]}}),
        # No shield-bash clip either; UnarmedAttack01 is an off-hand forward thrust and is
        # the closest available.
        ("Shield Slam", [142], {
            CAST: {"kits": [anim("UnarmedAttack01")]},
            IMPACT: {"kits": [fx("HeavyImpact", 25, "TARGET", "spine_03")]}}),
        ("Last Stand", [205], {
            CAST: {"kits": [fx("GuardBurst", 33)]}}),
        # Attack_1H_02 is 0.97 s and makes contact about a third of the way in.
        ("Cleave", [209], {
            CAST: {"kits": [anim("Attack_1H_02"),
                            fx("CleaveBurst", 26, bone="hand_r", delay=300)]},
            IMPACT: {"kits": [fx("SteelImpact", scope="TARGET", bone="spine_03")]}}),
        ("Provoke", [216], {
            CAST: {"kits": [anim("CastRelease"), fx("DreadBurst", 31, delay=150)]},
            IMPACT: {"kits": [fx("DreadBurst", scope="TARGET")]}}),
        ("Demoralizing Shout", [217], {
            CAST: {"kits": [anim("CastRelease"), fx("DreadBurst", 32, delay=150)]},
            AURA: {"kits": [fx("DreadBurst", scope="TARGET")]}}),
        # --- Spear path (talents 1131-1138). Green-white wind over pale steel; the sweep arcs
        # are tools/particle_gen/recipes/warrior_spear.py. No rig has a thrust or a spin clip:
        # Attack_1H_02 is the widest horizontal swing, UnarmedAttack01 the only forward jab
        # (Human male/female and Orc male; Orc female has no attack clips at all, missing
        # clips are skipped). Sounds: tools/sfx_gen/recipes/spear.py, catalog ids 454-457
        # (SPEAR_SOUNDS below); each sits on the kit whose timing its hit lines up with.
        # The arc starts as the swing reaches its contact third (~300 ms of 0.97 s).
        ("Spear Whirl", [1132], {
            CAST: {"kits": [anim("Attack_1H_02"), fx("SpearWhirl", SPEAR_SND["Spear Whirl"], delay=280)]}}),
        # UnarmedAttack01 (0.70 s) extends about 40 % in; the line shoots out with it, the
        # target's pierce lands as the streak reaches it.
        ("Impale", [1133], {
            CAST: {"kits": [anim("UnarmedAttack01"), fx("ImpaleThrust", SPEAR_SND["Impale"], delay=200)]},
            IMPACT: {"kits": [fx("ImpaleImpact", scope="TARGET", bone="spine_03", delay=260)]}}),
        # A double swing: Attack_1H_01, then Attack_1H_02 as the first one recovers. The
        # particle's own timing carries three revolutions and the final hit at ~0.95 s. The
        # sound starts with the first swing: its heavy hit at 1.08 s lands on the visual's
        # (0.95 s + the 150 ms kit delay).
        ("Spear Storm", [1138], {
            CAST: {"kits": [anim("Attack_1H_01", SPEAR_SND["Spear Storm"]), anim_at("Attack_1H_02", 480),
                            fx("SpearStorm", delay=150)]}}),
        # Proc-triggered buffs dispatch CAST_SUCCEEDED on every proc: the quick whoosh. The
        # idle swirl is fired only when the aura is newly applied, so stack refreshes do not
        # pile it up; it loops until the aura goes and carries no sound.
        ("Momentum", [1131], {
            CAST: {"kits": [fx("MomentumProc", SPEAR_SND["Momentum"])]},
            AURA_IDLE: {"kits": [fx("MomentumAura", scope="TARGET")]}}),
    ]


def load_type(schema_dir, protos, message_name):
    with tempfile.TemporaryDirectory(prefix="warrior_vis_") as tmp:
        desc = Path(tmp) / "d.pb"
        subprocess.run([str(find_protoc(ROOT)), f"-I{schema_dir}",
                        f"--descriptor_set_out={desc}", "--include_imports", *protos],
                       cwd=schema_dir, check=True)
        file_set = descriptor_pb2.FileDescriptorSet.FromString(desc.read_bytes())
    pool = descriptor_pool.DescriptorPool()
    for f in file_set.file:
        pool.Add(f)
    return message_factory.GetMessageClass(pool.FindMessageTypeByName(message_name))


def validate(dataset, sound_ids):
    """Everything that must hold before either dataset is written."""
    for vis in dataset.entry:
        if not vis.name.startswith("Warrior - "):
            continue
        for event, kit_list in vis.kits_by_event.items():
            for kit in kit_list.kits:
                _require(not kit.loop, f"{vis.name}: one-shot kits must not loop")
                _require(not kit.HasField("duration_ms"),
                    f"{vis.name}: duration_ms time-warps the clip; leave it unset")
                _require(not (kit.sounds and kit.sound_ids),
                    f"{vis.name}: a kit sets sounds or sound_ids, never both")
                _require(not kit.sounds, f"{vis.name}: warrior kits use sound_ids")
                for sound_id in kit.sound_ids:
                    _require(sound_id in sound_ids, f"{vis.name}: unknown sound id {sound_id}")
                for particle in kit.particles:
                    path = ROOT / "data/client" / particle
                    _require(path.is_file(), f"{vis.name}: missing particle {particle}")
                if event == 3:
                    _require(kit.scope == 0, "CastSucceeded has no target list")
    ids = [v.id for v in dataset.entry]
    _require(len(ids) == len(set(ids)), "duplicate visualization ids")
    _require(dataset.IsInitialized(), "visualizations dataset is missing required fields")


def upsert(dataset, drafts):
    by_name = {v.name: v for v in dataset.entry}
    for draft in drafts:
        target = by_name.get(draft["name"])
        if target is None:
            target = dataset.entry.add()
        else:
            _require(target.id == draft["id"],
                f"{draft['name']} already exists with id {target.id}, expected {draft['id']}")
            target.Clear()
        json_format.ParseDict(draft, target)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--apply", action="store_true")
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)

    catalogs = load_catalogs(str(ROOT))
    spells, visuals = catalogs["spells"], catalogs["spell_visualizations"]
    by_id = {s.id: s for s in spells.entry}
    existing = {v.name: v.id for v in visuals.entry}
    next_id = max(v.id for v in visuals.entry) + 1

    sounds_type = load_type(ROOT / "src/shared/proto_data", ["sounds.proto"], "mmo.proto.Sounds")
    sound_paths = [ROOT / "data/editor/data/sounds.data", ROOT / "data/client/ClientDB/sounds.data"]
    sounds = sounds_type.FromString(sound_paths[0].read_bytes())
    upsert_sounds(sounds)
    sound_ids = {e.id for e in sounds.entry}

    drafts, mapping = [], {}
    for suffix, spell_ids, events in definitions():
        name = "Warrior - " + suffix
        vis_id = existing.get(name)
        if vis_id is None:
            vis_id = next_id
            next_id += 1
        drafts.append({"id": vis_id, "name": name, "kits_by_event": events})
        for spell_id in spell_ids:
            _require(by_id[spell_id].name == suffix or suffix == "Strike",
                f"spell {spell_id} is named {by_id[spell_id].name!r}, expected {suffix!r}")
            mapping[spell_id] = vis_id

    # This script never writes spells.data -- each spell's own visualization_id has to
    # already point at the id authored here. `mapping` exists to check that the link still
    # resolves, not to change it: a mismatch means spells.data and spell_visualizations.data
    # have drifted apart, most likely because a spell's visualization_id was edited (or a
    # new visualization id assigned) without updating the other side.
    for spell_id, vis_id in mapping.items():
        spell = by_id[spell_id]
        _require(spell.HasField("visualization_id"),
            f"spell {spell_id} ({spell.name}) has no visualization_id set; "
            f"expected it to point at visualization {vis_id}")
        _require(spell.visualization_id == vis_id,
            f"spell {spell_id} ({spell.name}) points at visualization "
            f"{spell.visualization_id}, not the {vis_id} authored here for {spell.name!r} -- "
            f"spells.data and spell_visualizations.data have drifted")

    editor_visuals = type(visuals)()
    editor_visuals.CopyFrom(visuals)
    upsert(editor_visuals, drafts)
    validate(editor_visuals, sound_ids)

    (OUT / "visualizations.json").write_text(json.dumps(drafts, indent=2) + "\n")

    if not args.apply:
        print(f"validated {len(drafts)} visualizations across {len(mapping)} spells")
        return

    client_visuals_type = load_type(
        ROOT / "src/shared/client_data",
        ["spells.proto", "spell_visualizations.proto"],
        "mmo.proto_client.SpellVisualizations")

    paths = [ROOT / "data/editor/data/spell_visualizations.data",
             ROOT / "data/client/ClientDB/spell_visualizations.data"]

    # The ClientDB copy is a byte copy of the editor file: re-serializing it through the
    # client schema reorders map entries and drifts from the editor bytes. Parse the blob
    # with the client schema only to prove the client can read it.
    blob = editor_visuals.SerializeToString()
    validate(client_visuals_type.FromString(blob), sound_ids)

    backup = OUT / ("backup_" + datetime.now().strftime("%Y%m%d_%H%M%S"))
    backup.mkdir()
    for index, path in enumerate(paths + sound_paths):
        shutil.copy2(path, backup / f"{index}_{path.name}")

    for path in paths:
        path.write_bytes(blob)
    # The sound catalog is likewise one blob in both trees (ClientDB reads the same schema).
    sound_blob = sounds.SerializeToString()
    for path in sound_paths:
        path.write_bytes(sound_blob)

    print(f"wrote {len(drafts)} visualizations and {len(SPEAR_SOUNDS)} sound entries to both "
          f"datasets. Backup: {backup}")


if __name__ == "__main__":
    main()
