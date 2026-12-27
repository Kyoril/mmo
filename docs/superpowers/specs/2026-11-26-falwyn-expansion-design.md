# Falwyn Forest expansion: Dreamscape kit, the tower lake in the north

Date: 2026-11-26. Branch: `feature/falwyn-expansion` (worktree `D:/mmo-falwyn-expansion`).

Markers: **[U]** the user decided this. **[M]** my call, open to correction. **[B]** left to the builder.

## 1. Intent

Falwyn Forest is the opening region, and only its core is built: about 2 × 2 km around Oakenshire,
Briarwatch and the river valley down to Haven. Everything north and east of that is flat land at
height 0. The user wants the zone's map extended, with more assets and more inspiration behind it,
and pointed at the Unreal pack `D:\Backup\Unreal\MMO\Content\DreamscapeSeries`, its demo map, and
the PCG system. [U]

The expansion comes in stages, in this order [U]:

1. **Foundation:** import the Dreamscape kit and extend the Falwyn Forest PCG biome with it.
2. **North:** a new region at the end of the Northroad, built after the Dreamscape demo map: a lake
   with a mage tower on an island. Working title "Turmsee" (tower lake). [M]
3. **East:** the wilds behind the Oakenshire ring, reached from the north region around the outside
   of the ring through Greystone Pass. Oakenshire keeps its single exit to the west. [U]

**This document designs stages 1 and 2.** Stage 3 gets its own design once the user has seen the
north. This document only fixes what the north has to prepare for it (section 6.7).

## 2. Goals, non-goals, anti-goals

**Goals**

- Every usable Dreamscape mesh is in the engine, with materials, collision and catalog tags.
- The Falwyn Forest biome can build tower-lake country from controls: forest, rocky shore, cliffs
  steps, ruins, wheat fields.
- A walkable region of about 1.0 × 1.1 km north of the built land, reached by the Northroad, with
  the tower as a landmark that can be seen from far.
- Zone 5 "Mage Tower", which exists in the data without terrain, gets its terrain.
- Rebuilding the region twice changes no file. Deleting it restores the flat land.

**Non-goals**

- Quests, NPCs, creatures and spawns for the new land. That is a follow-up project (level 10–12,
  after Haven). [M]
- The east and Greystone Pass themselves.
- Porting Unreal blueprints and effects: spinning rune stones, spline chains, candle flames,
  Niagara emitters, the water system, the sky, wind sway, runtime-virtual-texture blending.
- A new environment profile for the zone.
- New engine or PCG features. If one turns out to be needed, stop and bring it back (section 9).

**Anti-goals**

- Any change to hand-built land: Oakenshire, the ring, Briarwatch, the valley, Haven. PCG on map 0
  is allowed for the expansion [U]; I read that as new land only. [M]
- A flat disc with scattered trees. The earlier PCG results were judged on exactly this: the land
  needs relief, irregular outlines and landmarks.
- A copy of the demo map. It is the model for composition and mood; the land must fit Falwyn.
- Committed one-off Python. Import and authoring scripts stay outside the repository (user rule).

## 3. What exists today

**The land** (north is −Z, east is +X; a page is 533.33 m, page index = floor(coordinate / 533.33) + 32)

- Sculpted land ends at about z −300 in the north. The last sculpted stretch (x −330..470,
  z −300..40) is zoned Falwyn Forest, 0–7 m high, with the buried old-Haven site and the Westwatch
  Training Yard at about (46, −48).
- North of z −300 the existing pages are flat at height 0, have no zone and no content, as far as
  z −2100. From about z −2100 the continent blockout's Whispering Woods (zone 14) begins.
- The atlas traces the **Northroad** from about (−56, 408) north to (−24, 116). The bible lists
  "where does the Northroad lead" as open.
- Page `33_29` is still a version 1 tile that `terrain_io` cannot load. The region stays out of it.
- The bible (sections 3 and 3.0) still says the sculpted land reaches z −530 and puts a river loop
  at about (−520, −450). That is out of date: `worldkit query` returns height 0, no zone and no
  water at (−520, −450), (−500, −450), (−450, −450) and along z −330 from x −500 to 400. The region
  rectangle is flat, empty land throughout.
- **Mesh entities are drawn up to 256 m** (`src/mmo_client/world_deserializer.cpp`, a fixed
  value). That holds for the whole world today.

**The Dreamscape pack**

- One kit, `DreamscapeTower` (620 files, 1.4 GB), plus `SharedResources` (166 files).
- 146 static meshes: 13 trees, 10 bushes, 27 flowers/grass/wheat/vines, 8 cliffs, 14 rocks and
  rune stones, 12 crystals, 20 structures (5 bridges, 6 fences, 3 floors, 5 walls, a brick),
  14 tower modules, 24 props (books, shelves, desk, chair, globe, candles, chains), 3 terrain
  meshes, a floating island. Many are named `_WIP`; their quality has not been judged.
- The engine has none of it. Its forest rock supply is a single mesh (`SM_stone_06`).

**The demo map** (`DreamscapeTower/Maps/DemoMap`, dumped with headless Unreal. The dump
`demomap.json` with every static mesh transform and foliage instance, the top-down plot
`demomap.png` and the two scripts `ue_dump_map.py` and `plot_demomap.py` are in
`D:\tmp\dream_import\`.)

- The built core is about 700 × 900 m.
- A **round lake**, about 250 m across, with a rocky shore ring and an **island** in the middle. A
  **bridge** of about 80 m reaches the island from the north shore.
- **Wheat fields** in a cross of four, each roughly 60 × 50 m, fenced, at the north-east shore.
- A **ruin and garden quarter** north-west of the lake on cliff terraces: walls, floors, fences,
  leaf-covered paths, a rune stone circle, crystal clusters, the floating island.
- **Open forest** all round: about 4,000 trees of 13 kinds, far beyond the core as a backdrop.
- Counts in the core: 272 cliff pieces, about 2,300 rocks, 375 fence pieces, 28 bridge pieces,
  20 tower modules, 21,000 wheat instances, about 5,000 flowers.
- 17 river splines (a stream system), 132 candles, 60 spline chains, 551 emitters.

**The PCG system** (on develop)

- Biome `Editor/Pcg/Biomes/FalwynForest` with controls `ForestArea`, `Road`, `River`, `Lake`,
  `Field`, `Exclusion`, `ValleyWall`, graphs `FalwynValley` and `ForestTest`, sections `ValleyWall`
  and `Waterfall`. The sections `FieldEdge` and `TestRoad` live in `Editor/Pcg/Sections`.
- Terrain ops: SectionPath, Noise, Raise, Carve, Paint, WaterArea (basin with depth and shore
  width), River. Noise, Raise and Carve are relative to the hand base. SectionPath targets an
  absolute height, and WaterArea and River use absolute water levels
  (`src/shared/pcg/graph/terrain_compose.h`). A region fades out at its border.
- A section's paint is mapped onto the layers of the tile it lands on; layers the tile's material
  does not have are dropped (`src/shared/pcg/section_path.h`).
- Section placements stand on the final ground under them. Each terrain tile has one material.
- On map 0 there are two PCG records so far: the test oasis (page 38_47) and TestRoad (31_33).

## 4. Approaches

| | A: north, the tower lake | B: east, through the ring | C: densify only |
|---|---|---|---|
| Where | North of the built land, at the end of the Northroad | Behind the Oakenshire ring | The existing core |
| Gains | New land; answers where the Northroad leads; zone 5 gets terrain | Zones 5 and 6 get terrain | Fills the rock and tree gap |
| Costs | Nothing hand-built is touched | A cut through the hand-sculpted ring; Oakenshire loses "the only gap faces west" | No new play space |

**Chosen [U]:** A first, then the east as well — but reached from the north around the outside of
the ring, with Greystone Pass (zone 6) as the narrows between north and east. That keeps the canon
of Oakenshire's single exit and removes the cost of B. C is not a stage of its own: the imported
kit becomes available to the existing land anyway, and dressing it is not part of this work.

## 5. Stage 1a: importing the kit

**Route.** The same route as the SoStylized desert import (2026-10-22):

1. Headless Unreal exports meshes as FBX and textures as TGA, and materials as T3D.
2. `mmo_edit --import-fbx <folder> <fbx...> --scale 0.01 --rotate -90 0 0` imports the meshes.
3. Materials are rebuilt as engine materials: a few masters plus instances.
4. Collision is built per mesh class.

**The Unreal project.** The backup project `D:\Backup\Unreal\MMO\MMO.uproject` cannot be opened by
the commandlet: its game module is not compiled. Use the module-free helper project
`D:\tmp\dream_ue\DreamView.uproject`, whose `Content` is a junction to the backup's `Content`.
Engine: `F:\Engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe`, run as
`<uproject> -run=pythonscript -script=<file> -unattended -nosplash`. Remove the junction with
`cmd /c rmdir`, never recursively. Component world transforms are zero in the commandlet: compose
relative transforms up the attach chain, or export the level as T3D.

**Scripts** live in `D:\tmp\dream_import\` (not in the repository). [M] The old import folders on
`H:\tmp` no longer exist, so the scripts are written fresh from the notes in the project memory
(`sostylized-desert-korash`, `unreal-kit-import`).

**Where it lands** [M]

| Content | Path in `data/client` |
|---|---|
| Meshes | `Models/Dreamscape/{Trees,Foliage,Stones,Cliffs,Crystals,Structures,Tower,Props}` |
| Materials | `Models/Dreamscape/Materials` |
| Textures | `Textures/Dreamscape/...` |

Mesh file names keep the Unreal name, as `Models/Desert` does (`SM_RockDesert_CliffA01.hmsh`), with
the `_WIP` suffix dropped. [M]

**What is imported.** Every static mesh of `DreamscapeTower/Meshes`, except `Terrain/SM_Terrain_0x`
(background terrain meshes; our terrain replaces them). From `SharedResources` only what the kit's
materials reference. [M]

**Materials.** Read each Unreal material from its T3D export and rebuild what carries the look:
albedo, normal, roughness/metal, masks, foliage translucency and two-sided flags, tint parameters.
Unreal vector parameters are linear; this engine's material maths expects sRGB-coded colours.
Changing the material compiler is not expected. If a generator change is needed after all, the
material compiler version rule in `CLAUDE.md` applies.

**Collision** [M]

| Class | Collision |
|---|---|
| Trees | Trunk only (`--build-collision-from <asset> <submeshes>`) |
| Cliffs, rocks (large and medium), structures, tower modules, rune stones, crystals, floating island | Full mesh |
| Bushes, flowers, grass, wheat, vines, pebbles, small rocks, books and other small props | None |

A mesh without a collision tree is skipped by `nav_builder` and can be walked through.

**Catalog.** Each mesh gets an entry in `tools/world/asset_tags.json`.

**Quality gate for stage 1a.** Two sets of pictures of every imported mesh go to the user:

- shape sheets from `python -m worldkit assets --sheets` (a software rasteriser, not
  engine-accurate: good for shape and scale only);
- engine pictures: the meshes laid out in rows in a throwaway showcase world and photographed with
  `mmo_edit --capture-view`. These show what the import is most likely to get wrong: translucency,
  tints, normals. Meshes that came out broken or look unfinished are listed with a proposal (fix, or
leave out). The user decides which stay. Nothing from the kit is placed in the world before that.

**Size.** The textures will add several hundred MB to the `data/client` repository. [M] Measure
after the texture export and tell the user the figure before committing.

## 6. Stage 1b and 2: the biome and the region

### 6.1 The site

- **Bounding rectangle:** x −500..500, z −1450..−320. That is pages 31–32 × 29–31, all existing and
  flat, and clear of page `33_29`.
- **Outline:** the region is an irregular polygon inside that rectangle, not the rectangle itself,
  so that no straight forest edge shows from the hills or the tower. The forest thins out towards
  the outline instead of stopping at it. [M]
- **Zone:** the land inside the outline becomes area 5 "Mage Tower", as it is named in the data.
  [M] "Turmsee" is a working title only; names and atlas pins are placeholders until the user
  promotes them.
- **Edges:** the region fades to height 0 at its west, north and east sides, where flat pages
  continue. The backdrop hills stand inside the outline, far enough from it to fall to 0 before the
  fade. In the south the outline stops at z −320, 20 m short of the sculpted land, on ground that is
  at height 0 on both sides.
- **Heights of water and roads are authored as absolute values**, because those ops are not
  relative: the lake level, the stream profile and the road's section height are set against the
  generated relief, with the lake at about +1 m. [M]

### 6.1a Ground

- The region uses the default Falwyn terrain material: grass, churned dirt, dirt, second grass. Its
  shader already turns steep flanks to grey cliff, which covers the hills and terrace faces. [M]
- The lake's shore and bed need rock or gravel. Tiles touching the lake use a variant of that
  material with a rock layer in place of the second grass, switched per tile with the Paint op's
  `tileMaterial`, as the `Field` control does for soil. A tile holds one material, so lake and
  wheat fields must not share a tile; the layout in 6.2 keeps them more than one tile (33.3 m)
  apart. [M]
- The pack's own ground textures (`DreamscapeTower/Textures/Terrain`) are imported only if the
  existing rock and dirt layers look wrong next to the Dreamscape rocks. That is judged on the
  stage 1b pictures. [M]

### 6.1b Draw distance

- The tower, the bridge and the floating island are world models (6.4), so that they are seen from
  the Northroad's entry into the region, about 580 m from the tower. [M] How far world models are
  drawn has to be checked first. [B] If it is not far enough for that view, stop and bring it to
  the user: a change to draw distances is an engine change and not part of this work.
- Everything PCG places as entities (cliff pieces, ruin walls, shore rocks) disappears beyond
  256 m, as in the rest of the world. That is accepted here. [M] The layout keeps each ensemble
  compact enough to be seen whole from its own approach.

### 6.2 Layout

North is up. Coordinates are a first placement, to be shifted on review. [M]

```
 z -1450 +--------------------------------------------------+
         |  forest (backdrop, hills rising to the north)    |
         |                                                  |
         |     ruin quarter            wheat fields         |
         |   terraces, rune circle     4 in a cross         |
         |   crystals, floating        (250,-1060)          |
         |   island  (-150,-1100)                           |
         |              \   bridge   /                      |
 z -900  |               \    |     /                       |
         |   stream ---> (  LAKE  r 125  ) ---> stream out  |
         |               (  island + tower )     to the E   |
         |                (120,-900)                        |
         |        rocky shore, meadows, forest              |
         |                    |                             |
         |                 Northroad          road stub SE  |
 z -320  +--------------------+-----------------------\-----+
         x -500               x 0                     x 500
```

- **Lake:** centre (120, −900), radius about 125 m, with an irregular outline, not a circle. Depth
  about 6 m in the middle, a shallow rocky shore.
- **Island:** in the lake, about 35 m across, 3–4 m above the water, off-centre. The tower stands
  on it.
- **Bridge:** from the north shore to the island, about 80 m.
- **Ruin quarter:** north-west of the lake on two or three terraces stepped with cliff pieces, each
  step 4–6 m. Broken walls and floors, fences, a rune stone circle, crystal clusters. The floating
  island hangs above it as scenery and cannot be reached.
- **Wheat fields:** north-east of the lake, four fenced fields in a cross with a path between them.
- **Streams:** one stream runs into the lake from the north-west hills and one leaves it to the
  east. The outflow ends in a small pond inside the region. [M]
- **Relief:** rolling ground between 2 and 12 m across the region; hills up to about 35 m along the
  north and north-west border as a backdrop for the tower; the lake basin is the lowest point.
  Outlines are irregular.
- **Forest:** open forest over most of the region, thinning into meadows with flowers near the lake
  and the fields, densest on the northern hills.

### 6.3 Biome additions

Everything is added to `Editor/Pcg/Biomes/FalwynForest`. Existing controls, graphs and sections are
not changed in their behaviour, because world 2's `FalwynValley` instance depends on them. [M]

| Addition | Kind | What it does |
|---|---|---|
| `TowerLake` | region graph | The graph for this region: terrain, lake, streams, forest, shore, ruins, fields, roads |
| `LakeShore` | section | Rocky shore ring: large and medium rocks, pebbles, reeds or grass |
| `CliffStep` | section | A terrace step faced with Dreamscape cliff pieces; used in the ruin quarter, and later by Greystone Pass |
| `RuinWall` | section | Runs of broken wall with floor slabs, vines and fence remains |
| `WheatField` | control | A `Field` variant: same rectangle and fence logic, wheat scattered inside instead of bare soil only |
| forest palette | graph nodes | The 13 Dreamscape trees, bushes, hazel, flowers, leaf fields and rocks as the scatter set of `TowerLake` |

Whether the existing Falwyn trees are mixed into the new forest is a look decision for the stage 2
review. Start with a mix: Dreamscape trees as the majority, existing Falwyn trees as a minority, so
the region reads as part of Falwyn Forest. [M]

### 6.4 Tower and bridge: hand-assembled world models, not PCG

- The **tower** is assembled from the kit's tower modules after the demo map's own tower (the dump
  has every module's transform) and saved as one world model,
  `Models/Dreamscape/Tower/MageTower.hwmo`. [M]
- The **bridge** is one world model too, `Models/Dreamscape/Structures/TowerLakeBridge.hwmo`. [M]
- The **floating island** above the ruin quarter is a third, single-mesh world model, for its draw
  distance (6.1b). [M]
- Reasons: section placements stand on the ground under them, so PCG cannot hold a bridge deck
  level over water; world models are drawn on the minimap, entities are not; and the tower is a
  single landmark, not a rule.
- Both are placed by hand as ordinary world placements, outside PCG ownership, inside `Exclusion`
  controls so that no scatter grows through them.
- **Interior:** the tower is enterable, with its stairs and floors as in the demo. Its furniture
  (shelves, books, desk, globe, candles) is a prop kit (`.hkit`). Rooms need containment volumes
  and a portal per opening.
- Build them with `mmo_edit --entities-to-wmo <job.json>`, as the Korash rocks were. [B]

### 6.5 The Northroad

- The road is extended from the atlas' end at (−24, 116) north to the lake's south shore, and
  continues round the east shore to the bridge head and the fields.
- Inside the region rectangle (north of z −320) it is a `Road` control of `TowerLake`.
- South of z −320, about 440 m of road cross **hand-sculpted land**. There the road is only painted
  on the terrain, with no height change and no props, as a second small `Road`-only graph instance
  (`NorthroadLink`). [M] This is the one place where the work touches existing land. It is listed
  for the user's explicit yes in section 10.
- The link never switches a tile's material on hand-built land. The default Falwyn material has
  the dirt layers a road needs. Where a tile on the route carries another material without them,
  the route moves to neighbouring tiles; if no route exists, the link is left out and reported.
- The stretch between (−56, 408) and (−24, 116) is only a line in the atlas today. Whether a road is
  painted there is not part of this work. [M]

### 6.6 Zone, atlas, bible

- Paint area 5 over the region rectangle. [B] for the means (terrain_tool zone map or the editor).
- Atlas placeholders: `mage_tower`, `tower_lake`, `tower_lake_ruins`, `tower_lake_fields`,
  `northroad_north`, `greystone_approach`; the road is traced as `northroad`.
- Bible: section 3.0 (north of the ring), a new section for the tower lake, section 3.6 (where the
  Northroad leads), all marked [C] for what is built and [?] for what it means. No lore is
  invented: who lives in the tower is the user's to say.

### 6.7 What the north prepares for the east

- A **road stub** leaves the region at its south-east corner, at about (500, −380), heading
  south-east towards (700, −100).
- Greystone Pass is expected around x 650–800, z −200..200, between the north region and the land
  east of the ring. No terrain is built there now.
- `CliffStep` is authored so that it can face a pass wall later (a step height parameter, not a
  fixed 5 m). [M]

### 6.8 After the region is built

- Navmesh for the touched pages; the tower island must be reachable on foot from the Northroad.
- Minimaps for the touched pages, the far-terrain `.tlod` files, and the world map's baked art
  ([docs/world-map.md](../../world-map.md)).
- `Development.hwld`: any world save rewrites its legacy MESH table; restore it after unattended
  runs.

## 7. How it is checked

- **Per stage, pictures to the user before the next stage starts:** contact sheets after 1a;
  section and palette previews in world 2 or a section world after 1b; `mmo_edit` capture views of
  the region from fixed viewpoints (from the Northroad looking north, from the bridge head, from
  the ruin terraces, from the air) after stage 2, with a north-up `render_map.py` before/after.
- **Determinism:** rebuild the region twice; `git status` in `data/client` is clean after the
  second run.
- **Ownership:** delete the region instance in a scratch copy; the pages return to their previous
  bytes.
- **Placement:** `tools/world/prop_lint.py --map 0` shows no new findings; baseline updated only
  for accepted ones.
- **Reachability:** a nav query from the Northroad's south end to the tower door succeeds.
- **Gate:** `/gate` green before `/ship`. No protocol change and no server code are expected.
- **Merge:** nothing reaches develop before the user has seen the region and said yes. Develop
  ships to players the next morning; the new land would then be reachable and empty. [M] That is
  acceptable for land without content, and the user confirms it at merge time.

## 8. Order of work

1. Worktree setup on `D:/mmo-falwyn-expansion`: submodules, build of `mmo_edit` and tools.
2. Stage 1a: export, import, materials, collision, tags, contact sheets. **User review.**
3. Stage 1b: sections, `WheatField`, forest palette, tested in world 2. **User review.**
4. Tower and bridge world models.
5. Stage 2: `TowerLake` region on map 0, roads, zone, atlas, bible, nav, minimaps. **User review.**
6. Gate, ship on the user's yes. Data submodule `master` is landed before develop.

## 9. Left to the builder

- The exact material masters and which Unreal parameters are worth carrying over.
- Scatter densities, the tree mix, rock sizes; tuned on captures.
- The graph's node layout, and whether hills come from Noise and Raise ops alone or from a section.
- The island: a Raise op inside the lake, or an outline that leaves the island out of the basin.
- Wheat as foliage instances or entities, and its density (the demo's 21,000 instances are an upper
  bound, not a target).
- How the tower's room volumes and portals are derived.

If something here needs a PCG or engine feature that does not exist (for example stamping a section
into an area, which exists only on the throwaway branch `feature/pcg-mountain-peak`), stop and
bring it to the user with the alternatives. Do not build it inside this work.

## 10. Calls made here that the user should check

1. **`NorthroadLink` paints a road over 440 m of hand-sculpted land** (section 6.5): paint only, no
   height change, no props.
2. **The whole region becomes zone 5 "Mage Tower"** (section 6.1).
3. **The tower is enterable**, with furniture, as in the demo (section 6.4). This is the largest
   single piece of stage 2.
4. **No quests, NPCs or creatures** in this work (section 2).
5. **Mesh paths and names** under `Models/Dreamscape`, Unreal names kept (section 5).
6. **Dreamscape trees mixed with existing Falwyn trees** (section 6.3).
7. **The new land may ship empty** once merged (section 7).
8. **PCG scenery disappears beyond 256 m**, as everywhere today; only tower, bridge and floating
   island are built to be seen from far (section 6.1b).
9. **Ground:** the existing Falwyn terrain material plus a rock variant at the lake; the pack's
   ground textures only if those look wrong (section 6.1a).
10. **The region's outline is irregular** and its forest thins out at the edge (section 6.1).
