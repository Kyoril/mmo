# First-Hour Light and Windows Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Readable, shaped shade in the start forest, day/night windows, and two UI fixes.

**Architecture:** One data change (environment profile 1), one engine change (hemispheric ambient in the
deferred lighting shader, math mirrored in a unit-tested header), one material change (window emissive
driven by existing global shader parameters), two UI layout fixes.

**Tech Stack:** C++17, HLSL (fxc at build time), Catch2, protobuf data via Python, `material_tool.py`,
`mmo_edit --capture-view`, `ui_test`.

**Spec:** `docs/superpowers/specs/2026-12-03-first-hour-light-design.md`

## Global Constraints

- Branch `feature/first-hour-light`, worktree `D:/mmo-first-hour-light`. Never edit `H:/mmo`'s data checkouts.
- Scratch scripts live in the session scratchpad, never in `tools/`, never committed.
- `--capture-view` needs the asset-relative world path `Worlds/Development/Development.hwld`; time is
  normalized (0.5 = noon, 0.8 = dusk, 0.97 = night).
- Night keys of profile 1 (time 0, 0.103, 0.171, 0.88, 1) must not change.
- No material compiler change; no protocol change.
- Allman braces, tabs, copyright header, Doxygen on public members.
- UI strings stay localized; a changed key changes in every locale.

## Review Focus

- Hollow Choir (constant ambient, indoor): the hemisphere must not visibly brighten floors. Control capture in Task 5.
- Night in the start forest: unchanged darkness. Night capture in Task 5.
- Windows inside the inn at night: must not be dark holes or blown out. Capture in Task 5.
- A degenerate G-buffer normal (zero length, sky pixels): ambient must stay finite. Unit test in Task 2 clamps the input.
- German/French/Russian experience labels are longer than English. `ui_test` shot per locale in Task 4.

---

### Task 1: Worktree data, build, and "before" captures

**Files:** none committed.

- [ ] **Step 1:** Init submodules per the local recipe (`submodule.<path>.url` to `H:/mmo/<path>`, `git -c protocol.file.allow=always submodule update --reference ...`). `data/client` and `data/editor` end at the commits `develop` records.
- [ ] **Step 2:** Configure and build `mmo_edit` and `deferred_shading_tests` (Release) in the worktree; copy `H:/mmo/bin/Release/config` to the worktree's `bin/Release/config` and point its data path at the worktree's `data/client`.
- [ ] **Step 3:** Capture "before" into `artifacts/first_hour_light/before/`: start `289.9,7.6,542,180,-3,70` at 0.5 / 0.8 / 0.97; boars `229,9.5,655,0,-5,70,0.5`; inn `265,4.6,608,180,-3,70` at 0.5 and 0.97; Haven `-689,30,985,180,-15,70,0.5`. Flags `--size 1920x1080 --grass --fog --warmup 240 --far-radius 4`.
- [ ] **Step 4:** Confirm the capture applies profile 1: temporarily multiply its ambient by 4 in the worktree's data, capture the start view, see a clearly brighter shade, revert. If it does not, find where the editor picks its environment and say so before going on.

### Task 2: Hemispheric ambient

**Files:**
- Create: `src/shared/deferred_shading/ambient_hemisphere.h`
- Create: `src/tests/deferred_shading_tests/test_ambient_hemisphere.cpp`
- Modify: `src/shared/deferred_shading/shaders/PS_DeferredLighting.hlsl` (the `albedo * AmbientColor * ao` line)

**Interfaces:**
- Produces: `namespace mmo::ambient_hemisphere { constexpr float SkyDelta[3] = { 0.10f, 0.18f, 0.35f }; Vector3 Evaluate(const Vector3& ambient, float normalY); }`

- [ ] **Step 1: Failing test** `test_ambient_hemisphere.cpp`, tag `[ambient_hemisphere]`:
  - `Evaluate(a, 0)` equals `a` for `a = (0.046, 0.053, 0.062)`.
  - `Evaluate(a, 1)` equals `a * (1.10, 1.18, 1.35)`; `Evaluate(a, -1)` equals `a * (0.90, 0.82, 0.65)`.
  - `Evaluate(a, 1) + Evaluate(a, -1)` equals `2 * a` (neutral average).
  - `Evaluate(a, 5)` equals `Evaluate(a, 1)`, `Evaluate(a, -5)` equals `Evaluate(a, -1)`, and a NaN-free result for `normalY = 0`.
- [ ] **Step 2:** Build `deferred_shading_tests`, run `"[ambient_hemisphere]"`, expect a compile failure.
- [ ] **Step 3:** Implement `Evaluate` (header only): `t = clamp(normalY, -1, 1)`, result per channel `ambient * (1 + SkyDelta * t)`.
- [ ] **Step 4:** Run the tag, expect all pass.
- [ ] **Step 5:** Mirror in the shader with a comment naming the header: `float3 ambient = AmbientColor * (1.0 + float3(0.10, 0.18, 0.35) * clamp(normal.y, -1.0, 1.0));` and use it in place of `AmbientColor` on the lighting init line. `normal` is the decoded world-space G-buffer normal already used for the lights.
- [ ] **Step 6:** Build `mmo_edit`; commit `feat(render): hemispheric ambient in deferred lighting`.

### Task 3: Profile 1 daytime ambient

**Files:**
- Modify: `data/editor/data/environment_profiles.data`, `data/client/ClientDB/environment_profiles.data`
- Create: `tools/tests/test_falwyn_ambient_data.py`

- [ ] **Step 1: Failing test** (skips without protoc or data, like `test_first_ten_minutes_data.py`): in both files, profile 1's ambient key nearest time 0.5 has `g >= 0.075`; the keys at time 0, 0.103, 0.171, 0.88 and 1 equal `(0.026, 0.032, 0.05)` / `(0.028, 0.026, 0.03)` as today (tolerance 0.001); both files hold identical ambient curves.
- [ ] **Step 2:** Run it, expect the noon assertion to fail.
- [ ] **Step 3:** Scratch script (pattern of `tools/hollow_choir/author_environment.py`): multiply r/g/b of profile 1's ambient keys with `0.2 <= time <= 0.8` by 1.5 in both files. No other profile or field changes.
- [ ] **Step 4:** Run the test, expect pass. Capture the start view at 0.5 and 0.97; tune the factor within 1.3 to 1.8 if shade is still crushed or the image goes flat, and update the test's threshold to match.
- [ ] **Step 5:** Commit in both data submodules, then the pointers plus the test in the main repo.

### Task 4: Windows and UI

**Files:**
- Modify: `data/client/Models/FalwynPlains/Buildings/Windows_Orange.hmat`
- Modify: `data/client/Interface/GameUI/GameMenuBar.xml` (experience bars), `data/client/Interface/GameUI/QuestLogFrame.xml` and/or the reward slot template in `QuestFrame.xml`

- [ ] **Step 1: Windows.** Export the graph with `material_tool.py export-json`. In a scratch script: replace the `Glow` scalar parameter with `DayGlow` (0.35) and `NightGlow` (1.6); add `GlobalScalarParameterNode` "NightFactor" and `GlobalVectorParameterNode` "SkyHorizonColor"; emissive = mask sum (node 88 output) is currently already multiplied by `Color`, so rebuild it as `maskRGBsum/3 * lerp(SkyHorizonColor.rgb * DayGlow, Color.rgb * NightGlow, NightFactor)`. New node and pin ids start above the graph's `next_id`. Apply with `apply-json --allow-stale-shaders`, then `mmo_edit --rebuild-material Models/FalwynPlains/Buildings/Windows_Orange.hmat`.
- [ ] **Step 2:** Check which other window materials the first hour shows (`Windows_Bl.hmi`, Haven's `House_001.hwmo`); list them in the commit message. Change only those that share this graph.
- [ ] **Step 3: Experience bars.** Give each label its own line: the bars keep their thickness, the label of each bar no longer overlaps the other bar (raise the dock height or show one combined line above the bars - pick what fits the BlueGold theme with the least change). `ui_test.ps1 shot -Scenario bluegold_hud` in enUS and deDE: no overlapping text.
- [ ] **Step 4: Quest reward names.** Reward slot text stays on one line (wider slot or ellipsis). `ui_test.ps1 shot -Scenario bluegold_quests`: "Deepwood Ward" on one line.
- [ ] **Step 5:** `status.json` of both shots has no errors. Commit in `data/client`, then the pointer.

### Task 5: After captures, control, gate

- [ ] **Step 1:** Repeat Task 1's captures into `artifacts/first_hour_light/after/`, plus a Hollow Choir interior view before (stash the shader change: build from `develop`'s shader) and after.
- [ ] **Step 2:** Compare pairs. Pass: noon shade shows ground and trunk detail; night start view is not brighter than before (mean luminance within 5 %); windows show mullions at night and read as glass at noon, inside and outside; Hollow Choir pair shows no obvious change in overall brightness (mean luminance within 5 %).
- [ ] **Step 3:** `powershell -File tools/gate/verify.ps1 -Tier fast` with `MMO_GATE_PYTHON` set to Python 3.14. Expect green.
- [ ] **Step 4:** One fresh reviewer over `git diff develop...HEAD` and the capture pairs.
