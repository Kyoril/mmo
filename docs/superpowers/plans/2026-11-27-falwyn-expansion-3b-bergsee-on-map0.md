# Falwyn Expansion, Plan 3b: The Bergsee on Map 0 — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The dressed mountain-lake massif that the user approved in the throwaway world stands on map 0, with its path, bridges, updrafts and the Northroad leading to it, checked for walkability on a scratch navmesh, and photographed for the user's review of the region.

**Architecture:** The scripts from plan 3a and its dressing round (`D:\tmp\dream_import\plan3\`) are pointed at world `Development` instead of `BergseeScratch`: `terrain_tool` imports heights, splat and zone into the four pages; `mmo_edit --apply-prop-kit` builds and places the rock world models, bridges, tower and floating islands; `mmo_edit --pcg-*` lays forest, lake and path clearings with the `TowerLake` graph; a scratch authoring script writes the updraft area triggers into `area_triggers.data`. A scratch navmesh proves the path and the glider-only places. Every write to map 0 is preceded by a backup of the files it touches.

**Tech Stack:** Python 3.14 (numpy, Pillow, worldkit, protobuf via `.agents/skills/mmo-npc-designer/scripts/proto_runtime.py`), `terrain_tool`, `mmo_edit`, `nav_builder` / `nav_query` through `tools/world/worldkit/nav.py`.

**Spec:** [docs/superpowers/specs/2026-11-26-falwyn-bergsee-design.md](../specs/2026-11-26-falwyn-bergsee-design.md) (sections 4–7), with the user's rulings of 2026-11-27 recorded in plan 3a's ledger: the massif is judged dressed; steep faces are kit rocks with the grass top layer, seated as terraces, assembled as world models; the terrain's stone layer is the kit's cliff texture.

**This is plan 3b** (design order step 2, ends with the user's review of the region). Plan 3c follows it: atlas and bible entries, real navmesh in `data/editor/nav`, minimaps, far-terrain bake, world map, gate, ship.

## Global Constraints

- Worktree `D:/mmo-falwyn-expansion`, branch `feature/falwyn-expansion`; data submodule `data/client` on its branch of the same name. Never push. Nothing reaches `develop` in this plan.
- Map 0 is world `Development` (`data/client/Worlds/Development/Development.hwld`). The massif is pages 31–32 × 29–30 (x −533.33..533.33, z −1600..−533.33). Nothing outside these pages changes, except the Northroad paint strip (Task 6) and `area_triggers.data` (Task 5).
- No change to hand-built land: on sculpted pages only splat paint, never heights, props or a tile's material.
- One-off scripts and their outputs stay in `D:\tmp\dream_import\plan3\`; no Python is committed. Engine tooling is not changed; if a feature is missing, stop and report.
- Backups before every write to map 0: copies of each touched file under `D:\tmp\dream_import\plan3\backup_map0\<step>\`, plus `git -C data/client status` clean before the step.
- Heights come from `bergsee_heights.npy` / `bergsee.png` as they are; `py -3.14 -m unittest test_heights` must be 13/13 before the import. Materials: terrain `Models/FalwynPlains_Terrain_Bergsee.hmi`; rocks use the committed top layer (data commit 5d1c65c66).
- Zone: area 5 "Mage Tower" (exists in `zones.data`, parent 1) on every tile of the four pages.
- Glide rules: 4 : 1, at most 119 m and 11.9 s per glide; updraft 8 m/s, drain 4/s inside; Vigor refills on the ground only.
- Unique ids of new placements: `73000000000000xxxxx`, checked unused on map 0 before the first write. New area trigger ids start at 30 (develop's Skywright line uses 14–18; ids 19–29 stay free for it).
- After every unattended `mmo_edit` run on map 0, `Development.hwld`'s mesh-name table may be rewritten in a different order; that is expected for a run that adds placements and is committed with it, but a run that should not change the world file (captures) is followed by `git checkout` of it.
- `$EDIT` = `D:\mmo-falwyn-expansion\bin\Release\mmo_edit.exe`, `$TT` = `…\terrain_tool.exe`, Python = `py -3.14`.

## Review Focus

1. **Rock collision opens a walking route into the Kessel or onto a glider-only place.** The heightfield tests cannot see world-model collision. Expected: no navmesh path from (0, −560) to the lake shore without the bridges' decks, none to the Needle, the shelves, the grotto or the floating islands. Check: Task 7 on the scratch navmesh.
2. **A rock, tree or plant blocks the path or a bridge head.** Expected: navmesh path along the whole path line, both bridges, the notch and the crest trails to both ledges. Check: Task 7.
3. **The south seam or a neighbour page changed.** Expected: page `31_31`, `32_31`, `30_29..30`, `33_29..30`, `31..32_28` byte-identical; border heights of the four pages equal to the neighbours'. Check: Task 2.
4. **A placement id collides with one already on map 0, or a PCG rebuild touches placements outside its area.** Expected: none. Check: Tasks 3 and 4.
5. **An updraft column starts over water or ends below its target.** Expected: every column's base over ground and its top at least 5 m above the place it serves. Check: Task 5's test.

---

### Task 0: Bring develop into the branch

**Files:** merge commits only (main repo and `data/client`).

- [ ] **Step 1:** `git -C data/client fetch` from the main checkout's data repo, then in `data/client` merge local `master` into `feature/falwyn-expansion`. Expected: no conflicts (the branch touched only Dreamscape files and `FalwynForest` PCG data). A conflict in a binary `.data` file: stop and report.
- [ ] **Step 2:** In the main worktree merge `develop` into `feature/falwyn-expansion`; resolve the `data/client` gitlink to the merge commit of Step 1. Expected: no other conflict.
- [ ] **Step 3:** Rebuild `mmo_edit`, `terrain_tool`, `nav_builder`, `nav_query` (Release). Run `py -3.14 -m unittest test_heights` in `plan3`. Expected: build succeeds, 13/13.
- [ ] **Step 4:** Commit the merge (main repo) with the data gitlink.

### Task 1: Pre-check and backup of map 0

**Files:** Create `D:\tmp\dream_import\plan3\precheck_map0.py`; output `precheck_map0.json`, `backup_map0\pre\`.

- [ ] **Step 1: Write and run `precheck_map0.py`** (the plan 3a pre-check against the merged data, plus): list every file under `Worlds/Development/Development/` whose name carries page 31_29, 32_29, 31_30 or 32_30 (tiles, entity and foliage files, PCG records under `Editor/Pcg/Worlds/Development/` whose area overlaps the rectangle); list every placement unique id on map 0 starting `730000`. Expected: heights 0 except the known south-seam feather (≤ 0.84 m, `south_edge.json` unchanged), no water, area 0, no content files, no PCG record overlapping, no `730000` id. Anything else: stop and report.
- [ ] **Step 2:** Copy the four tile files, `Development.hwld`, `Development.hflow` and the PCG world folder to `backup_map0\pre\`; record SHA-256 of the eight neighbour tiles of Review Focus 3 in `precheck_map0.json`.

### Task 2: Heights, splat and zone on map 0

**Files:** Modify `scratch_world.py` (add a `WORLD` switch: `BergseeScratch` or `Development`); create `zone.png` (16-bit, 32 × 32, every pixel 5), `bergsee_map0.json` (meta: world `Development`, pageRect 31,29–32,30, `material` `Models/FalwynPlains_Terrain_Bergsee.hmi`, `zoneMap` `zone.png`, minY/maxY as in `bergsee.json`).

- [ ] **Step 1: Test first.** Add `test_map0.py` with `test_round_trip` (export of the four pages equals `bergsee_heights.npy` within 0.02 m), `test_zone` (worldkit `area_id` 5 at the four page centres and at (0, −540)), `test_neighbours_untouched` (SHA-256 of the eight neighbour tiles equals `precheck_map0.json`), `test_seams` (heights along the rectangle's border equal the neighbours' edge heights within 0.01 m). Run: fails (nothing imported).
- [ ] **Step 2:** `$TT import --data data/client --heightmap bergsee.png --meta bergsee_map0.json --splat splat.png`. Expected: "Successfully wrote 4 terrain pages".
- [ ] **Step 3:** Run `test_map0.py`. Expected: 4/4.
- [ ] **Step 4:** Commit in `data/client` (`Worlds/Development/Development/` tiles only): "Raise the Bergsee massif north of the Northroad (heights, splat, zone 5)".

### Task 3: Rock world models, bridges, tower and floating islands on map 0

**Files:** Modify `dress.py` (`WORLD` = `Development`, unique ids `730000000000000xxxx`, world model paths unchanged: `Models/Dreamscape/Cliffs/Bergsee_Cliffs_{EN,ES,WN,WS}.hwmo`, `Models/Dreamscape/Structures/BergseeCanyonBridge.hwmo`); modify `scratch_world.py`'s place job likewise (tower, lake bridge with `MageTower_Furniture.hkit` assigned, three floating islands).

- [ ] **Step 1: Test first.** `test_map0.py::test_placements`: the 11 ids of the place jobs (4 rock models, 2 canyon bridges, tower, lake bridge, 3 islands) are present on map 0 exactly once, at the job's positions within 0.01 m, and no other placement on map 0 changed (compare the `Development.hwld` placement list before/after, ignoring the mesh-name table order). Run: fails.
- [ ] **Step 2:** `py -3.14 dress.py`, then `$EDIT --apply-prop-kit` for `cliffs_EN/ES/WN/WS.json`, `canyon_bridge.json`, `place_dress.json`, and the tower/island job. Expected: every exit 0.
- [ ] **Step 3:** Run the test. Expected: pass.
- [ ] **Step 4:** Commit in `data/client`: the five world models and `Development.hwld`: "Place the Bergsee rocks, bridges, tower and floating islands".

### Task 4: PCG forest, lake and clearings on map 0

**Files:** Modify `scratch_world.py`'s `pcg()` for `Development` (controls: `BergseeForest` density 0.3 over x −495..495, z −1562..−572; `KesselMeadow` on the rim polygon, density 0.06; `Bergsee` lake on the outline ×0.97, level 68; `PathClear*` one box per path and crest-trail segment, half width 6.5 m; `IslandClear` radius 22 m; graph instance `Bergsee` with `borderFade=0`, `hillAmplitude=0`, `minSpacing=12`, seed 11).

- [ ] **Step 1: Test first.** `test_map0.py::test_pcg`: the instance's rebuild log reports placements inside its area only (no placement file of a page outside 31–32 × 29–30 changes: SHA-256 of those pages' foliage/entity files before/after); water exists at the lake centre at 68 ± 0.05 m; no tree within 4 m of the path line (sample the page foliage files). Run: fails.
- [ ] **Step 2:** Create the controls and the instance, then `$EDIT --pcg-rebuild`. Expected: a placement count of the same order as the throwaway world (about 72,000), no warning.
- [ ] **Step 3:** Run the test. Expected: pass.
- [ ] **Step 4:** Commit in `data/client`: PCG records and the four pages' foliage/entity files: "Grow the Bergsee forest and fill the lake".

### Task 5: Updrafts

**Files:** Create `D:\tmp\dream_import\plan3\author_updrafts.py` (reads/writes `data/editor/data/area_triggers.data` through `proto_runtime`; dry-run by default, `--apply` writes; idempotent: replaces ids 30–36 if present).

**The columns** (box triggers, `updraft_strength` 8, map 0; base 1 m under the ground at the point, top as listed):

| id | name | centre (x, z) | box x × z | top |
|---|---|---|---|---|
| 30 | Updraft - Bergsee North Ledge | (70, −1195) | 10 × 10 | 130 |
| 31 | Updraft - Bergsee Gorge Shelf 1 | (148, −835) | 10 × 10 | 60 |
| 32 | Updraft - Bergsee Gorge Shelf 2 | (178, −745) | 10 × 10 | 43 |
| 33 | Updraft - Bergsee Gorge Shelf 3 | (199, −655) | 10 × 10 | 26 |
| 34 | Updraft - Bergsee Tower Island | island ground beside the tower, 12 m east of its axis | 8 × 8 | tower gallery + 10 |

- [ ] **Step 1: Test first.** `test_updrafts.py`: for each column, the ground at its centre is above water (heightfield vs lake level and the pond), its top is at least 5 m above the target place (ledge 100 → 130 serves island 1 at 118; shelf heights from `layout.json`; the gallery height from `tower_facts.json` + tower base), the climb's Vigor (climb / 8 × 4 + 5) plus the following glide's (distance / 10 × 8) stays under 95; the written entries round-trip through the proto. Run: fails.
- [ ] **Step 2:** `py -3.14 author_updrafts.py --apply`. Expected: 5 entries written, ids 30–34.
- [ ] **Step 3:** Run the test. Expected: pass. Copy `area_triggers.data` to the client DB as the Skywright line did (check how its commit did it, `git log -p --stat` on develop's area-trigger commit; do the same).
- [ ] **Step 4:** Commit (data/editor and/or client DB as that commit did): "Add the Bergsee updrafts".

### Task 6: The Northroad to the foothills

**Files:** Create `D:\tmp\dream_import\plan3\northroad.py` (route, paint masks, PCG road control for the flat stretch).

- [ ] **Step 1: Survey.** The route runs from the atlas end of `northroad` (11.3, 171.1) north to (0, −560). With worldkit, sample every 4 m along a smooth line: tile material, height, slope, props within 4 m. For every tile material on the sculpted stretch (z > −300), find which splat layer is its path/road texture. Expected: one road layer per material, no prop or building within 3 m of the line, slope under 18°. If a tile's material has no road layer or the line meets a building, stop and show the user a north-up render of the route.
- [ ] **Step 2: Test first.** `test_northroad.py`: on the sculpted stretch, heights and tile materials unchanged (export before/after), the road layer's weight ≥ 0.6 along the centre line; on the flat stretch, a PCG `Road` control exists from (x, −300) to (0, −560); the road meets the mountain path's first point within 1 m. Run: fails.
- [ ] **Step 3:** Sculpted stretch: zero-height delta import with `paint` masks per road layer (16-bit, splat resolution, 3 m half width, 1.5 m falloff). Flat stretch: `--pcg-new-control` `Road` + rebuild of a small graph instance using `Editor/Pcg/Sections/TestRoad.hsec` with `heightMode smoothedGround` (the plan 2 road), or the existing road graph if the flat page already belongs to one.
- [ ] **Step 4:** Run the test. Expected: pass. Commit in `data/client`: "Lead the Northroad to the Bergsee foothills".

### Task 7: Walkability on a scratch navmesh

**Files:** Create `D:\tmp\dream_import\plan3\check_nav.py` (uses `worldkit.nav.build_nav` into `generated/world/nav` and `NavQuery`).

- [ ] **Step 1:** Build the scratch navmesh of `Development` (`nav_builder -d data/client -w Development -o generated/world/nav/Development -p data/editor/data`), in the background; it may take long.
- [ ] **Step 2: Write `check_nav.py`** with these checks, each printing pass/fail and the route length:
  - path exists: (0, −560) → each bridge's west end, east end, the notch, the lake shore (`layout` lake centre − semi x − 14), the west ledge, the north ledge, the tower door;
  - path along the authored path line: consecutive points every 10 m are connected with a route no longer than 1.5 × their distance;
  - no path: (0, −560) → the Needle top, each shelf, the grotto, each floating island top;
  - over the bridges: the route between the two ends of each bridge is at most 1.2 × its span (it uses the deck).
  - Limit, said in the review packet: the navmesh cannot be asked "without the bridges". That the canyon cannot be walked round rests on plan 3a's heightfield test plus this rule of the rock placement: a rock's top sits at the slope behind it (no new high ground), and only crest crags stand above the rim, where the inner face is sheer.
- [ ] **Step 3:** Run it. Expected: every check passes. A failing "no path": find the rock or slope (route points from `nav_query`), fix it in `dress.py` (remove or move the rock) or in the heightfield (rerun plan 3a's tests), redo Task 3 for that world model, rebuild the navmesh, rerun. A failing "path exists": find the blocking rock or tree, same procedure.
- [ ] **Step 4:** Commit only what Step 3 changed in data, with the reason.

### Task 8: Pictures and the user's review of the region

**Files:** Modify `scratch_world.py`'s `capture` for `Development`; review packet `H:\mmo\generated\bergsee-region\README.md` plus images.

- [ ] **Step 1:** Capture the throwaway world's view list (01–14, 20–29) on map 0, plus three from the Northroad at z 100, z −100, z −300 looking north, and one from the Oakenshire north gate. `git checkout` `Development.hwld` afterwards if the capture changed it.
- [ ] **Step 2:** Write the README: what is on map 0, the commits, the check results of Tasks 2–7, the updraft table with the glide numbers, what plan 3c will do, the known weak points (the Kraterring from straight above, the even forest to the page borders, performance not measured in the client).
- [ ] **Step 3:** Delete the throwaway world `BergseeScratch` and its PCG folder (`scratch_world.py remove` for that world). `git -C data/client status` shows nothing but committed work.
- [ ] **Step 4:** Stop for the user: send the pictures, ask whether the region is right. Plan 3c is written after the answer.
