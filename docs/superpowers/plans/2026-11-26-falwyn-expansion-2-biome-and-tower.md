# Falwyn Expansion, Plan 2 of 3: Biome Blocks, Tower and Bridge — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The Falwyn Forest biome can build tower-lake country from controls, proven on a small test site in world 2, and the mage tower, its bridge and the floating island exist as world models.

**Architecture:** Everything PCG is data: JSON control types and a JSON region graph `TowerLake.hpcgg`, plus section mini-worlds baked to `.hsec`. Section worlds are filled by scratch Python (worldkit's `.wobj`/`.hfol` writers, `terrain_tool import` for heights) and baked with `mmo_edit --bake-section`. The tower, bridge and floating island are world models written by `mmo_edit --apply-prop-kit` from explicit mesh lists. Nothing is built on map 0.

**Tech Stack:** `mmo_edit` unattended flags, `terrain_tool`, Python 3.14 scratch scripts with `tools/world/worldkit`, the Dreamscape assets from plan 1.

**Spec:** [docs/superpowers/specs/2026-11-26-falwyn-expansion-design.md](../specs/2026-11-26-falwyn-expansion-design.md), sections 6.1a–6.4 and 6.7. Read it first.

**This is plan 2 of 3.** Plan 3 places the region on map 0 (layout, Northroad, zone, atlas, bible, nav, minimaps). It is written after the user's review that ends this plan.

## What the research settled (binding for this plan)

- **No island support exists.** `WaterArea` takes one loop without holes and `RaiseAlongSpline` takes only splines. The island is therefore a section (`Island.hsec`) stamped at a point control with a `stackOrder` above the lake's. Water stays flagged under the island and is hidden by the ground.
- **Sections have no height scale.** The spec's "step height parameter" for `CliffStep` becomes two baked sections, 5 m and 10 m.
- **Portals and interior groups cannot be made unattended**; only the interactive world model editor creates them. The tower is one exterior-group world model. It renders, collides and is walkable; it has no interior culling. Spec 6.4's "containment volumes and a portal per opening" is left to the user in the editor and listed in the review packet.
- **World models have no draw distance limit**; mesh entities stop at 256 m; foliage instances at the `ViewDistance` cvar (default 600 m). Trees, bushes, flowers, wheat and small rocks are therefore spawned as `Foliage`.
- **The demo map's bridge is a ruin** (pieces tilted up to 47°). The bridge here is assembled intact from the kit's pieces.

## Global Constraints

- Worktree `D:/mmo-falwyn-expansion`, branch `feature/falwyn-expansion`, data branch of the same name. Never push. Nothing is written into `Worlds/Development` (map 0).
- `$EDIT` = `D:\mmo-falwyn-expansion\bin\Release\mmo_edit.exe`, working directory its folder. Python: `py -3.14`.
- One-off scripts go to `D:\tmp\dream_import\plan2\`. No new Python is committed.
- New PCG data goes under `data/client/Editor/Pcg/Biomes/FalwynForest/{Controls,Graphs,Sections}`. Existing controls, graphs and sections are not edited (world 2's `FalwynValley` instances depend on them).
- Test site: world 2 (`Worlds/Collision/Collision.hwld`), the plateau at x 870..1060, z 2700..3200 (heights 69–77 m), outside every existing graph instance. The existing instances `54f16e831be4eb82` and `05143037980a1481` and their controls are not touched; after every rebuild `git -C data/client status` must show no change to their records or to pages outside the test site.
- Scratch worlds and biomes used for trials are deleted before a commit.
- Any world save rewrites `Development.hwld`'s legacy table; this plan never opens that world.
- No change to `src/`. If a block cannot be built from existing nodes, stop and report with alternatives.
- Section paint uses only layers 0–2 of the default Falwyn material (grass, churned dirt, dirt); layer 3 is the slot farmland and the lake's rock variant replace.
- Engine code style and commit attribution follow `CLAUDE.md`.

## Review Focus

1. **A rebuild is not deterministic or touches foreign pages.** Expected: a second `--pcg-rebuild` leaves `git status` clean; nothing outside the test site changes. Check: Task 7.
2. **The player cannot walk into the tower or up its stairs.** Expected: a nav path from the bridge's shore end to the top floor. Check: Task 5 (nav query on a scratch world).
3. **The island is under water or has a moat-like ring at its foot.** Expected: island top 3–4 m above the lake level, shore sloping into the water. Check: Task 3 pictures and height samples.
4. **Wheat or trees pop at 256 m.** Expected: they are foliage. Check: Task 7 asserts the placement kinds in the eval output.
5. **Section runs come out broken at corners or gaps appear in the shore ring.** Expected: a closed ring without holes wider than 4 m. Check: Task 2 and 7 pictures from above.

---

### Task 1: Control types and the forest palette

**Files (data/client/Editor/Pcg/Biomes/FalwynForest):**
- Create: `Controls/TowerForest.hctl`, `Controls/WheatField.hctl`, `Controls/Island.hctl`, `Controls/TowerLake.hctl`, `Controls/CliffEdge.hctl`, `Controls/RuinLine.hctl`
- Create: `D:\tmp\dream_import\plan2\write_controls.py`, `test_controls.py`

**Interfaces — produces these control types (JSON, `"version": 1`, modelled on `ForestArea.hctl` and `Field.hctl`):**

| File | shape | defaultTags | Properties (name, type, default, min..max) |
|---|---|---|---|
| `TowerForest.hctl` | closedLoop | `towerforest` | `density` float 0.5 0..1; `minSpacing` float 7 0..100 |
| `WheatField.hctl` | rectangle | `exclusion`, `field`, `wheat` | `section` asset `Editor/Pcg/Biomes/FalwynForest/Sections/WheatEdge.hsec`; `tileMaterial` asset `Models/Terrain/Briarwatch_Farmland_Plowed.hmi`; `texture` asset `Textures/Tilesets/T_Field_Plowed_C.htex`; `falloff` float 1.5 0..20; `wheatSpacing` float 0.9 0.3..5 |
| `Island.hctl` | point | `exclusion`, `island` | `section` asset `.../Sections/Island.hsec` |
| `TowerLake.hctl` | closedLoop | `exclusion`, `water`, `towerlake` | `level` float 1 -1000..1000; `section` asset `.../Sections/LakeShore.hsec` |
| `CliffEdge.hctl` | openSpline | `cliffedge` | `section` asset `.../Sections/CliffStep5.hsec` |
| `RuinLine.hctl` | openSpline | `ruin` | `section` asset `.../Sections/RuinWall.hsec` |

`WheatField` carries the tag `field` so the existing road/valley exclusion logic treats it like a `Field`.

- [ ] **Step 1: Write `test_controls.py`** — loads each file as JSON and asserts shape, tags and property names/defaults from the table; asserts that every `asset` default that is not a `.hsec` exists under `data/client`.
- [ ] **Step 2: Run it; expect FAIL** (files missing).
- [ ] **Step 3: Write the six files with `write_controls.py`.**
- [ ] **Step 4: Run the test; expect PASS.** Then check that the editor accepts them: `$EDIT --pcg-new-control Worlds/PcgScratch/PcgScratch.hwld --type Editor/Pcg/Biomes/FalwynForest/Controls/TowerForest.hctl --points 900,2750;960,2750;960,2800;900,2800` on a scratch copy of world 2 (`Worlds/PcgScratch`, copied from `Worlds/Collision`, deleted again in Task 7). Expected: exit 0 and a new `.hpcgc` whose `typePath` names the control.
- [ ] **Step 5: Commit** (data): `Add tower-lake control types to the Falwyn Forest biome`.

---

### Task 2: Sections for shore, cliffs, ruins and the wheat fence

**Files (data/client/Editor/Pcg/Biomes/FalwynForest/Sections):**
- Create: section worlds and baked assets `LakeShore`, `CliffStep5`, `CliffStep10`, `RuinWall`, `WheatEdge` (each `<Name>/<Name>.hwld`, `<Name>/<Name>.hsecdef`, data folder, and `<Name>.hsec`)
- Create: `D:\tmp\dream_import\plan2\section_<name>.py` (one per section), `section_lib.py` (shared: entity and foliage writing through worldkit's `wobj_bytes`, `write_hfol`; heights through `terrain_tool import`)

**Interfaces — each section's definition (`.hsecdef` keys `length`, `halfWidth`, `sideFalloff`; local +X points away from the floor side, local Z along the path):**

| Section | length | halfWidth | sideFalloff | Height | Content |
|---|---|---|---|---|---|
| `LakeShore` | 24 | 5 | 3 | flat (laid with `keepGround`) | Floor side = water. Rules: `SM_RockLarge_01/02` keep 0.35, `SM_RockMedium_01/02` keep 0.6, `SM_RockSmall_01..03` keep 0.8, `SM_Pebbles_*` keep 0.9, all with position jitter 1.5, yaw jitter 180, scale jitter 0.25, swap groups within each size class. Paint: dirt (layer 2) under the rocks. Two straight variants. |
| `CliffStep5` | 20 | 8 | 6 | floor side at 0, far side at +5 m, the step over 3 m of width | Cliff pieces (`SM_Cliff_01..08`) standing in the face, sunk 1 m, overlapping so no terrain shows through; rules keep 1.0 with swap groups and yaw jitter 8. `SM_Bush_*` on the upper rim keep 0.5. Three straight variants, one `innerCorner`, one `outerCorner`. |
| `CliffStep10` | 20 | 9 | 6 | as above with +10 m, cliffs scaled 1.6 | as above |
| `RuinWall` | 16 | 3 | 2 | flat (`keepGround`) | A run `Wall` of `SM_Wall_Ruin_01..03` and `SM_Wall_Modular_01/02` end to end; rules: `SM_Floor_01..03` keep 0.4, `SM_Brick_01` keep 0.7 jitter 2, `SM_Vines_*` on the wall keep 0.4 (heightAboveTerrain so they hang from the wall top). Three variants with different piece orders. |
| `WheatEdge` | 20 | 2 | 1 | flat (`keepGround`) | A run `Fence` of `SM_Fence_01..06` at local x +1, as `FieldEdge` does; rule: `SM_Bush_02`, `SM_Flower*` keep 0.5 outside the fence. Straight variant and `innerCorner` variant. |

All section entities are kind `mesh` (entities). Rocks and cliffs are structural; they stay entities.

- [ ] **Step 1: Read `FieldEdge.hsecdef`, `ValleyWall.hsecdef` and one entity file of each** to copy their exact JSON shape (rule fields `keepChance`, `positionJitter`, `yawJitterDeg`, `scaleJitter`, `swapGroup`; `runs` with member entity ids; `variants` with `originX` and kind).
- [ ] **Step 2: Create the section worlds:** `$EDIT --new-section <Name> --folder Editor/Pcg/Biomes/FalwynForest/Sections` for the five names. Expected: exit 0, each with a 2×2 page world.
- [ ] **Step 3: Write `section_lib.py` and the five scripts.** Each writes the variants' entities at `originX` multiples of 100 m, the heights for the cliff steps (a heightmap PNG per section world imported with `terrain_tool import`), and the `.hsecdef`. Mesh footprints come from `D:\tmp\dream_import\out\bounds.json`.
- [ ] **Step 4: Bake:** `$EDIT --bake-section <world.hwld>` for each. Expected: exit 0 and a `.hsec` next to each section folder.
- [ ] **Step 5: Look at each section world** with `$EDIT --capture-view` (one oblique view per variant, one from straight above). Expected: cliffs form a closed face without terrain gaps; the wall and fence runs are continuous; rocks do not float. Fix the script and re-bake until true.
- [ ] **Step 6: Commit** (data): `Add shore, cliff, ruin and wheat-fence sections`.

---

### Task 3: The island section

**Files:**
- Create: `Sections/Island/…` and `Sections/Island.hsec`
- Create: `D:\tmp\dream_import\plan2\section_island.py`

**Interfaces:**
- Produces `Island.hsec`: length 44, halfWidth 22, sideFalloff 0. An irregular mound: a flat top of about 26 × 30 m at **+4.5 m above the section's zero line**, sides falling to **−6 m** at the footprint edge over 8–10 m, so that with the zero line at the lake level the foot is under water everywhere. Laid by `StampSectionAtPoints` with `anchor` centre, height mode `followSpline` (the control point's y is the lake level). No entities except 6–10 shore rocks on the slope. Paint: grass on top, dirt on the slope.
- Consumed by Task 6's graph through the `Island` control's `section` property, with `stackOrder` 20 (the lake's `WaterArea` runs at 0).

- [ ] **Step 1: Write the height check first** (`check_island.py`): after the Task 7 test build it samples the terrain at the island control's position and at 8 points on a 13 m circle and on a 24 m circle. Expected: centre and 13 m ring between level+3 and level+5; 24 m ring below level−1. It fails now (no build).
- [ ] **Step 2: Create, fill, bake** as in Task 2 (`--new-section Island`, heightmap via `terrain_tool import`, `--bake-section`).
- [ ] **Step 3: Check how a point control's y is set.** `--pcg-new-control` takes heights from the terrain; the island's zero line must be the lake level instead. Read `StampSectionAtPoints` in `src/shared/pcg/graph/nodes_section.cpp` for the height the stamp uses. If it uses the point's y, Task 6 copies the lake's `level` onto the island points with `CopyAttributesFromControl` + `AttributeMath`, as the Waterfall chain does (`FalwynValley.hpcgg` nodes 22–25); write down which attribute the stamp reads.
- [ ] **Step 4: Commit** (data): `Add the island section`.

---

### Task 4: Tower, bridge and floating island as world models

**Files:**
- Create (data/client): `Models/Dreamscape/Tower/MageTower.hwmo`, `Models/Dreamscape/Structures/TowerLakeBridge.hwmo`, `Models/Dreamscape/Stones/FloatingIsland.hwmo`
- Create (repo): `data/world/kits/mage_tower.json` (the furniture kit job, like `data/world/kits/oakenshire_inn.json`)
- Create (data/client): `Models/Dreamscape/Tower/MageTower_Furniture.hkit`
- Create: `D:\tmp\dream_import\plan2\build_tower.py`, `build_bridge.py`, `test_tower_job.py`

**Interfaces:**
- Job format: `$EDIT --apply-prop-kit <job.json>` with `worldModel {path, name, props[]}`; each prop `{mesh, name, position [x,y,z], rotation [w,x,y,z], scale}`. Read [docs/world-model-prop-kits.md](../../world-model-prop-kits.md) lines 52–128 for the full schema.
- Unreal → engine for placements: position `0.01 * (x, z, y)`, rotation quaternion `(w, -x, -z, -y)`, scale `(sx, sz, sy)`.
- **Tower source:** the 22 module placements of the demo map at Unreal (523.0, 435.8) m in `D:\tmp\dream_import\demomap.json` (components whose mesh is under `Meshes/Tower/` within 12 m of that axis; they span z −115.6 .. −56.6 m). The tower's local origin is the centre of `SM_Tower_Base` at its ground contact, so local y = 0 is the ground floor.
- **Furniture source:** demo components under `Meshes/Props/` within 9 m of the tower axis and between the tower's bottom and top; they go into the kit, not the world model. Candles are placed without flames.
- **Bridge:** local origin at the shore end, deck surface at local y = 0, running along local −Z for 84 m. Six `SM_Bridge_01` spans (each 14.0 m along its length; 15.2 m tall, so the pillars reach 15 m below the deck) in a straight line, with `SM_Bridge_03`/`04` deck pieces as the two end ramps down to y = −1.5.
- `MageTower.hwmo` produces: door position and facing in local space, written to `D:\tmp\dream_import\plan2\tower_facts.json` (`{"door": [x,y,z], "doorYaw": deg, "radius": m, "height": m, "floors": [y...]}`) for plan 3.

- [ ] **Step 1: Write `test_tower_job.py`** — asserts on the generated job JSON: 22 tower props; every mesh path exists as `.hmsh`; `SM_Tower_Base` at local (0, 0±0.5, 0); the highest prop's y between 55 and 62; five `SM_StairsInterior_01`; the bridge job has six `SM_Bridge_01` whose z positions are 14.0 m apart within 0.05; the furniture kit has at least 20 props and none of class tower.
- [ ] **Step 2: Run; expect FAIL.**
- [ ] **Step 3: Write `build_tower.py` and `build_bridge.py`**, generate the jobs; run the test; expect PASS.
- [ ] **Step 4: Make the stairs walkable:** `$EDIT --stairs-to-ramp Models/Dreamscape/Tower/SM_StairsInterior_01.hmsh`. Expected: exit 0. If it refuses (collision recipe), report it in the ledger and keep the stepped collision.
- [ ] **Step 5: Apply the jobs:** `$EDIT --apply-prop-kit <job>` for tower, bridge, floating island (single mesh `SM_FloatingIsland`) and the furniture kit. Expected: exit 0 each; three `.hwmo` and one `.hkit` exist.
- [ ] **Step 6: Look at them** in a throwaway world (flat page copied as in plan 1's showcase, the three world models placed with a `place[]` job, the kit assigned to the tower): capture the tower from four sides and from 300 m, the interior of each floor looking at the stairs, the bridge from the side and along the deck. Expected: no gaps between tower rings, floors meet the stairs, windows sit in their openings, the deck is continuous. Module rotations in the demo are deliberate (each ring is turned); do not "tidy" them.

---

### Task 5: Tower walkability

**Files:**
- Create: `D:\tmp\dream_import\plan2\check_tower_nav.py`

- [ ] **Step 1: Write the check** — in the throwaway world of Task 4 (bridge placed so its far end meets the tower door), build a navmesh for the page with `nav_builder` and query a path with `nav_query` (or `tools/world/worldkit/nav.py`) from the bridge's shore end to a point on the top floor (`tower_facts.json` floors[-1]). Expected: a path exists and its length is below 400 m.
- [ ] **Step 2: Run it.** If no path: find where it breaks (door threshold, a stair landing, a floor opening) with `--capture-view --collision 30` and fix the cause in the job (piece offset) or the stairs' collision; record what was changed. A break that needs geometry the kit does not have (a missing landing) is reported, not papered over.
- [ ] **Step 3: Remove the throwaway world. Commit** (data + repo): `Add the mage tower, its bridge, furniture kit and the floating island as world models`.

---

### Task 6: The `TowerLake` region graph

**Files:**
- Create: `data/client/Editor/Pcg/Biomes/FalwynForest/Graphs/TowerLake.hpcgg`
- Create: `D:\tmp\dream_import\plan2\write_graph.py`, `test_graph.py`

**Interfaces — graph parameters:** `minSpacing` float 7; `hillAmplitude` float 6. **Chains (node types from the registry; ids are the builder's):**

| Chain | Nodes |
|---|---|
| Relief | `GetRegion` → `TerrainNoise` (amplitude `$hillAmplitude`), `stackOrder` −10 |
| Lake | `GetControls` tags `towerlake` → `WaterArea` (depth 6, shoreWidth 10, level from the control), `stackOrder` 0; the same controls → `LaySectionAlongLoop` (`sectionAttribute` section, `floorInside` true, heightMode `keepGround`) for the shore ring; → `PaintSplat` with `tileMaterial` `Models/Terrain/Falwyn_LakeRock.hmi` (Task 6 Step 3) |
| Island | `GetControls` tags `island` → level copy (per Task 3 Step 3) → `StampSectionAtPoints` (`sectionAttribute` section, anchor centre), `stackOrder` 20 |
| Cliffs | `GetControls` tags `cliffedge` → `LaySectionAlongSpline` (`sectionAttribute` section, heightMode `followGround`), `stackOrder` 5 |
| Ruins | `GetControls` tags `ruin` → `LaySectionAlongSpline` (`keepGround`); Exclude ← exclusions |
| Roads | `GetControls` tags `road` → `LaySectionAlongSpline` (`Editor/Pcg/Sections/TestRoad.hsec`, `smoothedGround`); Exclude ← exclusions minus road, field, water |
| Rivers | `GetControls` tags `river` → `River` (waterMargin 3) |
| Wheat fields | `GetControls` tags `wheat` → `PaintSplat` (texture and tileMaterial from the control) and `LaySectionAlongLoop` (`keepGround`, `floorInside`; Exclude ← exclusions minus field); the same controls → `SampleArea` (cellSize from `wheatSpacing`, jitter 1) → `TransformPoints` (upright, yaw 0..360, scale 0.85..1.15) → `SpawnMeshes` kind `Foliage`, collides false, meshes `SM_Wheat_01\|3;SM_Wheat_02\|3;SM_WheatGrass\|1` |
| Forest | `GetControls` tags `towerforest` → `SampleArea` (cellSize 2, jitter 1, `densityAttribute` density, `minSpacing` `$minSpacing`) → `Difference` (Subtract ← exclusions, roads, rivers, cliffs, ruins with clearance) → `SelfPrune` → `FilterByTerrain` (slope 0..28, `excludeUnderWater`) → `TransformPoints` (upright, yaw 0..360, uniform scale 0.8..1.25) → `SpawnMeshes` kind `Foliage`, collides true, meshes: the 13 `Models/Dreamscape/Trees/*` at weight 3 each, `Models/Trees/Tree_02.hmsh` and `Models/Trees/SM_Tree_05.hmsh` at weight 4 each (about one tree in six is an existing Falwyn tree) |
| Understorey | from the forest's pre-prune points: `DensityNoise` → `DensityFilter` → `SelfPrune` 2.5 → `SpawnMeshes` kind `Foliage`, collides false: `SM_Bush_01..07`, `SM_HazelBush_01..03` (collides true for these three via a second spawn node), `SM_Flower*`, `SM_LeafField_*`, `SM_Grass_*` |
| Meadow flowers | `GetControls` tags `towerforest` → `SampleArea` (cellSize 3) → `DistanceTo` (Target ← lake and wheat controls) → `FilterByAttribute` (distance ≤ 60) → `DensityNoise` → `SpawnMeshes` kind `Foliage`, collides false: `SM_FlowerField_*`, `SM_FlowerGroup_*`, `SM_FlowerTall_01` |

Mesh paths are the `.hmsh` assets under `Models/Dreamscape`.

- [ ] **Step 1: Write `test_graph.py`** — loads the `.hpcgg` and asserts: it is valid JSON with `version` 1; every node `type` is one of the registered types (list from `src/shared/pcg/graph/node_registry.cpp`); every link's nodes and pins exist; every mesh in a `meshes` setting exists on disk; every `.hsec` named exists; the three `SpawnMeshes` nodes for trees, wheat and understorey have `kind` `Foliage`; the `StampSectionAtPoints` node has `stackOrder` 20 and `WaterArea` 0.
- [ ] **Step 2: Run; expect FAIL.**
- [ ] **Step 3: Make the lake's tile material:** `Models/Terrain/Falwyn_LakeRock.hmi`, a copy of the default Falwyn tile material instance with layer 3 (`T_GrassTerrain_01_01`) replaced by a rock texture already in the engine (pick the one that sits best next to the Dreamscape rocks on a capture; `Textures/Dreamscape/Terrain/T_CliffBase_Tower_C.htex` is the candidate), made the way `Briarwatch_Farmland_Plowed.hmi` was (export it with `material_tool.py export-json`, change name and layer texture, `apply-json` to the new path).
- [ ] **Step 4: Write the graph with `write_graph.py`; run the test; expect PASS.**
- [ ] **Step 5: Validate in the editor:** create a graph instance on the scratch world and run `$EDIT --pcg-eval-graph Worlds/PcgScratch/PcgScratch.hwld --id <id> --out eval.json`. Expected: exit 0 (the graph validates and no node fails).
- [ ] **Step 6: Commit** (data): `Add the TowerLake region graph and the lake rock tile material`.

---

### Task 7: Test site in world 2

**Files:**
- Create (data/client): records under `Editor/Pcg/Worlds/Collision/` for one graph instance `TowerLakeTest` and its controls; the test site's terrain pages, entities and foliage change
- Create: `D:\tmp\dream_import\plan2\build_test_site.py`, `check_test_site.py`
- Output: `generated/world/review/tower-lake-blocks/` (gitignored)

**Interfaces — the test site** (world 2, all inside x 880..1050, z 2710..3190; the plateau's ground is about 72 m, so the lake level is set from a terrain sample at the lake centre minus 1.5 m):

| Control | Type | Where |
|---|---|---|
| region | graph instance `TowerLake`, `--set borderFade=15` | rectangle x 880..1050, z 2710..3190 |
| `TestForest` | TowerForest | the whole rectangle inset 10 m |
| `TestLake` | TowerLake | irregular loop of 10 points, about 70 × 60 m, centre (965, 2800) |
| `TestIsland` | Island | (968, 2803) |
| `TestCliff` | CliffEdge (`CliffStep5`) | open spline (900, 2900) → (960, 2925) → (1030, 2905) |
| `TestRuin` | RuinLine | (910, 2960) → (960, 2975) |
| `TestWheatA`, `TestWheatB` | WheatField | 40 × 30 m at (930, 3060) and (990, 3060), 12 m apart |
| `TestRoad` | Road | (900, 3170) → (965, 3110) → (965, 2845) (ends at the lake's south shore, passing between the fields) |

The tower, bridge and floating island world models are placed by hand placement (`place[]` job): tower on the island with its door facing north-east, bridge from the north shore to the door, floating island 25 m above the ruin line. An `Exclusion` loop of radius 12 m lies under the bridge's shore end.

- [ ] **Step 1: Write `check_test_site.py`** — from `--pcg-eval-graph` output and the built pages it asserts: tree, wheat and understorey placements exist and are kind `Foliage`; at least 150 trees and 1,500 wheat; no tree within the lake loop, the fields, 3 m of the road or the island; the island heights of Task 3's check; the shore ring has entities on every 8 m stretch of the lake outline; exactly the instance and control records of this task were added under `Editor/Pcg/Worlds/Collision/`.
- [ ] **Step 2: Run; expect FAIL.**
- [ ] **Step 3: Build the site on the scratch copy first** (`Worlds/PcgScratch`): `build_test_site.py` issues the `--pcg-new-control`, `--pcg-new-graph-instance`, `--pcg-rebuild` calls, then captures. Iterate on sections, densities and the graph there until the pictures hold up. Changes to sections or the graph go back through their own task's test.
- [ ] **Step 4: Build it for real** on `Worlds/Collision`, run the check; expect PASS.
- [ ] **Step 5: Determinism:** commit the data, run `$EDIT --pcg-rebuild Worlds/Collision/Collision.hwld --id <id>` again. Expected: `git -C data/client status --short` is empty.
- [ ] **Step 6: Ownership:** on the scratch copy, `--pcg-delete` the instance. Expected: the site's pages are byte-identical to world 2's pages before this task (compare with the commit before Step 4).
- [ ] **Step 7: Foreign content untouched:** `git -C data/client diff --stat <commit before Task 7>..HEAD -- Worlds/Collision Editor/Pcg/Worlds/Collision` lists only pages and page folders that intersect x 880..1050, z 2710..3190, and no existing record.
- [ ] **Step 8: Pictures** to `generated/world/review/tower-lake-blocks/`: from the road looking at the lake and tower; from the far shore; the island and bridge; along the cliff step; the ruin line; the wheat fields from eye height and from above; the whole site from above; and one from 450 m away showing the tower over the trees.
- [ ] **Step 9: Delete `Worlds/PcgScratch` and its PCG records. Commit** (data + gitlink): `Build the tower-lake test site in world 2`.

---

### Task 8: Review packet and hand-over

- [ ] **Step 1: Write `generated/world/review/tower-lake-blocks/README.md`:** what each block does and its picture; what differs from the spec (island as a stamped section, two cliff heights, tower without rooms and portals, intact bridge instead of the demo's ruin) and why; what looks weak; the numbers (trees, wheat, rebuild time); what the user would do in the editor (portals and interior flag for the tower); where the test site is in world 2 so the user can open it.
- [ ] **Step 2: Run the world tool tests** (`py -3.14 -m unittest discover -s tools/tests -p "test_world_*.py"`) and `pcg_tests` if a build exists. Expected: OK.
- [ ] **Step 3: Stop for the user.** Send the pictures and the README summary and ask for the verdict on the blocks. Plan 3 is written only after the answer.
