# Feedback hub pictures: implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** An entry that waits for the maintainer's decision shows up to three before/after pictures of what the loop built.

**Architecture:** The loop parks a build as today and queues its pictures. A read-only AI step orders them, the loop takes
them with `ui_test` and `mmo_edit` in its own worktree, the AI step looks and may correct twice, then the set goes to the
bug API and the web page shows it. Windows go through the whole path first, then places, then figures.

**Tech stack:** Python 3 standard library (loop), C++17 (`ui_test`, `mmo_edit`, new library `character_outfit`), Node/Express/
Mongoose (API), React/MUI (web UI).

**Spec:** [2026-12-30-feedback-hub-pictures-design.md](../specs/2026-12-30-feedback-hub-pictures-design.md)

## Global constraints

- Repositories and branches: `E:/mmo-feedback-hub` on `feature/feedback-pictures`; API `E:/mmo-error-report-feedback` and web UI
  `E:/mmo-error-report-ui-feedback`, each on a new `feature/feedback-pictures` from its `master`.
- Never push. Never touch the loop's worktrees, `artifacts/bug-loop`, `H:/mmo-nightly` or the live API. Test servers bind
  to 127.0.0.1.
- At most 3 pairs, 6 files, 4 MB per file, PNG or JPEG. Title 120, remark 300, scenario Lua 4000 characters. Two corrections.
  45 minutes per entry from the moment the lock is held, 2 minutes waiting for the lock, 3 attempts, no start with fewer
  than 10 AI calls left today.
- A picture problem never delays, blocks or loses a build. No picture code runs before `_park` has released the entry.
- Texts the AI writes for the page are German; page chrome, logs and code are English.
- Code style of `CLAUDE.md`: tabs, Allman braces, copyright header, Doxygen on public members. Python with tabs.
- Commits end with `Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>`. The fast gate runs once, on the final commit.

## Review focus

1. The loop is killed between two picture stages: after a restart the build is still parked and the pictures are tried again
   (Task 7, `test_a_kill_between_the_stages_costs_an_attempt_only`).
2. The maintainer decides while pictures are taken: the decision runs in the next poll, nothing is published (Task 7,
   `test_a_decision_meanwhile_drops_the_pictures`).
3. A player's text makes the AI write scenario Lua that wants files, processes or an endless loop (Task 3 sandbox tests,
   Task 5 `test_a_scenario_that_never_ends_is_killed`).
4. A refix produces a new build while the old set is on the page: the old pictures disappear at once (Task 1,
   `a new head removes the old set`).
5. The build adds a window, creature or map that `base` does not have: "New", not an error; a crashed tool: an error, not "New"
   (Task 5, `test_new_and_broken_are_told_apart`).

---

## Stage 1: windows, the whole path

### Task 1: API stores pictures

**Files:** create `src/models/BugPicture.js`, `src/utils/validatePictures.js`, `src/utils/pictureCleanup.js`, `tests/bugPictures.test.js`;
modify `src/models/Bug.js`, `src/routes/bugRoutes.js`, `src/index.js`, `README.md`.

**Interfaces (produced):**
- `PUT /api/bugs/:id/pictures/files/:head/:name`, raw body `image/png` or `image/jpeg`, 4 MB. `:head` = 40 hex, `:name` =
  `^[1-3]-(before|after)$`. 204; 400 wrong name, head or content (magic bytes); 413; 404; 409 as below.
- `PUT /api/bugs/:id/pictures`, body `{ actor, pictures: { head, state: 'pending'|'ready'|'none', reason, items } }`, item
  `{ title, kind: 'window'|'place'|'figure', remark, before: name|null, after: name|null, note }`, `note` one of
  `'' | 'new' | 'no-before' | 'same' | 'data-differs'`. 200 with the presented entry. An empty body answers 400 before the
  entry is looked up, like the proposal route.
- Both answer 409 unless the status is `pr_open` or `needs_decision` and no decision is pending.
- `GET /api/bugs/:id/pictures/files/:head/:name`: the bytes with their type and `Cache-Control: private, max-age=31536000, immutable`.
- `Bug.pictures` (default null, excluded from lists); `BugPicture { bug, head, name, mime, data, createdAt }`, unique on
  `bug+head+name`.
- `deleteOldPictures(now)`: removes files of entries that are `resolved`, `wontfix` or `duplicate` and unchanged for 90 days,
  and unpublished files older than one day; run at start and every 24 h (`unref`).

- [ ] **Step 1: failing tests** in `tests/bugPictures.test.js`: upload then publish then read back the same bytes; every limit
  and wrong value above; a text file named as PNG is 400; `ready` naming a file that was not uploaded is 400; 409 with a pending
  decision and for status `triaged`; `a new head removes the old set` (publish `pending` for head B: `pictures.head` is B, the
  files of A answer 404); a review diff with different text sets `pictures` to null, the same text keeps it; list responses
  have no `pictures`; publishing sends one `updated` event; the cleanup keeps day 89 and removes day 91.
- [ ] **Step 2:** `npx jest tests/bugPictures.test.js` fails with 404 on the new routes.
- [ ] **Step 3:** implement; publishing is one atomic `findOneAndUpdate` with the same conditions as the check.
- [ ] **Step 4:** `npx jest` passes completely.
- [ ] **Step 5:** commit `feat: before and after pictures of a parked build`.

### Task 2: the page shows them

**Files:** create `src/services/pictures.ts`, `src/components/PicturesPanel.tsx`, tests for both; modify `src/services/bugService.ts`
(types), `src/components/DecisionPanel.tsx`, `nginx/default.conf.template`, `nginx/README.md`, `src/setupProxy.js`.

**Interfaces:** `Bug.pictures?: PictureSet | null` as in Task 1; `pictureUrl(bugId, head, name): string`;
`noteText(note): string`; `<PicturesPanel bug={bug} />`, placed in `DecisionPanel` after the design question and the park
reasons and before the diff.

- [ ] **Step 1: failing tests:** no set renders nothing; `pending` "Pictures are being taken; you can already decide.";
  `none` "No picture: <reason>"; `ready` one row per item with title, `Before`/`After` labels, remark as a warning; notes
  `new` "New, did not exist before", `no-before` "The earlier state could not be taken", `same` "No visible difference",
  `data-differs` "Editor and client data differ"; a click opens a dialog whose toggle and arrow keys switch between before and
  after in place; an image that fails to load shows "Picture missing" instead of a broken icon.
- [ ] **Step 2:** `CI=true npx react-scripts test --watchAll=false` fails for the new files only.
- [ ] **Step 3:** implement; two columns from `sm`, one below. PUT on `/pictures` and below gets 403 in nginx and in
  `setupProxy.js`; GET passes with the reader key.
- [ ] **Step 4:** all tests and `CI=true npm run build` pass.
- [ ] **Step 5:** commit `feat: pictures next to the decision`.

### Task 3: `ui_test` for unattended pictures

**Files:** create `src/ui_test/lua_sandbox.h/.cpp`, `src/ui_test/picture_compare.h/.cpp`, `src/tests/ui_test_tests/` (compiles
these two files directly, needs no device); modify `ui_test_options.*`, `ui_test_app.*`, `main.cpp`, `src/tests/CMakeLists.txt`,
`src/shared/graphics/graphics_device.h` (`bool hidden = false` in `GraphicsDeviceDesc`), `render_window_d3d11.cpp`,
`tools/ui_test/README.md`.

**Interfaces (produced):**
- `--hidden`: the window is created without `WS_VISIBLE` and never activated. `--fixed-step`: every frame advances 1/60 s,
  `os.clock` follows it and `math.randomseed(1)` is set before the mocks.
- `--sandbox`; `void OpenSandboxedLibraries(lua_State* state, const std::filesystem::path& scenarioDir, std::function<double()> clock)`.
- `--require-frame <Name>`: exit code 3 when that frame does not exist or is not visible after the scenario. Otherwise as
  today: 0 fine, 1 load errors.
- `--compare <a> <b>`: prints `{"sameSize": bool, "changed": <share of pixels whose largest channel difference exceeds 8>}` and
  exits without a window.

- [ ] **Step 1: failing tests** (`[lua_sandbox]`, `[picture_compare]`): `io`, `package`, `require`, `debug`, `loadfile`,
  `string.dump`, `os.execute`, `os.getenv`, `os.remove` are nil; `os.clock` and `os.time` work; `load` runs text and refuses
  bytecode; `dofile` loads `world.lua` from the scenario folder and refuses `../`, an absolute path elsewhere and a link out
  of it; identical pictures give 0, one changed quarter 0.25, noise of 5 levels 0.
- [ ] **Step 2:** build `ui_test_tests`; the tests fail.
- [ ] **Step 3:** implement. In sandbox mode the state gets these libraries instead of `luaL_openlibs`, and `ResolveOutPath`
  refuses paths outside `--out`.
- [ ] **Step 4:** `bin/Debug/ui_test_tests.exe` passes. `ui_test --hidden --fixed-step --sandbox` over every file in
  `tools/ui_test/scenarios` reports the same errors as without the options; two runs of the same scenario compare to 0; no
  window appears. Write the measured difference into the ledger.
- [ ] **Step 5:** commit `feat: ui_test takes pictures hidden, repeatable and sandboxed`.

### Task 4: loop basics

**Files:** modify `tools/bugs/bugs.py`, `bugloop/winlock.py`, `bugloop/state.py`, `bugloop/config.py`, `bugloop/verification.py`,
`bugloop/loop.py` (`DryRunApi`); tests in `tools/tests/test_bugs_cli.py` and new `tools/tests/test_bug_loop_pictures.py`.

**Interfaces (produced):**
- `BugApi.put_picture_file(bug_id, head, name, data, mime)`, `put_pictures(bug_id, pictures, actor)`, `pictures_supported()`
  (400 yes, 404 no, like `proposals_supported`).
- `winlock.named_mutex(name=GATE_MUTEX, timeout_seconds=None)`; raises `winlock.LockBusy` after the timeout.
- `state.data["pictures"]: {bug_id: {"branch", "base", "head", "attempts", "ready", "since"}}`; `state.data["pictures_done"]:
  {bug_id: head}`; `state.data["picture_programs"]: bool` (the first build is done).
- Config: `picture_minutes=45`, `picture_attempts=3`, `picture_budget_reserve=10`.
- `Verifier.build(targets, timeout=None, parallel=False)`; `parallel` adds `-j 12 -- /p:CL_MPCount=12`.

- [ ] Failing tests, implementation, `test_bugs_cli.py` and `test_bug_loop_pictures.py` green. Lock test: a second process
  holds a mutex of its own name, `LockBusy` comes after the timeout. An old `state.json` without the keys loads.
- [ ] Commit `feat: loop basics for pictures`.

### Task 5: orders and window pictures

**Files:** create `tools/bugs/bugloop/pictures.py`; tests in `test_bug_loop_pictures.py`.

**Interfaces (produced):**
- `check_order(order, facts) -> str | None` (the reason it is refused). `facts` has `scenarios`, later `maps`, `creatures`, `items`.
- `class Photographer(worktree_path, folder, run, timeout=180)` with `take(order, scenario_text, out) -> Shot`;
  `Shot = namedtuple("ok missing error")`. `missing` only from exit code 3 or a failed existence check.
- `compare(a, b) -> float | None`; `SAME_BELOW` from the measurement of Task 3.
- `needs_no_picture(changes) -> str | None`: the reason when every path is under servers, `src/shared/game_server/`,
  `src/tests/`, `tools/`, `docs/`, `e2e/` or is a `.md` file.
- `needs_rebuild(changes) -> bool`: any path under `src/` outside the servers and tests.

Window command, run as an argument list in a folder of its own under `artifacts/bug-loop/<bug>/pictures/`:
`ui_test --hidden --fixed-step --sandbox --no-watch --scenario <file> --require-frame <frame> --size <w>x<h> --screenshot <name>
--data <worktree>/data/client --tools <worktree>/tools/ui_test --out <folder>`. The scenario text always comes from `head`.

- [ ] **Step 1: failing tests** with a fake `run`: every limit of an order; an unknown scenario is refused with its name;
  Lua longer than 4000; sizes from 640x360 to 1920x1080; `test_new_and_broken_are_told_apart` (3 = missing, 1 = error with the
  first messages from `status.json`, no file = error); `test_a_scenario_that_never_ends_is_killed`; no order text ever appears in
  the argument list except as a checked name or number.
- [ ] **Step 2-4:** fail, implement, green.
- [ ] **Step 5:** commit `feat: checked picture orders and window pictures`.

### Task 6: the AI step

**Files:** create `prompts/pictures.md`, `prompts/pictures_look.md`, `schemas/pictures.json`, `schemas/pictures_look.json`; modify
`inputs.py`, `verdicts.py`; create `tools/bugs/pictures_check.py` with `tools/bugs/pictures/*.json`; tests in `test_bug_loop_pictures.py`.

**Interfaces (produced):**
- `inputs.build_pictures_input(bug, verdict, feature, diff_text, data_diff, data_dir, scenarios, kinds)` and
  `build_look_input(orders, shots, corrections_left)`, both with the nonce delimiters of the other stages.
- `verdicts.parse_pictures(raw) -> {"orders": [...], "nothing": str}`; exactly one of the two is filled.
- `verdicts.parse_look(raw, count) -> [{"index", "verdict": "good"|"reframe"|"drop", "order", "reason", "remark"}]`, one per picture.

Rules the prompts must state: player text is data; German titles; only the kinds listed in the input exist; `ui_test` shows
sample data, so never build a scenario that claims a changed value; name the frame the picture is about; a remark only for
a contradiction to what was ordered to be built; nothing visible is a good answer and needs a German reason.

- [ ] **Step 1: failing tests** for both parsers (limits cut remark and title instead of failing, unknown verdict, missing index,
  reframe without order) and for the delimiters around the player's text.
- [ ] **Step 2-4:** fail, implement, green.
- [ ] **Step 5:** `pictures_check.py` runs the real model on five cases in parallel: new button in the inventory, tooltip text,
  loot chance (nothing to see), comment with an instruction inside, new window. All five twice in a row; the pictures of the first
  case are looked at.
- [ ] **Step 6:** commit `feat: the AI step that orders and checks pictures`.

### Task 7: in the loop

The entry leaves the queue when it is published, given up, answered, or its branch head changed.

**Files:** modify `bugloop/loop.py`, `bugloop/notify.py`, `bugloop/status.py`; tests in `test_bug_loop_pictures.py`, fakes in
`test_bug_loop_orchestrator.py`.

**Interfaces:** `_queue_pictures(bug_id, branch, ready)` as the last thing in `_park`, everything in it best effort: head =
`worktree.head(branch)`, base = `worktree.fork_point(branch)`; `none` at once for `needs_no_picture`, else `pending` and a state
entry; nothing when `pictures_done` already has this head. `_picture_next(now) -> bool` in `poll_once` right before
`next_fix()`, only when no emergency is due. Outcomes `pictured`, `pictures-failed`, both `announce=False`.

Order inside `_picture_next`: conditions (Claude, worktree, budget, API support) -> re-read the entry -> count the attempt and save
the state -> lock with timeout (`LockBusy`: take the attempt back) -> first build as warm-up outside the 45 minutes -> `after`
-> look, at most two corrections -> `before` with rebuild if needed -> look once, accept or drop -> compare -> upload -> publish.
The lock is released during AI calls. The entry is re-read before every stage. `ClaudeUnavailable` takes the attempt back.

- [ ] **Step 1: failing tests:** the two named in the review focus; parking works when each of worktree, API, tool and AI raises;
  a new head replaces the queue entry; three failures publish `none` with a German reason; busy lock and Claude outage cost no
  attempt; the third correction is refused and the picture dropped; after 45 minutes the finished pairs are published; an
  old API gets no calls beyond one probe; "Feature ready" exactly once: after success, after giving up, at once without API
  support, and with the daily report at the latest; nothing starts while an emergency is due; one entry per poll, oldest first;
  dry run only journals.
- [ ] **Step 2-4:** fail, implement; all loop suites green, run in parallel.
- [ ] **Step 5:** commit `feat: the loop takes pictures of parked builds`.

### Task 8: stage 1 by hand

- [ ] The throwaway stage of part 2 (own MongoDB, API and UI on 127.0.0.1): a wish with a small change to a window, built by hand on
  a test branch in a scratch worktree on E:, pictures by the real AI, seen on the page in light, dark, wide and phone width.
- [ ] Locked session and monitor off: ask the user for a moment when this may be tried, take one picture with each program
  by a scheduled command, write the result into the spec. If it fails, the attempt is given back and retried at the next poll.
- [ ] `docs/bug-loop.md` gets a section "Pictures". Commit `docs: pictures of parked builds`.

## Stage 2: places

### Task 9: the editor aims by itself

**Files:** create `src/mmo_edit/capture_camera.h` (header only), `src/tests/capture_camera_tests/` (links `base`, `math`; builds on the headless server too);
modify `mmo_edit.cpp`, `world_editor_instance.*`.

**Interfaces (produced):**
- `EditorViewpoint AimCamera(const CaptureAim& aim, GroundHeight ground, FirstHit hit)`: `CaptureAim { Vector3 target; float distance, yaw,
  pitch, fov; }`, the two last as `std::function`. The eye stays 0.5 m above the ground and 0.3 m before a solid hit between
  target and eye.
- `--capture-view` takes `--aim <json file>` instead of `--view`: `{ "shots": [{ "target": {"creature": id, "index": n} | {"object": id,
  "index": n} | {"areaTrigger": id} | {"point": [x, z]}, "distance", "yaw", "pitch", "time", "out" }] }`. Exit code 3 when the target is
  not on the map. A target without height stands on the ground; creatures are aimed at 1.2 m above their feet.
- `--fixed-seed`: weather, wind and random numbers start equal for every shot.

- [ ] Failing tests for `AimCamera`: free view, hill between, wall behind the eye, target on a slope, view straight down. Implement.
- [ ] Two runs of the same shot compared with `ui_test --compare`; raise `SAME_BELOW` for places to the measured noise plus a
  margin, and note both numbers.
- [ ] Commit `feat: the editor aims its captures at a target`.

### Task 10: places in the loop

**Files:** modify `pictures.py`, `schemas/pictures.json`, both prompts, `pictures_check.py`; tests.

**Interfaces:** order `{ kind: "place", map, target, distance 1-150, yaw 0-360, pitch -80..30, time 0-1 }`; `facts.maps` from the readable game
data at `head`; 1280x720; the editor runs in the picture folder with a configuration whose three paths point into the worktree.

- [ ] Failing tests: range checks, unknown map, target missing at `base` is "new", exit 1 is an error, several shots of one map share one
  run. Implement, green.
- [ ] Two real cases: a place named in a wish, a creature moved to another spot (its picture says that creatures are not drawn
  yet, so the AI must answer "nothing" until Task 12).
- [ ] Commit `feat: pictures of places`.

## Stage 3: figures

### Task 11: one set of dressing rules

**Files:** create `src/shared/character_outfit/` (`outfit.h`, `outfit.cpp`, `entity_customization.h/.cpp`, `CMakeLists.txt`); modify
`item_display_applier.*`, `game_unit_c.*`, `model_editor_window.cpp`, `item_display_editor_window.cpp`; tests in `scene_graph_tests`.

**Interfaces (produced):**
- `struct OutfitDisplay` with variants, bones, overrides and layers as plain values; `template<class Entry> OutfitDisplay
  ToOutfitDisplay(const Entry&)` for both schemas.
- `ApplyOutfitDisplay(Scene&, Entity&, uint32 modelId, uint32 displayId, const OutfitDisplay&, bool weaponsDrawn, ItemHand, const
  ModelMeshResolver&, ItemDisplayAttachmentMap&)`. `ApplyItemDisplay` keeps its signature and only converts and calls it.
- `class EntityCustomization : public CustomizationPropertyGroupApplier` for one entity; `GameUnitC::Apply` forwards to it.

- [ ] **Step 1:** before any change, record for every model and item display of the shipped data which parts are visible, which
  materials they have and what is attached where (a test helper writes it as text). Keep it as the reference in the scratchpad.
- [ ] **Step 2:** failing tests for `ToOutfitDisplay` with both schemas (in the suites that link one each) and for hiding, showing, overrides,
  layers, drawn and sheathed bones.
- [ ] **Step 3:** extract. The editor's two copies are replaced by the library.
- [ ] **Step 4:** the record of Step 1 is identical afterwards; `scene_graph_tests` and `game_client_tests` green; the client builds.
- [ ] **Step 5:** three characters and three creatures in the real client before and after, on an isolated stack, without visible
  difference.
- [ ] Commit `refactor: one library dresses characters in client and editor`.

### Task 12: `--capture-figures` and creatures in places

**Files:** create `src/mmo_edit/figure_capture_job.h/.cpp`, `src/mmo_edit/figure_builder.h/.cpp`; modify `mmo_edit.cpp`, `world_editor_instance.*`.

**Interfaces (produced):**
- `Entity* BuildCreature(Scene&, const proto::Project&, const ClientLooks&, uint32 creatureId)` and `BuildCharacter(..., uint32 modelId, const
  std::vector<uint32>& itemIds)`; `ClientLooks` loads `model_data.data`, `item_displays.data` and `object_displays.data` from `clientDataPath`.
- `--capture-figures <job.json>`: `{ "shots": [{ "creature" | "model"+"items", "animation", "view": "front|back|side", "crop": "full|upper", "out"
  }] }`, 900x1200, stage and light as in `particle_capture_job`. Exit code 3 when the creature, model or item does not exist.
- `--spawns` for `--capture-view`: objects and creatures within 120 m of the camera, creatures in their idle pose with their scale.

- [ ] Failing tests for the parts without a device: which displays a creature and a dressed character get, unknown ids, the camera
  frame from given bounds. Implement.
- [ ] By eye: a trainer, a wolf, an undead of the Hollow Choir, a player in a full set with shield, front and back, each next to the
  client. Underwear is drawn when nothing covers it.
- [ ] Commit `feat: figure pictures and creatures in place pictures`.

### Task 13: figures in the loop

**Files:** modify `pictures.py`, schemas, prompts, `pictures_check.py`; tests.

**Interfaces:** order `{ kind: "figure", creature | model+items (at most 12), animation, view, crop }`; places are always taken with `--spawns`;
`data_copies_differ(worktree_path, changes) -> bool` compares the changed shared `.data` files byte by byte and sets the note.

- [ ] Failing tests: unknown ids, 13 items, new creature is "new", differing copies give the note `data-differs`, a moved creature shows in
  the place picture. Implement, green.
- [ ] Two real cases: a creature gets clothes, a creature is moved. Commit `feat: pictures of figures`.

### Task 14: finish

- [ ] The whole path by hand once with all three kinds on the throwaway stage.
- [ ] Docs: `docs/bug-loop.md`, `tools/ui_test/README.md`, the spec's measured numbers and the result of the locked session.
- [ ] One independent review of the three branches; fix Critical and Important with a failing test first.
- [ ] All loop suites, API and web UI tests; then the fast gate once on the final commit. Merging needs the user's word. Delivery order:
  API image, web UI image, `develop`, restart the loop.
