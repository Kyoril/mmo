# Warrior Weapon Paths — Part 3: Talent Tree with Four Paths — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The Warrior talent tab becomes four weapon paths — Spear, Two-Hander, Dual Wield, Bulwark — each bound to its weapon, with the mechanics the user approved (Momentum, Shatter Armor, Weapon Mastery, Frenzy, Twin Strike, real Iron Answer / Mirrored Shield), and every Warrior's talents are refunded once.

**Architecture:** Seven small engine additions (Tasks 1–7), each Catch2-tested, then data: the talent UI/layout learns four paths (Task 8), the WARRIOR block of `tools/talent_trees/author_talent_trees.py` is rewritten (Tasks 9–10) and applied with `--apply`, and a realm SQL migration refunds Warrior talents (Task 11). Part 1's weapon requirement (`SpellEntry.itemclass` / `itemsubclassmask` / `RequiresOffhandWeapon`) binds every node; Part 1 already removes bound buffs/debuffs, suspends bound passives and blocks bound casts on weapon change or breakage.

**Tech Stack:** C++17 world server (`src/shared/game_server`), Catch2 `game_server_tests`, protobuf game data via the author script (Python 3.14), Lua talent UI (`data/client/Interface/GameUI/TalentFrame.lua`), realm MySQL migrations (`data/realm/updates/`).

**Spec:** `docs/superpowers/specs/2026-12-08-warrior-weapon-paths-design.md`, section "Part 3 — Warrior talent tree with four paths" plus "Decisions made with the user" (Momentum rules, hit rule, anti-abuse rule).

## Global Constraints

- Worktree `D:/mmo-warrior-weapon-paths`, branch `feature/warrior-talent-paths` in the repo, `data/client` and `data/editor` (base develop e79f81c1). Data commits in the submodules first, then code/test/gitlinks in the main repo. Never push.
- C++ style per `CLAUDE.md`: Allman braces, tabs, braces on every `if`, `m_camelCase`, PascalCase methods, Doxygen on public members, `#pragma once`, copyright header `// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.`, no exceptions. Builds in PowerShell (`cmake --build build --config Debug -t game_server_tests -- /m:3`); Git Bash mangles `/m`.
- Enum additions are **append-only** (never renumber): new aura types go right before `Count_` in `src/shared/game/aura.h`; new target types right before `Count_` in `src/shared/game/spell_target_map.h`; new attribute bits in `spell_attributes_b` after `ProcOncePerCast = 1 << 13`. Add each new enum value to the spell editor's name lists (`src/mmo_edit`, grep where `ProcOncePerCast` / `DrainVigor` / `TargetSecondaryEnemy` are named) and to the constants of the author script where it uses them.
- Nothing here changes a packet layout. If an implementer finds that one of these changes does go on the wire, stop and report (protocol bump rules in CLAUDE.md).
- Runtime proc-ex values are `proc_ex_flags` in `game_unit_s.h` (Dodge 0x20, Parry 0x40, Block 0x80, CriticalHit 0x2), **not** `spell_proc_flags_ex` in `spell.h`.
- Talent data is authored **only** in `tools/talent_trees/author_talent_trees.py` and applied with its `--apply` (writes editor data, ClientDB and Localization.txt); `tools/tests/test_talent_trees.py` must pass. Never hand-edit talents in mmo_edit. All four locales (DE, EN, FR, RU) for every text. German addresses the player with Ihr/Euch/Euer (user rule). The current WARRIOR block still says "du/dein", so every German text of the Warrior tab, old and new, is written in Ihr/Euch form when the block is rewritten (Tasks 9–10).
- Weapon masks (bit = subclass id): **Spear** `itemclass 1`, mask `1<<28` = `0x10000000`. **Two-Hander** `itemclass 1`, mask `(1<<2)|(1<<4)|(1<<6)` = `0x54`. **Dual Wield** `itemclass 1`, mask `(1<<1)|(1<<3)|(1<<5)|(1<<7)` = `0xAA` plus `spell_attributes_b::RequiresOffhandWeapon`. **Bulwark** `itemclass 2`, mask `1<<9` = `0x200`. Every rank spell **and every spell a talent creates or triggers** (proc results, buffs, debuffs, sub-passives, granted abilities) carries its path's requirement.
- New spell ids come from the free range **1128–1199**; new talent ids start at **249**. New family flag bits (global across classes; bits 0x1–0x2000 are taken): Spear Whirl `0x4000`, Impale `0x8000`, Spear Storm `0x10000`, Earthsplitter `0x20000`, Twin Strike `0x40000`.
- Visuals and sounds reuse existing ids (AoE abilities: Cleave's visualization 37; single-target strikes: Strike's; buffs: Battle Trance buff's 12; Last Stand 36). Icons reuse existing `Interface/Icons/Spells/T_Icon_*` textures not used elsewhere in the Warrior tab. New visuals/animations are follow-ups.
- Scratch scripts go to `C:/Users/ROBINK~1/AppData/Local/Temp/claude/s/192513754953/scratchpad/part3/`, never committed. Commit messages end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **A spear warrior swaps to a sword mid-fight with 5 Momentum stacks.** Attack speed must drop back immediately on the next swing and the stacks vanish; swapping back must start from 0. Covered by Part 1's removal plus Task 1's stack scaling; Task 9 adds an end-to-end test (procs → 5 stacks → +25% → swap → gone).
2. **Momentum at 5 stacks keeps procing.** Stack count stays 5 and the duration resets to 30 s (user requirement). Task 1 test.
3. **Shatter Armor on a creature.** Today creature armor ignores armor modifiers, so the debuff would silently do nothing. Task 2 makes it work; Task 9 tests −15% at 5 stacks on a creature, and that another warrior's stacks on the same target are independent.
4. **A warrior logs in after rollout with old talents.** They must get all points back and no orphaned talent spells/sub-auras (Weapon Mastery sub-passives included). Tasks 7 and 11.
5. **The four-path tab fits the window.** No node or label may leave the backdrop/window; the other classes look exactly as before. Task 8 renders all trees with `preview.py` and compares the three-path classes byte-for-byte with the pre-change layout output.

---

### Task 1: Aura effects that scale with stacks

**Files:**
- Modify: `src/shared/game/spell.h` (`spell_attributes_b`), `src/shared/game_server/spells/aura_container.cpp/.h`, `src/shared/game_server/spells/aura_effect.cpp/.h`, spell editor flag list
- Test: `src/tests/game_server_tests/aura_stack_scaling_test.cpp`

**Interfaces:**
- Produces: `spell_attributes_b::ScaleWithStacks = 1 << 14`. With the bit set, every effect of the aura applies `basepoints × stackCount`; on a stack change the container removes and re-applies its modifier-type effects with the new magnitude. Without the bit nothing changes (existing stacking auras keep today's behaviour).

- [ ] **Step 1: Write failing tests** (tag `[aura_stacks]`), using an existing fixture pattern (e.g. `attack_speed_zone_duration_test.cpp`):
  - "ScaleWithStacks multiplies ModAttackSpeed by the stack count": buff `ModAttackSpeed` 5, `stackamount 5`, `stack_reset_policy 1`, duration 30000, attribute bit set; apply 3 times → `GetAutoAttackTime` equals base / 1.15 (±1 ms); apply 3 more times → stack count 5, base / 1.25.
  - "At max stacks a re-application refreshes the duration": after reaching 5, advance 20 s, apply again → stack count 5, remaining duration 30 s.
  - "Without ScaleWithStacks the magnitude stays one stack": same buff without the bit, 3 applications → base / 1.05.
  - "Removing a scaled aura restores the base value": remove after 5 stacks → base attack time.
  - "ScaleWithStacks scales an AddPctModifier": `AddPctModifier` OP_DAMAGE +10 on a family mask, 4 stacks → the spell mod total for a matching spell is +40%.
- [ ] **Step 2: Run** `bin/Debug/game_server_tests.exe "[aura_stacks]"` → FAIL.
- [ ] **Step 3: Implement.** Scale in `AuraEffect` (base points read through one place, e.g. `GetBasePoints()`, multiplied by `m_container.GetStackCount()` when the spell has the bit); in `AuraContainer::RefreshAura`, when the stack count changes and the bit is set, un-apply and re-apply the effects so cached modifiers (unit mods, spell mods, attack speed) pick up the new magnitude. Add the bit to the spell editor checkbox list and `ATTR_B_SCALE_WITH_STACKS = 0x4000` to the author script.
- [ ] **Step 4: Run the tests** → PASS; run the whole `game_server_tests` once.
- [ ] **Step 5: Commit** `feat(auras): effects that scale with stack count`.

### Task 2: Creature armor honours armor modifiers

**Files:**
- Modify: `src/shared/game_server/objects/game_creature_s.cpp` (`RefreshStats` ~772–784 and the stat-formula path ~930)
- Test: `src/tests/game_server_tests/creature_armor_mod_test.cpp`

**Interfaces:**
- Produces: a creature's `object_fields::Armor` = template/formula armor with `unit_mods::Armor` applied (same `TotalPct` / `TotalValue` order as `GamePlayerS::UpdateArmor`, `game_player_s.cpp` ~2987), recomputed when an armor modifier changes.

- [ ] **Step 1: Failing tests** (`[creature_armor]`): a creature with template armor 1000 gets an aura `ModResistancePct` misc 0 (armor) −15 → Armor field 850; removing it → 1000; two auras −10 and −10 from different casters → 810 (multiplicative, matches players); a stat-formula creature behaves the same.
- [ ] **Step 2: Run** → FAIL.
- [ ] **Step 3: Implement** in both creature armor paths; make `HandleModResistancePct` on a creature trigger the creature's armor refresh.
- [ ] **Step 4: Run** → PASS; full suite once.
- [ ] **Step 5: Commit** `fix(creatures): armor modifiers apply to creature armor`.

### Task 3: Melee crit chance aura

**Files:**
- Modify: `src/shared/game/aura.h` (append `ModMeleeCritChance` before `Count_`; expected value 48), `aura_effect.cpp` (handler), `game_unit_s.h/.cpp` (cached bonus, `CriticalHitChance` ~2804 and the technique crit roll in `spell_effects.cpp` ~1930), editor aura name list, author script constant
- Test: `src/tests/game_server_tests/melee_crit_aura_test.cpp`

**Interfaces:**
- Produces: `AuraType::ModMeleeCritChance`; basepoints = percentage points added to auto-attack and melee technique crit chance of the aura's owner.

- [ ] **Step 1: Failing tests** (`[melee_crit]`): `CriticalHitChance` for an auto-attack rises by exactly 5.0 with a +5 aura and returns to the base after removal; two auras add; a melee technique's crit roll uses the bonus too (assert through the function the technique path calls).
- [ ] **Step 2–4:** run → FAIL, implement (mirror the cached `m_dodgeChanceBonus` pattern), run → PASS, full suite once.
- [ ] **Step 5: Commit** `feat(auras): melee crit chance aura`.

### Task 4: Damage bonus while power is above a threshold

**Files:**
- Modify: `src/shared/game/aura.h` (append `ModDamageDonePctAbovePower`, expected 49), `aura_effect.cpp`, the outgoing damage path (where `unit_mods::Damage` / `ModDamageDonePct` is applied to melee auto-attacks and weapon techniques), editor list, author script constant
- Test: `src/tests/game_server_tests/power_threshold_damage_test.cpp`

**Interfaces:**
- Produces: `AuraType::ModDamageDonePctAbovePower`: `miscvaluea` = power type (rage = the rage power type id), `miscvalueb` = threshold, basepoints = % damage done bonus, evaluated **at the moment damage is dealt** (no toggling state).

- [ ] **Step 1: Failing tests** (`[power_threshold]`): warrior with the aura (rage, 50, +10%): at rage 49 an auto-attack/technique damage roll is unmodified, at rage 50 and 80 it is ×1.10 (fix the RNG or compare the damage-calculation function directly); removing the aura removes the bonus; two auras add.
- [ ] **Step 2–4:** FAIL → implement → PASS, full suite once.
- [ ] **Step 5: Commit** `feat(auras): damage bonus above a power threshold`.

### Task 5: Line target shape

**Files:**
- Modify: `src/shared/game/spell_target_map.h` (append `LineEnemy` before `Count_`), `src/shared/game/spell_negativity.h` (treat as enemy-hostile like `ConeEnemy`), `src/shared/game_server/spells/spell_target_resolver.cpp` (next to `ResolveConeEnemyTargets` ~354), editor target list, author script constant
- Test: `src/tests/game_server_tests/line_target_test.cpp`

**Interfaces:**
- Produces: `spell_effect_targets::LineEnemy`: hostile units inside a rectangle starting at the caster, along the caster's facing; `effect.radius` = length (yd), `effect.miscvalueb` = full width (yd, default 2 when 0); honours `maxtargets` and line of sight like the cone.

- [ ] **Step 1: Failing tests** (`[line_target]`): caster facing +X, length 8, width 2: enemies at (3,0), (7.5,0.9) hit; (8.5,0) (too far), (4,1.2) (outside width), (−1,0) (behind) not hit; a friendly unit at (3,0) not hit; `maxtargets 2` caps.
- [ ] **Step 2–4:** FAIL → implement → PASS, full suite once.
- [ ] **Step 5: Commit** `feat(spells): line target shape`.

### Task 6: Off-hand weapon damage in techniques

**Files:**
- Modify: `src/shared/game_server/spells/spell_effects.cpp` (`ApplyWeaponDamageSingleTarget` ~1676 / `HandleInternalWeaponDamage` ~1995)
- Test: `src/tests/game_server_tests/offhand_weapon_damage_test.cpp`

**Interfaces:**
- Produces: for `WeaponPercentDamage` (28) and `WeaponDamage`/`WeaponDamageNoSchool`, `miscvaluea == 1` selects the off hand: damage range from `GetAutoAttackDamageRange(OffhandAttack, ...)` times the combat setting `offhand_damage_multiplier` (default 0.5). `miscvaluea == 0` stays main hand (no behaviour change). Without an off-hand weapon the effect deals nothing (the spell's `RequiresOffhandWeapon` normally prevents the cast).

- [ ] **Step 1: Failing tests** (`[offhand_damage]`): player with main hand 10–10 and off hand 20–20 weapons; a spell with two `WeaponPercentDamage` 100 effects (misc 0 and misc 1) on a target with 0 armor deals 10 + 20×0.5 = 20 (no crit: force the roll); misc 0 alone deals 10.
- [ ] **Step 2–4:** FAIL → implement → PASS, full suite once.
- [ ] **Step 5: Commit** `feat(spells): off-hand weapon damage effects`.

### Task 7: Talent sub-spells are removed with their talent

**Files:**
- Modify: `src/shared/game_server/objects/game_unit_s.cpp` (`RemoveSpell` ~1439) and/or `game_player_s.cpp` (`ResetTalents` ~801, talent rank replacement in `LearnTalent`)
- Test: `src/tests/game_server_tests/talent_subspell_test.cpp`

**Interfaces:**
- Produces: when a spell is removed from a unit, auras of the spells its `TriggerSpell` (53) effects cast **on the caster** are removed too (one level deep is enough). Weapon Mastery (Task 9) relies on this: its rank spell is a passive with three `TriggerSpell` effects casting three hidden passive sub-spells, each with its own weapon mask.

- [ ] **Step 1: Failing tests** (`[talent_subspells]`): a passive rank spell with two TriggerSpell effects learned as a talent → both sub-auras present; `ResetTalents()` → both gone; re-learning → present exactly once (no duplicates); a sub-spell with a weapon requirement the player does not meet starts suspended (Part 1 behaviour) and is still removed by the reset; login path (`InitializeTalents`) re-creates them exactly once.
- [ ] **Step 2–4:** FAIL → implement → PASS, full suite once.
- [ ] **Step 5: Commit** `feat(talents): remove talent-triggered sub-auras with the talent`.

### Task 8: Four-path talent layout

**Files:**
- Modify: `tools/talent_trees/author_talent_trees.py` (layout section ~96–130, `build` ~1580–1597, `summary` ~1734), `tools/talent_trees/make_backdrop.py`, `tools/talent_trees/preview.py`, `tools/tests/test_talent_trees.py`, `data/client/Interface/GameUI/TalentFrame.lua` (+ `.xml`/theme only if the backdrop must be chosen per tab)
- Create (data/client): a four-path backdrop texture next to `Interface/GameUI/TalentConstellation.htex`

**Interfaces:**
- Produces: a class dict may carry 3 **or 4** paths; per-class path angles (three-path classes keep `(-90, 150, 30)` and `HUB`, so their output is unchanged); the WARRIOR layout for four paths is chosen by the implementer so that all 36 nodes, labels and the hub fit inside the existing canvas/backdrop window without overlap (e.g. diagonals `(-135, -45, 45, 135)` with an adjusted hub, or two upper and two lower paths — pick by rendering). The TalentFrame shows the four-path backdrop for a tab with four path labels and the old one otherwise.

- [ ] **Step 1: Capture the before state:** run `preview.py` for all classes on the base commit and keep the images and the `build()` output of MAGE/CLERIC/ACOLYTE/SCOUT positions (scratchpad).
- [ ] **Step 2: Failing test changes** in `test_talent_trees.py`: per-tab expectations derive from the class's path count (3 → 27 talents / 9 roots / 3 labels; 4 → 36 / 12 / 4); capstone still costs 6 of 9 points. Add a test that no two nodes of a tab are closer than the node diameter and every node lies inside the backdrop ellipse. (The WARRIOR block still has three paths until Task 9 — make the test pass for both counts.)
- [ ] **Step 3: Implement** the per-class layout and four-path support in the script, `make_backdrop.py` (dividers between paths derived from the actual angles, not `+60`), the four-path backdrop texture (render with `make_backdrop.py`, import as `.htex` with `bin/Debug/mmo_edit.exe --import-texture ... --compress`), and the TalentFrame selection.
- [ ] **Step 4: Verify:** three-path classes' node positions are identical to Step 1; render a temporary four-path WARRIOR draft with `preview.py` (do not apply it) and check the fit; run `ui_test` (`tools/ui_test/README.md`) with the talent window open for a three-path class to confirm the UI still renders.
- [ ] **Step 5: Commit** (data/client backdrop, then repo) `feat(talents): four-path talent layout`.

### Task 9: Warrior content — Spear and Two-Hander paths

**Files:**
- Modify: `tools/talent_trees/author_talent_trees.py` (WARRIOR block, `FAMILY_FLAGS` for the new abilities), data via `--apply` (`talents.data`, `talent_tabs.data`, `spells.data` + ClientDB copies, `Localization.txt` ×4)
- Test: `tools/tests/test_talent_trees.py` (extend), `src/tests/game_server_tests/warrior_paths_test.cpp`

**Interfaces:**
- Consumes: `ATTR_B_SCALE_WITH_STACKS` (Task 1), creature armor (Task 2), `ModMeleeCritChance` (Task 3), `LineEnemy` (Task 5), sub-spell cleanup (Task 7), four-path layout (Task 8).

Paths replace today's Blade / Warcry; Bulwark stays the second path in Task 10. All spells of a path carry its weapon requirement. Values:

**Spear** (accent 0xFF6FC7A0, label key `TALENT_PATH_SPEAR`, DE "Speer" / EN "Spear" / FR "Lance" / RU "Копьё")

| Slot | Talent | Content |
|---|---|---|
| A1 | Momentum (new, 3 ranks) | passive proc: procflags DoneMeleeAutoAttack \| DoneSpellMeleeDmgClass, attribute `ProcOncePerCast`, procchance 10 / 20 / 30, triggers **Momentum buff** on the caster |
| — | Momentum buff (extra) | BUFF_ATTRS + `ScaleWithStacks`, duration 30000, `stackamount 5`, `stack_reset_policy 1`, effects: ModAttackSpeed +5; AddPctModifier OP_DAMAGE +10 on mask `0x10000` (Spear Storm) |
| A2 | Spear Whirl (new active) | targeta `SourceAreaEnemy` radius **6.5** (5 + the 1.5 spear reach; the spell only works with a spear, so the bonus is constant), WeaponPercentDamage 80, rage 20, cooldown 8000, family `0x4000` |
| A3 | Thundering Charge (existing talent 36 / spell 213) | moved from Warcry, unchanged effects |
| B1 | Impale (new active) | targeta `LineEnemy` radius 8, width 2, maxtargets 5, WeaponPercentDamage 120, rage 25, cooldown 10000, family `0x8000` |
| M | Spear Mastery (new passive) | AddPctModifier OP_DAMAGE +15 on mask `0x4000 \| 0x8000` |
| B2 | Whirling Momentum (new passive) | proc procflags DoneSpellMeleeDmgClass, procfamily `0x4000`, procchance 100, `ProcOncePerCast`, triggers the Momentum buff (one guaranteed stack per Spear Whirl; stacks are never consumed) |
| C1 | Keen Point (new passive) | AddFlatModifier OP_CRIT +15 on mask `0x8000` |
| C2 | Battle Rhythm (new passive) | AddFlatModifier OP_COOLDOWN −2000 on mask `0x8000` |
| CAP | Spear Storm (new active capstone) | targeta `SourceAreaEnemy` radius 6.5, WeaponPercentDamage 200, rage 30, cooldown 20000, family `0x10000`; each Momentum stack adds +10% to it via the buff's second effect (up to +50%) |

**Two-Hander** (absorbs Blade; label key `TALENT_PATH_ARMS` kept, texts DE "Zweihänder" / EN "Two-Hander" / FR "Arme à deux mains" / RU "Двуручник")

| Slot | Talent | Content |
|---|---|---|
| A1 | Jagged Edge (existing 9: spells 94/95) | unchanged |
| A2 | Shatter Armor (new, 1 rank) | passive proc: procflags DoneMeleeAutoAttack \| DoneSpellMeleeDmgClass, procchance 100, **no** ProcOncePerCast (applies per target hit), triggers **Shattered Armor** on the victim (targetb Instigator) |
| — | Shattered Armor (extra debuff) | DEBUFF_ATTRS + `ScaleWithStacks`, duration 20000, `stackamount 5`, `stack_reset_policy 1`, effect ModResistancePct misc 0 (armor) −3 on the enemy |
| A3 | Battle Trance (existing 132 / 1123 + 1124) | moved from Warcry, unchanged |
| B1 | Lingering Wounds (existing 121 / 1102) | unchanged |
| M | Weapon Mastery (new, 1 rank) | passive with three TriggerSpell effects (targeta caster) casting three hidden passives: **Axe** (mask `1<<6`): ModMeleeCritChance +5; **Sword** (mask `1<<2`): proc DoneMeleeAutoAttack procchance 8, proccooldown 3000 → AddExtraAttacks 1; **Mace** (mask `1<<4`): proc DoneMeleeAutoAttack procchance 6, proccooldown 10000 → stun (ModStun) 1500 ms on the victim. The rank spell itself carries the Two-Hander mask `0x54`. |
| B2 | Headsman (existing 122 / 1103) | unchanged |
| C1 | Earthsplitter (new active, line ground slam) | targeta `LineEnemy` radius 10, width 3, WeaponPercentDamage 110, rage 25, cooldown 12000, family `0x20000`; visual: Cleave's for now (ground-slam clip is a follow-up) |
| C2 | Open Veins (existing 120 / 1100 + 1101) | unchanged |
| CAP | Cleave (existing 34 / spell 209) | unchanged |

- [ ] **Step 1: Extend the tests.** `test_talent_trees.py`: the Warrior tab has 4 paths; every rank and extra spell of the Spear path has `itemclass 1` / mask `0x10000000`, Two-Hander `0x54`; Momentum buff has the ScaleWithStacks bit, `stackamount 5`, `stack_reset_policy 1`, duration 30000; Shattered Armor the same with duration 20000; the five new family bits are assigned exactly as in Global Constraints. `warrior_paths_test.cpp` (`[warrior_paths]`), loading the real spells from `data/editor` through the project loader used by other data-driven server tests (or building the spells from the applied data):
  - "Momentum stacks to five on spear hits and is gone after a weapon swap": spear equipped, learn Momentum rank 3, force procs (procchance 100 override or loop enough swings with a seeded RNG) → 5 stacks, attack time = base / 1.25; equip a sword → after revalidation no Momentum aura, base attack time.
  - "Momentum never procs without a spear": sword equipped, 50 auto-attacks → no Momentum aura.
  - "Spear Whirl rolls Momentum once per cast": 3 enemies in range, Whirling Momentum learned → exactly one stack per cast.
  - "Shatter Armor stacks on a creature and only from its caster": two warriors with two-handers hit one creature (template armor 1000) → each caster's debuff stacks to 5 independently; one caster's 5 stacks give 850 armor; that caster swapping to a one-hander removes only their stacks.
  - "Weapon Mastery follows the equipped subclass": with a two-handed axe only the axe sub-passive is applied (the others suspended); switching to a two-handed mace swaps which one is applied; resetting talents removes all three.
- [ ] **Step 2: Run** → FAIL.
- [ ] **Step 3: Author** the two paths in the WARRIOR block (texts in four locales, icons, visualizations per Global Constraints; the paths' order in the block: Spear, Two-Hander, then the existing Bulwark and the Warcry path left as-is until Task 10), run `author_talent_trees.py` without `--apply`, inspect the summary, then `--apply`.
- [ ] **Step 4: Run** both test suites → PASS; `preview.py` render of the Warrior tab attached to the report.
- [ ] **Step 5: Commit** (data submodules, then repo) `feat(talents): warrior spear and two-hander paths`.

### Task 10: Warrior content — Dual Wield and Bulwark paths, Warcry retired

**Files:**
- Modify: as Task 9
- Test: extend `tools/tests/test_talent_trees.py` and `src/tests/game_server_tests/warrior_paths_test.cpp`

**Interfaces:**
- Consumes: `ModDamageDonePctAbovePower` (Task 4), off-hand weapon damage (Task 6), Tasks 8–9.

**Dual Wield** (label key `TALENT_PATH_BATTLE` kept, texts DE "Zwei Waffen" / EN "Dual Wield" / FR "Ambidextrie" / RU "Две руки"; requirement mask `0xAA` + RequiresOffhandWeapon on every spell)

| Slot | Talent | Content |
|---|---|---|
| A1 | Boiling Blood (existing 129 / 1120) | moved from Warcry, unchanged |
| A2 | Frenzy (new, 2 ranks) | each rank: proc procflags **DoneOffhandAttack**, procchance 100 → energize rage +2 / +4 (ENERGIZE_ATTRS spell); plus effect `ModDamageDonePctAbovePower` misc a = rage, misc b = 50, +5 / +10 |
| A3 | Economy of Motion (existing 8 / 93) | moved from Blade, unchanged |
| B1 | Honed Steel (existing 33 / 206, 207) | moved from Blade, unchanged |
| M | Twin Strike (new active) | target enemy, two effects WeaponPercentDamage 70 (misc 0 main hand) and 70 (misc 1 off hand), rage 20, cooldown 6000, family `0x40000` |
| B2 | Ambidexterity (new passive) | AddFlatModifier OP_CRIT +15 on mask `0x40000` |
| C1 | Voice of the Warhost (existing 131 / 1122) | moved from Warcry, unchanged |
| C2 | Wounded Pride (existing placeholder 134 / 1126 → real) | proc procflags TakenMeleeAutoAttack, procexflags CriticalHit 0x2, procchance 100 → buff DMG_DONE_PCT +15 for 8000 ms; drop `is_placeholder` |
| CAP | Berserker's Oath (existing 135 / 1127) | unchanged |

**Bulwark** (kept; requirement `itemclass 2`, mask `0x200` on every spell): A1 Ironhide (15), A2 Unyielding Glare (30), A3 talent 31 (204), B1 talent 35 (211), M Read the Blade (125), B2 Hold the Line (126), CAP Last Stand (32) — all unchanged apart from the requirement — and:
- C1 **Iron Answer** (127 / 1112 → real): proc procflags TakenMeleeAutoAttack, procexflags Dodge 0x20 \| Block 0x80, procchance 100, proccooldown 4000 → counterattack on the instigator (targetb Instigator 18): WeaponPercentDamage 75 plus high threat (use the threat mechanism existing tank spells use; if none exists, skip the threat part and say so).
- C2 **Mirrored Shield** (128 / 1113 → real): there is no spell-reflect mechanic, so it becomes an active: DamageImmunity for all non-physical schools for 4000 ms, cooldown 45000, rage 10; texts rewritten to "Raise your shield and ignore all magic damage for 4 sec." in four locales.

**Retired:** Warcry talents 37 (Commanding Presence 215), 123 (Steel Cyclone 1104), 124 (Punish the Opening 1105), 130 (Unstoppable 1121), 133 (Reaping Sweep 1125) leave the tab; their spells are retired per the script's `RETIRED_RANK_SPELLS` convention. Battlecry (9), Demoralizing Shout (217) and Shield Slam (142) stay trainer spells.

Final path order in the tab: Spear, Two-Hander, Dual Wield, Bulwark.

- [ ] **Step 1: Extend the tests**: Dual Wield spells carry `0xAA` + RequiresOffhandWeapon, Bulwark spells `itemclass 2` / `0x200`; the Warrior tab has 36 talents, 4 paths, no placeholders; retired talents are absent. `[warrior_paths]`: "Frenzy grants rage on off-hand hits only" (main-hand swing: no rage from the proc; off-hand swing: +4 at rank 2); "Frenzy's damage bonus applies at 50 rage"; "Twin Strike hits with both weapons" (main + 0.5×off-hand damage); "Iron Answer counterattacks after a dodge"; "Mirrored Shield blocks a fire spell but not a melee hit"; "Bulwark talents are suspended without a shield".
- [ ] **Step 2: Run** → FAIL.
- [ ] **Step 3: Author, dry-run, `--apply`.**
- [ ] **Step 4: Run** both suites → PASS; `preview.py` render of the final Warrior tab in the report.
- [ ] **Step 5: Commit** `feat(talents): warrior dual wield and bulwark paths, warcry retired`.

### Task 11: Refund every Warrior's talents once

**Files:**
- Create: `data/realm/updates/20261209_1_reset_warrior_talents.sql`
- Modify: the realm full-database script (`data/realm/*_db_full.sql`, find it) — add the `history` INSERT for the new migration, per CLAUDE.md "Database Migrations"

**Interfaces:**
- Produces: `DELETE FROM character_talents WHERE class = 1;` (Warrior class id 1). Points are recomputed on login (`UpdateTalentPoints`), so nothing else is needed. The migration deletes rows only (no schema change), so the previous server build keeps working on the migrated DB.

- [ ] **Step 1:** Write the migration and the history line; check the file naming and the `history` table format against an existing migration (e.g. `20261102_1_remove_learned_bind_shadow.sql`).
- [ ] **Step 2:** If MySQL is reachable for the E2E stack (`$env:MMO_E2E_MYSQL_PASSWORD`, see memory `e2e-test-harness`), run `tools/e2e/e2e_up.ps1`, confirm the realm log applies the migration once and a restart does not re-apply it, then `e2e_down.ps1`. Otherwise say it was not run.
- [ ] **Step 3: Commit** `feat(realm): refund warrior talents for the four-path tree`.

### Task 12: Docs and gate

- [ ] **Step 1:** Update the spec's Part 3 with an "As built" sub-section (paths, ids, engine additions, follow-ups: spell visuals/animations for Spear Whirl/Impale/Spear Storm/Earthsplitter/Twin Strike, spear thrust animation, Mirrored Shield as magic immunity instead of reflect). Add the new aura types / target type / attribute bit to the docs that list them, if any (grep `docs/` for `DrainVigor` / `ProcOncePerCast`).
- [ ] **Step 2:** Fast gate: `$env:MMO_GATE_PYTHON = "<Python314 path>"; powershell -ExecutionPolicy Bypass -File tools/gate/verify.ps1 -Tier fast -All` → GREEN including Linux.
- [ ] **Step 3: Commit** the docs.

### Task 13: Spear audio-visuals — Spear Whirl, Impale, Spear Storm, Momentum (added 2026-12-09 at the user's request; runs after Task 10)

User request: the new spear abilities get fitting spell visuals and sounds; "es soll sich richtig schwungvoll anfühlen und anhören" — sweeping, fast, momentum-driven.

**Files:**
- Modify: `data/editor/data/spell_visualizations.data` (+ ClientDB copy), the visualization ids on spells 1132 (Spear Whirl), 1133 (Impale), 1138 (Spear Storm), 1131 (Momentum buff) in `tools/talent_trees/author_talent_trees.py`; new particle systems (`.hpar`) and sound files + `SoundEntry` catalog entries in `data/client`; recipe module `tools/sfx_gen/recipes/warrior.py` (or a new `spear.py`) with `MIXES`
- Test: `tools/tests/test_warrior_visual_data.py` (extend), `tools/tests/test_sfx_recipes.py` stays green

**Interfaces:**
- Consumes: the conventions in memory notes / docs: `docs/warrior_spell_visuals.md`, `.agents/skills/particle-author`, `tools/sfx_gen/README.md`. Kit sounds route through `SpellKit.sound_ids` (SoundEntry catalog), never raw paths and ids together; leave kit animation `duration_ms` unset (it time-warps clips); no additive blending — stylized particles = density at low alpha + motion (swirls, arcs, streaks, expanding rings).
- Produces: four new visualizations (ids from the next free range in spell_visualizations.data):
  - **Spear Whirl:** a full 360° sweeping arc around the caster at radius 6.5 (wind/steel streak ring that spins once, leaves trailing gusts), caster plays the most spin-like existing clip; sound: a layered whoosh-sweep (rising wind whoosh + steel shimmer + low thump at the end of the sweep).
  - **Impale:** a fast forward thrust streak along the line (8 yd, narrow), a piercing burst at the far end; per-target impact; sound: sharp air-cut "fwip" + piercing metal impact + short wind tail.
  - **Spear Storm (capstone):** a bigger, multi-revolution storm — several spinning arcs, wind vortex columns, debris/leaf gusts, rising pitch; sound: layered building storm whoosh (2–3 rising sweeps) + heavy final impact + wind tail. Must feel like the climax of Momentum.
  - **Momentum buff:** a subtle green wind swirl around the caster while active (low alpha, not distracting), a quick whoosh on proc; no loop sound.
- Colour language matches the Spear path's green (T_Icon_Nature) palette: green-white wind, pale steel.

- [ ] **Step 1:** Read the conventions above, the existing warrior visualizations for Cleave (37) / Battle Trance (12), the available animation clips per rig (no thrust clip exists; pick the closest), and the particle-author skill.
- [ ] **Step 2: Sounds (layered, per the user rule):** one prompt per layer (each explicitly excluding the other elements), 4 takes per layer via the ElevenLabs connector `sfx` node, prompts ≤ 450 chars, `prompt_influence` ~0.75; postprocess; measure and pre-select; mix 2–3 variants per ability with `tools/sfx_gen/layer.py`; render an audition reel (all four abilities, variants back to back) and STOP for the user's audition before wiring sounds (report the reel path; the controller sends it to the user). After the pick: record `MIXES`, re-render, add SoundEntry catalog entries, wire via `sound_ids`.
- [ ] **Step 3: Particles:** author the systems with the particle-author pipeline, render preview sheets, look at them, tune (err brighter than the black-background sheet suggests); attach the sheet paths to the report.
- [ ] **Step 4: Wire** the visualizations into the four spells via the author script, dry run, `--apply`; extend `test_warrior_visual_data.py` (new kits exist, use `sound_ids` not paths, no `duration_ms`, referenced particle/sound files exist).
- [ ] **Step 5:** tool tests green; commit submodules first, then repo.
