# Falwyn Expansion, Plan 1 of 3: Dreamscape Kit Import — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Every usable static mesh of the Unreal pack `DreamscapeSeries/DreamscapeTower` is in `data/client` with materials, textures, collision and catalog tags, and the user has pictures to judge it by.

**Architecture:** Headless Unreal exports FBX, TGA and T3D from a module-free helper project. `mmo_edit`'s unattended flags import textures and meshes; the material skill's `material_tool.py` plus `mmo_edit --rebuild-material` build a few master materials and their instances. One-off scripts live in `D:\tmp\dream_import\`, outside the repository. Nothing is placed in a game world.

**Tech Stack:** Unreal 5.8 commandlet (Python), `mmo_edit` (C++ editor, unattended flags), Python 3.14 scratch scripts, `tools/world` (worldkit).

**Spec:** [docs/superpowers/specs/2026-11-26-falwyn-expansion-design.md](../specs/2026-11-26-falwyn-expansion-design.md), section 5. Read it first.

**This is plan 1 of 3.** Plan 2 (biome sections, `WheatField`, forest palette, tower and bridge world models) and plan 3 (the `TowerLake` region on map 0) are written after the user's review that ends this plan, because they depend on which meshes survive it.

## Global Constraints

- Work only in the worktree `D:/mmo-falwyn-expansion`, branch `feature/falwyn-expansion`. Data changes go on a branch `feature/falwyn-expansion` of the `data/client` submodule. Never push.
- One-off scripts go to `D:\tmp\dream_import\`. No new Python is committed to the repository.
- Unreal: `F:\Engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe D:\tmp\dream_ue\DreamView.uproject -run=pythonscript -script=<file> -unattended -nosplash -stdout`. `D:\tmp\dream_ue\Content` is a junction to the backup; never delete it recursively (`cmd /c rmdir` only). Never write into `D:\Backup\Unreal\MMO`.
- Component world transforms are zero in the commandlet.
- Python: `py -3.14` (the `python` alias does not launch in agent shells).
- Mesh import transform: `--scale 0.01 --rotate -90 0 0`.
- Target paths: meshes `Models/Dreamscape/{Trees,Foliage,Stones,Cliffs,Crystals,Structures,Tower,Props}`, materials `Models/Dreamscape/Materials`, textures `Textures/Dreamscape/<Category>`.
- Mesh file names keep the Unreal name with the `_WIP` suffix dropped, whatever its letter case (`SM_Bush_05_WIp` → `SM_Bush_05`, `SM_Tree_E_02_wip` → `SM_Tree_E_02`, `SM_Wall_Ruin_03_Final` stays).
- Not imported: `Meshes/Terrain/SM_Terrain_0x`, blueprints, effects, maps, water, sky, billboards, the pack's ground textures.
- Unreal vector parameters are linear; this engine's material maths expects sRGB-coded colours. Convert.
- No change to `src/`. If one seems necessary, stop and report (spec section 9). A change to generated shader code would need the material compiler version bump from `CLAUDE.md`.
- Nothing from the kit is placed in `Worlds/Development` or any other game world in this plan.
- Engine code style and commit attribution follow `CLAUDE.md`.

## Review Focus

Failure modes the spec implies and no step below would catch by itself, most likely first. Each has its check in the task named.

1. **A foliage card renders black or opaque** (alpha-tested, two-sided leaves; cut-out materials with the depth pre-pass). Expected: leaves cut out and lit from both sides. Check: Task 6 engine pictures with and without `--prepass`.
2. **Two source meshes collapse onto one target name** after dropping `_WIP`. Expected: the import refuses or the manifest shows 143 distinct targets. Check: Task 2 manifest test.
3. **A mesh has no collision tree and can be walked through**, or a tree blocks with its whole crown. Expected: the classes of spec section 5. Check: Task 5 collision listing.
4. **Colours are washed out or too dark** because a tint was not converted from linear. Expected: engine pictures match the Unreal material's look. Check: Task 4 colour step and Task 6 pictures.
5. **A mesh arrives at the wrong scale, lying on its side, or with its pivot off the ground.** Expected: a tree stands upright on y = 0 at 6–20 m. Check: Task 3 bounds table.

---

### Task 1: Worktree data and editor

**Files:**
- Modify: worktree submodule config only (no tracked file)

**Interfaces:**
- Produces: `D:\mmo-falwyn-expansion\bin\Release\mmo_edit.exe`, populated `data/client` and `data/editor`, data branch `feature/falwyn-expansion`. `$EDIT` below means that `mmo_edit.exe`, run with working directory `D:\mmo-falwyn-expansion\bin\Release`.

- [ ] **Step 1: Initialise the submodules from the local repositories**

```powershell
cd D:\mmo-falwyn-expansion
git submodule init
git config submodule.data/client.url H:/mmo/data/client
git config submodule.data/editor.url H:/mmo/data/editor
git -c protocol.file.allow=always submodule update --reference H:/mmo/data/client data/client
git -c protocol.file.allow=always submodule update --reference H:/mmo/data/editor data/editor
git -c protocol.file.allow=always submodule update
git -C data/client switch -c feature/falwyn-expansion
```

Expected: `git submodule status` shows no line starting with `-`.

- [ ] **Step 2: Configure and build the editor**

```powershell
cmake -S . -B build -DMMO_BUILD_CLIENT=ON -DMMO_BUILD_EDITOR=ON -DMMO_BUILD_TOOLS=ON -DMMO_BUILD_LAUNCHER=OFF -DMMO_WITH_DEV_COMMANDS=ON
cmake --build build --config Release -t mmo_edit
```

Expected: exit 0 and `bin\Release\mmo_edit.exe` exists.

- [ ] **Step 3: Copy the editor configuration**

Copy `H:\mmo\bin\Release\config` to `D:\mmo-falwyn-expansion\bin\Release\config`. Check that the data path in it resolves to the worktree's `data`, not to `H:\mmo\data`; if it is absolute, change it in the copy.

- [ ] **Step 4: Smoke test**

Run `$EDIT --rebuild-material Models/Desert/Materials/Desert_Rock.hmat`.
Expected: exit 0, and `git -C data/client status --short` is empty or shows only that file. Restore it with `git -C data/client checkout -- .` afterwards.

No commit: this task changes no tracked file.

---

### Task 2: Export from Unreal and the import manifest

**Files:**
- Create: `D:\tmp\dream_import\ue_export.py`, `D:\tmp\dream_import\build_manifest.py`, `D:\tmp\dream_import\test_manifest.py`
- Output: `D:\tmp\dream_import\out\{fbx,tex,t3d}\...`, `D:\tmp\dream_import\out\ue_assets.json`, `D:\tmp\dream_import\manifest.json`

**Interfaces:**
- Produces `manifest.json`, the single source every later task reads:

```json
{
  "meshes": [{
    "ue": "/Game/DreamscapeSeries/DreamscapeTower/Meshes/Trees/SM_Tree_E_02_wip",
    "fbx": "out/fbx/Trees/SM_Tree_E_02_wip.fbx",
    "target": "Models/Dreamscape/Trees/SM_Tree_E_02.hmsh",
    "category": "Trees",
    "collision": "trunk",
    "slots": [{"index": 0, "material": "MI_TreeTrunk_01"}, {"index": 1, "material": "MI_TreeLeaves_01"}],
    "uvChannels": 2, "hasVertexColor": true, "triangles": 9120
  }],
  "materials": [{
    "ue": "MI_TreeLeaves_01", "parent": "M_Foliage_Master", "t3d": "out/t3d/MI_TreeLeaves_01.t3d",
    "target": "Models/Dreamscape/Materials/TreeLeaves_01.hmi",
    "twoSided": true, "blend": "masked",
    "textures": {"BaseColor": "T_TreeLeaves_01_D"}, "scalars": {}, "vectors": {}
  }],
  "textures": [{
    "ue": "T_TreeLeaves_01_D", "file": "out/tex/Trees/T_TreeLeaves_01_D.tga",
    "target": "Textures/Dreamscape/Trees/T_TreeLeaves_01_D.htex",
    "usage": "color", "srgb": true
  }]
}
```

`collision` is one of `trunk`, `full`, `none`. `usage` is one of `color`, `normal`, `grayscale`. `blend` is one of `opaque`, `masked`, `translucent`.

- [ ] **Step 1: Write the manifest test**

`test_manifest.py` (plain `unittest`, run with `py -3.14 -m unittest`) loads `manifest.json` and asserts:

```python
def test_mesh_count(self):            # 146 meshes minus 3 terrain meshes
    self.assertEqual(len(m["meshes"]), 143)
def test_targets_unique(self):
    targets = [x["target"].lower() for x in m["meshes"]]
    self.assertEqual(len(targets), len(set(targets)))
def test_no_wip_in_target(self):
    self.assertFalse([x["target"] for x in m["meshes"] if "_wip" in x["target"].lower()])
def test_no_terrain_meshes(self):
    self.assertFalse([x for x in m["meshes"] if "/Meshes/Terrain/" in x["ue"]])
def test_every_slot_material_exists(self):
    names = {x["ue"] for x in m["materials"]}
    self.assertFalse([s for x in m["meshes"] for s in x["slots"] if s["material"] not in names])
def test_every_material_texture_exists(self):
    names = {x["ue"] for x in m["textures"]}
    self.assertFalse([t for x in m["materials"] for t in x["textures"].values() if t not in names])
def test_collision_classes(self):
    by = {x["target"].rsplit("/", 1)[1]: x["collision"] for x in m["meshes"]}
    self.assertEqual(by["SM_Tree_A_01.hmsh"], "trunk")
    self.assertEqual(by["SM_Cliff_01.hmsh"], "full")
    self.assertEqual(by["SM_RockLarge_01.hmsh"], "full")
    self.assertEqual(by["SM_RockSmall_01.hmsh"], "none")
    self.assertEqual(by["SM_Tower_Base.hmsh"], "full")
    self.assertEqual(by["SM_Wheat_01.hmsh"], "none")
    self.assertEqual(by["SM_Book_01.hmsh"], "none")
    self.assertEqual(by["SM_FloatingIsland.hmsh"], "full")
def test_files_exist(self):
    for x in m["meshes"]: self.assertTrue(os.path.isfile(os.path.join(ROOT, x["fbx"])), x["fbx"])
    for x in m["textures"]: self.assertTrue(os.path.isfile(os.path.join(ROOT, x["file"])), x["file"])
```

If the pack's real mesh count differs from 143, correct the number in the test and say so in the task report with the list of differences.

- [ ] **Step 2: Run it; expect FAIL** (`manifest.json` does not exist).

- [ ] **Step 3: Write `ue_export.py`**

It walks `/Game/DreamscapeSeries/DreamscapeTower/Meshes` (asset registry, recursive) and for each static mesh:
- exports FBX with `unreal.AssetExportTask` (`automated=True`, `replace_identical=True`, `FbxExportOption` with `collision=False`, `level_of_detail=False`, `vertex_color=True`) to `out/fbx/<Category>/<name>.fbx`;
- records per mesh: material slot names in order, the material asset in each slot, number of UV channels, whether LOD 0 has vertex colours, the LOD 0 triangle count, and the bounds.

For every material found in a slot, and its parent chain up to the root material: export T3D to `out/t3d/<name>.t3d`; record parent, `two_sided`, blend mode, and every texture, scalar and vector parameter override.

For every texture referenced: export TGA to `out/tex/<Category>/<name>.tga`; record `srgb`, `compression_settings` (normal map or not) and size. Textures of `SharedResources` are exported only when referenced.

It writes everything to `out/ue_assets.json`. Nanite meshes export their fallback LOD 0; record `nanite: true` for them.

- [ ] **Step 4: Run the export**

Run the Unreal command from Global Constraints with `ue_export.py`.
Expected: the log ends with `LogPythonScriptCommandlet: Display: Python script executed successfully`; `out/fbx` holds one FBX per non-terrain mesh.

- [ ] **Step 5: Write `build_manifest.py`**

It reads `out/ue_assets.json` and writes `manifest.json` in the shape above. Rules:
- `target` name: Unreal name, a trailing `_WIP` removed case-insensitively; category = the folder under `Meshes` (`Stones/Cliffs` → `Cliffs`).
- `collision`: `Trees` → `trunk`; `Cliffs`, `Structures`, `Tower`, `Crystals` → `full`; `Stones` → `full` for `RockLarge*`, `RockMedium*`, `RuneStone*`, `FloatingIsland`, else `none`; `Foliage`, `Props` → `none`.
- Material `target`: Unreal name without the `MI_`/`M_` prefix, `.hmi`.
- Texture `usage`: `normal` when Unreal marks it a normal map; `grayscale` for single-channel masks; else `color`.
- It fails with a message naming both sources when two meshes map to one target.

- [ ] **Step 6: Run the test; expect PASS.**

- [ ] **Step 7: Record the export size**

Print the total size of `out/tex`. Keep the figure for Task 7.

No repository commit: everything is outside the repository.

---

### Task 3: Textures and meshes into `data/client`

**Files:**
- Create: `D:\tmp\dream_import\import_assets.py`
- Create (data/client): `Textures/Dreamscape/**.htex`, `Models/Dreamscape/**.hmsh`

**Interfaces:**
- Consumes: `manifest.json`; `$EDIT --import-texture <asset folder> <image>... [--normal | --grayscale] [--compress] [--mipmaps]`; `$EDIT --import-fbx <asset folder> <model>... --scale 0.01 --rotate -90 0 0 [--color-from-uv <channel>]`.
- Produces: one `.hmsh` per manifest mesh at its `target`; `D:\tmp\dream_import\out\bounds.json` (`{target: {min:[x,y,z], max:[x,y,z], subMeshes:n}}`).

- [ ] **Step 1: Write `import_assets.py`**

It groups manifest textures by target folder and usage and calls `--import-texture` once per group with `--compress --mipmaps` (plus `--normal` or `--grayscale`). It groups meshes by category and calls `--import-fbx` once per category. It first copies each FBX to a staging folder under its target name, on the assumption that the FBX file name becomes the asset name. Check that assumption on one mesh (`SM_Tree_E_02_wip` → `SM_Tree_E_02.hmsh`) before importing the rest; if the importer names assets differently, rename the results to the manifest targets instead. It stops at the first non-zero exit code and prints the tail of `texture_import.log` or `fbx_import.log`.

Foliage meshes whose `uvChannels` ≥ 3 and whose Unreal material reads a gradient from UV2 are imported with `--color-from-uv 2`. Decide per material from its T3D in Task 4; until then import without it.

- [ ] **Step 2: Import the textures**

Expected: exit 0 for every group; the number of `.htex` files under `Textures/Dreamscape` equals `len(manifest["textures"])`.

- [ ] **Step 3: Import the meshes**

Expected: exit 0 for every category; 143 `.hmsh` files under `Models/Dreamscape` (or the corrected count from Task 2).

- [ ] **Step 4: Write and check the bounds table**

Read each `.hmsh` with `tools/world/worldkit` (its mesh reader) and write `out/bounds.json`. Then assert in a short script, and paste the result into the task report:

- every tree: `min.y` between −1.0 and 0.3, height between 6 and 25 m, and the height is the largest extent;
- `SM_Cliff_*`: largest extent between 4 and 60 m;
- `SM_Book_01`: largest extent below 0.6 m;
- `SM_Tower_Base`: width between 6 and 30 m;
- no mesh with a zero extent on two axes except cards the manifest marks as planes.

A failure here means the scale or rotation is wrong for that class. Fix the import flags for the class; do not edit meshes by hand.

- [ ] **Step 5: Commit in the data repository**

```powershell
git -C data/client add Textures/Dreamscape Models/Dreamscape
git -C data/client commit -m "Import Dreamscape kit meshes and textures"
```

---

### Task 4: Materials

**Files:**
- Create: `D:\tmp\dream_import\build_materials.py`, `D:\tmp\dream_import\assign_materials.py`
- Create (data/client): `Models/Dreamscape/Materials/Dreamscape_{Opaque,Foliage,Bark,Rock,Crystal}.hmat` and one `.hmi` per manifest material
- Modify (data/client): every `Models/Dreamscape/**.hmsh` (sub-mesh material references)

**Interfaces:**
- Consumes: `manifest.json`, the T3D files; `.agents/skills/mmo-material-editor` (read its `SKILL.md` and `references/file-formats.md` first) with `material_tool.py apply-json ... --allow-stale-shaders`; `$EDIT --rebuild-material <asset>`; `$EDIT --set-submesh-material <asset> <submesh> <material>`.
- Produces: `D:\tmp\dream_import\out\material_map.json` (`{ueMaterialName: {"asset": "Models/Dreamscape/Materials/X.hmi", "master": "Dreamscape_Foliage", "colorFromUv": null|2}}`).

- [ ] **Step 1: Read the Unreal masters**

List the distinct root materials from the manifest (`parent` chains). For each, read its T3D and write down, in `D:\tmp\dream_import\out\masters.md`: which texture feeds base colour, normal, roughness, metallic, opacity mask; which parameters tint or scale them; two-sided; blend mode; anything driven by world position, time or vertex colour. This file is the task's analysis record and goes into the task report.

- [ ] **Step 2: Decide the master set**

Start from five masters and merge or split only where the Unreal roots demand it:

| Master | For | Must carry |
|---|---|---|
| `Dreamscape_Opaque` | structures, tower, props | base colour, normal, roughness/metal from the packed mask, colour tint |
| `Dreamscape_Rock` | rocks, cliffs, rune stones, floating island | as Opaque, plus the "coverage" top layer (`M_*_Coverage` variants) if it is a world-up blend |
| `Dreamscape_Bark` | tree trunks | as Opaque |
| `Dreamscape_Foliage` | leaves, bushes, flowers, grass, wheat, vines | alpha test, two-sided, tint, vertex-colour or UV2 gradient if the Unreal master uses one |
| `Dreamscape_Crystal` | crystals | emissive colour parameter; opaque unless the Unreal master is translucent |

The existing `Models/Desert/Materials/Desert_{Basic,Rock,Bark,Leaves,Foliage}.hmat` are the model for graph structure: export one with `material_tool.py` to see the node layout this engine expects. Do not reference Desert materials from Dreamscape assets; Dreamscape gets its own masters.

Not ported: wind and world-position offset, runtime virtual texture blending, parallax occlusion (`MI_BricksTiling_POM` uses the non-POM look), subsurface.

- [ ] **Step 3: Write `build_materials.py`**

It builds each master's graph JSON, applies it with `material_tool.py apply-json --output <hmat> --overwrite --allow-stale-shaders`, compiles it with `$EDIT --rebuild-material <hmat>`, then writes one `.hmi` per manifest material with its textures and parameters. Vector parameters are converted from linear to sRGB coding before they are written; where the Unreal graph overlays colours, the overlay is done in linear space (`pow 2.2` before, `pow 1/2.2` after).

- [ ] **Step 4: Build and compile**

Expected: `--rebuild-material` exits 0 for each master, and `material_rebuild.log` contains no line with `error`.

- [ ] **Step 5: Assign materials to sub-meshes**

`assign_materials.py` calls `--set-submesh-material` for every manifest slot, mapping the slot index to the sub-mesh index (same order as the FBX material slots; verify on `SM_Tree_A_01` that trunk and leaves are not swapped by comparing sub-mesh triangle counts with the Unreal section counts recorded in `ue_assets.json`).

Expected: exit 0; a scan of all Dreamscape `.hmsh` files finds no sub-mesh without a material and none pointing outside `Models/Dreamscape/Materials`.

- [ ] **Step 6: Re-import the foliage that needs UV2 colour**

For materials whose `colorFromUv` is 2, re-run Task 3's mesh import for their meshes with `--color-from-uv 2`, then re-run Step 5 for them.

- [ ] **Step 7: Commit in the data repository**

```powershell
git -C data/client add Models/Dreamscape
git -C data/client commit -m "Add Dreamscape materials and assign them"
```

---

### Task 5: Collision

**Files:**
- Create: `D:\tmp\dream_import\build_collision.py`
- Modify (data/client): `Models/Dreamscape/**.hmsh` for the `trunk` and `full` classes

**Interfaces:**
- Consumes: `manifest.json`, `material_map.json`; `$EDIT --build-collision <asset>`; `$EDIT --build-collision-from <asset> <submesh>[,<submesh>...]`.
- Produces: `D:\tmp\dream_import\out\collision.json` (`{target: {"class": "trunk|full|none", "hasTree": bool, "triangles": n}}`).

- [ ] **Step 1: Write `build_collision.py`**

`full` → `--build-collision`. `trunk` → `--build-collision-from` with the indices of the sub-meshes whose material master is `Dreamscape_Bark`. `none` → nothing. Afterwards it reads each `.hmsh` and records whether a collision chunk is present (on disk the chunk tag reads `LLOC`, not `COLL`) and its triangle count.

- [ ] **Step 2: Run it**

Expected: exit 0 for every call; `collision_rebake_asserts.log` is empty.

- [ ] **Step 3: Check the listing**

Assert: every `trunk` and `full` mesh has `hasTree: true`; every `none` mesh has `hasTree: false`; for every tree the collision triangle count is below 40 % of the mesh's triangle count (the crown is not in it). Paste the per-class totals into the task report.

- [ ] **Step 4: Commit in the data repository**

```powershell
git -C data/client add Models/Dreamscape
git -C data/client commit -m "Build collision for Dreamscape meshes"
```

---

### Task 6: Catalog tags and review pictures

**Files:**
- Modify: `tools/world/asset_tags.json`
- Create: `D:\tmp\dream_import\build_showcase.py`
- Output: `generated/world/review/dreamscape-import/` (gitignored): `README.md`, `sheets/*.png`, `engine/*.png`

**Interfaces:**
- Consumes: `tools/world/worldkit` (`python -m worldkit assets --sheets`), worldkit's `.wobj` writer, `$EDIT --capture-view <world.hwld> --view <x,y,z,yaw,pitch[,fov[,time]]> --out <file.png> [--size <w>x<h>] [--prepass]`. Capture yaw: forward = (−sin yaw, −cos yaw); yaw 0 looks towards −Z.

- [ ] **Step 1: Add the tag rules**

Append to `rules` in `tools/world/asset_tags.json`, after the existing rules:

```json
{"match": "Models/Dreamscape/Trees/*", "tags": ["tree"], "scale": [0.8, 1.25], "max_slope": 30, "sink": 0.3, "footprint_scale": 0.15, "may_overlap": ["plant", "bush", "herb"]},
{"match": "Models/Dreamscape/Foliage/*", "tags": ["plant"], "scale": [0.8, 1.3], "max_slope": 40, "sink": 0.05, "may_overlap": ["plant", "bush", "herb", "rock", "tree", "tree_dead"], "collides_override": false},
{"match": "Models/Dreamscape/Foliage/SM_*Bush*", "tags": ["bush"]},
{"match": "Models/Dreamscape/Foliage/SM_Flower*", "tags": ["herb"]},
{"match": "Models/Dreamscape/Stones/SM_Rock*", "tags": ["rock"], "scale": [0.7, 1.4], "align_to_slope": true, "max_slope": 60, "sink": 0.2, "may_overlap": ["rock", "plant", "herb"]},
{"match": "Models/Dreamscape/Stones/SM_Pebbles*", "tags": ["rubble"], "max_slope": 40, "collides_override": false},
{"match": "Models/Dreamscape/Stones/SM_RuneStone*", "tags": ["ruin"], "max_slope": 15},
{"match": "Models/Dreamscape/Cliffs/*", "tags": ["cliff_rock"], "align_to_slope": false, "max_slope": 90, "sink": 1.0, "may_overlap": ["rock", "cliff_rock", "plant", "bush", "herb"]},
{"match": "Models/Dreamscape/Crystals/*", "tags": ["crystal"], "max_slope": 40, "sink": 0.2},
{"match": "Models/Dreamscape/Structures/SM_Wall*", "tags": ["ruin", "wall"], "max_slope": 15, "sink": 0.3, "may_overlap": ["ruin", "rubble", "rock"]},
{"match": "Models/Dreamscape/Structures/SM_Floor*", "tags": ["ruin"], "max_slope": 10, "may_overlap": ["ruin", "rubble"]},
{"match": "Models/Dreamscape/Tower/*", "tags": ["tower"]},
{"match": "Models/Dreamscape/Props/*", "tags": ["furniture"]}
```

`*Fence*` and `*/Bridge_*` rules exist already; check that `SM_Fence_01` gets `fence`, and add `{"match": "Models/Dreamscape/Structures/SM_Bridge*", "tags": ["bridge"]}` because the existing bridge rule does not match the `SM_` prefix.

- [ ] **Step 2: Run the world tool tests**

Run: `py -3.14 -m unittest discover -s tools/tests -p "test_world_*.py"`
Expected: OK. Then `py -3.14 -m worldkit assets --untagged` (from `tools/world`) lists no `Models/Dreamscape` asset.

- [ ] **Step 3: Shape sheets**

Run `py -3.14 -m worldkit assets --sheets` and copy the sheets that contain Dreamscape assets to `generated/world/review/dreamscape-import/sheets/`.

- [ ] **Step 4: Build the showcase world**

`build_showcase.py` creates a throwaway world `Worlds/DreamscapeShowcase` in the worktree's `data/client` (never committed): a flat page, and every Dreamscape mesh as an entity in rows, one row per category, spaced by each mesh's footprint from `bounds.json` plus 2 m, in manifest order. It writes `out/showcase_rows.json` with each row's start, end and the names in order. Model the world's files on `Worlds/Collision` (terrain page, `.hwld`, entities via worldkit's `.wobj` writer).

- [ ] **Step 5: Capture engine pictures**

For each row, one or more `--capture-view` shots at 1920x1080 looking at the row from 15–40 m (far enough to hold 6–8 meshes), daytime. For the `Trees` and `Foliage` rows, a second set with `--prepass`. Save to `generated/world/review/dreamscape-import/engine/<Category>_<n>.png`.

Expected: every picture shows meshes with textures; none shows a grey grid material (the engine's missing-material look), black cards, or opaque leaf rectangles. Look at every picture. A defect goes back to the task that owns it (4 for materials, 3 for transforms) and the picture is taken again.

- [ ] **Step 6: Remove the showcase world**

Delete `Worlds/DreamscapeShowcase` from the worktree. `git -C data/client status --short` shows nothing outside `Models/Dreamscape` and `Textures/Dreamscape`.

- [ ] **Step 7: Commit the tags**

```powershell
git add tools/world/asset_tags.json
git commit -m "Tag Dreamscape assets for the world catalog"
```

---

### Task 7: Review packet and hand-over to the user

**Files:**
- Create: `generated/world/review/dreamscape-import/README.md` (gitignored)
- Modify: the `data/client` gitlink in the worktree

- [ ] **Step 1: Write the review README**

Contents, in this order: how many meshes, materials and textures were imported; the size added to `data/client` (`git -C data/client count-objects -vH` before and after, and the working-tree size of the two new folders); a table of every mesh that is broken, unfinished-looking or doubtful, each with a picture reference and a proposal (fix, or leave out); what was not ported (wind, POM, virtual-texture blending, blueprints, effects); the paths of the pictures.

- [ ] **Step 2: Record the data commit in the worktree**

```powershell
git add data/client
git commit -m "Point data/client at the Dreamscape import"
```

Do not push, and do not merge into `develop` or the data repository's `master`.

- [ ] **Step 3: Stop for the user**

Send the README's summary and the engine pictures to the user and ask which doubtful meshes stay. This is the spec's quality gate for stage 1a: plan 2 is written only after the answer.
