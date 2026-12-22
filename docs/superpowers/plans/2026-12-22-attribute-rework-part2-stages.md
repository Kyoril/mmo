# Attribute Rework Part 2 (Stages) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 5, 10 and 15 points assigned to an attribute unlock a bonus: the same for all classes first, then a class effect, then a stronger version of it.

**Architecture:** Every bonus is a passive spell named by the game data. One pure function computes the wanted spells from class and assigned points; the player applies the difference as hidden passive auras. The client learns the assigned points from a new player field and shows progress.

**Tech Stack:** C++17, protobuf 2, Catch2, Python 3 (`py`), Lua UI, headless E2E client.

**Spec:** `docs/superpowers/specs/2026-12-22-attribute-rework-design.md`, section Stages. Requires part 1 to be merged.

## Global Constraints

- Thresholds 5, 10, 15 count only points the player assigned, never growth, items or buffs. Costs and budget are unchanged.
- Stage 3 replaces stage 2; stage 1 stays active beside them. All 55 bonus values come from the spec tables.
- Stage spells are never saved and never in the spellbook or trainer.
- No stage effect is a special case for one spell in code; new behaviour is a general aura or effect type, appended at the end of its enum.
- Game protocol bump, `py tools/protocol_version_check.py --update`, entry in `docs/protocol_versions.md`.
- Names and descriptions of every bonus in enUS, deDE (Ihr/Euch), frFR, ruRU.
- Branch, submodule, style and push rules as in part 1.

## Review Focus

- Switching class with different spreads and back leaves exactly the new class's bonuses, no leftovers and no doubles (Task 2).
- Logging in with 15 points applies stages 1 and 3 once, prints no "stage reached" line and plays no sound (Tasks 2 and 5).
- Death and resurrection keep the bonuses; dispels and "remove all auras" paths do not strip them (Task 2).
- Resetting points while a triggered effect runs, or with more health than the new maximum, ends cleanly: health is capped, no crash (Tasks 2 and 3).
- A data entry that names a missing spell logs one error and is skipped (Task 1).

---

### Task 1: Stage data, stage function, replicated points

**Files:**
- Modify: `attributes.proto` and `classes.proto` in `src/shared/proto_data` and `src/shared/client_data`; `src/shared/game/attribute.h`; `src/shared/game/object_type_id.h:343`; `src/shared/game_server/objects/game_player_s.cpp:3064` (`UpdateAttributePoints`); `src/shared/game_protocol/game_protocol.h`
- Create: `src/shared/game/attribute_stages.h`; Test: `src/tests/game_tests/attribute_stages_test.cpp`

**Interfaces:**
- Produces: `AttributeEntry.stageThresholds = 5` (repeated uint32), `AttributeEntry.stageSpell = 6` (optional uint32). `message ClassAttributeStage { required uint32 attribute = 1; required uint32 stage = 2; required uint32 spell = 3; }`, `ClassEntry.attributeStages = 41` (repeated).
- `template<...> uint32 GetAttributeStage(const TAttributeEntry& entry, uint32 assignedPoints)` returns 0-3.
- `template<...> std::vector<uint32> CollectAttributeStageSpells(const TAttributes& attributes, const TClassEntry& cls, const std::array<uint32, MaxAttributes>& assignedPoints)`, ascending, no duplicates.
- Player field block `AttributePointsAssigned`, `AttributePointCostFieldCount` fields after `AttributePointCost`, one byte per attribute, capped at 255.

- [ ] **Step 1: Failing tests:** 4 points give stage 0, 5 stage 1, 9 stage 1, 10 stage 2, 14 stage 2, 15 and 40 stage 3. 5 points collect only the universal spell; 10 the universal and stage 2 spell; 15 the universal and stage 3 but not stage 2. An attribute without thresholds has no stages. In `attribute_spending_test.cpp`: the packed byte follows assigning and resetting.
- [ ] **Step 2:** Run the suite. Expected: FAIL. **Step 3:** Implement, bump the protocol. On project load the server logs an error for each stage spell id that does not exist.
- [ ] **Step 4:** Run `all_tests` and the protocol check. Expected: PASS. **Step 5:** Commit `feat: attribute stage data and replicated assigned points`.

### Task 2: Grant and remove stage passives

**Files:**
- Modify: `src/shared/game_server/objects/game_player_s.{h,cpp}`; Test: `src/tests/game_server_tests/attribute_stage_passives_test.cpp` (new)

**Interfaces:**
- Consumes: `CollectAttributeStageSpells`.
- Produces: `void GamePlayerS::RefreshAttributeStages()`, private state `std::vector<uint32> m_activeStageSpells`, `[[nodiscard]] const std::vector<uint32>& GetActiveStageSpells() const`.

- [ ] **Step 1: Failing tests:** assigning the 5th, 10th and 15th point changes the active set as in Task 1; a reset empties it and removes the auras; applying saved spending of 15 points gives each aura once; class change A to B to A ends with A's set; bonuses survive death and resurrection; the spells are not in the spell list handed to persistence or to the client's spellbook; a +20 item or buff does not change the set.
- [ ] **Step 2:** Run `game_server_tests "[attribute_stages]"`. Expected: FAIL.
- [ ] **Step 3:** Implement: diff wanted against active, remove auras by spell id, then apply new ones the way passive spells are applied at login, without `AddSpell`. Call it at the end of `AddAttributePoint`, `ResetAttributePoints`, `ApplyAttributeSpending` (once, not per replayed point) and after step 7 of the class change. Guard against re-entry through `RefreshStats`. Applying before the player is in the world must work, because login applies spending there; if auras cannot be applied that early, hook the login path where passive spells are applied.
- [ ] **Step 4:** Run the suite. Expected: PASS. **Step 5:** Commit `feat: attribute stages grant passive bonuses`.

### Task 3: Missing general effects

**Files:**
- Modify: `src/shared/game/aura.h`, `src/shared/game/spell.h`, `src/shared/game_server/spells/aura_effect.{h,cpp}`, `spell_effects.{h,cpp}`, `single_cast_state.cpp:1322`, `src/shared/game_server/objects/game_unit_s.{h,cpp}`, the aura and effect name lists in `src/mmo_edit`, `docs/spell_effects_cookbook.md`
- Test: `src/tests/game_server_tests/attribute_stage_effects_test.cpp` (new)

**Interfaces:**
- Produces aura types `ModHealingDonePct = 50`, `ModCritDamageBonus = 51` (percentage points, all crits), `ModMaxHealthPct = 52`, `ModRageGenerationPct = 53`; spell effect `EnergizePct = 62` (percent of maximum of the power in `miscvaluea`). If another branch took a number, use the next free one everywhere.

- [ ] **Step 1: Failing tests:** 3 % on a heal of 100 heals 103, also for a tick; +10 crit damage makes x2.0 to x2.1 and x1.5 to x1.6 for direct and periodic crits; +5 % health turns 200 into 210, and removing it at full health leaves 200/200; +5 % rage adds to the Fervor bonus (1.225 becomes 1.275); `EnergizePct` 2 at 500 maximum mana restores 10, never above the maximum, and logs like `Energize`. Two auras of one type add up.
- [ ] **Step 2:** Run. Expected: FAIL. **Step 3:** Implement through the handler tables. **Step 4:** Run the suite, build `mmo_edit`. Expected: PASS.
- [ ] **Step 5:** Commit `feat: auras for healing, crit damage, maximum health and rage, percent energize`.

### Task 4: Author the bonuses

**Files:**
- Create: `tools/attributes/author_stages.py`; Test: `tools/tests/test_attribute_stages.py`
- Data: `spells.data`, `attributes.data`, `classes.data`, client copies

**Interfaces:**
- Produces: spell ids 2100-2199 (check that they are free): stage passives `2100 + ...` and the spells they trigger, assigned in a table in the tool; `author_stages.py [--apply]`, idempotent.

- [ ] **Step 1: Failing tests:** each attribute has thresholds 5, 10, 15 and a stage 1 spell; each class has a stage 2 and a stage 3 spell for all five attributes (50 rows); every named spell exists, is passive, hidden, has an icon and four locales; the numbers in the test table, copied from the spec, equal the effect values, durations and proc cooldowns; triggered effects refer to families that hit exactly the named abilities in all their ranks.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Author them after these existing patterns: next-ability buffs with one charge = Riposte (1428/1429); on kill = Battle Trance (1123); on dodge, parry or block = Iron Answer (1112); on melee hit taken against the attacker = Venomous Backlash (1358); free next spell = Wellspring (1002); stacks = Momentum (1130); energy refund = Opportunist (1430) with a chance; Drain Essence and Corrupting Touch ticks = Gloom Tether (1346). Percent heals use `HealPct`, percent mana `EnergizePct`. Reuse existing icons. The Mage kill bonus also raises regeneration while casting.
- [ ] **Step 4:** Apply, run the tests. Expected: PASS.
- [ ] **Step 5:** For each of the 25 stage 2 bonuses, one case in `src/tests/game_server_tests/attribute_stage_bonus_test.cpp`, loading the shipped data the way existing data-driven tests do: the trigger happens, the effect has the specified strength, it does not react to another ability. Skip loudly when the data is not present, as those tests do.
- [ ] **Step 6:** Extend `balance_report.py` with the four maximal spreads per class; no spread may beat the class average by more than 15 %. Tune values in the tool and carry them into the spec.
- [ ] **Step 7:** Commit data and tool `feat: 5 universal and 25 class attribute bonuses`.

### Task 5: Show stages in the character window

**Files:**
- Modify: `src/shared/game_client/game_player_c.{h,cpp}`, `unit_handle.{h,cpp}`, `src/mmo_client/game_script.cpp`, `CharacterWindow.lua`, `CharacterWindow.xml`, `Localization.txt` (four locales), ui_test mocks and `scenarios/character_attributes.lua`

**Interfaces:**
- Produces Lua: `unit:GetAssignedAttributePoints(attributeId) -> number`; `GetAttributeStageInfo(attributeId, stage) -> threshold, spellId` (spell of the player's class; 0, 0 when undefined). Bonus text comes from the spell description through the existing Lua spell description function.
- Keys: `ATTRIBUTE_STAGE_PROGRESS` deDE "%d von %d Punkten bis zur nächsten Stufe", `ATTRIBUTE_STAGE_MAX`, `ATTRIBUTE_STAGE_TITLE` "Stufe %d", `ATTRIBUTE_STAGE_REACHED` "%s hat Stufe %d erreicht."

- [ ] **Step 1:** Extend the ui_test scenario with 0, 3, 5, 12 and 15 assigned points; run it. Expected: missing API reported.
- [ ] **Step 2:** Implement three marks per row, filled when reached, and the tooltip: effects, the three stages with reached ones highlighted, progress. The chat line and an existing UI sound come only when points rise through the player's own click, tracked like `CharacterWindow_TrackAttributePointGrant`, never on login or class change.
- [ ] **Step 3:** Run in deDE and enUS, look at the image. Expected: marks do not overlap value or button, the tooltip fits, no errors.
- [ ] **Step 4:** Commit `feat: character window shows attribute stages`.

### Task 6: End to end and landing

**Files:**
- Modify: `e2e/scenarios/attribute_points.lua`, `docs/multi_class_system.md`

- [ ] **Step 1:** Scenario: level to 10, put 5 points into Fortitude, assert that maximum health rises by more than the fifth point alone gives; relog and assert the same maximum; use the Tome of Rebirth spell (21) and assert that the bonus is gone and all 120 points are back.
- [ ] **Step 2:** Run the scenario alone, then the whole E2E suite. Expected: green.
- [ ] **Step 3:** Document stages in the doc: rules, data fields, how to add a bonus. Commit.
- [ ] **Step 4:** Whole-branch review, merge `develop`, recheck the protocol number, `tools/gate/verify.ps1 -Tier full`. Expected: GREEN. Landing as in part 1, only on the user's word.
