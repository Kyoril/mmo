# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards the constellation talent trees authored by tools/talent_trees/author_talent_trees.py.

* The live data is exactly what the authoring script produces (a re-run changes nothing), so
  a hand edit in mmo_edit that the script would revert shows up here instead of being lost.
* ClientDB mirrors the editor blobs for talents, talent tabs and spells.
* Every class tab is a hub with three or four labeled paths of nine talents, prerequisites
  stay inside the tab, no real talent sits behind a placeholder, and a capstone costs six points.
* The three- and four-path layouts keep nodes apart, inside the backdrop and the canvas, and
  keep labels clear of nodes.
* Placeholders carry a spell without effects; real talents carry working spells.
* The path labels and the "Coming soon" string exist in all four locales.

Skips rather than fails when protoc or the data submodules are unavailable.
"""

import math
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/talent_trees"))
sys.path.insert(0, str(ROOT / "tools/spell_text"))


class TalentTreesTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            import author_talent_trees as att
            cls.att = att
            cls.spells = att.load_editor("spells")
            cls.talents = att.load_editor("talents")
            cls.tabs = att.load_editor("talent_tabs")
        except (FileNotFoundError, OSError, SystemExit, ImportError) as exc:
            raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
        cls.spells_by_id = {spell.id: spell for spell in cls.spells.entry}
        cls.talents_by_id = {talent.id: talent for talent in cls.talents.entry}
        cls.class_tabs = {cls_def["tab_id"] for cls_def in att.CLASSES}

    def test_live_data_matches_the_authoring_script(self):
        spells = self.att.load_editor("spells")
        talents = self.att.load_editor("talents")
        tabs = self.att.load_editor("talent_tabs")
        self.att.build(spells, talents, tabs)
        for name, rebuilt in (("spells", spells), ("talents", talents), ("talent_tabs", tabs)):
            self.assertEqual(rebuilt.SerializeToString(), self.att.editor_path(name).read_bytes(),
                             f"{name}.data differs from author_talent_trees.py; re-run it with --apply "
                             f"or move the hand edit into the script")

    def test_client_db_mirrors_the_editor(self):
        for name in ("spells", "talents", "talent_tabs"):
            self.assertEqual(self.att.client_path(name).read_bytes(), self.att.editor_path(name).read_bytes(),
                             f"ClientDB/{name}.data drifted from the editor")

    def test_every_class_tab_is_a_hub_with_its_labeled_paths(self):
        classes_by_tab = {cls_def["tab_id"]: cls_def for cls_def in self.att.CLASSES}
        for tab in self.tabs.entry:
            if tab.id not in self.class_tabs:
                continue
            path_count = len(classes_by_tab[tab.id]["paths"])
            self.assertIn(path_count, (3, 4), tab.name)
            hub, _ = self.att.layout(path_count)
            self.assertEqual((tab.hub_x, tab.hub_y), hub, tab.name)
            self.assertEqual(len(tab.labels), path_count, tab.name)
            self.assertTrue((ROOT / "data/client" / tab.icon).is_file(), f"{tab.name}: missing emblem {tab.icon}")
            talents = [t for t in self.talents.entry if t.tab == tab.id]
            self.assertEqual(len(talents), 9 * path_count, tab.name)
            roots = [t for t in talents if not t.prerequisites]
            self.assertEqual(len(roots), 3 * path_count, f"{tab.name}: three roots per path")

    def assert_layout_fits(self, name, hub, nodes, labels):
        """nodes: (x, y, scale) talent centers; labels: (x, y) label centers."""
        att = self.att
        boxes = [(x, y, att.NODE_SIZE * scale) for x, y, scale in nodes] + [(hub[0], hub[1], att.HUB_SIZE)]
        for index, (x, y, size) in enumerate(boxes):
            for other_x, other_y, other_size in boxes[index + 1:]:
                self.assertGreaterEqual(math.hypot(x - other_x, y - other_y), (size + other_size) / 2,
                                        f"{name}: nodes at ({x}, {y}) and ({other_x}, {other_y}) overlap")
            half = size / 2
            reach_x = (abs(x - hub[0]) + half) / (att.BACKDROP_RADIUS * att.STRETCH)
            reach_y = (abs(y - hub[1]) + half) / att.BACKDROP_RADIUS
            self.assertLessEqual(reach_x ** 2 + reach_y ** 2, 1.0, f"{name}: node at ({x}, {y}) leaves the backdrop")
            self.assertTrue(half <= x <= att.CANVAS_W - half and half <= y <= att.CANVAS_H - half,
                            f"{name}: node at ({x}, {y}) leaves the canvas")
        half_w, half_h = att.LABEL_WIDTH / 2, att.LABEL_HEIGHT / 2
        for label_x, label_y in labels:
            self.assertTrue(half_w <= label_x <= att.CANVAS_W - half_w and half_h <= label_y <= att.CANVAS_H - half_h,
                            f"{name}: label at ({label_x}, {label_y}) leaves the canvas")
            for x, y, size in boxes:
                apart = abs(label_x - x) >= half_w + size / 2 or abs(label_y - y) >= half_h + size / 2
                self.assertTrue(apart, f"{name}: label at ({label_x}, {label_y}) covers the node at ({x}, {y})")

    def test_three_and_four_path_layouts_fit(self):
        for path_count in (3, 4):
            hub, angles = self.att.layout(path_count)
            self.assertEqual(len(angles), path_count)
            nodes = [(x, y, scale) for _, _, x, y, scale in self.att.layout_nodes(path_count)]
            self.assertEqual(len(nodes), 9 * path_count)
            labels = [self.att.label_position(angle, hub) for angle in angles]
            self.assert_layout_fits(f"{path_count} paths", hub, nodes, labels)

    def test_class_tabs_fit_their_layout(self):
        for tab in self.tabs.entry:
            if tab.id not in self.class_tabs:
                continue
            nodes = [(t.position_x, t.position_y, t.node_scale) for t in self.talents.entry if t.tab == tab.id]
            labels = [(label.x, label.y) for label in tab.labels]
            self.assert_layout_fits(tab.name, (tab.hub_x, tab.hub_y), nodes, labels)

    def test_prerequisites_stay_in_the_tab_and_never_hide_real_talents(self):
        for talent in self.talents.entry:
            for prerequisite in talent.prerequisites:
                parent = self.talents_by_id.get(prerequisite.talent_id)
                self.assertIsNotNone(parent, f"talent {talent.id}")
                self.assertEqual(parent.tab, talent.tab, f"talent {talent.id}")
                self.assertLessEqual(prerequisite.rank, len(parent.ranks), f"talent {talent.id}")
                if parent.placeholder:
                    self.assertTrue(talent.placeholder, f"real talent {talent.id} behind placeholder {parent.id}")

    def test_a_capstone_costs_six_of_nine_points(self):
        for talent in self.talents.entry:
            if talent.tab not in self.class_tabs or talent.row != 3:
                continue
            chain_cost, node = 1, talent
            while node.prerequisites:
                prerequisite = node.prerequisites[0]
                chain_cost += prerequisite.rank
                node = self.talents_by_id[prerequisite.talent_id]
            self.assertLessEqual(chain_cost, talent.required_points + 1)
            self.assertEqual(talent.required_points + 1, 6, f"capstone {talent.id}")

    def test_placeholders_do_nothing_and_real_talents_work(self):
        for talent in self.talents.entry:
            if talent.tab not in self.class_tabs:
                continue
            for spell_id in talent.ranks:
                spell = self.spells_by_id[spell_id]
                if talent.placeholder:
                    self.assertEqual(len(spell.effects), 0, f"placeholder {spell.name} must not have effects")
                else:
                    self.assertGreater(len(spell.effects), 0, f"talent spell {spell.name} has no effects")

    def test_retired_rank_spells_can_not_be_cast(self):
        # A retired active spell (Umbral Bloom) would otherwise keep a button that spends mana and
        # does nothing; it must be a hidden passive without cost, cooldown or visualization.
        live_rank_spells = {spell_id for talent in self.talents.entry for spell_id in talent.ranks}
        for spell_id in sorted(self.att.RETIRED_RANK_SPELLS - live_rank_spells):
            spell = self.spells_by_id.get(spell_id)
            if spell is None:
                continue
            self.assertEqual(len(spell.effects), 0, spell.name)
            self.assertTrue(spell.attributes[0] & self.att.ATTR_PASSIVE, f"{spell.id} {spell.name} is not passive")
            self.assertTrue(spell.attributes[1] & self.att.ATTR_B_HIDDEN_AURA, f"{spell.id} {spell.name} is not hidden")
            self.assertEqual((spell.cost, spell.cooldown, spell.visualization_id), (0, 0, 0), spell.name)

    def test_single_rank_talents_have_rank_zero_unless_higher_ranks_continue_them(self):
        # Higher ranks of a single-rank talent spell are trainer ranks (Fireball rank 2); retired
        # rank spells of older trees keep their baseid but have no effects.
        live_rank_spells = {spell_id for talent in self.talents.entry for spell_id in talent.ranks}
        continued = {spell.baseid for spell in self.spells.entry
                     if spell.baseid not in (0, spell.id) and spell.id not in live_rank_spells and spell.effects}
        for talent in self.talents.entry:
            if talent.tab not in self.class_tabs:
                continue
            ranks = [self.spells_by_id[spell_id] for spell_id in talent.ranks]
            if len(ranks) == 1 and ranks[0].id in continued:
                self.assertEqual((ranks[0].rank, ranks[0].baseid), (1, ranks[0].id), ranks[0].name)
            elif len(ranks) == 1:
                self.assertEqual((ranks[0].rank, ranks[0].baseid), (0, 0), ranks[0].name)
            else:
                self.assertEqual([spell.rank for spell in ranks], list(range(1, len(ranks) + 1)))

    def warrior_path(self, label_key):
        """The talents of a Warrior path and every spell they rank in or create (extra spells)."""
        warrior = next(cls_def for cls_def in self.att.CLASSES if cls_def["class_id"] == 1)
        slots = next(slots for key, _, _, slots in warrior["paths"] if key == label_key)
        spells = [self.spells_by_id[draft.id] for node in slots.values() for draft in node["ranks"] + node["extra"]]
        return slots, spells

    def test_warrior_tab_has_four_paths(self):
        warrior = next(cls_def for cls_def in self.att.CLASSES if cls_def["class_id"] == 1)
        self.assertEqual([key for key, _, _, _ in warrior["paths"]],
                         ["TALENT_PATH_SPEAR", "TALENT_PATH_ARMS", "TALENT_PATH_BATTLE", "TALENT_PATH_PROTECTION"])
        tab = next(tab for tab in self.tabs.entry if tab.id == warrior["tab_id"])
        self.assertEqual(len(tab.labels), 4)
        talents = [t for t in self.talents.entry if t.tab == tab.id]
        self.assertEqual(len(talents), 36)
        self.assertEqual([t.id for t in talents if t.placeholder], [])

    def test_retired_warrior_talents_are_gone(self):
        # Warcry leftovers (Commanding Presence, Unstoppable, Reaping Sweep) and the Blade
        # placeholders (Steel Cyclone, Punish the Opening).
        for talent_id, spell_id in ((37, 215), (123, 1104), (124, 1105), (130, 1121), (133, 1125)):
            self.assertNotIn(talent_id, self.talents_by_id)
            self.assertIn(spell_id, self.att.RETIRED_RANK_SPELLS)

    def test_weapon_paths_require_their_weapon(self):
        # Weapon Mastery's sub-passives (and what they trigger) follow their own two-hand subclass.
        mastery_subs = {1142: 1 << 6, 1143: 1 << 2, 1144: 1 << 2, 1145: 1 << 4, 1146: 1 << 4}
        for label_key, item_class, mask in (("TALENT_PATH_SPEAR", 1, 0x10000000), ("TALENT_PATH_ARMS", 1, 0x54),
                                            ("TALENT_PATH_BATTLE", 1, 0xAA), ("TALENT_PATH_PROTECTION", 2, 0x200)):
            _, spells = self.warrior_path(label_key)
            self.assertGreater(len(spells), 9, label_key)
            for spell in spells:
                expected = mastery_subs.get(spell.id, mask)
                self.assertEqual((spell.itemclass, spell.itemsubclassmask), (item_class, expected),
                                 f"{label_key}: {spell.id} {spell.name}")
                needs_off_hand = bool(spell.attributes[1] & self.att.ATTR_B_REQUIRES_OFFHAND_WEAPON)
                self.assertEqual(needs_off_hand, label_key == "TALENT_PATH_BATTLE", f"{label_key}: {spell.id} {spell.name}")

    def test_weapon_paths_use_one_icon_family(self):
        for label_key, family in (("TALENT_PATH_SPEAR", "T_Icon_Nature_"), ("TALENT_PATH_ARMS", "T_Icon_BloodCombat_"),
                                  ("TALENT_PATH_BATTLE", "T_Icon_Fire_"), ("TALENT_PATH_PROTECTION", "T_Icon_Frost_")):
            _, spells = self.warrior_path(label_key)
            for spell in spells:
                self.assertIn(family, spell.icon, f"{label_key}: {spell.id} {spell.name}")

    def test_warrior_talent_nodes_have_distinct_icons(self):
        warrior = next(cls_def for cls_def in self.att.CLASSES if cls_def["class_id"] == 1)
        icons = [self.spells_by_id[self.talents_by_id[node["id"]].ranks[0]].icon
                 for _, _, _, slots in warrior["paths"] for node in slots.values()]
        self.assertEqual(len(icons), len(set(icons)))
        # The Bulwark capstone (Last Stand) shows a shield.
        self.assertEqual(self.spells_by_id[205].icon, self.att.ICONS + "T_Icon_Frost_21.htex")

    def test_whirling_momentum_follows_spear_whirl(self):
        prerequisites = [p.talent_id for p in self.talents_by_id[253].prerequisites]
        self.assertEqual(prerequisites, [250])

    def assert_stacking_aura(self, spell, duration):
        self.assertTrue(spell.attributes[1] & self.att.ATTR_B_SCALE_WITH_STACKS, spell.name)
        self.assertEqual((spell.stackamount, spell.stack_reset_policy, spell.duration), (5, 1, duration), spell.name)

    def test_momentum_and_shattered_armor_stack_to_five(self):
        momentum = self.spells_by_id[1131]
        self.assertEqual(momentum.name, "Momentum")
        self.assert_stacking_aura(momentum, 30000)
        self.assertEqual([(e.aura, e.basepoints) for e in momentum.effects],
                         [(self.att.MOD_ATTACK_SPEED, 10), (self.att.ADD_PCT, 10)])
        self.assertEqual(momentum.effects[1].affectmask, 0x10000)
        self.assertEqual([self.spells_by_id[i].procchance for i in (1128, 1129, 1130)], [10, 20, 30])

        shattered = self.spells_by_id[1140]
        self.assertEqual(shattered.name, "Shattered Armor")
        self.assert_stacking_aura(shattered, 20000)
        self.assertEqual([(e.aura, e.miscvaluea, e.basepoints) for e in shattered.effects],
                         [(self.att.MOD_RESIST_PCT, 0, -3)])

    def test_new_warrior_abilities_have_their_own_family_bits(self):
        expected = {1132: 0x4000, 1133: 0x8000, 1138: 0x10000, 1147: 0x20000, 1152: 0x40000}
        for spell_id, bit in expected.items():
            self.assertEqual(self.spells_by_id[spell_id].familyflags, bit, self.spells_by_id[spell_id].name)
        for spell in self.spells.entry:
            if spell.id not in expected:
                self.assertEqual(spell.familyflags & 0x7C000, 0, f"{spell.id} {spell.name} shares a new family bit")

    def test_warrior_german_texts_address_the_player_with_ihr(self):
        informal = re.compile(r"\b(du|dich|dir|dein\w*)\b", re.IGNORECASE)
        for label_key in ("TALENT_PATH_SPEAR", "TALENT_PATH_ARMS", "TALENT_PATH_BATTLE", "TALENT_PATH_PROTECTION"):
            _, spells = self.warrior_path(label_key)
            for spell in spells:
                for entry in list(spell.description_loc) + list(spell.auratext_loc):
                    if entry.locale == 1:
                        self.assertIsNone(informal.search(entry.value), f"{spell.id} {spell.name}: {entry.value}")

    def test_dual_wield_and_bulwark_mechanics(self):
        att = self.att
        frenzy = [self.spells_by_id[i] for i in self.talents_by_id[260].ranks]
        self.assertEqual([s.procflags for s in frenzy], [att.DONE_OFFHAND_ATTACK] * 2)
        self.assertEqual([s.procchance for s in frenzy], [100, 100])
        gains = [self.spells_by_id[s.effects[0].triggerspell] for s in frenzy]
        self.assertEqual([(g.effects[0].type, g.effects[0].miscvaluea, g.effects[0].basepoints) for g in gains],
                         [(att.ENERGIZE, att.POWER_RAGE, 2), (att.ENERGIZE, att.POWER_RAGE, 4)])
        self.assertEqual([(s.effects[1].aura, s.effects[1].miscvaluea, s.effects[1].miscvalueb, s.effects[1].basepoints)
                          for s in frenzy], [(att.MOD_DMG_ABOVE_POWER, att.POWER_RAGE, 50, 5),
                                             (att.MOD_DMG_ABOVE_POWER, att.POWER_RAGE, 50, 10)])

        twin = self.spells_by_id[1152]
        self.assertEqual([(e.type, e.basepoints, e.miscvaluea, e.targeta) for e in twin.effects],
                         [(att.WEAPON_PERCENT_DAMAGE, 70, 0, att.T_ENEMY), (att.WEAPON_PERCENT_DAMAGE, 70, 1, att.T_ENEMY)])
        self.assertEqual((twin.powertype, twin.cost, twin.cooldown), (att.POWER_RAGE, 20, 6000))

        mirrored = self.spells_by_id[1113]
        self.assertEqual([(e.aura, e.miscvaluea) for e in mirrored.effects], [(att.DAMAGE_IMMUNITY, 0x7E)])
        self.assertEqual((mirrored.duration, mirrored.cooldown, mirrored.cost), (4000, 45000, 10))

        iron_answer = self.spells_by_id[1112]
        self.assertEqual((iron_answer.procflags, iron_answer.procexflags, iron_answer.proccooldown),
                         (att.TAKEN_MELEE_AUTO_ATTACK, att.EX_DODGE | att.EX_BLOCK, 4000))
        self.assertEqual(iron_answer.effects[0].targetb, att.T_INSTIGATOR)

    def test_texts_exist_in_all_locales(self):
        keys = {label.text for tab in self.tabs.entry for label in tab.labels} | {"TALENT_COMING_SOON"}
        for folder in ("Locale_deDE", "Locale_enUS", "Locale_frFR", "Locale_ruRU"):
            text = (ROOT / "data/client/Locales" / folder / "Localization.txt").read_text(encoding="utf-8")
            for key in keys:
                self.assertIn(f'"{key}"', text, f"{folder} lacks {key}")
        for talent in self.talents.entry:
            if talent.tab not in self.class_tabs:
                continue
            for spell_id in talent.ranks:
                spell = self.spells_by_id[spell_id]
                self.assertEqual(sorted(entry.locale for entry in spell.name_loc), [1, 2, 3, 4], spell.name)


if __name__ == "__main__":
    unittest.main()
