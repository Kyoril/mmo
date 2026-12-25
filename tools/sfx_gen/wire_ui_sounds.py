# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Writes the user interface sounds into the sound catalog, see docs/ui-sounds.md.

Every row of ENTRIES becomes the SoundEntry ``UI_<name>``. Its files are the picked takes in
``data/client/Sound/Interface/UI/<name>_<n>.wav``, unless the row names files that exist already. Idempotent: entries
are found by their name, new ones get the next free id. Writes both copies of ``sounds.data``.

Run:  py -3.14 tools/sfx_gen/wire_ui_sounds.py [--dry-run]
"""

from __future__ import annotations

import argparse
import importlib
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
CLIENT = REPO / "data" / "client"
TABLES = (REPO / "data" / "editor" / "data" / "sounds.data", CLIENT / "ClientDB" / "sounds.data")

INTERFACE = 3   # SoundEntryCategory.INTERFACE

# How far a frequent sound varies in pitch, so that it does not wear out.
VARIED = (0.97, 1.03)
STEADY = (1.0, 1.0)

# name: (volume, pitch range, existing files or None). The files are all normalized to the same peak, so the volumes
# say how loud a sound sits in the interface. They come from the measured loudness: what is heard a hundred times an
# hour is 15 to 25 dB below the quest and level-up fanfares, a hover is barely there.
ENTRIES = {
    "BUTTON_HOVER": (0.23, VARIED, None),
    "BUTTON_HOVEREND": (0.10, VARIED, None),
    "BUTTON_CLICK": (0.36, VARIED, None),
    "SLOT_HOVER": (0.16, VARIED, None),
    "SLOT_CLICK": (0.40, VARIED, None),
    "WINDOW_SHOW": (0.37, VARIED, None),
    "WINDOW_HIDE": (0.38, VARIED, None),
    "BAG_SHOW": (0.64, VARIED, None),
    "BAG_HIDE": (0.64, VARIED, None),
    "BOOK_SHOW": (0.23, VARIED, None),
    "BOOK_HIDE": (0.60, VARIED, None),
    "MAP_SHOW": (0.72, VARIED, None),
    "MAP_HIDE": (0.20, VARIED, None),
    "LOOT_SHOW": (0.42, VARIED, None),
    "LOOT_HIDE": (0.42, VARIED, None),
    "DIALOG_SHOW": (0.36, STEADY, None),
    "DIALOG_HIDE": (0.39, STEADY, None),
    "ITEM_PICKUP": (0.32, VARIED, None),
    "ITEM_DROP": (0.46, VARIED, None),
    "SPELL_PICKUP": (0.32, VARIED, None),
    "SPELL_DROP": (0.34, VARIED, None),
    "LOOT_ITEM": (0.72, VARIED, None),
    "LOOT_ITEM_RARE": (0.46, STEADY, None),
    "COINS": (1.0, STEADY, ["Sound/Interface/Coins_1.wav"]),
    "FRIEND_ONLINE": (0.39, STEADY, None),
    "FRIEND_OFFLINE": (0.29, STEADY, None),
    "INVITE": (0.59, STEADY, None),
    "WHISPER": (0.47, STEADY, None),
    "ENTER_WORLD": (0.62, STEADY, None),
    "ERROR": (0.64, STEADY, None),
}


def files_of(name, existing):
    if existing:
        return existing
    takes = sorted((CLIENT / "Sound" / "Interface" / "UI").glob(f"{name}_[0-9].wav"))
    return [take.relative_to(CLIENT).as_posix() for take in takes]


def main():
    parser = argparse.ArgumentParser(description=__doc__.strip().split("\n\n")[0])
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()

    sys.path.insert(0, str(REPO / ".agents" / "skills" / "mmo-item-designer" / "scripts"))
    from proto_runtime import compile_proto_modules
    compile_proto_modules(REPO)
    sounds = importlib.import_module("sounds_pb2").Sounds()
    sounds.ParseFromString(TABLES[0].read_bytes())

    by_name = {entry.name: entry for entry in sounds.entry}
    next_id = max(entry.id for entry in sounds.entry) + 1
    missing = []
    for name, (volume, pitch, existing) in ENTRIES.items():
        files = files_of(name, existing)
        if not files:
            missing.append(name)
            continue
        entry = by_name.get(f"UI_{name}")
        if entry is None:
            entry = sounds.entry.add()
            entry.id = next_id
            entry.name = f"UI_{name}"
            next_id += 1
        entry.files[:] = files
        entry.category = INTERFACE
        entry.volume = volume
        entry.pitch_min, entry.pitch_max = pitch
        print(f"{entry.id:5} {entry.name:20} volume {volume:4.2f}  {len(files)} file(s)")

    if missing:
        sys.exit(f"no files for: {', '.join(missing)}. Nothing written.")
    if not args.dry_run:
        for table in TABLES:
            table.write_bytes(sounds.SerializeToString())


if __name__ == "__main__":
    main()
