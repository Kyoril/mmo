# Breath and Swimming Implementation Plan

> **For agentic workers:** executed natively in one session (superpowers:executing-plans), one whole-branch review at the end.

**Goal:** Breath with a bar and drowning, swim speed auras, camera-driven diving, no more traps at steep shores, underwater polish.

**Architecture:** `BreathTracker` settles at transitions like `VigorTracker`; `GamePlayerS` owns it with one countdown and replicates
value, maximum and rate, and the client only advances by the rate. Pure rules live in small headers so unit tests reach them.

**Tech Stack:** C++17, Catch2, protobuf, HLSL, Lua/XML UI.

**Spec:** [design](../specs/2026-12-30-breath-and-swim-speed-design.md)

## Global Constraints

- Breath values only in `CombatSettings`: 30 s, refill 10 s, 10 % every 2 s, depth 2.0 / 1.8.
- Aura types appended: 55 `ModMaxBreathPct`, 56 `WaterBreathing`, 57 `ModSwimSpeed`. Opcodes appended.
- Game protocol 0x3d to 0x3e once for the branch, with `docs/protocol_versions.md` and the fingerprint.
- Texts in all locales; German Ihr/Euch. Allman braces, tabs.

## Review Focus

1. An aura ends under water: breath goes on from its share, no instant drowning (task 2 test).
2. God mode or water breathing switched on while drowning: damage stops at once (task 2 test).
3. Dying under water and releasing: breath is full, no damage to a dead character (task 3 test).
4. A swim buff ends while swimming: the last fast packets are no violation (task 4 test).
5. A shard change while diving: breath is carried over, old saves are not touched (task 3 test).

## Tasks

- [x] **1. Steep shore.** `unit_movement.cpp` cap sweeps; `movement_tests/test_swim_steep_shore.cpp`.
- [x] **2. `BreathTracker`** (`game_server/objects/breath_tracker.h/.cpp`, `game_server_tests/breath_tracker_test.cpp`):
  `Configure`, `Reset(now)`, `SetSubmerged(now, bool)`, `SetMaxPercent(now, float)`, `SetDisabled(now, bool)`, `GetCurrent(now)`,
  `GetMax()`, `GetRate()`, `GetNextEventTime(now)`, `ConsumeDrowningTicks(now)`; `IsUnderWater(depth, wasUnder, settings)`.
- [x] **3. Server integration.** `CombatSettings` fields 39-45 and editor section; auras 55 and 56; owner in `GamePlayerS`
  (movement, spawn, death, god mode, timer, drowning damage); fields `Breath`, `MaxBreath`, `BreathRate`; `CharacterTransit`.
- [x] **4. Swim speed.** Aura 57; `NotifySpeedChanged` per medium; allowed speed as a rule in `movement_rules.h`; opcode
  `CheatSwimSpeed`, client command `swimspeed`; protocol bump.
- [x] **5. Swim controls.** `game_client/swim_pitch.h` (`GetSwimPitch(cameraPitch, atSurface)`) with tests; `PlayerController`.
- [x] **6. Client bar.** Prediction, Lua functions, `BreathBar`, texts, `ui_test` scenario.
- [x] **7. Content.** Spells Water Breathing and Swift Current in four languages; editor names of the auras.
- [x] **8. Underwater picture.** Lens phase in `underwater_settings.h` with tests, shader, `gxWaterLens`.
- [x] **9. Verification.** Suites touched, real client, review, fast gate once.
