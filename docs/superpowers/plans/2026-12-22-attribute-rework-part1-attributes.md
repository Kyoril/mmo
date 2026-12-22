# Attribute Rework Part 1 (Attributes) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace Stamina, Strength, Agility, Intellect and Spirit by Might, Finesse, Fortitude, Fervor and Instinct, each useful to every class.

**Architecture:** Attributes are already data. The server gets new per-class source lists (spell power, crits, crit damage, resources, crit taken) with a neutral value; a one-shot tool converts all game data to ids 5-9. Damage and healing over time learn to crit.

**Tech Stack:** C++17, protobuf 2, Catch2, Python 3 (`py`), Lua UI, headless E2E client.

**Spec:** `docs/superpowers/specs/2026-12-22-attribute-rework-design.md`. Part 2 (stages) is `2026-12-22-attribute-rework-part2-stages.md`.

## Global Constraints

- Ids: Might 5, Finesse 6, Fortitude 7, Fervor 8, Instinct 9. `MaxAttributes` stays 10. Item stat = 64 + id. Neutral value 20.
- German names: Macht, Finesse, Zähigkeit, Eifer, Instinkt; German text uses Ihr/Euch. Every changed string in enUS, deDE, frFR, ruRU.
- Nothing player-visible in part 1 mentions stages.
- Naked class values at levels 1 and 10 within 5 % of today; geared health and mana within 10 %, damage or healing over 60 s within 15 %.
- Creatures: health, mana, armor, attack power, crit and dodge exactly as today, mana regeneration within 10 %.
- No SQL migration. Bump `mmo::game::ProtocolVersion` (0x32 on develop at planning time; take the next free value), run `py tools/protocol_version_check.py --update`, record it in `docs/protocol_versions.md`.
- Code style per CLAUDE.md: Allman braces, tabs, `m_camelCase`, Doxygen on public members, no exceptions.
- Work in `D:/mmo-attributes` on `feature/attribute-rework`; `git submodule update --init` first. Data edits are commits on a `feature/attribute-rework` branch in `data/client` and `data/editor`. Nothing is pushed without the user's word.
- Field numbers of `ClassEntry` and `AttributeEntry` are identical in `src/shared/proto_data` and `src/shared/client_data`.

## Review Focus

- A periodic effect whose caster has logged out or died still ticks and crits with the caster's stored chance, no crash (Task 4).
- An attribute below 20 (Curse of Frailty, Bloodrush) gives no negative crit, spell damage or resource bonus (Task 2).
- Crit taken reduction larger than the attacker's crit chance gives 0 %, never a negative chance; the sitting bonus still applies (Task 3).
- A character saved with old points on ids 0-4 logs in, gets everything refunded once and can spend again after a relog (Task 8).
- Two old stats on one item that become the same new one are one merged line, not two (Task 6).

---

### Task 1: Count flat spell damage once

**Files:**
- Modify: `src/shared/game_server/spells/spell_effects.cpp:163-171` (`DealSchoolDamage`) and every other `CalculateModifiedValue(unit_mods::SpellDamage, ...)`
- Test: `src/tests/game_server_tests/talent_and_spell_crit_test.cpp`

- [ ] **Step 1: Failing tests** `"Flat spell damage reaches a direct spell only through its power factor"`: base 100, factor 0.5, SpellDamage TotalValue 20, crit off: damage is 110 (today 130). Same spell with factor 0: 100. With SpellDamage TotalPct 1.2 and TotalValue 0: 120.
- [ ] **Step 2:** Build `game_server_tests` (Debug), run `bin/Debug/game_server_tests "[spell_crit]"` (use the tag of that file). Expected: the first two fail.
- [ ] **Step 3:** Replace the second application by a multiplication with `GetModifierValue(SpellDamage, BasePct) * GetModifierValue(SpellDamage, TotalPct)`.
- [ ] **Step 4:** Run the whole `game_server_tests` suite. Expected: PASS.
- [ ] **Step 5:** Commit `fix: flat spell damage no longer counts twice on direct spells`.

### Task 2: Source lists with a neutral value

**Files:**
- Modify: `src/shared/proto_data/classes.proto`, `src/shared/client_data/classes.proto`, `src/shared/proto_data/unit_classes.proto`
- Modify: `src/shared/game_server/objects/game_unit_s.h:656-690`
- Test: `src/tests/game_server_tests/attribute_sources_test.cpp` (new)

**Interfaces:**
- Produces: `AttributeRatioSource.above = 3` and `UnitClassAttributeRatioSource.above = 3` (optional float, default 0). `ClassEntry` repeated `AttributeRatioSource`: `spellDamageSources = 34`, `healingSources = 35`, `spellCritSources = 36`, `critDamageSources = 37`, `rageGenerationSources = 38`, `energyRegenSources = 39`, `critTakenSources = 40`. The client schema gets these and the missing 24, 25, 29-32.
- Contribution of one source: `max(0, value - above) / pointsPer`; with `above == 0` exactly the old `value / pointsPer`, including negative values.

- [ ] **Step 1: Failing tests** on a player with one source `{attribute 6, pointsPer 2, above 20}`: value 26 gives 3, value 20 gives 0, value 12 gives 0; the same source without `above` and value 26 gives 13; an attribute id of 10 is ignored.
- [ ] **Step 2:** Run `game_server_tests "[attribute_sources]"`. Expected: FAIL to compile (`above`).
- [ ] **Step 3:** Add the fields and extend `SumAttributeModifierRatios` and `SumAttributeFieldRatios` through one shared static helper `float AttributeSourceContribution(float value, float above, float pointsPer)`.
- [ ] **Step 4:** Run the suite. Expected: PASS.
- [ ] **Step 5:** Commit `feat: attribute sources can start above a neutral value`.

### Task 3: New attribute effects on the server

**Files:**
- Modify: `src/shared/game_server/objects/game_unit_s.{h,cpp}`, `game_player_s.{h,cpp}`, `src/shared/game_server/spells/spell_effects.cpp`
- Test: `src/tests/game_server_tests/attribute_sources_test.cpp`

**Interfaces:**
- Produces on `GameUnitS`, all `[[nodiscard]] virtual float ... const`, default 0, overridden in `GamePlayerS` from the class sources: `GetSpellCritChanceFromAttributes()`, `GetCritDamageBonusFromAttributes()` (percentage points), `GetCritTakenReductionFromAttributes()`, `GetRageGenerationBonusPct()`, `GetEnergyRegenBonusPct()`.
- `GetBaseSpellCritChance()` includes the attribute part. `GetCritChanceTakenBonus()` subtracts the crit taken reduction, so all three call sites get it. `ApplyCritDamageBonus` adds `GetCritDamageBonusFromAttributes()` to its bonus percent.

- [ ] **Step 1: Failing tests**, each with Finesse, Might, Fervor or Instinct at 35 and the spec's factors:
  - spell damage and healing fields are 12 (`(35 - 20) * 0.8`), and stay 12 after a second `RefreshStats()`; a flat aura of +8 makes 20;
  - spell crit field and melee crit field are base + 10; direct spell, heal and weapon technique roll with it (crit chance pushed to 100 by a modifier only for the sources under test);
  - crit damage: melee x2.15, spell x1.65, heal x2.15;
  - rage from a swing and rage from damage taken are 1.225 times as high, fractions carried in the existing remainder for swings and rounded down for damage taken; energy regeneration is 12.25 per second at the default 10;
  - Instinct 35: an attacker with 5 % crit has 0 %, with 12 % has 7 %; a sitting victim (+100) still has at least 95 %;
  - a creature gets none of these.
- [ ] **Step 2:** Run `game_server_tests "[attribute_sources]"`. Expected: FAIL.
- [ ] **Step 3:** Implement. Spell damage and healing go into `unit_mod_type::BaseValue` of `SpellDamage` and `HealingDone` in `GamePlayerS::RefreshStats` (rebuilt, not added). Heals replace the literal `5.0f` at `spell_effects.cpp:532` by `GetBaseSpellCritChance()`. Weapon techniques (`:1988`) add `GetMeleeCritChanceFromAttributes()`. Melee crits at `game_unit_s.cpp:4818` and `spell_effects.cpp:1794` multiply by the setting plus the attribute bonus / 100. Rage: `GainAutoAttackRage` and the block at `game_unit_s.cpp:1094`. Clamp every final chance to 0-100.
- [ ] **Step 4:** Run the whole suite. Expected: PASS; adapt `character_sheet_stats_test.cpp` only where it names Agility.
- [ ] **Step 5:** Commit `feat: attributes feed spell power, crits, crit damage, resources and crit taken`.

### Task 4: Critical ticks

**Files:**
- Modify: `src/shared/game_server/spells/aura_effect.{h,cpp}` (constructor, `HandlePeriodicDamage`, `HandlePeriodicHeal`, `HandlePeriodicEnergize`), `spell_effects.{h,cpp}`
- Modify: `src/mmo_client/systems/combat_log_client.cpp:468`, `src/shared/bot_core/bot_realm_connector.{h,cpp}`, `src/e2e_client/scenario_engine.cpp:881`, `src/shared/game_protocol/game_protocol.h`, `docs/protocol_versions.md`
- Test: `src/tests/game_server_tests/periodic_crit_test.cpp` (new)

**Interfaces:**
- Produces: `struct SpellCritProfile { float chance; float multiplier; };` and `SpellCritProfile GetSpellCritProfile(const GameUnitS& caster, const proto::SpellEntry& spell, bool isHeal);` in `spell_effects.h`: melee and ranged `dmgclass` use the technique chance and multiplier, everything else spell crit; heals use the spell crit chance and x2. Talents (`CritChance`, `CritDamageBonus`) are included, the victim is not. Direct damage and heals use it too, so there is one source of truth.
- Wire: `PeriodicAuraLog` gets `uint8 crit` right after the `uint32` aura type, for damage, heal and energize (always 0 there).
- `BotRealmConnector::PeriodicAuraTicked` gets a trailing `bool crit`; the scenario API gets `GetPeriodicCrits(guid, spellId)`.

- [ ] **Step 1: Failing tests:** with chance 100 a tick of 10 deals 15 (spell), 20 (melee class bleed) and heals 20; with chance 0 it stays 10; chance 100 with a crit taken reduction of 100 does not crit; the crit flag in the captured packet matches; a caster removed after applying still crits; a proc aura with `procexflags = CriticalHit` and `DonePeriodicDamage` does not fire on a critical tick; a creature's tick uses the base chance.
- [ ] **Step 2:** Run `game_server_tests "[periodic_crit]"`. Expected: FAIL.
- [ ] **Step 3:** Store the profile next to `m_casterSpellPower` in the constructor. Roll once per tick after the caster's modifiers and before the victim's damage taken multiplier; add the victim's `GetCritChanceTakenBonus()` for damage. Threat, log and procs use the critical amount; procs keep `NormalHit`.
- [ ] **Step 4:** Client: read the flag; show a critical tick the way `OnSpellDamageLog` in the same file shows a direct crit; keep the green of heals. Pass the crit flag to the combat log line if direct hits do.
- [ ] **Step 5:** Bump the protocol, run `py tools/protocol_version_check.py --update`, then the check itself. Expected: "in sync".
- [ ] **Step 6:** Run the suite, build `mmo_client` and `e2e_client`. Expected: PASS, no errors.
- [ ] **Step 7:** Commit `feat: damage and healing over time can crit`.

### Task 5: Convert attributes, classes and creatures

**Files:**
- Create: `tools/attributes/rework_attributes.py`, `tools/attributes/stat_model.py`
- Test: `tools/tests/test_attribute_rework.py`
- Data: `attributes.data`, `classes.data`, `unit_classes.data` in `data/editor/data`, byte copies of the first two in `data/client/ClientDB`

**Interfaces:**
- Produces: `rework_attributes.py [--apply]`, idempotent, prints every change; later tasks add `items` and `spells` steps to it. `stat_model.class_values(class_entry, level, points={}, gear={}) -> dict` and `stat_model.creature_values(unit, unit_class, level) -> dict` (health, mana, armor, attack_power, crit, dodge, mana_regen, health_regen, ...), mirroring `GamePlayerS::RefreshStats` and `GameCreatureS::RefreshStats` including integer truncation.
- Load protobuf modules like `migrate_attributes.py` does (`find_any_protoc`, `load_modules`); move those two into `tools/attributes/data_io.py` and use them from both.

- [ ] **Step 1:** Write `stat_model.py` and commit a snapshot of today's values, `tools/tests/data/attribute_rework_baseline.json`: every class at levels 1-10, every unit at its min and max level with its elite multiplier.
- [ ] **Step 2: Failing tests:** creature values equal the baseline (mana regeneration within 10 %); class health, mana, attack power, armor and both regenerations within 5 % at levels 1 and 10; class growth equals the spec table; no source anywhere names an id 0-4; editor and client copies are identical; running the tool twice changes nothing.
- [ ] **Step 3:** Run `py -m unittest tools.tests.test_attribute_rework`. Expected: FAIL.
- [ ] **Step 4:** Implement. Base values become arrays of 10 with slots 0-4 = 0. Class sources get the spec's factors; crit, dodge, crit taken, crit damage, spell power, rage, energy, health regen and mana regen use `above = 20`. Attack power per level, attack power offset, level health, level mana and flat regeneration are solved from the baseline. Creature mapping: Might = Strength, Finesse = Instinct = Agility, Fortitude = Stamina, Fervor = Intellect; crit and armor read Finesse, dodge reads Instinct (creature armor comes from old Agility; Fortitude would change it). Mana regeneration: per unit class, `pointsPer` minimises the deviation over the creatures in use, with `baseManaRegenPerTick` as the second free value.
- [ ] **Step 5:** `py tools/attributes/rework_attributes.py --apply`, then the tests. Expected: PASS.
- [ ] **Step 6:** Commit in both data submodules, then the tool and the submodule pointers: `feat: five new attributes for classes and creatures`.

### Task 6: Convert items

**Files:**
- Modify: `tools/attributes/rework_attributes.py`; Create: `tools/attributes/item_overrides.json`
- Test: `tools/tests/test_attribute_rework.py`; Data: `data/editor/data/items.data`

- [ ] **Step 1: Failing tests:** sum of attribute points per item unchanged; no stat type 64-68; no item has the same stat type twice; each of the five attributes is on at least 10 % of the items with attributes, and at least once on cloth, leather and mail; unit test of the pure function `convert_item_stats(stats: list[tuple[int, int]]) -> list[tuple[int, int]]`: Agility 3 + Stamina 2 becomes Might 2, Finesse 1, Fortitude 2; Intellect 4 + Spirit 3 becomes Might 2, Fervor 5.
- [ ] **Step 2:** Run the test module. Expected: FAIL.
- [ ] **Step 3:** Implement the spec's table (halves round up for Might), then `item_overrides.json` (`{item id: {attribute name: value}}`) for the hand-picked pass on uncommon and better items: warrior and scout pieces get Finesse or Instinct, caster pieces Finesse. Fewer than 10 stat slots per item stay in use.
- [ ] **Step 4:** Apply, run the tests. Expected: PASS. **Step 5:** Commit data and tool `feat: items carry the new attributes`.

### Task 7: Convert spells and texts

**Files:**
- Modify: `tools/attributes/rework_attributes.py`; Data: `spells.data`, `items.data` (Elixir of Strength), `Localization.txt` in all four locales, plus `quests.data`, `npc_texts.data`, `talents.data`, `loading_tips.data` where the search hits
- Test: `tools/tests/test_attribute_rework.py`

- [ ] **Step 1: Failing tests:** every `ModStat` and `ModStatPct` effect names an id 5-9; the ten rows of the spec's spell table hold (e.g. spell 11 is "Aether Flow"/"Ätherfluss" with Fervor +2; 116 uses `ModPowerRegenPercent` for mana with 100; 248 has five effects for ids 5-9 with 2); no name or description in any locale contains an old attribute name as a word (Stamina, Strength, Agility, Intellect, Spirit, Ausdauer, Stärke, Beweglichkeit, Intelligenz, Willenskraft and the frFR/ruRU names), with an explicit allow list in the test for ordinary uses such as "guardian spirit"; `GLIDE_AGILITY` is untouched.
- [ ] **Step 2:** Run. Expected: FAIL. **Step 3:** Implement; replace the client keys `STAMINA_*`, `STRENGTH_*`, `AGILITY_*`, `INTELLECT_*` by the keys of Task 8. Attribute names, descriptions and level-up lines for four locales go into `attributes.data`.
- [ ] **Step 4:** Apply, run. Expected: PASS. **Step 5:** Commit `feat: spells and texts use the new attributes`.

### Task 8: Character window, refund, end to end

**Files:**
- Modify: `src/shared/game_client/game_unit_c.{h,cpp}:2314`, `unit_handle.{h,cpp}`, `src/mmo_client/game_script.cpp:1283`, `data/client/Interface/GameUI/CharacterWindow.lua` (`CharacterWindow_StatLabel_OnEnter`), `Localization.txt` (four locales)
- Modify: `tools/ui_test/mocks/01_api_stubs.lua`, `20_units.lua`; Create: `tools/ui_test/scenarios/character_attributes.lua`
- Modify: `e2e/scenarios/attribute_points.lua`; `src/tests/game_server_tests/attribute_spending_test.cpp`

**Interfaces:**
- Produces: Lua `unit:GetAttributeEffect(attributeId, effect) -> number`, the current contribution, where `effect` is one of `"attackPower"`, `"spellDamage"`, `"healing"`, `"crit"`, `"critDamage"`, `"health"`, `"armor"`, `"blockValue"`, `"healthRegen"`, `"mana"`, `"manaRegen"`, `"rage"`, `"energy"`, `"dodge"`, `"critTaken"`; 0 when the class has no such source. It reads the client copy of the class data with the same formula as the server.
- Localization keys `ATTRIBUTE_EFFECT_ATTACK_POWER` ... `ATTRIBUTE_EFFECT_CRIT_TAKEN`, one per effect with one number placeholder, e.g. deDE "Erhöht Eure Angriffskraft um %d."

- [ ] **Step 1: Failing tests:** in `attribute_spending_test.cpp`, data saved under the layout of ids 0-4 with points on id 2 is refunded under a project with ids 5-9, `attributePointsReset` fires once, and saving and applying again keeps new points without another refund. In `src/tests/client_ui_tests`, the effect formula gives the same values as Task 3's cases.
- [ ] **Step 2:** Run both suites. Expected: FAIL. **Step 3:** Implement; the tooltip prints one line per effect with a value above 0 and no literal attribute ids in Lua.
- [ ] **Step 4:** E2E: `attribute_points.lua` uses Fortitude (7) and the undefined slot 0; add a check that a point in Might raises attack power, and a Rend or Corrupting Touch run that sees at least one critical tick after `GM` buffs crit (skip this check if no GM command can force it; the unit tests cover it).
- [ ] **Step 5:** Run the suites, the scenario (`powershell -File tools/e2e/e2e_run.ps1`, that scenario only) and `ui_test` with the new scenario in deDE and enUS; look at `artifacts/ui_test/latest.png`. Expected: green, five readable rows, no missing keys.
- [ ] **Step 6:** Commit `feat: character window explains the new attributes`.

### Task 9: Balance check and landing

**Files:**
- Create: `tools/attributes/balance_report.py`; Test: `tools/tests/test_attribute_rework.py`
- Modify: `docs/multi_class_system.md`, `docs/creature_stat_system.md`

- [ ] **Step 1:** `balance_report.py` prints, per class at level 10, damage or healing over 60 s for a fixed rotation and one fixed gear set, before (baseline) and after, with 0 and 15 points in each attribute, using `stat_model` and the crit rules above, ticks included. The rotations and the gear sets are tables at the top of the file.
- [ ] **Step 2:** Test: geared limits from the Global Constraints hold; the gains of 15 Might and 15 Finesse differ by at most 25 % per class. Tune factors in the tool (not by hand in the data) until it passes, and write the final factors back into the spec table.
- [ ] **Step 3:** Update the two docs. Commit `feat: balance the new attributes`.
- [ ] **Step 4:** Final whole-branch review, merge the current `develop` in (recheck the protocol number and submodule pointers), run `tools/gate/verify.ps1 -Tier full`. Expected: GREEN.
- [ ] **Step 5:** Report the balance table to the user. `/ship` only on their word; the data submodule commits must be on GitHub `master` first, which needs their approval to push.
