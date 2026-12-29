# Falwyn Expansion, Plan 3c: Finishing the Bergsee — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The Bergsee region that the user accepted on map 0 becomes shippable: real navmesh, minimaps and world map, far-terrain bake, atlas and bible entries, its glide lines flown once by the E2E bot, a green gate and a fresh whole-branch review, so the user can `/ship` it.

**Architecture:** No new content. Engine bakes (`nav_builder`, `mmo_edit --bake-minimaps / --bake-terrain-lod`) refresh derived data for the massif's pages only; the tooling-side atlas and the bible get the region's places as placeholders for the user to confirm; one E2E scenario flies the glide lines on map 0 through the real server; the quality gate and a fresh reviewer close the branch.

**Tech Stack:** `nav_builder`, `mmo_edit`, `tools/world` (atlas, bible, worldkit, render_map), E2E harness (`tools/e2e/e2e_run.ps1`, Lua scenario API in `e2e/README.md`), `tools/gate/verify.ps1`.

**Spec:** [docs/superpowers/specs/2026-11-26-falwyn-bergsee-design.md](../specs/2026-11-26-falwyn-bergsee-design.md) sections 5 (atlas pins), 6 (order step 3) and 7 ("flown once"); [the expansion design](../specs/2026-11-26-falwyn-expansion-design.md) section 7. Plan 3b's ledger holds the rulings this plan builds on.

## Global Constraints

- Worktree `D:/mmo-falwyn-expansion`, branch `feature/falwyn-expansion`; `data/client` and `data/editor` on their branches of the same name. Never push. Nothing is merged into `develop` or a data `master` in this plan; the plan ends with the user's `/ship` decision.
- Derived data is committed only for what the Bergsee changed: navmesh, minimap, far-terrain and world-map files of pages 30–33 × 28–32 (the massif and its ring, the Northroad strip). Files of other pages that a bake rewrites are restored (`git checkout`), and the review packet says so.
- The atlas is tooling-side JSON; every new place and zone band gets `status: placeholder` with an `ask`. Canon entries (e.g. road `northroad`) are not edited; the extension is its own placeholder road.
- Bible text follows its own legend (section 1 of `docs/world/bible.md`): facts read from data are marked as such, intent from the design as intent. German addressing rule does not apply (the bible is English).
- After every unattended `mmo_edit` run, `git checkout` `Worlds/Development/Development.hwld` if only its HSEM palette changed, and page `33_29.tile` if a run rewrote it.
- No `src/` change. An engine defect found on the way is reported, not fixed here.
- Python `py -3.14`; one-off scripts stay in `D:\tmp\dream_import\plan3\`.

## Review Focus

1. **A bake rewrites pages outside the region** (stale-builder improvements, a full minimap bake). Expected: only pages 30–33 × 28–32 change. Check: Tasks 1–3 compare file lists before/after and restore the rest.
2. **The real navmesh differs from the scratch one that passed 20/20.** Expected: same builder, same data, same result. Check: Task 1 reruns `check_nav.py` against `data/editor/nav`.
3. **The world map shows the massif as sea or with holes.** Expected: the four pages drawn from their new minimap tiles. Check: Task 2 renders the world-map art around the massif.
4. **An updraft lifts the bot in the editor numbers but not on the server.** Expected: the server accepts the glide (no violation, bot stays connected) and the column lifts. Check: Task 5's E2E scenario.
5. **The gate's step selection skips what the branch can break.** Expected: the fast gate runs the steps `select_steps.py` picks for the changed paths; the E2E scenario of Task 5 runs in addition. Check: Task 6 records the selected steps.

---

### Task 1: The real navmesh

**Files:** `data/editor/nav/Development/<x>_<z>.nav` for pages 30–33 × 28–32 (as changed), maybe `data/editor/nav/Development.map`.

- [ ] **Step 1:** Rebuild `nav_builder` (Release) so no stale builder runs. Build into a fresh scratch dir: `nav_builder -d data/client -w Development -o generated/world/bergsee_nav_final -p data/editor/data -j 16`.
- [ ] **Step 2:** Compare every `.nav` file and `Development.map` of the scratch build with `data/editor/nav`. Expected: differences on pages 30–33 × 28–32. Differences elsewhere are recorded by page and left out.
- [ ] **Step 3:** Copy the region's changed files into `data/editor/nav`; copy `Development.map` only if it differs, and record why.
- [ ] **Step 4:** Point `check_nav.py` at `data/editor/nav` (a `--nav` argument) and run it. Expected: 20/20.
- [ ] **Step 5:** Commit in `data/editor`: "Rebuild the navmesh of the Bergsee pages".

### Task 2: Minimaps and world map

**Files:** `data/client/Textures/Minimaps/Development/*.htex` of the region's pages, `data/client/Textures/WorldMap/Development/**` as rebaked.

- [ ] **Step 1:** `mmo_edit --bake-minimaps Worlds/Development/Development.hwld --region 30,28,33,32`. Expected: log lists the region's pages; the world map rebakes at the end.
- [ ] **Step 2:** `git status` in `data/client`: minimap tiles outside the region that changed are restored. World-map files are kept as a whole (the art pyramid is one bake).
- [ ] **Step 3: Check.** Render the minimap tiles of the region into one image and the world-map art around (0, −1000) (decode with the material skill's `htex_tool`); look at them: the massif, lake and path are visible, no sea or holes on the four pages.
- [ ] **Step 4:** Commit in `data/client`: "Bake the Bergsee minimaps and the world map".

### Task 3: Far-terrain bake

**Files:** the far-terrain (`.tlod`) files `--bake-terrain-lod` writes for stale pages.

- [ ] **Step 1:** `mmo_edit --bake-terrain-lod Worlds/Development/Development.hwld` (stale pages only; the PCG and terrain runs marked 3+ pages stale).
- [ ] **Step 2:** Keep only the region's files (restore others, record them). Capture `01_from_northroad` and a view from Oakenshire's north gate with `--far-radius 4` to see the massif from afar; compare with plan 3b's pictures.
- [ ] **Step 3:** Commit in `data/client`: "Rebake the far terrain of the Bergsee pages".

### Task 4: Atlas and bible

**Files:** `data/world/atlas/map_0.json`, `docs/world/bible.md` (main repo).

- [ ] **Step 1: Test first.** `D:\tmp\dream_import\plan3\test_atlas.py`: the atlas has zone band `areaId 5` and the places below with `status placeholder`, each inside zone 5 per worldkit (`area_at`), each with an `ask`; road `northroad_mountain` from (11.3, 171.1) along the painted route to (0, −560); `tools/world/lint.py --map 0` reports nothing new against `lint_baseline.json`. Run: fails.
- [ ] **Step 2: Atlas.** Zone band 5 "Mage Tower" (no level band yet: `ask` names it). Places (kind, centre, radius): `bergsee` landmark (85, −1052) 120; `mage_tower` landmark (42, −1055) 20; `bergsee_notch` landmark (74, −930) 25; `bergsee_west_ledge` landmark (−95, −1010) 10; `bergsee_north_ledge` landmark (70, −1195) 10; glider places as landmarks with the place type in the name and the ask "glider secret — what is found here is for the follow-up project": `the_needle` (−181, −1040) 8, `gorge_grotto` (121, −777) 8, `floating_islands` (105, −1133) 40, `tower_top` (42, −1055) 10, `gorge_shelves` (178, −745) 100. Road `northroad_mountain` placeholder with the route points of `northroad.py` plus the path legs.
- [ ] **Step 3: Bible.** In 3.1 replace "Mage Tower (zone 5) … no terrain" with a pointer to a new section **3.13 The Bergsee (zone 5, Mage Tower)**: where it is, what stands there (data facts), the way in (path, two bridges, notch), the five glider places and updrafts 30–34, and what is intent only (secrets' content, quests: follow-up project).
- [ ] **Step 4:** Run the test. Expected: pass. Render `render_map.py --map 0 --zone 5 --out generated/world/review/bergsee/zone5.png` and look at it.
- [ ] **Step 5:** Commit (main repo): "Add the Bergsee to the atlas and the world bible".

### Task 5: The glide lines, flown once

**Files:** Create `e2e/scenarios/bergsee_glides.lua` (main repo).

- [ ] **Step 1: Write the scenario** after `traversal_glide.lua`'s pattern (glider item 181, full Vigor, GM worldport, `SetLandingHeight`, `Jump`, `OpenGlider`, `SetGlideDirection`, `WaitUntilLanded`), on map 0, three flights:
  1. **North ledge updraft:** worldport onto the north ledge (70, 101, −1195), jump in column 30, glide towards floating island 1; assert the column lifts the bot above 118 m before it leaves the column.
  2. **Notch to shelf 1:** worldport to the notch path leg above the canyon head (105, 67, −915), jump, glide towards shelf 1 (148, −835); record the height when the bot is nearest above the shelf; assert it is at least 1.5 m above 38 m.
  3. **Island column:** worldport beside the tower (54, 72, −1055), jump in column 34; assert the lift reaches above 130.5 m (the attic floor).
  Each flight asserts the bot is still connected and gliding until it lands (the server accepted every glide packet), and logs height, Vigor and distance.
- [ ] **Step 2:** Run only this scenario with the E2E harness (`powershell -File tools/e2e/e2e_run.ps1 -Scenario bergsee_glides`; `MMO_E2E_MYSQL_PASSWORD` must be set; header directives `-- e2e-own-character:` and `-- timeout:` as in `traversal_glide.lua`). Expected: green. If the harness cannot run unattended here (no MySQL password in the environment), stop that step, say so in the review packet, and leave the flights to the user.
- [ ] **Step 3:** Commit (main repo): "test(e2e): fly the Bergsee glide lines on map 0".

### Task 6: Gate and fresh review

- [ ] **Step 1:** `powershell -File tools/gate/verify.ps1 -Tier fast` on the branch (Python 3.14 first on PATH). Record the steps `select_steps.py` chose. Expected: green.
- [ ] **Step 2:** Fresh whole-branch review (executing-plans' final review): review package from `merge-base develop HEAD` to HEAD, the three plans of the Bergsee (3a, 3b, 3c) and the design, Review Focus sections, and all `Ruling:` lines of the 3a/3b/3c ledgers. The reviewer also gets the data commits' list (both submodules) with their purpose, since the main diff shows only gitlinks.
- [ ] **Step 3:** Critical/Important findings: one fix pass, each fix with a test that fails first, suite green. Minors to the ledger.
- [ ] **Step 4:** Review packet `H:\mmo\generated\bergsee-finish\README.md`: what changed in this plan, test and gate results, the rulings of all three plans with their costs, deferred minors, and what landing needs (data branches onto their `master`, then `/ship`, push by the user; data gitlinks must be on GitHub `master` before develop is pushed).
- [ ] **Step 5:** Stop for the user: ask whether to land it (the user types `/ship`; landing the data branches on `master` first is done on their yes).
