# Feedback Hub, Part 1 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The in-game report window invites wishes as well as problems, and every entry stores which of the two it is.

**Architecture:** One byte `kind` travels client -> realm -> world inside the existing `BugReportPayload`, becomes the string `kind` in the JSON document, is stored by the API and shown to the triage. The window gets a two-button switch.

**Tech Stack:** C++17, frame_ui XML/Lua, Node/Mongoose/Jest (`mmo-error-report`), Python unittest.

**Spec:** `docs/superpowers/specs/2026-12-30-feedback-hub-client-design.md`

## Global Constraints

- Internal names stay: `BUG_REPORT`, `BUGREPORT` binding, `/api/bugs`, classes, files.
- `game::ProtocolVersion` 61, `auth::ProtocolVersion` 25 (or the next free numbers); fingerprint and docs updated.
- `schemaVersion` stays 1. A missing kind means `problem`.
- Texts in enUS, deDE, frFR, ruRU; German says Ihr/Euch; no promise that a wish gets built.
- Never touch the worktrees of the bug loop; nothing is pushed.

## Review Focus

- Text typed, then the switch used: text, subject and focus stay (checked in ui_test).
- Switch clicked while an entry is being sent: ignored, the thank-you matches the kind that was sent (ui_test).
- Window reopened after a problem report: starts on wish again (ui_test).
- An entry from an old server or old API without a kind: treated as `problem` (API and loop tests).
- Long labels and prompts in German, French and Russian: nothing is cut off (screenshots).

### Task 1: The kind in protocol, servers and clients

**Files:** `src/shared/game/bug_report.h`, `src/mmo_client/systems/bug_report_client.{h,cpp}`, `src/world_server/bug_report_{document,service}.cpp`, `src/e2e_client/scenario_engine.cpp`, `src/shared/{auth,game}_protocol/*_protocol.h`, `src/shared/protocol_fingerprint.json`, `docs/protocol_versions.md`, `e2e/scenarios/bug_report.lua`. Tests: `src/tests/game_protocol_tests/test_bug_report.cpp`, `src/tests/game_server_tests/bug_report_world_test.cpp`.

**Produces:** `game::bug_report_kind::{Problem = 0, Wish = 1, Count_}`, `const char* GetBugReportKindName(uint8)` ("problem"/"wish"), `bool ParseBugReportKind(const std::string&, uint8&)`, `uint8 BugReportPayload::kind = Problem`, first field on the wire; Lua `SubmitBugReport(kind, subjectType, subjectId, subjectGuid, subjectName, comment)`; in E2E the same with a trailing `clientJson`.

- [ ] Tests first: round trip keeps `Wish`; names parse back and `"banana"` does not; the document has `"kind"` `"wish"` and, by default, `"problem"`.
- [ ] Implement; the world answers `Invalid` for `kind >= Count_`; the client refuses an unknown name.
- [ ] Bump both versions, `python tools/protocol_version_check.py --update`, add the docs entry.
- [ ] `bug_report.lua` sends a wish and asserts `"kind":"wish"`.
- [ ] Run `game_protocol_tests "[bug_report]"` and `game_server_tests "[bug_report]"`; commit.

### Task 2: The window

**Files:** `data/client/Interface/GameUI/BugReporter/BugReporter.{lua,xml,toc}`, `data/client/Locales/*/Localization.txt`, `tools/ui_test/mocks/45_feedback.lua`, `tools/ui_test/scenarios/feedback{,_problem}.lua`.

**Consumes:** the Lua signature of Task 1.

- [ ] `BugReporter.kind`, `BugReportFrame_SelectKind(kind)`; two buttons `BugReportWishButton`, `BugReportProblemButton` from `MailFrameTabButtonTemplate`.
- [ ] Keys `BUGREPORT_KIND_WISH|PROBLEM`, `BUGREPORT_PROMPT_<KIND>_<SUBJECT>`, `BUGREPORT_RESULT_ACCEPTED_<KIND>`; the old `BUGREPORT_PROMPT_<SUBJECT>` and `BUGREPORT_RESULT_ACCEPTED` go; remaining texts speak of feedback.
- [ ] ui_test: both scenarios without errors; behaviour from Review Focus; screenshots in all four languages.
- [ ] `python tools/localization/name_check.py`; commit in `data/client`, then the pointer here.

### Task 3: API

**Files (repository mmo-error-report, own worktree, branch `feature/feedback-kind`):** `src/models/Bug.js`, `src/utils/validateBug.js`, `src/routes/bugRoutes.js`, `README.md`, `tests/bugIngest.test.js`.

- [ ] Tests first: `kind: 'wish'` is stored; a missing kind is stored as `problem`; `kind: 'banana'` answers 400 naming `kind`.
- [ ] Implement `KINDS = ['problem', 'wish']`; run `npm test`; commit.

### Task 4: Triage

**Files:** `tools/bugs/bugloop/inputs.py`, `tools/bugs/bugloop/prompts/triage.md`, `tools/tests/test_bug_loop_verdicts.py`, `docs/bug-loop.md`.

- [ ] Tests first: metadata has `"kind": "wish"`; without the field, or with an unknown value, `"kind": "problem"`.
- [ ] Prompt per spec section "Triage in the meantime".
- [ ] Run the bug loop tests; commit.
