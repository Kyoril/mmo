# Hollow Choir Part 2: Abbey Grounds Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:executing-plans (native execution, chosen by the user). Steps use checkbox syntax.

**Goal:** The way from the west gate to the dungeon door looks finished: rock walls instead of bare terrain, a pilgrim gate, a real churchyard, a ruined nave and a framed view back.

**Architecture:** Rock walls are world models written by a generator (`generated/hollow_choir_part2/`, not tracked) through `mmo_edit --apply-prop-kit`; the jobs are tracked in `data/world/kits/`. Single pieces go in through dressing passes (`tools/world/dress.py`, manifests in `data/world/passes/`), groves through the PCG graph `AbbeyWoodland`. A data test pins what must stay true.

**Spec:** `docs/superpowers/specs/2026-12-22-hollow-choir-quests-and-grounds-design.md`, section 9. Cliff sample `s7_5` approved by the user on 2026-12-22 ("Ja, so weiterbauen").

## Global Constraints

- The course of the path, `HollowChoir_WestFront.hkit`, courtyard, portal, portal building, environment and fog of zone 27 stay as they are.
- No `SM_stone_06` on rock walls, no bare terrain wall in view of the path, one material family for all rock (`Models/HollowChoir/Materials/Abbey*`).
- Nothing solid within 2.5 m of the middle of the path; every spawn of zone 27 keeps 1.5 m of free ground.
- At four points (fork, ascent, arch, nave) the frame costs at most 10 % more than before; otherwise it is thinned out before landing.
- PCG only through `abbeyGrove`/`abbeySpire`/`abbeyClear` controls. World saves restore the mesh name table of `Development.hwld`.
- `data/client` commits first, then the pointer. `mmo_edit` closed for every write.

## Review Focus

- A player walks off the path between or behind the rocks: no spot to get stuck in, no hole to look into the hill.
- Creatures and lamps of part 1: none inside a rock, all reachable, guards still pull the same way.
- The view from far away (Briarwatch camp, kings road): walls do not pop in or out.
- Night: rocks neither black nor glowing beside the moonlit terrain.
- Camera collision in the ascent: the camera does not end up inside a rock.

### Task 1: Rock walls

**Files:** Create `data/world/kits/abbey_cliffs_{west,gate,ascent,north}.json`, `tools/tests/test_hollow_choir_grounds.py`; data/client: `Models/HollowChoir/AbbeyCliffs_{West,Gate,Ascent,North}.hwmo`, materials `AbbeyCliff_01..08.hmi`, `AbbeyRock_01..02.hmi`, `Textures/HollowChoir/T_AbbeyCliff_D.htex`, four `.wobj`.

| Model | Area (x, z) | Seen from |
|---|---|---|
| West | 58–100, 368–426; the approved sample is its core | path, ponds |
| Gate | 68–130, 424–458 | fork, west gate |
| Ascent | 70–100, 318–392 | switchback |
| North | 68–100, 292–340 | ponds, north shore |

- [ ] Test `test_walls_stand`: each of the four jobs has its world model on disk, exactly one placement with the job's id, every mesh and material on disk. `test_no_boulders_on_walls`: no `SM_stone_06` where the terrain within 3 m is steeper than 38° in x 55–130, z 290–460. `test_path_is_free`: no solid prop of the kits nearer than 2.5 m to the path line. Run it: fails (no job).
- [ ] Generator: rocks along terrain contour lines (storeys every 9 to 11 m), shelves, foot blocks, rubble, plants; same recipe and materials as `s7_5`. Pictures per wall by day, all four by night.
- [ ] Apply, remove the boulders on the walls, run the test: passes. Commit.

### Task 2: Pilgrim gate at the fork

Two broken columns, the rest of a lintel on the ground, two burning lanterns, three gravestones around (59, 498). Pass `20261222-dungeon_entrance-1`.
- [ ] Test `test_pilgrim_gate`: two columns 5 to 8 m apart on both sides of the path within 15 m of (59, 498), a lantern within 3 m of each, middle free. Fails, build, pictures by day and night, passes, commit.

### Task 3: Ponds and grave lamps

- [ ] Test `test_no_desert_ferns`: no `SM_Fern1`/`SM_Fern3` in x 30–200, z 290–510. `test_lamps_have_graves`: a gravestone within 2.5 m of each of the six lamps of quest 124/134. Fails.
- [ ] Ferns replaced by `Bush`/`Shrub`; at least 25 more rushes along the shore, four pieces of dead wood; pictures; passes; commit.

### Task 4: Churchyard

- [ ] Test `test_churchyard`: at least 24 gravestones on the lawns x 130–170, z 310–378, all facing east within 15°, none in the church walls, two dead trees at least 1.4 times the usual size. Fails.
- [ ] Rows north and south of the nave, sunken wall pieces, high grass, ivy; the round leaf tree goes; pictures; passes; commit.

### Task 5: Nave

- [ ] Test `test_nave_aisle`: rubble, at least two fallen columns and four remains of pews inside the nave; an aisle 5 m wide stays free of solid props from end to end. Fails, build, pictures, passes, commit.

### Task 6: West hollow and the view back

- [ ] Grove controls at the edges of x −10–50, z 310–380 and left and right of the axis through the arch; `AbbeyWoodland` gets two more kinds of tree. Test `test_grove_kinds`: at least six tree meshes in the graph, no tree within 6 m of the axis. Pictures from b15, b16; commit.

### Task 7: Navigation, cost, whole check

- [ ] `nav_builder` for map 0, minimaps and far terrain of the touched pages, routes fork → arch → every lamp, register and spawn: no longer than before by more than 5 %, 0 unreachable.
- [ ] Frame time and draw calls at the four points before and after with the real client; result in the review folder.
- [ ] All tool tests, lint, E2E `abbey_grounds_solo`, `crypt_quest_chain`, `daily_quest_reset`; bible 3.9; then one independent review of part 2.
