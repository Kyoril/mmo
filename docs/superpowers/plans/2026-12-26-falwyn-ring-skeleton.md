# Falwyn Ring Skeleton Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The land around Falwyn Forest (five regions, border strips, about 14 km²) is walkable, watered, connected by roads and grown with each region's own plants, without quests, creatures or buildings.

**Architecture:** One generator reads `plan.json` and today's terrain and writes a height offset, tile materials and paint, which `terrain_tool import` adds to the pages. Everything after that is PCG on top: rivers and lakes (`Rivers`), roads and paths (`Trails`), and one new woodland graph whose areas and densities come from controls. What people made (bridges, signposts) is placed by hand from lists that give a reason for every object. Each step can be run again from an untouched copy of the data.

**Tech Stack:** Python 3.14 (numpy, scipy, Pillow), `terrain_tool`, `mmo_edit` jobs, PCG graphs (`.hpcgg`), Blender 5.2 (background), `nav_builder`, unittest.

**Spec:** `docs/superpowers/specs/2026-12-26-falwyn-ring-design.md`, coordinates in `docs/superpowers/specs/falwyn-ring/plan.json`. Section numbers below refer to it.

**Execution:** native, in one session, on the user's word of 2026-12-26 ("Ja bau mal"). The user looks at three points: after task 4, after task 7 and after task 10.

## Global Constraints

- Work in `E:/mmo-falwyn-ring` on `feature/falwyn-ring`. The probe works in `E:/mmo-falwyn-ring-probe` only. Generators live in `H:/mmo/artifacts/falwyn-ring-kit/` (not in git, never in `tools/`).
- Protected ground does not change: the core with its paths, the farms with fields and fences, the Bergsee massif with gorge and path. Haven, Oakenshire, Briarwatch, the abbey stay as they are. The existing 17 graph instances keep their ids, areas and content.
- Slopes: roads at most 15 %, paths at most 25 %, new ones only. Lines may leave `plan.json` by at most 60 m. No road or path runs through water except at fords.
- All new water flows into existing water or the sea. New lakes lie at −0.5.
- No lead tree of one region is a lead tree in another. Each kind has at least three shapes. Trees have detail levels that neither pop nor look broken.
- Every man-made object has one sentence saying who put it there and why. No sentence, no object. No model stands in for something it was not made for. PCG scatters only what grows or lies there by itself, in groups with calm ground between.
- Frame time at each region's measuring points at most 10 % above the reference near Haven, at least five alternating rounds in one session.
- If the navigation data of the whole ring extrapolates to more than 60 MB, `feature/nav-pages-on-demand` (its own project) lands before the skeleton does.
- Bare heights are never shown to the user as a result. Nothing goes to develop before the user's final walk.
- Names are working titles. Regions become child zones of Falwyn Forest with names in all languages.

## Review Focus

- A player walks along the seam between two regions or two PCG areas: no step in the ground, no line in the paint, no row of missing or doubled trees. (Tasks 5, 7)
- A player follows an existing path out of the core (outpost road, North Path, Haven's West Gate, South Gate, South Bridge): the new road takes over without a gap or a ledge. (Task 6)
- Creatures and quest objects near the edge of the core stand where they stood, on the ground, and can be reached. (Task 5)
- A player rides from Haven to the farthest place without stopping: no new hitches, and trees are there before the player is. (Task 9)
- A server restart with 200 players in the ring: memory stays inside the budget of section 10. (Tasks 1, 9)

---

## Files

| File | Responsibility |
|---|---|
| `H:/mmo/artifacts/falwyn-ring-kit/ring.py` | Loads `plan.json`, curves, distance fields, region weights. No writing |
| `.../heights.py` | Target heights, protected mask, road profiles, writes the offset PNG for `terrain_tool` |
| `.../ground.py` | Tile material and paint per region |
| `.../controls.py` | Creates PCG controls and graph instances through `mmo_edit`, keeps their ids in `instances.json` |
| `.../trees/*.py` | One Blender script per kind of plant |
| `.../look.py`, `.../bench.py` | Pictures of fixed viewpoints; alternating frame times |
| `data/client/Editor/Pcg/Biomes/FalwynRing/` | Controls `Woodland`, `PlotClear`; graph `RingWoodland`; brook templates |
| `data/client/Models/FalwynRing/<Region>/` | New plants |
| `data/client/Models/Terrain/Ring_<Region>.hmi` | Ground material per region |
| `docs/falwyn-ring.md` | Guide: areas, seeds, materials, how to rebuild |
| `tools/tests/test_falwyn_ring_data.py` | The data test of section 12 |

---

### Task 1: Technique probe (thrown away)

**Files:** everything in `E:/mmo-falwyn-ring-probe`; create `docs/superpowers/specs/falwyn-ring/probe.md`.

**Site:** pages `28_33` to `29_34`, square x −1750 to −1250, z 750 to 1250: the crossroads, the Kornbach and the way up to the mills. It holds a road, a country road, a path, a brook, slopes, fields and wood in 500 × 500 m.

**Produces:** numbers for tasks 5 to 9: seconds and entities per km², nav bytes per page with trees that collide, frame times against Haven, and the cut of the PCG areas.

- [ ] **Step 1:** Heights for the four pages with `heights.py` (long swells of 6 to 14 m, wavelength 250 to 500 m, the crossroads on a shoulder, the brook in a hollow, road profile below 15 %), offset 0 at the outer border. Check: `terrain_tool export` shows the target within 0.05 m; the steepest road segment is printed.
- [ ] **Step 2:** Brook with `RiverCourse` and `StonyBrook`; roads and path with `Trail` in three widths (king 4.5, country 3.2, path 1.4 m half width). Check: no water on the road, brook continuous in the picture from above.
- [ ] **Step 3:** One wheat field and one hedge line with the farm kit, wood with a `DensityNoise` graph in three states (edge, grove, dense). Check: pictures from the road, from the hill and from above.
- [ ] **Step 4:** Measure: time of each job; `nav_builder` size of the four pages with and without colliding trees; `mmo_edit --capture-view --grass --foliage-lods --prepass --fog --frames 120 --size 2560x1440` with the views reference (Haven road −640/700 looking south), crossroads, hill, inside the wood, in five alternating rounds.
- [ ] **Step 5:** Decide and write into `probe.md`: size of a PCG area, trees with or without collision for the server's navigation, king's road as trail or section, nav extrapolation (rate per page × 79 and × 103), what must change in the engine if a limit is missed. Commit `docs: Falwyn ring technique probe`.

### Task 2: Bergsee papers

**Files:** from `feature/falwyn-expansion`: `docs/superpowers/specs/2026-11-26-falwyn-*.md`, the four plans `2026-11-2*-falwyn-expansion-*.md`, `docs/world/bible.md` (14 lines), the Bergsee entries of `data/world/atlas/map_0.json`, `data/world/kits/mage_tower.json`, `data/world/props/*`, `tools/world/asset_tags.json`, `e2e/scenarios/bergsee_glides.lua`.

- [ ] **Step 1:** Take over documents and data files by path; merge atlas, bible and tags by hand on top of develop's state. The scenario goes to `e2e/playtests/` (a gliding route is not a gate matter). Leave the uncommitted change in `D:/mmo-falwyn-expansion` where it is and name it in the final report.
- [ ] **Step 2:** `python -m unittest tools.tests.test_world_atlas` and `python tools/world/lint.py --map 0`: green, no new errors.
- [ ] **Step 3:** Commit `docs: the Bergsee's design, plans, atlas entries and playtest from the old expansion branch`.

### Task 3: Data test

**Files:** create `tools/tests/test_falwyn_ring_data.py`.

**Interfaces (consumes):** `worldkit.snapshot.load_snapshot("Development")`, `plan.json`. Skips when the submodules are missing, and skips the ring checks while no page carries a `Ring_` material.

- [ ] **Step 1:** Write the tests and see them fail against a snapshot with a deliberately broken road (fixture in the test):

```python
def test_roads_and_paths_keep_their_grade(self):      # 0.15 roads, 0.25 paths, measured over 8 m along the painted course
def test_no_road_or_path_under_water(self):           # except within 25 m of a point listed in plan.json "fords"
def test_ground_is_continuous(self):                  # shared rows of neighbouring pages are equal; no step above 1.5 m between vertices outside "cliffs"
def test_protected_ground_is_unchanged(self):         # SHA-256 of the heights inside the core polygon equals the value stored in the test
def test_every_place_has_a_level_clearing(self):      # radius from plan.json "plots": slope at most 6 degrees, no tree inside
def test_every_place_is_in_the_atlas(self):           # status placeholder, areaId of its region, purpose, level band, conflict
```

- [ ] **Step 2:** Add `fords`, `cliffs`, `plots` (radius per place: 25 m for a camp up to 70 m for the academy) and `core` (the protected polygon) to `plan.json`.
- [ ] **Step 3:** Commit `test: the Falwyn ring's roads, water, ground and places`.

### Task 4: Lead plants

**Files:** `data/client/Models/FalwynRing/{Nordwald,Kornland,Seenland,Silberhain,Windschatten}/`, scripts in the kit.

Sizes in metres, triangles for the full model, each with LOD1 and LOD2 from `mmo_edit --build-foliage-lods`:

| Kind | Shapes | Height | Triangles |
|---|---|---|---|
| Old spruce | 3 | 20–28 | ≤ 3500 |
| Young spruce | 2 | 4–8 | ≤ 1200 |
| Old oak | 2 (with the existing oaks: 3) | 14–18 | ≤ 4500 |
| Poplar | 3 | 16–22 | ≤ 2500 |
| Hedge piece, 4 m, end piece, gap | 4 | 1.6–2.4 | ≤ 900 |
| Willow | 3 | 9–13 | ≤ 4000 |
| Alder | 3 | 10–14 | ≤ 3000 |
| Birch, group of birches | 3 + 1 | 12–17 | ≤ 2800 |
| Wind-bent pine | 3 | 8–14 | ≤ 2800 |
| Heather, dry grass, dry shrub | 3 each | 0.3–1.2 | ≤ 250 |

- [ ] **Step 1:** One spruce, next to an existing tree in the game (`--capture-view`, day and evening). Judge silhouette, colour, leaf size, trunk against the old tree. Change until both look like one hand made them.
- [ ] **Step 2:** The rest of the row, one sheet per region with all shapes side by side and an existing tree for scale.
- [ ] **Step 3:** Detail levels: pictures just before and behind each switch distance; trunk collision with `--build-collision`, cylinder only.
- [ ] **Step 4:** Tags in `tools/world/asset_tags.json`; commit data, then the pointer: `feat: lead plants of the Falwyn ring`.
- [ ] **Step 5: The user looks** at the sheets. Pictures in the game, no renders. Go on with task 5 meanwhile; plants can be exchanged without rebuilding heights.

### Task 5: Heights and water

**Files:** `heights.py`, terrain pages 26 to 37 × 27 to 37, `Rivers/Templates/*` copies for the ring.

- [ ] **Step 1:** Target heights by region (section 5): swells for the Kornland, ridges towards the massif for the Nordwald, flat land with basins for the Seenland, soft hills for the Silberhain, steps and backs for the Windschatten, the range between core and east with both passages. Regions blend over 120 m along a wandering line. Rough forms from noise bent by domain warping, never the same amplitude everywhere.
- [ ] **Step 2:** Road profiles are solved before the import: heights along each course smoothed until the grade is below 13 % (roads) or 22 % (paths), then blended 12 to 25 m into the land, cut and fill balanced. Plots are levelled the same way.
- [ ] **Step 3:** The three hard edges of section 11 disappear: rise to the old ground over 60 to 150 m outside the protected polygon.
- [ ] **Step 4:** Import with `applyAsDelta`; build the eight waters and two lakes as graph instances `Ring Waters North/West/South`. Mouths join existing water as in `docs/pcg-rivers.md`.
- [ ] **Step 5:** Tests of task 3 for continuity and protected ground: green. `tools/world/lint.py --map 0`: no new errors. Pictures from above of every mouth and every old edge.
- [ ] **Step 6:** One data commit for heights and water together.

### Task 6: Ground, roads, places, bridges, signposts

- [ ] **Step 1:** `Ring_<Region>.hmi` with the shared grass on layer 0 and the shared path on layer 1, so that no texture changes its layer at a border; each with its own plant list. Region paint in patches along slope, moisture and height.
- [ ] **Step 2:** Roads and paths as `Trail` controls, one graph instance per road, borders 15 m away from the course. New ends start on the centre line of the existing ones.
- [ ] **Step 3:** Placement list `data/world/props/falwyn_ring_roads.json` with `reason` for each bridge and signpost. Models: signpost with painted arms (ear, anchor, tower, axe, hammer), milestone, border stone, timber bridge in two lengths. Signposts stand only where two named ways meet.
- [ ] **Step 4:** Tests of task 3 for grade, water and clearings: green. Walk each of the 25 places from Haven with `nav_query` on a scratch mesh.
- [ ] **Step 5:** Commit data and list.

### Task 7: Woodland and meadows

- [ ] **Step 1:** Graph `RingWoodland`: groves from `DensityNoise`, layered by control tags `ringDense`, `ringGrove`, `ringOpen`; edges get smaller trees and shrubs; `Difference` against roads, water, plots. The mesh list comes from the control, so one graph serves all regions.
- [ ] **Step 2:** One piece first: 600 × 600 m at the seam of Nordwald and Kornland, with a road through it. Frame times and pictures. **The user looks.**
- [ ] **Step 3:** All regions and strips, area by area as decided in `probe.md`. Calm land stays calm: at least a third of each region open.
- [ ] **Step 4:** By hand: single trees and rocks at the viewpoints after each larger bend (list with coordinates and what one should see).
- [ ] **Step 5:** Commit per region.

### Task 8: Zones, light, map, atlas

- [ ] **Step 1:** Five child zones of Falwyn Forest with names in every locale, level, environment profile (light, haze); painted by region outline, strips follow the new borders. `zones.data` in both places it lives, if it is one of the doubled files.
- [ ] **Step 2:** 24 new atlas places with purpose, level and conflict; roads of the ring in the atlas.
- [ ] **Step 3:** `--bake-terrain-lod`, `--bake-minimaps --region`, `--bake-worldmap`, `nav_builder` into a scratch folder, copy the touched pages. The bright square at the Bergsee and the dark band at z ≈ 2133 are gone from the world map.
- [ ] **Step 4:** All tests of task 3: green. Commit.

### Task 9: Performance

- [ ] **Step 1:** Two measuring points per region and one in each strip, against the reference, five alternating rounds. Over 10 %: take out variants and density there, not everywhere.
- [ ] **Step 2:** Ride along the king's roads in the real client, hitches against Briarwatch to Haven.
- [ ] **Step 3:** World server memory with 200 bots spread over the ring against develop, both at the same time.
- [ ] **Step 4:** Numbers into `docs/falwyn-ring.md`; commit.

### Task 10: Guide, walk, merge

- [ ] **Step 1:** `docs/falwyn-ring.md` finished; `docs/pcg-trails.md` and `docs/pcg-rivers.md` name the new areas.
- [ ] **Step 2:** Own walk through the real client along every road and path; fix what is wrong.
- [ ] **Step 3: The user walks.** After the user's yes: gate once, merge into local develop. Pushing stays with the user.
