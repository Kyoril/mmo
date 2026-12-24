# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""Keep character creation previews in sync with the gear granted by the realm."""

import contextlib
import io
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
try:
    import apply_character_outfits as outfits
finally:
    sys.path.pop(0)


class CharacterOutfitTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            cls.classes, cls.races, cls.items, cls.displays = outfits.load_catalogs()
        except FileNotFoundError as exc:
            raise unittest.SkipTest(f"Data submodules or protoc unavailable: {exc}")

    def test_playable_previews_show_the_starting_items(self):
        for race in self.races.entry:
            if race.disabled:
                continue
            for entry in self.classes.entry:
                if entry.disabled or (race.allowedClasses and entry.id not in race.allowedClasses):
                    continue
                with self.subTest(race=race.name, character_class=entry.name):
                    self.assertIn(entry.id, race.initialItems)
                    items = [self.items[i] for i in race.initialItems[entry.id].items]
                    # The current starter kits contain clothing, weapons and consumables.
                    expected = [item.displayid for item in items if item.inventorytype]
                    self.assertTrue(expected)
                    self.assertTrue(set(expected) <= self.displays)
                    for gender in (0, 1):
                        matches = [o for o in entry.outfits if o.race == race.id and o.gender in (-1, gender)]
                        self.assertTrue(matches, "Missing race-specific preview")
                        selected = max(matches, key=lambda o: o.gender == gender)
                        self.assertCountEqual(expected, selected.item_displays)
                        if any(item.inventorytype == outfits.TWO_HANDED for item in items):
                            self.assertEqual("2HLReady", selected.animation)

    def test_regenerating_previews_keeps_both_catalogs_identical(self):
        updated = type(self.classes)()
        updated.CopyFrom(self.classes)
        with contextlib.redirect_stdout(io.StringIO()):
            outfits.sync_outfits(updated, self.races, self.items, self.displays)
        self.assertEqual(self.classes, updated, "Re-run tools/apply_character_outfits.py")
        self.assertEqual((outfits.CLIENT / "classes.data").read_bytes(),
                         (outfits.EDITOR / "classes.data").read_bytes())


if __name__ == "__main__":
    unittest.main()
