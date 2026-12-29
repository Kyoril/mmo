# Falwyn Expansion, Plan 3a: The Mountain's Shape — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The heights of the mountain-lake massif exist as one heightmap that satisfies the design's numbers, imported into a scratch world, with pictures for the user to judge the shape. Nothing is written to map 0.

**Architecture:** One layout file holds every position and height of the design. A scratch Python script builds the heightfield from it with `tools/terrain_gen/terrain_lib.py` (reference-guided mountain masses, carved gorge, path benches, shelves, ledges) and a test file checks the result against the design's rules on the heightfield itself, before any import. `terrain_tool` imports it into a throwaway world; `mmo_edit --capture-view` photographs it.

**Tech Stack:** Python 3.14 with numpy and `tools/terrain_gen` (read `.agents/skills/terrain-author/SKILL.md`, `references/pitfalls.md` and `references/example-layout-zone.py` first), `terrain_tool`, `mmo_edit --capture-view`.

**Spec:** [docs/superpowers/specs/2026-11-26-falwyn-bergsee-design.md](../specs/2026-11-26-falwyn-bergsee-design.md), sections 3–5 and 7. Read it first.

**This is plan 3a.** Plan 3b (import on map 0, PCG, world models, updrafts, Northroad, zone, atlas, bible, navmesh, minimaps) is written after the user's review that ends this plan.

## Global Constraints

- Worktree `D:/mmo-falwyn-expansion`, branch `feature/falwyn-expansion`. Never push. **Nothing is written under `Worlds/Development`** in this plan.
- Scripts and outputs live in `D:\tmp\dream_import\plan3\`. No Python is committed.
- Massif rectangle: pages 31–32 × 29–30, x −533.33..533.33, z −1600..−533.33. Heightmap 257 × 257 px, 4.1667 m per pixel; column → +X (east), row → +Z (south); pixel (0, 0) is world (−533.33, −1600).
- Height 0 exactly on all four borders.
- Glide rules: 4 : 1 glide ratio; one glide at most 119 m and 11.9 s; start cost 5 Vigor, 8 per second gliding, 4 per second in an updraft; updraft 8 m/s; Vigor refills on the ground only.
- Walkable: players up to 55°. "Unwalkable all round" means every cell-to-cell step leaving the place rises or falls at least 8 m per 4.17 m.
- The scratch world is deleted before any commit; the review packet goes to `generated/world/review/bergsee-shape/` (gitignored).
- `$EDIT` = `D:\mmo-falwyn-expansion\bin\Release\mmo_edit.exe`, `$TT` = `…\bin\Release\terrain_tool.exe`, Python = `py -3.14`.

## Review Focus

1. **A glider-only place has a walkable way off.** Expected: none. Check: Task 2's flood-fill test from the path over cells with slope under 55°.
2. **The main path needs a jump or exceeds 18°.** Expected: continuous bench. Check: Task 2's path slope test, and the same flood fill must reach the notch and both launch ledges.
3. **The mountain reads as cones or a wall.** Expected: ragged rim, spurs, saddles. Check: Task 3 previews, looked at, and Task 4 pictures.
4. **The lake would flood out through a low rim cell, or the Kessel floor is bumpy under the lake.** Expected: every cell on the lake outline's outside is above 69.5 m except at the notch. Check: Task 2.
5. **A landing shelf is too small to land on.** Expected: each shelf and island landing at least 10 × 10 m flat. Check: Task 2.

---

### Task 1: Pre-checks on map 0 (read-only)

**Files:**
- Create: `D:\tmp\dream_import\plan3\precheck.py`, output `precheck.json`

- [ ] **Step 1: Write and run `precheck.py`.** With worldkit (`tools/world/worldkit`, the snapshot or `WorldQuery`), for pages `31_29`, `32_29`, `31_30`, `32_30` of world `Development`: sample height, water depth and area id on a 16 m grid; list entity folders and foliage files of those pages; read the tile version from each file header (`REVM` chunk). For page `33_29`: sample the heights along its west edge (x = 533.4, z −1600..−1067, every 8 m).

Expected: all samples at height 0 (±0.01), no water, area id 0, no entity or foliage file for the four pages, `33_29`'s west edge at 0. Versions are recorded (the design expects `31_29` and `32_29` to be version 1).

- [ ] **Step 2: Decide.** Any non-zero sample, any content, or a non-zero edge: stop and report to the user. Otherwise write `precheck.json` with the facts; plan 3b's import cites it.

No commit.

---

### Task 2: Layout, heightfield and its tests

**Files:**
- Create: `D:\tmp\dream_import\plan3\layout.json`, `bergsee_heights.py`, `test_heights.py`
- Output: `bergsee.png` (16-bit), `bergsee.json` (import meta), `bergsee_heights.npy`

**Interfaces — `layout.json` is the single source of positions (world metres, heights in metres). First placement; the script may move points to make the tests pass, and then the file is the record:**

```json
{
  "kessel": {"centre": [60, -1050], "size": [260, 220], "floor": 70.0},
  "lake": {"level": 68.0, "bed": 62.0, "centre": [75, -1050], "size": [170, 140]},
  "island": {"centre": [20, -1055], "top": 71.5, "radius": 20},
  "rim": {"westhorn": {"at": [-120, -1080], "height": 145}, "north": {"heights": [125, 135]}, "east": 115, "southMax": 95},
  "notch": {"at": [110, -905], "height": 66.0},
  "gorge": {"line": [[110, -905], [125, -840], [150, -760], [175, -680], [180, -610]], "floor": [35, 5], "width": [30, 45]},
  "pond": {"at": [180, -600], "level": 3.0},
  "path": {"line": "polyline from [0, -560] up the west flank of the gorge to the notch, with 3-4 switchbacks",
           "width": 5.0, "maxSlopeDeg": 18.0, "bridges": [{"a": "west flank", "b": "east flank", "deck": 40.0, "span": 45},
                                                          {"a": "east flank", "b": "notch side", "deck": 62.0, "span": 35}]},
  "crestTrail": {"west": {"from": "lake shore", "to": [-95, -1045], "ledge": 120.0}, "north": {"to": "north ridge inner face", "ledge": 100.0}},
  "needle": {"at": [-185, -1045], "top": 90.0, "topRadius": 7},
  "floatingIslands": [{"at": "35 m from the north ledge's updraft", "height": 118}, {"height": 108}, {"height": 98}],
  "grotto": {"below": "bridge 1", "drop": 12.0, "offset": 20.0},
  "shelves": [{"name": "shelf1"}, {"name": "shelf2"}, {"name": "shelf3"}],
  "viewpoints": {"northroad": [0, -545], "notch": "at the notch looking north", "westLedge": "on the west ledge looking east"}
}
```

Strings above are the builder's to replace with coordinates; the numbers are binding unless a test forces a change, which is recorded.

**`bergsee_heights.py` produces** `heights` (257 × 257 float32, metres) and exposes `world_to_px(x, z)`, `height_at(x, z)` and `slope_deg` (per-cell maximum slope to the 8 neighbours).

- [ ] **Step 1: Write `test_heights.py`** (plain `unittest`; it loads `bergsee_heights.npy` and `layout.json`). Tests, with these assertions:

| Test | Asserts |
|---|---|
| `test_borders_zero` | every border pixel equals 0.0 |
| `test_kessel_floor` | within the lake outline grown by 15 m, excluding the island: heights between 61 and 71; lake bed cells (inside the outline shrunk by 12 m) between 61.5 and 63 |
| `test_lake_holds` | every cell 6–14 m outside the lake outline is at least 69.5 m, except within 20 m of the notch |
| `test_island` | cells within 9 m of the island centre between 71.0 and 72.0; water (below 67.7) on all 16 bearings between island and outline |
| `test_rim` | Westhorn peak within 143–148 m; north ridge maximum 125–137 m; east rim maximum 112–118 m; south rim (rim cells with z > −960) maximum ≤ 95 m; notch cell 65.5–66.5 m |
| `test_not_cones` | along the rim line, height range ≥ 45 m and at least 4 local maxima separated by saddles ≥ 8 m lower |
| `test_gorge` | along the gorge line the floor falls monotonically from 35 ± 2 to 5 ± 2; at every 20 m, both walls rise ≥ 15 m within 2 cells (steeper than 55°) |
| `test_path` | along the path polyline sampled every 4 m, each step's slope ≤ 18°, total climb ≥ 60 m, and the bench is ≥ 5 m wide (cells within 2.5 m of the line differ ≤ 0.6 m from it); the two bridge gaps are excluded and their end cells are at the deck heights ± 0.5 |
| `test_walk_reach` | flood fill over cells with slope < 55° from the path start, treating the two bridge spans as connected: reaches the notch, the lake shore, both launch ledges |
| `test_glider_only` | the same flood fill does **not** reach the Needle top, any shelf, or the grotto ledge |
| `test_needle` | top cells within 87–93 m, flat area ≥ 10 × 10 m; every ring cell at 2 cells beyond the top is ≥ 16 m lower |
| `test_landings` | each shelf and the grotto ledge has a flat area ≥ 10 × 10 m (range ≤ 0.8 m) |
| `test_glide_lines` | for each line in the table below: horizontal distance ≤ 100 m (≤ 40 m where the height step binds), arrival height = launch − distance / 4 ≥ target + 1.5, Vigor used = 5 + 8 × distance / 10 (plus 4 × climb / 8 for an updraft climb) ≤ 95 |

Glide lines to assert: west ledge (120) → Needle top; north ledge + updraft to 130 → island 1 (118) → island 2 (108) → island 3 (98) → Kessel floor; notch → shelf 1 → shelf 2 → shelf 3 → pond shore, each leg starting from the shelf's updraft top (shelf height + its column height, which the layout records); bridge 1 deck → grotto (drop 12, offset 20: assert only that a 5 m glide loss plus a free drop fits).

- [ ] **Step 2: Run; expect FAIL** (no heightfield).
- [ ] **Step 3: Write `bergsee_heights.py`.** Order of operations (the skill's rule: plateaus before water carves, feathered clamps):
  1. Mountain mass from blobs (`mountain_mass_ref` with the reference relief, applied multiplicatively) for west, north and east rim masses of different sizes; outer falloff to 0 at the border through `radial_falloff`-style masks, not a rectangle.
  2. Kessel: stamp the floor plateau, then the lake basin to the bed level with a feathered anti-flood rim.
  3. Notch and gorge: carve with `carve_channel` along the gorge line in two passes (wide vale, then channel), floor profile from the layout.
  4. Needle: a separate narrow stamp with a flat top and walls of ≥ 8 m per cell; a 20 m gap of low ground between it and the rim.
  5. Path and crest trail: `flatten_along` benches with the layout's slopes; shelves and ledges as small plateaus cut into the walls.
  6. Foothills and knolls (`scatter_knolls`), light erosion (`thermal_erode`) everywhere except benches, shelves, ledges and the Needle's top.
  7. Force the border to 0; quantise as `save_zone` does (16-bit, minY −1, maxY 160).
- [ ] **Step 4: Iterate until the tests pass.** Change the layout file when a number must move, and note each change with its reason at the top of `layout.json` under `"changes"`.

No repository commit.

---

### Task 3: Previews, looked at

**Files:**
- Output: `D:\tmp\dream_import\plan3\preview\*.png`

- [ ] **Step 1: Shaded relief with 10 m contours** (`tools/terrain_gen/preview.py bergsee.png --contours 10`) and a second image with the layout drawn on it: path, trail, bridges, shelves, ledges, Needle, lake outline, glide lines with their distances.
- [ ] **Step 2: A slope map** (green under 28°, yellow to 45°, orange to 55°, red above) and three section profiles: south–north through the notch and the tower; west–east through the Westhorn, the island and the east rim; along the path.
- [ ] **Step 3: Look at all of them.** Against the anti-goals: no even cones, no ring, no straight wall; the rim has spurs and saddles; the gorge reads as cut by water; the path is findable. Go back to Task 2 for what fails, keeping the tests green.

---

### Task 4: Scratch world and pictures

**Files:**
- Create: `D:\tmp\dream_import\plan3\scratch_world.py`
- Output: `generated/world/review/bergsee-shape/` (gitignored)

- [ ] **Step 1: Build the scratch world** `Worlds/BergseeScratch`: a minimal `.hwld` (copy of `Worlds/Test/Test.hwld`), import the heightmap with `$TT import --data data/client --heightmap bergsee.png --meta bergsee.json` (meta: world `BergseeScratch`, pageRect 31,29–32,30, material `Models/FalwynPlains_Terrain_Inst.hmi`, no water level). Then `$TT export` the four pages and assert the round trip differs from `bergsee_heights.npy` by less than 0.02 m everywhere.
- [ ] **Step 2: Stand-ins for scale:** place `MageTower.hwmo` on the island (base at the island top − 0.15), three `FloatingIsland.hwmo` at the layout's positions, and the plan 2 bridge between the lake's north shore and the tower door, with a `--apply-prop-kit` `place[]` job. No PCG, no water.
- [ ] **Step 3: Capture** at 1600 × 900: from the Northroad viewpoint at (0, −545) looking north (does the tower show over the south rim?); from the pond up the gorge; from bridge 1's west end along the span line; from the notch into the Kessel; from the west ledge towards the Needle and towards the tower; from the north ledge over the lake; from the Needle top back to the rim; two aerial obliques (from the south-east and the north-west); one straight down.
- [ ] **Step 4: Look at every picture.** Fix what the shape gets wrong in Task 2 and repeat from Task 2 Step 4.
- [ ] **Step 5: Delete `Worlds/BergseeScratch`.** `git -C data/client status --short` is empty.

---

### Task 5: Review packet and hand-over

- [ ] **Step 1: Write `generated/world/review/bergsee-shape/README.md`:** the previews and pictures; the layout's final numbers against the design's (a table of every changed number with the reason); the glide table with distances, height loss and Vigor per line; the pre-check result for the old-format pages; what looks weak; what plan 3b will add on top (water, forest, cliffs, bridges, updrafts).
- [ ] **Step 2: Stop for the user.** Send the pictures and the summary. Ask whether the shape is right. Plan 3b is written only after the answer.
