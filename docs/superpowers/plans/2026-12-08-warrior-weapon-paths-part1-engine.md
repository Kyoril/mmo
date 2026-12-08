# Warrior Weapon Paths, Part 1 (Engine) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Spells, auras and procs can require an equipped weapon type. The server enforces this on
cast, removes or suspends weapon-bound auras when the weapon changes, limits area procs to one roll
per cast, and lets the weapon type extend auto-attack reach.

**Architecture:**
- Pure rule functions (`spells/weapon_requirement.*`) decide whether equipment satisfies a spell's
  `itemclass` / `itemsubclassmask` / *RequiresOffhandWeapon* requirement.
- `GamePlayerS` applies them in three places:
  - the cast check,
  - a deferred re-validation after any weapon-slot stat change. It removes own and applied-to-others
    weapon-bound auras, and suspends or resumes passives.
  - `GetMeleeAttackReach()`, which adds the subclass reach bonus.
- `AuraContainer` gets a once-per-cast proc guard keyed by a per-unit cast serial.

**Tech Stack:** C++17, protobuf (proto2), Catch2 (`game_server_tests`), CMake.

**Spec:** `docs/superpowers/specs/2026-12-08-warrior-weapon-paths-design.md` (Part 1).

## Global Constraints

- **Code style:**
  - Allman braces; braces on every `if`.
  - Tabs for indentation.
  - Members `m_camelCase`; methods `PascalCase`; files `snake_case`.
  - `#pragma once` and Doxygen on public members.
  - Header `// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.`
- **Errors:** no exceptions. Use `ASSERT` / `VERIFY` / `ELOG`.
- **Requirement semantics:**
  - `itemclass == 0` means no requirement. The proto field is `int32`, unset = 0.
  - Item class ids: Weapon **1**, Armor **2**.
  - Subclass ids are global; the mask bit is `1u << subclass` (ids ≤ 31).
  - Weapon class checks the **main-hand** item. Armor class (shields) checks the **off-hand** item.
- **Equipment that counts as absent:** an equipped item whose required proficiency the player lacks
  (the same rule as `GamePlayerS::ApplyItemStats`, `game_player_s.cpp:499-521`).
- **Spear reach bonus value:** 1.5 (set in data in Part 2; the engine default is 0).
- **Protocol:** a new `spell_cast_result` value is a wire change.
  - Bump `game::ProtocolVersion` 0x2C → 0x2D (`game_protocol.h:136`).
  - Run `python tools/protocol_version_check.py --update`.
  - Add a row to `docs/protocol_versions.md`.
- **Localization:** every new string goes into all four locales (`Locale_deDE`, `enUS`, `frFR`,
  `ruRU`). deDE addresses the player with Ihr/Euch/Euer.
- **Branch and worktree:** `feature/warrior-weapon-paths` in `D:/mmo-warrior-weapon-paths`. Data
  changes need `git submodule update --init` there first. Data submodule commits must reach the data
  repo's `master` before `/ship` (memory `submodule-pointer-landing`).
- **Tests:** build and run with
  `cmake --build build --config Debug -t game_server_tests && bin/Debug/game_server_tests "[weapon_req]"`.
  Configure `build` in the worktree first if it does not exist.

## Review Focus

1. **Spear → spear swap mid-fight keeps Momentum.** The swap path removes before it applies. Pinned
   in Task 3 (`"Swapping to a weapon of the same subclass keeps weapon-bound auras"`).
2. **Class switch disables the equipped spear without unequipping it.** Auras must still go, because
   the item counts as absent without proficiency. Pinned in Task 3
   (`"A weapon that loses its proficiency counts as unequipped"`).
3. **Debuffed enemy died or despawned before the swap.** The caster's tracking list holds expired
   references, which must be skipped without a crash. Pinned in Task 3
   (`"Expired tracked targets are skipped on revalidation"`).
4. **Weapon-bound passive talent learned while holding the wrong weapon.** It must be learned and
   suspended, not fail. It must apply once the weapon is equipped. Pinned in Task 3
   (`"A weapon-bound passive learned without its weapon starts suspended"`).
5. **Two warriors put the same weapon-bound debuff on one enemy, and one swaps.** Only the swapper's
   copy goes. Pinned in Task 3 (`"Only the swapping caster's weapon-bound debuff is removed"`).

---

### Task 1: Weapon requirement rules

**Files:**
- Create: `src/shared/game_server/spells/weapon_requirement.h`, `src/shared/game_server/spells/weapon_requirement.cpp`
- Modify: `src/shared/game/spell.h` (`spell_attributes_b`, after `CannotBeInterrupted = 1 << 11`)
- Modify: `src/shared/game_server/objects/game_item_s.cpp:60-77`
- Test: `src/tests/game_server_tests/weapon_requirement_test.cpp`

**Interfaces:**
- Produces:
  - `spell_attributes_b::RequiresOffhandWeapon = 1 << 12` (the off-hand slot must hold an item of
    class Weapon).
  - `spell_attributes_b::ProcOncePerCast = 1 << 13` (declared here, used in Task 4).
  - `bool HasWeaponRequirement(const proto::SpellEntry& spell)`: true if `itemclass() != 0` or the
    RequiresOffhandWeapon bit is set in `attributes(1)`.
  - `bool MeetsWeaponRequirement(const proto::SpellEntry& spell, const proto::ItemEntry* mainHand, const proto::ItemEntry* offHand)`:
    `nullptr` means an empty or absent slot.
  - The namespace is `mmo`. Read `attributes(1)` only if `attributes_size() > 1`.

- [ ] **Step 1: Write the failing tests** (tag `[weapon_req]`). Build entries inline with
  `proto::ItemEntry` / `proto::SpellEntry`. Spear subclass id 28, two-handed sword 2, one-handed
  sword 1, shield 9.

```cpp
TEST_CASE("A spell without itemclass has no weapon requirement", "[weapon_req]")
	// spell.itemclass() == 0 -> HasWeaponRequirement false; MeetsWeaponRequirement(spell, nullptr, nullptr) true
TEST_CASE("A weapon mask checks the main hand subclass", "[weapon_req]")
	// itemclass 1, mask 1u<<28: spear main hand -> true; 2H sword main hand -> false; nullptr -> false
	// spear in OFF hand only (main nullptr) -> false
TEST_CASE("An armor mask checks the off hand subclass", "[weapon_req]")
	// itemclass 2, mask 1u<<9: off hand shield -> true; off hand 1H sword (class 1) -> false; main hand shield ignored
TEST_CASE("RequiresOffhandWeapon needs a weapon in the off hand", "[weapon_req]")
	// attributes(1) = RequiresOffhandWeapon, itemclass 1, mask (1u<<1)|(1u<<3)|(1u<<5):
	// main 1H sword + off 1H sword -> true; main 1H sword + off shield -> false; main 1H sword + off nullptr -> false
TEST_CASE("IsCompatibleWithSpell treats itemclass 0 as no requirement", "[weapon_req]")
	// GameItemS of a 2H sword: spell with itemclass 0 -> true (today it returns false)
```

- [ ] **Step 2: Run the tests and verify they fail.** Run the test command from Global Constraints.
  Expected: compile failure (`weapon_requirement.h` not found).
- [ ] **Step 3: Implement.**
  - Add both flags with Doxygen.
  - Implement the two functions with the semantics in Global Constraints.
  - Change `IsCompatibleWithSpell`'s guard from `!= -1` to `!= 0` and its shift to `1u <<`.
- [ ] **Step 4: Run the tests and verify they pass.** Expected: all `[weapon_req]` cases pass.
- [ ] **Step 5: Commit.**
  `git commit -m "feat(spells): weapon requirement rules and RequiresOffhandWeapon flag"`

### Task 2: Cast check with a new cast result

**Files:**
- Modify: `src/shared/game/spell.h` (`spell_cast_result`, append after `FailedTargetTooHighLevel`)
- Modify: `src/shared/game_server/objects/game_player_s.h/.cpp` (new accessor)
- Modify: `src/shared/game_server/spells/single_cast_state.cpp:515-525` (next to the trade-skill
  checks)
- Modify: `src/mmo_client/game_states/world_state.cpp:4536-4537` (string table + `static_assert`)
- Modify: `src/mmo_client/systems/pet_info.cpp` (only if its switch must list every value; follow
  the compiler)
- Modify: `data/client/Locales/Locale_*/Localization.txt` (4 files)
- Modify: `src/shared/game_protocol/game_protocol.h:136`, `docs/protocol_versions.md`, and the file
  `protocol_version_check.py --update` rewrites
- Test: `src/tests/game_server_tests/weapon_requirement_test.cpp` (extend)

**Interfaces:**
- Consumes: `HasWeaponRequirement`, `MeetsWeaponRequirement` (Task 1).
- Produces:
  - `spell_cast_result::FailedEquippedItemRequirement`
  - `const proto::ItemEntry* GamePlayerS::GetUsableEquippedEntry(uint8 equipmentSlot) const`:
    the entry in `player_equipment_slots::Mainhand` / `Offhand` (or any slot), or `nullptr` if the
    slot is empty or the player lacks the item's proficiency.
  - `bool GamePlayerS::MeetsWeaponRequirement(const proto::SpellEntry& spell) const`: wraps the
    free function with the main-hand and off-hand entries.
  - Localization key `SPELL_CAST_FAILED_EQUIPPED_ITEM_REQUIREMENT`:
    - enUS "You do not have the required weapon equipped."
    - deDE "Ihr habt nicht die nötige Waffe angelegt."
    - frFR / ruRU: translated equivalents.

- [ ] **Step 1: Write the failing tests.**
  - Use `pet_tests::PersistentPetFixture` + `SpawnPlayer()`.
  - Equip items with `player->GetInventory().AddItemToSlot(item, InventorySlot::FromRelative(player_inventory_slots::Bag_0, player_equipment_slots::Mainhand).GetAbsolute())`.
  - Do **not** define another `InventoryTestAccess`: it is already defined in another test file of
    the same executable (ODR).
  - Put shared equip helpers in a new `src/tests/game_server_tests/weapon_test_helpers.h`.

```cpp
TEST_CASE("An active spell requiring a spear fails without one", "[weapon_req]")
	// player learns active spell (itemclass 1, mask 1u<<28), no main hand -> cast result == FailedEquippedItemRequirement
TEST_CASE("An active spell requiring a spear casts with one", "[weapon_req]")
	// spear equipped (player has proficiency 15 via a passive proficiency spell) -> result != FailedEquippedItemRequirement
TEST_CASE("A spear without proficiency does not satisfy the requirement", "[weapon_req]")
	// spear equipped, no proficiency -> FailedEquippedItemRequirement
TEST_CASE("Passive spells are not cast-checked for weapons", "[weapon_req]")
	// passive weapon-bound spell learned with no weapon -> player->HasSpell(id) true
```

- [ ] **Step 2: Run the tests and verify they fail.** Expected: compile failure
  (`FailedEquippedItemRequirement` undeclared).
- [ ] **Step 3: Implement.**
  - Append the enum value with Doxygen.
  - In `SingleCastState`'s player-caster checks: if the spell is not `Passive` and
    `HasWeaponRequirement`, and `!playerCaster->MeetsWeaponRequirement(m_spell)`, then
    `SendEndCast(spell_cast_result::FailedEquippedItemRequirement)` and return false.
  - Add the client string and the 4 locale lines.
- [ ] **Step 4: Bump the protocol.** Change `ProtocolVersion` to `0x0000002D`, then run
  `python tools/protocol_version_check.py --update` and add the row to `docs/protocol_versions.md`
  ("45: spell_cast_result FailedEquippedItemRequirement"). Expected: `protocol_version_check.py`
  without flags exits 0.
- [ ] **Step 5: Run the tests and verify they pass.** Run the test command, then build `mmo_client`
  (`cmake --build build --config Debug -t mmo_client`) so the `static_assert` is checked. Expected:
  the tests pass and the client builds.
- [ ] **Step 6: Commit.**
  `git commit -m "feat(spells): cast check for weapon requirements (protocol 45)"`

### Task 3: Weapon-bound aura re-validation

**Files:**
- Modify: `src/shared/game_server/objects/game_player_s.h/.cpp`
- Modify: `src/shared/game_server/objects/game_unit_s.h/.cpp` (caster-side tracking list, recorded
  in `ApplyAura` next to the `m_singleTargetAuras` bookkeeping at `game_unit_s.cpp:1264-1283`)
- Test: `src/tests/game_server_tests/weapon_bound_aura_test.cpp`

**Interfaces:**
- Consumes:
  - `HasWeaponRequirement` (Task 1)
  - `GamePlayerS::MeetsWeaponRequirement`, `GetUsableEquippedEntry` (Task 2)
  - `AuraContainer::SetApplied(bool apply, bool notify)`
  - `GameUnitS::RemoveAllAurasFromCaster(uint64 casterGuid, uint32 spellId)`
- Produces:
  - `void GamePlayerS::RefreshWeaponBoundAuras()`, which:
    - **(a)** for each aura on the player whose spell `HasWeaponRequirement` and whose caster is the
      player: if the spell is Passive, call `SetApplied(MeetsWeaponRequirement(spell))` when the
      state differs; otherwise remove it if the requirement fails;
    - **(b)** for each tracked target, removes this player's weapon-bound auras whose requirement
      now fails, via `RemoveAllAurasFromCaster(GetGuid(), spellId)`, and prunes expired or empty
      entries.
  - `std::vector<std::weak_ptr<GameUnitS>> GameUnitS::m_weaponBoundAuraTargets`: appended in
    `ApplyAura` when the aura's spell `HasWeaponRequirement`, the caster is not the owner, and the
    target is not already listed.
  - `Countdown m_weaponRevalidationCountdown` on `GamePlayerS`:
    - armed with 0 ms in `ApplyItemStats` when the item's `inventorytype()` is one of
      MainHandWeapon, OffHandWeapon, Weapon, TwoHandedWeapon, Shield, Holdable;
    - its `ended` signal calls `RefreshWeaponBoundAuras()`.
    - This defers the check until the whole inventory operation is done (swap = remove then apply).
  - When a passive weapon-bound spell is activated, it starts suspended if the requirement fails:
    call `RefreshWeaponBoundAuras()` at the end of `GamePlayerS` passive activation, or apply the
    same check when the aura is applied.

- [ ] **Step 1: Write the failing tests** (tag `[weapon_req]`; the tests call
  `RefreshWeaponBoundAuras()` directly after changing slots).

```cpp
TEST_CASE("Changing to another weapon type removes own weapon-bound buffs", "[weapon_req]")
	// spear equipped, self buff (itemclass 1, mask 1u<<28) applied -> replace spear with 2H sword -> refresh -> !player->HasAura(buffId)
TEST_CASE("Swapping to a weapon of the same subclass keeps weapon-bound auras", "[weapon_req]")
	// spear A equipped + buff; remove spear A, add spear B, THEN refresh -> buff still present with same stack count
TEST_CASE("A weapon that loses its proficiency counts as unequipped", "[weapon_req]")
	// spear equipped + buff; unlearn proficiency spell -> refresh -> buff gone
TEST_CASE("Weapon-bound debuffs on enemies are removed when the caster swaps", "[weapon_req]")
	// player applies debuff (itemclass 1, mask 1u<<2) to creature; equip spear; refresh -> creature has no aura from player
TEST_CASE("Only the swapping caster's weapon-bound debuff is removed", "[weapon_req]")
	// two players each apply the debuff to the same creature; player A swaps + refresh -> creature keeps B's aura
TEST_CASE("Expired tracked targets are skipped on revalidation", "[weapon_req]")
	// debuff applied, creature destroyed (reset shared_ptr / removed from world), swap + refresh -> no crash, tracking list empty
TEST_CASE("A weapon-bound passive is suspended without its weapon and resumes with it", "[weapon_req]")
	// passive aura ModAttackSpeed +10 (mask spear); spear equipped -> aura IsApplied; remove spear + refresh -> !IsApplied and player still HasSpell; re-equip + refresh -> IsApplied
TEST_CASE("A suspended weapon-bound proc talent does not proc", "[weapon_req]")
	// passive proc aura (mask spear, procchance 100, on DoneMeleeAutoAttack) with 2H sword equipped + refresh -> auto-attack hit -> triggered buff not applied
TEST_CASE("A weapon-bound passive learned without its weapon starts suspended", "[weapon_req]")
	// no weapon, learn passive -> aura present but !IsApplied
TEST_CASE("Weapon-slot stat changes arm the deferred revalidation", "[weapon_req]")
	// spear + buff; swap to 2H sword; buff still present right after AddItemToSlot; poll the io_service once (io.poll()) -> buff gone
TEST_CASE("Momentum-style stacking refreshes duration at max stacks", "[weapon_req]")
	// aura stackamount 5, stack_reset_policy 1, duration 30000: apply 6 times -> stack count 5, remaining duration reset to 30000 on the 6th
```

- [ ] **Step 2: Run the tests and verify they fail.** Expected: compile failure
  (`RefreshWeaponBoundAuras` not a member).
- [ ] **Step 3: Implement the tracking list in `GameUnitS::ApplyAura`, and `RefreshWeaponBoundAuras`
  per the Interfaces block.**
- [ ] **Step 4: Implement the deferred trigger in `ApplyItemStats`, and passive start-suspended
  handling.**
- [ ] **Step 5: Run the tests and verify they pass.** Also run the whole suite once
  (`bin/Debug/game_server_tests`) to catch regressions in auras and inventory. Expected: all pass.
- [ ] **Step 6: Run `python tools/shutdown_check.py`.** The new Countdown must not block shutdown.
  Expected: exit 0.
- [ ] **Step 7: Commit.**
  `git commit -m "feat(spells): remove or suspend weapon-bound auras on weapon change"`

### Task 4: Once-per-cast procs

**Files:**
- Modify: `src/shared/game_server/objects/game_unit_s.h/.cpp` (cast serial)
- Modify: `src/shared/game_server/spells/single_cast_state.cpp:1144` (`ApplyAllEffects`)
- Modify: `src/shared/game_server/spells/aura_container.h/.cpp:634` (`HandleProc`)
- Test: `src/tests/game_server_tests/weapon_requirement_test.cpp` (extend), or a new
  `proc_once_per_cast_test.cpp`

**Interfaces:**
- Consumes: `spell_attributes_b::ProcOncePerCast` (Task 1).
- Produces:
  - `uint64 GameUnitS::GetCurrentCastSerial() const`: 0 outside spell effect execution.
  - `ApplyAllEffects` sets a fresh non-zero serial (a monotonically increasing per-unit counter) on
    the executer for its duration, then restores 0, using an RAII guard.
  - `AuraContainer::m_lastProcCastSerial`.
  - In `HandleProc`, after the flag, school and family checks and **before** the chance roll: if the
    aura's spell has ProcOncePerCast, the owner's serial is non-zero, and it equals
    `m_lastProcCastSerial`, return false. Otherwise store the serial, then roll. The attempt is
    recorded even when the roll fails.

- [ ] **Step 1: Write the failing tests.**

```cpp
TEST_CASE("A ProcOncePerCast aura rolls once for a multi-target spell", "[weapon_req]")
	// proc aura procchance 100, flag set, proc on DoneSpellMeleeDmgClass; caster AoE melee spell hits 3 targets -> triggered spell applied once (stack count 1)
TEST_CASE("Without ProcOncePerCast an aura rolls per target", "[weapon_req]")
	// same without flag -> 3 applications (stack count 3, stackamount 5)
TEST_CASE("Auto-attacks are not limited by ProcOncePerCast", "[weapon_req]")
	// flag set, proc on DoneMeleeAutoAttack, 2 swings -> 2 procs
```

- [ ] **Step 2: Run the tests and verify they fail.** Expected: the first case fails (3 procs).
- [ ] **Step 3: Implement per the Interfaces block.**
- [ ] **Step 4: Run the tests and verify they pass,** including `aura_proc_family_test` (tag
  `[proc]` or the file's tags). Expected: all pass.
- [ ] **Step 5: Commit.** `git commit -m "feat(spells): ProcOncePerCast proc limiter"`

### Task 5: Weapon reach for auto-attacks

**Files:**
- Modify: `src/shared/proto_data/item_subclasses.proto` (add field 15)
- Modify: `src/shared/game_server/objects/game_unit_s.h/.cpp:3341`, `:4527`
- Modify: `src/shared/game_server/objects/game_player_s.h/.cpp`
- Modify: the editor's item subclass editing UI only if it lists fields explicitly (check
  `src/mmo_edit` for `attackanimation` editing; add a float input next to it)
- Test: `src/tests/game_server_tests/weapon_requirement_test.cpp` (extend)

**Interfaces:**
- Consumes: `GamePlayerS::GetUsableEquippedEntry` (Task 2).
- Produces:
  - `optional float melee_reach_bonus = 15 [default = 0];` on `ItemSubclassEntry`, with a comment.
  - `virtual float GameUnitS::GetMeleeAttackReach() const`, returning `GetMeleeReach()`.
  - `GamePlayerS` overrides it as `GetMeleeReach()` + the main-hand subclass `melee_reach_bonus`.
  - The swing check at `game_unit_s.cpp:4527` uses
    `GetMeleeAttackReach() + victim->GetMeleeReach()`. No other call site changes; creature AI
    keeps `GetMeleeReach()`.

- [ ] **Step 1: Write the failing tests.**

```cpp
TEST_CASE("A spear extends the player's auto-attack reach", "[weapon_req]")
	// subclass 28 with melee_reach_bonus 1.5, spear equipped -> GetMeleeAttackReach() == Approx(GetMeleeReach() + 1.5f)
TEST_CASE("Weapon reach does not change the player's reach as a target", "[weapon_req]")
	// same setup -> GetMeleeReach() unchanged vs. no weapon
TEST_CASE("No weapon or a weapon without bonus adds no reach", "[weapon_req]")
	// no main hand -> GetMeleeAttackReach() == GetMeleeReach(); 2H sword (bonus unset) -> same
```

- [ ] **Step 2: Run the tests and verify they fail.** Expected: compile failure
  (`GetMeleeAttackReach`).
- [ ] **Step 3: Implement per the Interfaces block.** Regenerate protobuf through the normal build.
- [ ] **Step 4: Run the tests and verify they pass.** Build `mmo_edit` too if its subclass UI was
  touched. Expected: pass.
- [ ] **Step 5: Commit.** `git commit -m "feat(combat): weapon subclass auto-attack reach bonus"`

### Task 6: Data cleanup for weapon masks

**Files:**
- Modify: `data/editor/data/spells.data`, plus its byte-identical copy
  `data/client/ClientDB/spells.data` (data submodules)
- Test: `tools/tests/test_spell_weapon_requirements.py`

**Interfaces:**
- Consumes: the semantics from Global Constraints.
- Produces: data in which every spell with `itemclass != 0` uses class 1 or 2 and only mask bits of
  existing subclasses of that class.

- [ ] **Step 1: Write the failing data test.**
  - Load `spells.data`, `item_subclasses.data` and `item_classes.data`.
  - Load them the same way `tools/tests/test_talent_trees.py` loads editor data.
  - For every spell with `itemclass != 0`: assert the class exists, and assert every set mask bit is
    a subclass whose `itemclass` equals the spell's.
  - Assert the editor and client copies of `spells.data` are byte-identical.
- [ ] **Step 2: Run the test and verify it fails.** Run
  `python -m pytest tools/tests/test_spell_weapon_requirements.py -v`. Expected: FAIL naming
  proficiency spells 125–137 and Shield Slam 142.
- [ ] **Step 3: Fix the data.**
  - Use the `mmo-spell-designer` skill's scripts (no one-off script under `tools/`; scratch code goes
    to the session scratchpad).
  - Clear `itemclass`/`itemsubclassmask` on proficiency spells 125–137, since proficiency is granted
    by effect 52, not by these fields.
  - Set Shield Slam 142 to `itemclass 2`, `itemsubclassmask 0x200`.
  - Write both copies.
- [ ] **Step 4: Run the test and verify it passes.** Run the data test, then the full
  `[weapon_req]` suite. Expected: pass.
- [ ] **Step 5: Commit** the data submodules (on a branch in each data repo), then the gitlink and
  test in the main repo.
  `git commit -m "fix(data): weapon masks use project item class ids; Shield Slam requires a shield"`

### Task 7: Gate

- [ ] **Step 1: Run the fast gate on the branch.** Run
  `powershell -File tools/gate/verify.ps1 -Tier fast -All`. Expected: green, including the WSL Linux
  build. gcc may flag things MSVC accepts; fix and re-run.
- [ ] **Step 2: Hand over for `/ship`.** Report the gate result. Merging is the user's `/ship`.
