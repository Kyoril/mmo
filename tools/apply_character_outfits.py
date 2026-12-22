#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""Sync character creation previews with the starting equipment in races.data.

Run python tools/apply_character_outfits.py after changing starting items or their
displays. Use --dry-run to inspect the outfits without writing either classes.data.
Race-specific previews take precedence over the existing wildcard outfits.
"""

from __future__ import annotations

import argparse
import importlib
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EDITOR = ROOT / "data/editor/data"
CLIENT = ROOT / "data/client/ClientDB"

# Visible equipment slots in application order, with their accepted inventory_type
# values (game/item.h). The realm puts a second item for an occupied slot into the bag.
VISIBLE_SLOTS = {
    "head": (1,), "shoulders": (3,), "shirt": (4,), "chest": (5, 20),
    "waist": (6,), "legs": (7,), "feet": (8,), "wrists": (9,), "hands": (10,),
    "back": (16,), "main": (13, 17, 21), "off": (14, 22, 23), "ranged": (15, 25),
    "tabard": (19,),
}
TWO_HANDED = 17
MALE = 0


def load_catalogs():
    proto_dir = ROOT / "src/shared/proto_data"
    sys.path.insert(0, str(ROOT / ".agents/skills/mmo-item-designer/scripts"))
    try:
        from proto_runtime import find_protoc
    finally:
        sys.path.pop(0)

    with tempfile.TemporaryDirectory(prefix="mmo_outfits_proto_") as out_dir:
        subprocess.run(
            [str(find_protoc(ROOT)), f"-I{proto_dir}", f"--python_out={out_dir}",
             "classes.proto", "races.proto", "items.proto", "localization.proto", "item_display.proto"],
            check=True,
            cwd=proto_dir,
        )
        sys.path.insert(0, out_dir)
        try:
            classes = importlib.import_module("classes_pb2").Classes
            races = importlib.import_module("races_pb2").Races
            items = importlib.import_module("items_pb2").Items
            displays = importlib.import_module("item_display_pb2").ItemDisplayData
        finally:
            sys.path.pop(0)

    return (
        classes.FromString((EDITOR / "classes.data").read_bytes()),
        races.FromString((EDITOR / "races.data").read_bytes()),
        {i.id: i for i in items.FromString((EDITOR / "items.data").read_bytes()).entry},
        {d.id for d in displays.FromString((CLIENT / "item_displays.data").read_bytes()).entry},
    )


def starting_gear(initial_items, items):
    equipped = {}
    for item_id in initial_items:
        item = items[item_id]
        for slot, types in VISIBLE_SLOTS.items():
            if item.inventorytype in types:
                equipped.setdefault(slot, item)
                break

    # Match ShouldShowEquipmentSlot in the world and character selection.
    if "chest" in equipped:
        equipped.pop("shirt", None)
    return equipped


def sync_outfits(classes, races, items, display_ids):
    for entry in classes.entry:
        if entry.disabled:
            continue
        for race in races.entry:
            if race.disabled or entry.id not in race.initialItems:
                continue
            if race.allowedClasses and entry.id not in race.allowedClasses:
                continue

            gear = starting_gear(race.initialItems[entry.id].items, items)
            displays = [gear[slot].displayid for slot in VISIBLE_SLOTS if slot in gear]
            for display_id in displays:
                if not display_id or display_id not in display_ids:
                    raise ValueError(f"{race.name} {entry.name}: missing item display {display_id}")

            # Keep wildcard outfits and overrides for races outside this export.
            for index in reversed(range(len(entry.outfits))):
                if entry.outfits[index].race == race.id:
                    del entry.outfits[index]

            # The male skeletons use the one-handed ready pose even for the staff.
            two_handed = "main" in gear and gear["main"].inventorytype == TWO_HANDED
            outfit = entry.outfits.add(race=race.id)
            outfit.item_displays.extend(displays)
            if "main" in gear:
                outfit.animation = "2HLReady" if two_handed else "1HReady"
            if two_handed:
                male = entry.outfits.add(race=race.id, gender=MALE, animation="1HReady")
                male.item_displays.extend(displays)

            print(f"{race.name} {entry.name}: {displays}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()
    classes, races, items, display_ids = load_catalogs()
    sync_outfits(classes, races, items, display_ids)
    if not args.dry_run:
        data = classes.SerializeToString()
        for directory in (EDITOR, CLIENT):
            path = directory / "classes.data"
            if path.read_bytes() != data:
                path.write_bytes(data)


if __name__ == "__main__":
    main()
