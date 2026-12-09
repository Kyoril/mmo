# Warrior Weapon Paths — Part 2: Spears as Items — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Spears exist in the game as a weapon type: subclass 28, three meshes, eight items for levels 1–15, on a vendor, in loot tables and on a boss.

**Architecture:** Pure content on top of Part 1. The subclass carries `requiredproficiency 15` and `melee_reach_bonus 1.5` (the field Part 1 added), so reach and the coming weapon-bound talents work with no code change. Meshes are modelled by a scratchpad Blender script, imported with `mmo_edit --import-fbx`, and share one texture atlas. Items, displays, vendor and loot rows are written with the `mmo-item-designer` skill scripts and scratchpad Python. One committed data test pins all of it.

**Tech Stack:** protobuf game data (`data/editor/data/*.data`, mirrored byte-identically into `data/client/ClientDB/`), Blender 5.2 (`C:/Program Files/Blender Foundation/Blender 5.2/blender.exe`, background mode), `bin/Debug/mmo_edit.exe` (unattended import flags), Python 3.14 unittest for the data test.

**Spec:** `docs/superpowers/specs/2026-12-08-warrior-weapon-paths-design.md`, section "Part 2 — Spears as items".

## Global Constraints

- Work in worktree `D:/mmo-warrior-weapon-paths`, branch `feature/warrior-spears` (based on `feature/warrior-weapon-paths`); the data submodules `data/client` and `data/editor` are on their own `feature/warrior-spears` branches. Commit data in the submodule, then the gitlink in the main repo. Never push.
- Python: `C:/Users/RobinKlimonow/AppData/Local/Programs/Python/Python314/python.exe` (the `python` alias does not launch).
- One-off scripts (Blender modelling, data patching, loot simulation) live in the session scratchpad `C:/Users/ROBINK~1/AppData/Local/Temp/claude/s/192513754953/scratchpad/part2/` and are never committed (user rule). Only data, the data test and docs are committed.
- Every edited `.data` file that also exists in `data/client/ClientDB/` must be written byte-identically there (items, item_displays, item_subclasses, spells, …; check which ones the client has). Vendors and loot are server-only unless a ClientDB copy exists.
- Subclass id **28**, name "Spear", item class 1 (Weapon), `requiredproficiency` **15**, `melee_reach_bonus` **1.5**. Items use `inventorytype` TwoHandedWeapon (**17**).
- Glaives and halberds are visual variants of subclass 28; there is no second polearm subclass.
- deDE text that addresses the player uses Ihr/Euch/Euer. Every new localized string goes into all four locales (`data/client/Locales/Locale_{enUS,deDE,frFR,ruRU}/Localization.txt`), at least as a placeholder. Item names use the item's `name_loc` per the `proto-data-localization` convention used by existing items (check an existing item's `name_loc`).
- Icons come from the image-generation connector (ElevenLabs `creative_generate_image`), normalized and imported per `.agents/skills/mmo-item-designer/SKILL.md` steps 8–10. No hand-drawn or procedural icons, no reused project icons. If the connector is unavailable, stop and report BLOCKED.
- Copyright header on any new source file: `// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.` (Python test: `# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.`).
- Commit messages end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## The eight spears (values pinned here; Task 3 applies them)

Damage type 0, physical. Delays are 2600–2900 ms, below the 3000–3500 ms of the existing two-handers (the spec wants spears slightly faster with less damage per hit). Stats: Strength + Stamina only (look up their `item_stat` ids in `references/item-format.md`).

| # | Name (enUS) | Name (deDE) | Mesh | q | ilvl | req | dmg | delay | stats | bonding | buy / sell | durability | Source |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | Worn Spear | Abgenutzter Speer | Spear_01 | 1 | 0 | 0 | 2–5 | 2600 | – | 0 | 85 / 7 | 25 | Trash Loot (20) |
| 2 | Militia Spear | Milizspeer | Spear_01 | 1 | 3 | 1 | 3–6 | 2600 | – | 0 | 450 / 45 | 28 | Vendor 4 |
| 3 | Pikeman's Spear | Pikenierspeer | Spear_01 | 1 | 6 | 3 | 4–8 | 2600 | – | 0 | 520 / 52 | 30 | Vendor 4 |
| 4 | Ashwood Glaive | Eschenholzglefe | Glaive_01 | 1 | 6 | 3 | 5–9 | 2800 | – | 0 | 560 / 56 | 32 | Vendor 4 |
| 5 | Kingsroad Pike | Königsstraßenpike | Spear_01 | 2 | 11 | 6 | 12–22 | 2600 | Str 2, Sta 1 | 2 | 0 / 600 | 45 | Open World Greens (18) |
| 6 | Wingblade Spear | Flügelklingenspeer | Spear_Winged_01 | 2 | 12 | 7 | 13–25 | 2700 | Str 2, Sta 2 | 2 | 0 / 640 | 45 | Open World Greens (18) |
| 7 | Westwatch Halberd | Westwacht-Hellebarde | Glaive_01 | 2 | 13 | 8 | 15–27 | 2900 | Str 3, Sta 1 | 2 | 0 / 680 | 50 | Open World Greens (18) |
| 8 | Marrowpiercer | Markdurchbohrer | Spear_Winged_01 | 3 | 15 | 10 | 19–35 | 2800 | Str 4, Sta 3 | 1 | 3800 / 760 | 65 | Ossuar, the Bonebinder (loot 29) |

frFR/ruRU names: translate (placeholder English allowed only if a translation is impossible).

## Review Focus

1. **A warrior equips a spear and auto-attacks from 1.5 yd further than with a sword.** The reach comes only from subclass 28's `melee_reach_bonus`; a wrong subclass id on an item silently removes it. Pinned by the data test (every spear item's subclass is 28 and 28 has bonus 1.5).
2. **A non-warrior picks up a spear.** Only Warriors have proficiency 15 (spell 137); other classes must be unable to equip it (server checks `requiredproficiency`). Pinned by the data test (subclass 28 requires proficiency 15, and only class 1 teaches spell 137).
3. **The spear shows in the hand and on the back without clipping into the head or floor.** No automated test can see this; Task 2 verifies it with an editor/client screenshot of a HumanMale and a HumanFemale holding each mesh, drawn and sheathed.
4. **Loot changes do not shift existing drop rates more than intended.** Adding an entry to a single-pick group dilutes the others; Task 4 simulates 100k rolls of every touched table before/after and reports per-item rates.
5. **A ClientDB copy diverges from the editor data.** The client then shows wrong tooltips or no model. Pinned by the data test (byte equality for every touched file that has a ClientDB copy).

---

### Task 1: Spear subclass

**Files:**
- Modify (data): `data/editor/data/item_subclasses.data` and its `data/client/ClientDB/` copy
- Create: `tools/tests/test_spear_items.py` (grows in Tasks 3 and 4)

**Interfaces:**
- Consumes: `ItemSubclassEntry.melee_reach_bonus` (field 15, Part 1).
- Produces: subclass id 28 for Tasks 3–4; the data test file with helpers `load_editor(name)` / `load_client(name)` that later tasks extend.

- [ ] **Step 1: Write the failing data test** `tools/tests/test_spear_items.py`, modelled on `tools/tests/test_spell_weapon_requirements.py` (same proto loading, same skip-on-missing-protoc pattern). Test `test_spear_subclass`: subclass 28 exists; `name == "Spear"`, `itemclass == 1`, `requiredproficiency == 15`, `melee_reach_bonus == 1.5`; `readyanimation`, `swing_sound`, `impact_sounds`, `crit_layer_sound`, `miss_sound`, `parry_sound` equal those of subclass 2 (Two-Handed Sword); `attackanimation` equals what Step 3 decides. Test `test_only_warriors_learn_spears`: the only class whose `spells` contain spell 137 is class 1. Test `test_client_db_mirrors_the_editor` for `item_subclasses.data`.
- [ ] **Step 2: Run** `python -m unittest -v tools.tests.test_spear_items` → FAIL (no subclass 28).
- [ ] **Step 3: Pick the attack animation.** List the animation states of the player rigs (HumanMale/HumanFemale skeletons; see how `game_player_c.cpp:168-190` resolves `attackanimation`). If a thrust or two-handed attack clip exists, use it; otherwise leave `attackanimation` empty (falls back to unarmed, like subclasses 2/4/6) and record "spear thrust animation" as a follow-up in the report.
- [ ] **Step 4: Add subclass 28** with a scratchpad script (compile protos via `.agents/skills/mmo-item-designer/scripts/proto_runtime.py`), copying the sound fields from subclass 2. Keep a `.bak` beside each written file only outside git (do not commit `.bak`).
- [ ] **Step 5: Tooltip name.** Find how the client UI names a weapon subclass in tooltips (the locale files already contain `SPEAR`, `POLEARM`, `TWO_HANDED_SWORD` keys; find the Lua/C++ that maps subclass → key) and make subclass 28 show "Spear"/"Speer". If the mapping is by subclass id, add 28 → `SPEAR`. Check the deDE value of `SPEAR` is "Speer".
- [ ] **Step 6: Run the test** → PASS.
- [ ] **Step 7: Commit** data submodule(s), then the main repo (test + gitlinks + any UI file): `feat(items): spear weapon subclass`.

### Task 2: Spear meshes and atlas

**Files:**
- Create (scratchpad only): `part2/spears.blend.py` (Blender modelling + atlas painting + FBX export)
- Create (data/client): `Models/Character/Items/Weapons/Spear_01.hmsh`, `Spear_Winged_01.hmsh`, `Glaive_01.hmsh`, `Spear_Atlas_01_Inst.hmi`; `Textures/Character/Items/Weapons/T_Spear_Atlas_01_Bl_D.htex`, `T_Spear_Atlas_01_MR.htex`, `T_Spear_Atlas_01_N.htex`

**Interfaces:**
- Produces: the three mesh paths and the material instance above, used by Task 3's displays.

- [ ] **Step 1: Study the existing newbie weapons** so the spears match: `Sword_1H_Newbie_01.hmsh` and `Staff_Newbie_01.hmsh` (scale, triangle count, which axis is the blade, where the grip origin is — the memory rule is grip centre at origin, blade +Z, flat faces ±X), and `Sword_1H_Newbie_01_Inst.hmi` (instance of `Weapon_Base.hmat` with `_Bl_D`, `_MR`, `_N` textures; MR = RGB metallic, A gloss). Read `tools/world/worldkit/formats/hmsh.py` for a headless reader. Measure the staff's length: spears are about 2.0–2.2 m long, grip origin at about one third from the butt.
- [ ] **Step 2: Model in Blender (background mode)** with `blender.exe -b -P part2/spears.blend.py`: low-poly (≤ 1200 triangles each), hand-painted style matching the newbie set.
  - **Spear_01:** round ash shaft, leather grip wrap, iron socket + leaf-shaped blade, butt cap.
  - **Spear_Winged_01:** same shaft, longer blade with two lugs ("wings") below the head, a cloth/leather tassel ring.
  - **Glaive_01:** same shaft, long single-edged curved blade with a back spike.
  - One shared 1024² atlas, regions for wood, leather, iron, steel, brass. Paint the atlas procedurally (numpy) into `_Bl_D` (albedo), `_MR` (RGB metallic, A gloss: metal ≈ 96, wood/leather ≈ 13 of 255) and `_N` (tangent-space normal, flat plus subtle grain). Export each mesh as FBX with the axes the engine expects (verify by importing the existing sword FBX `C:/Users/RobinKlimonow/Documents/ExportHuman/Sword_1H_Newbie_01.FBX` the same way and comparing orientation).
- [ ] **Step 3: Import** with `bin/Debug/mmo_edit.exe --import-texture <folder> <png>... [--normal] --compress --mipmaps` and `mmo_edit --import-fbx Models/Character/Items/Weapons <fbx> [--scale/--rotate as needed]`. Before running mmo_edit unattended, copy `H:/mmo/bin/Debug/config` into `bin/Debug/config` if missing. mmo_edit jobs must not pop windows (they run hidden). Create `Spear_Atlas_01_Inst.hmi` as a copy of `Sword_1H_Newbie_01_Inst.hmi` with the three texture paths swapped, and point each mesh's submesh material at it.
- [ ] **Step 4: Verify the geometry headlessly:** each `.hmsh` parses, ≤ 1200 triangles, bounding box length 2.0–2.2 m along the blade axis, origin inside the grip region.
- [ ] **Step 5: Visual check** (Review Focus 3): render each mesh attached to HumanMale and HumanFemale, drawn (`hand_r`) and sheathed (back), by the cheapest available route — the editor's model preview or the client (see memory `client-visual-verification`). Iterate attachment transforms here and record the final `attached_bone_*` transforms in the report for Task 3. Attach screenshots to the report.
- [ ] **Step 6: Commit** the data/client assets, then the gitlink: `feat(items): spear, winged spear and glaive meshes`.

### Task 3: The eight spear items

**Files:**
- Modify (data): `items.data`, `item_displays.data` (editor + ClientDB)
- Create (data/client): eight icons `Interface/Icons/Items/<snake_name>_icon.htex`
- Modify: `tools/tests/test_spear_items.py`

**Interfaces:**
- Consumes: subclass 28 (Task 1); mesh paths, `Spear_Atlas_01_Inst.hmi` and the attachment transforms (Task 2).
- Produces: eight item ids and display ids, reported for Task 4 (assigned by `apply_item_json.py`, not hardcoded in this plan).

- [ ] **Step 1: Extend the data test** with `test_spear_items` that finds items by enUS name from the table above and asserts for each: `itemclass 1`, `subclass 28`, `inventorytype 17`, quality, itemlevel, requiredlevel, min/max damage, delay, stats, bonding, buy/sell, durability exactly as the table; `displayid` points at a display whose `icon` file exists under `data/client` and whose variants attach one of the three spear meshes (file exists) to `hand_r` when drawn; the deDE `name_loc` equals the table. Extend `test_client_db_mirrors_the_editor` to `items.data` and `item_displays.data`.
- [ ] **Step 2: Run** → FAIL.
- [ ] **Step 3: Follow the `mmo-item-designer` skill** (`.agents/skills/mmo-item-designer/SKILL.md`) for each spear: JSON draft under `generated/items/` (git-ignored), with an `item_display` using the Task 2 mesh and transforms (model 0 unless the visual check showed a gender split is needed), icon via the image-generation connector in the style of the reference icons (spear silhouettes must differ: leaf blade, winged blade, glaive), normalize, import as `.htex`, validate, apply with `--backup`.
- [ ] **Step 4: Run the test** → PASS. Re-inspect the items with `inspect_item_catalog.py --section items` and list the assigned ids.
- [ ] **Step 5: Commit**: `feat(items): eight spears for levels 1-15`.

### Task 4: Vendor and loot

**Files:**
- Modify (data/editor): `vendors.data`, `unit_loot.data` (plus ClientDB copies if they exist)
- Modify: `tools/tests/test_spear_items.py`

**Interfaces:**
- Consumes: the eight item ids (Task 3).

- [ ] **Step 1: Extend the data test** with `test_spears_are_sold_and_dropped`: vendor 4 ("Human Start Area - Weapon Vendor") lists Militia Spear, Pikeman's Spear and Ashwood Glaive (active, no `maxcount`); loot entry 20 contains Worn Spear in group 0 with `dropchance` 15.89 (the Worn Shortsword's chance); loot entry 18 contains Kingsroad Pike, Wingblade Spear and Westwatch Halberd in group 0 with `dropchance` 5.0; loot entry 29 contains Marrowpiercer in group 0 with the same `dropchance` as the other entries of that group.
- [ ] **Step 2: Run** → FAIL.
- [ ] **Step 3: List every unit linking tables 18, 20 and 29** (`unitlootentries`, field 85, plus legacy `unitlootentry`) and include the list in the report (shared tables change many creatures).
- [ ] **Step 4: Simulate 100k rolls** of tables 18, 20 and 29 before the change (scratchpad, following `LootInstance::GenerateItemsFromEntry`: one roll per group, every entry with chance ≥ roll is a candidate, one picked uniformly; group chance 0 semantics as the code implements them — read it).
- [ ] **Step 5: Add the rows** with a scratchpad script.
- [ ] **Step 6: Simulate again** and report before/after per-item drop rates. Expected: the new spears drop at rates comparable to the existing entries of their group; no existing item loses more than a third of its rate. If one does, stop and report instead of committing.
- [ ] **Step 7: Run the test** → PASS. **Commit**: `feat(loot): spears on the weapon vendor and in loot tables`.

### Task 5: Docs and gate

**Files:**
- Modify: `docs/superpowers/specs/2026-12-08-warrior-weapon-paths-design.md` (Part 2: record the actual ids, meshes, the animation decision and any follow-ups)

- [ ] **Step 1: Update the spec's Part 2** with what was built (subclass 28, item ids, mesh names, attack animation outcome).
- [ ] **Step 2: Run the fast gate**: `$env:MMO_GATE_PYTHON = "<Python314 path>"; powershell -ExecutionPolicy Bypass -File tools/gate/verify.ps1 -Tier fast -All` (PowerShell). Expected: GREEN including the Linux gate; `test_spear_items` ran (not skipped).
- [ ] **Step 3: Commit** the doc.
