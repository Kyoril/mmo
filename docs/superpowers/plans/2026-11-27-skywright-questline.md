# Skywright Questline Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Five quests in and around Haven, from level 10, that give the player Dash and the first glider and teach gliding and updrafts.

**Architecture:** This is pure game data, no engine code.
- The data goes in through the quest, NPC and item skill scripts (`.agents/skills/mmo-*/scripts/*_json.py --backup`) into `data/editor/data/*.data`.
- The mirrored tables are copied byte for byte to `data/client/ClientDB/`.
- A data guard test (`tools/tests/test_skywright_quests_data.py`) pins the chain.
- An E2E scenario plays it through the real server.
- Placement is surveyed first and signed off by the user on a map render before any data is written.

**Tech Stack:** protobuf game data, skill scripts (Python 3.14), worldkit/lint/report/render_map, `tools/xp_audit.py`, e2e_client Lua.

**Spec:** `docs/superpowers/specs/2026-11-25-skywright-glider-questline-design.md` (Part 4)

## Global Constraints

- Every quest sets `rewardxp` **and** `rewardclassxp` (user rule).
- Quest rewards and collect objectives are never grey (quality ≥ 1; keepsake ≥ 2).
- Every quest ends at an NPC turn-in. No `AutoRewarded`, no `starttriggers` (never run). Exploration credit only through `QuestExplorationCredit` with a `QuestStatus` condition.
- Texts in enUS and deDE at least; frFR/ruRU get placeholders if the data carries those locales (follow the Haven Road quests). deDE addresses the player with Ihr/Euch/Euer, never du/dich/dein.
- Next free ids (re-check at Task 2):

  | Table | Next free id |
  |---|---|
  | quests | 95 |
  | units | 151 |
  | objects | 24 |
  | object displays | 16 |
  | items | 182 |
  | item displays | 241 |
  | area triggers | 14 |
  | triggers | 144 |
  | gossip menus | 33 |
  | conditions | 27 |
  | unit loot | 37 |
  | sound entries | 454 |
- Mirrored tables (`maps`, `area_triggers`, `object_displays`, `item_displays`, `spells`, …) must stay byte-identical between `data/editor/data` and `data/client/ClientDB`. Copy each changed mirrored file after the editor write.
- No new committed content-authoring Python (user rule): one-off scripts go to the scratchpad. The data guard test is a test, not a tool.
- `tools/world/lint.py --map 0` and `report.py --map 0` raise no new errors. `tools/xp_audit.py` coverage stays ≥ 120 %.
- Data submodules: commit on their `feature/skywright-quests` branches in this worktree; they land on master only at merge time.

## Decided by the builder (rulings on the spec)

- **The prototype is the reward of q3, not the accept item of q4.** `srcitemid` items are taken back at turn-in, which would contradict "the prototype is the player's to keep". So q3 rewards Dash (`rewardspell` 1437) **and** item 181. q4's accept text has Elowen tell the player to put it on. The re-ask gossip covers a lost prototype. *(Cost if wrong: Dash and glider arrive together at q3 instead of one quest apart; the order "Dash before the first flight" still holds.)*
- **No smithy chimneys.** Haven has no smithy. q5's updrafts are columns at Gate Island and along the Keep (placed in Task 1), which together lift the player to the Keep top. *(Cost if wrong: the story line about warm air from forges becomes warm air from the harbour and the Keep walls; texts adapt.)*
- **The sailcloth is a gossip hand-over.** The sailmaker's gossip option, while q96 is incomplete, runs a trigger. The trigger gives exploration credit for "Fetch the sailcloth" (q96 has the Exploration flag plus the ash-stave object requirement, like q87's text requirement plus item).
- **The folio drops from Thornhand Smugglers (u140) and Bosun Kerrick (u141):** 40 % on the smugglers, 100 % on the bosun, with a `QUEST_CHECK` condition (q97 incomplete). This follows the q92 / loot 36 pattern.

## Review Focus

1. **A player who abandons q98 (First Flight) or loses the prototype:** they must still be able to finish the line. The re-ask gossip gives a new prototype only while the player has none, q97 is rewarded and q98 is not.
2. **q98's markers must be reachable only by gliding:**
   - Mid-air, no walkable surface within reach.
   - Not passable by a jump or a fall from any walkable point.
   - Each one lies on the descent path of a glide from the start point.
3. **q99 (On Warm Air) must not strand the player:** the flag stands where a walkable way down exists or where a glide brings the player down safely, and the updrafts actually reach it.
4. **A player without the glider who walks into q99's updrafts or q98's markers:** nothing happens (the trigger conditions check quest status; the updrafts lift only gliders).
5. **Turn-ins at 10 for a level-10 class:** `rewardclassxp` is non-zero on all five quests. The E2E turn-ins see class XP rise.

---

### Task 1: Placement survey and the user's sign-off

**Files:**
- Create: `generated/world/review/skywright-quests/` (README.md with a placement table, before.png, after-plan.png). This is a review packet, as for the Haven Road quests.
- Create: `docs/skywright-quests.md`: the placement table and the reasons for each spot, kept with the data.

**Interfaces:**
- Produces a placement table that Tasks 2 and 3 copy verbatim. Each row is one of the following, with position (x, y, z), facing and size:
  - Elowen (harbour workshop, prefer Gate Island's east house at (-653, 0.2, 884), clear of Lysa Fairwind u143 at (-672, 1.0, 886));
  - the sailmaker (harbour);
  - 6 ash-stave objects (River Valley, atlas `river_valley` (-509, 656), r 170, off roads and clear of Old Tam);
  - q98's start point on the Keep or town wall (a walkable surface checked in collision);
  - 3 marker spheres;
  - q99's updraft columns (box sizes and strengths);
  - the flag object on the Keep top (walkable, reachable by the updrafts, with a way down).

- [ ] **Step 1: Survey the walkable heights.**
  - For each candidate point, run `cd tools/world; python -m worldkit query --map 0 --at X Z` for terrain.
  - For Keep and wall surfaces, use the walkable collision: the world server's collision or the nav mesh tiles of `Development`, via a scratch script (scratchpad, not committed). Alternatively capture views with the collision overlay; see memory `inn-simple-collision`.
  - Record the wall-walk height, the Keep top or roof walkable height and the court height under each marker.
- [ ] **Step 2: Check the marker rule numerically.**
  - Per marker, the vertical gap to every walkable surface within 15 m horizontally must be at least 6 m.
  - The marker must lie on the glide path from q98's start: sink 2.5 m/s at 10 m/s forward means a drop of 1 m per 4 m. Markers are radius 4 spheres along that slope.
  - No walkable point may be within jump reach: 1.25 m up plus a 7 m/s run for the jump time.
- [ ] **Step 3: Check the updraft rule numerically.**
  - The columns (strength 8) must overlap vertically from glide-reachable start heights up to the flag's height + 3 m.
  - The flag must stand within 6 m horizontally of the top column's edge.
- [ ] **Step 4: Render the review images.**
  - Run `python tools/world/render_map.py --map 0 --zone haven --dump-state generated/world/review/skywright-quests/before.json`.
  - Make an annotated after-plan image (scratch script) with all planned points. Write README.md.
- [ ] **Step 5: Send the user the images and the table** (`SendUserFile`), and **wait for the user's sign-off** before Task 2. This is a spec requirement: the user signs off placements visually. Ledger the outcome.
- [ ] **Step 6: Commit** `docs/skywright-quests.md` (the review packet stays untracked, as generated/ is).

### Task 2: NPCs, items, objects, loot

**Files (data, via the skill scripts with `--backup`):**
- `data/editor/data/units.data`, `maps.data` (spawns), `items.data`, `item_displays.data` (if new looks), `objects.data`, `object_displays.data` (if new looks), `unit_loot.data`, `conditions.data`.
- Mirrored copies in `data/client/ClientDB/` for `maps`, `item_displays`, `object_displays`.
- Test: `tools/tests/test_skywright_quests_data.py` (new, modelled on `test_haven_road_data.py`, skips without protoc).

**Interfaces (ids fixed here, used by Tasks 3-4):**
- **u151 Master Elowen Marsh "the Skywright":**
  - human female, friendly, level 12, vendor flags none;
  - gives q95 end, q96-q99 start/end;
  - gossip menu 33.
- **u152 the sailmaker:** name chosen in Task 1, e.g. "Bram Tollen, Sailmaker"; friendly, gossip menu 34.
- **Items:**
  - 182 Seasoned Ash Stave: quest item, quality 1, stack 6.
  - 183 Waxed Sailcloth: quest item, quality 1.
  - 184 Elowen's Folio: quest item, quality 1.
  - 185 the keepsake: quality 2, e.g. "Skywright's Pennant", a non-combat trinket with no stats, or a tabard if a tabard display fits.
- **Objects:** 24 Ash Stave Pile (QuestObject, `requiredquest` 96, used 6×); 25 Skywright Flag (QuestObject, `requiredquest` 99, used once). Displays come from existing object displays where possible; a new display id is 16+.
- **Loot 37:** item 184, 40 % on u140, 100 % on u141, condition 27 (QUEST_CHECK, q97 incomplete). It is appended to the units' `unitlootentries`.
- **Conditions 27+:**
  - 27 = q97 incomplete;
  - 28 = q96 incomplete;
  - 29 = q97 rewarded;
  - 30 = q98 not rewarded;
  - 31 = no item 181 (if a has-item condition type exists; otherwise ledger a ruling and gate the re-ask on quest status only).

- [ ] **Step 1: Write the failing data test.** `test_skywright_quests_data.py` asserts:
  - u151 and u152 exist and are spawned once on map 0 at their placement-table positions (±0.5).
  - Items 182-185 exist with quality ≥ 1 (185 ≥ 2) and enUS/deDE names.
  - Objects 24 and 25 have type QuestObject with `requiredquest` 96 / 99.
  - Loot 37 holds item 184 under condition 27, and u140/u141 reference it.
  - The mirrored ClientDB files are byte-identical to the editor copies.
- [ ] **Step 2: Run it, expect FAIL.**

Run: `py -3.14 -m pytest tools/tests/test_skywright_quests_data.py -q`, or through `tools/gate/run_tool_tests.py`.
Expected: failures on the missing ids.

- [ ] **Step 3: Apply.**
  - Apply the data through `apply_npc_json.py --apply-spawns --backup`, `apply_item_json.py --backup` and the object/loot/condition paths the skills document. Draft JSON goes in the scratchpad.
  - Copy the mirrored files to ClientDB.
  - Run `lint.py --map 0 --draft` for the NPC drafts first.
- [ ] **Step 4: Run the test, expect PASS.** Then run `python tools/world/lint.py --map 0` and `report.py --map 0` (no new errors).
- [ ] **Step 5: Commit**

Commit data/editor and data/client on their feature branches, then the superproject: `feat(data): Skywright NPCs, items, objects and loot`.

### Task 3: Quests, triggers, area triggers, gossip

**Files:**
- `quests.data`, `triggers.data`, `area_triggers.data` (plus ClientDB copy), `gossip_menus.data`, `units.data` (quest lists).
- Test: extend `tools/tests/test_skywright_quests_data.py`.

**Interfaces:**
- **Quests 95-99,** all `minlevel` 10, `questlevel` 10, chained by `prevquestid`: 96←95, 97←96, 98←97, 99←98.

  | Quest | Giver → ender | Requirements | Reward |
  |---|---|---|---|
  | 95 Wings over the Basin | u98 → u151 | none (talk) | rewardxp/classxp 400, money 50 |
  | 96 Ash and Sailcloth | u151 → u151 | object 24 ×6 + Exploration flag ("Fetch the sailcloth from u152") | 1400/1400, money 150 |
  | 97 The Stolen Folio | u151 → u151 | item 184 ×1 | 1600/1600, `rewardspell` 1437 (Dash), reward item 181 |
  | 98 First Flight | u151 → u151 | Exploration flag (3 markers, text requirements) | 1600/1600 |
  | 99 On Warm Air | u151 → u151 | object 25 ×1 | 1800/1800, reward item 185 |

  - The amounts are starting values. Task 4's `xp_audit.py` may adjust them so coverage stays ≥ 120 %, and `rewardclassxp` always equals `rewardxp` (as on q73-94).
- **q98 needs all three markers.** Use three text requirements, each credited by its own trigger in order. If one quest supports only one exploration credit, chain them instead:
  - marker 1's trigger sets a server variable or step;
  - the last marker gives `QuestExplorationCredit` only when the earlier ones were passed;
  - otherwise ledger a ruling: the final marker alone credits, and markers 1-2 only show emotes or texts.
  - Check how q87/q93 count multiple parts and choose the supported way.
- **Area triggers:**
  - 14-16: q98 marker spheres, `on_enter_trigger` 144-146, each conditioned on `QuestStatus(98) == incomplete`.
  - 17-19 (more if Task 1 needs them): q99 updraft columns with `updraft_strength` (8 unless Task 1 says otherwise), no on-enter trigger.
- **Triggers:**
  - 144-146: q98 marker credit.
  - 147: sailmaker gossip → `QuestExplorationCredit` 96 (condition q96 incomplete).
  - 148: Elowen's re-ask gossip → give item 181. Use the trigger action that adds an item; if none exists, ledger and use a quest-free path the engine supports.
- **Gossip:**
  - menu 33 (Elowen) with the re-ask option, condition 29 ∧ 30 (∧ 31);
  - menu 34 (sailmaker) with the hand-over option, condition 28.
- **Texts:** quest title, description, objective and completion texts for enUS and deDE (Ihr/Euch), written in the tone of the spec (grounded, a little humorous, no magic in the glider). They link to the end of the Thorn story without requiring it.

- [ ] **Step 1: Extend the data test.** Assert:
  - The chain 95-99 (prev ids) and level 10.
  - `rewardclassxp` > 0 and equal to `rewardxp` on all five.
  - q97 rewards spell 1437 and item 181; q99 rewards item 185.
  - Markers 14-16 exist on map 0 with their on-enter triggers and conditions.
  - Updrafts 17+ have strength > 0.
  - Gossip menus 33/34 have their conditioned options.
  - ClientDB `area_triggers.data` is byte-identical.
- [ ] **Step 2: Run, expect FAIL.**
- [ ] **Step 3: Apply** with `apply_quest_json.py --backup` (chain in prerequisite order) and the trigger, area-trigger and gossip writes. Copy area_triggers to ClientDB.
- [ ] **Step 4: Run, expect PASS.** Run lint and report (no new errors).
- [ ] **Step 5: Commit** (data branches first): `feat(data): the Skywright questline 95-99`.

### Task 4: XP audit, E2E playthrough, gate

**Files:**
- Create: `e2e/scenarios/skywright_quests.lua` (header `-- e2e-own-character: sky`).
- Modify: `docs/skywright-quests.md` (final ids, how to test).

- [ ] **Step 1: XP audit.** Run `python tools/xp_audit.py`. Expected: coverage ≥ 120 %. If not, raise the quest XP (and the matching `rewardclassxp`), then re-run the data test.
- [ ] **Step 2: Write the E2E scenario.**
  1. `GM.SetLevel` or the equivalent to level 10.
  2. Accept q95 at u98 and turn it in at u151.
  3. q96: use 6 ash piles (GM teleport next to each, `CastSpellOnObject`/use), and pick the sailmaker gossip option.
  4. q97: `GM.CreateMonster(141)`, kill it, loot item 184, turn in. Check that Dash is known and item 181 is in the bags.
  5. q98: equip 181. Worldport to q98's start point, then `SetLandingHeight`, `Jump`, `OpenGlider`, `SetGlideDirection` along the marker line. Send `SendAreaTrigger` for each marker as the bot passes within its radius (poll the position). Land, turn in.
  6. q99: glide into the first updraft column and ride the columns up. If the bot cannot steer between columns reliably, worldport to the top column's base inside the updraft. Land on the flag platform, use the flag, turn in. Check item 185.
  7. Check that `rewardclassxp` was received after each turn-in (class XP rises; see `GetClassXp` or the equivalent query in the API; if none exists, check character XP and ledger it).
- [ ] **Step 3: Run it.**

Run: `powershell -File tools/e2e/e2e_run.ps1 -Scenario skywright_quests`
Expected: green. On red, debug with superpowers:systematic-debugging; data fixes go back through Tasks 2-3's test.

- [ ] **Step 4: Run the whole E2E suite.**

Run: `powershell -File tools/e2e/e2e_run.ps1`
Expected: exit 0.

- [ ] **Step 5: Commit**

Commit: `test(e2e): play the Skywright questline through`.

- [ ] **Step 6: Fast gate**

Run: `tools/gate/verify.ps1 -Tier fast` with `MMO_GATE_PYTHON` set.
Expected: GREEN.
