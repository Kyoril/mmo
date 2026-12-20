# Dynamic Respawn Implementation Plan

**Goal:** Spawn points respawn faster, and before the corpse is gone, while many players are around.

**Architecture:** Three small units without engine dependencies (pace table, vacancy queue, player grid),
wired together by `CreatureSpawner` and `WorldInstance`.

**Spec:** `docs/superpowers/specs/2026-12-20-dynamic-respawn-design.md` (all values come from there)

## Tasks

- [ ] `world/respawn_pace.h`: `GetRespawnPace(playerCount)`, `GetRespawnDelay(baseDelay, pace)`.
- [ ] `world/player_density_grid.h/.cpp`: `Clear()`, `Add(position)`, `CountNear(position, limit)`.
- [ ] `world/respawn_queue.h/.cpp`: `OnKilled`, `OnRemoved`, `OnRevived`, `Rebase`, `TakeDue`, `GetNextDue`, `GetReplacedCorpses`.
- [ ] `WorldInstance::CountPlayersNear(position)`: lazily rebuilt grid, early out below 6 players.
- [ ] `CreatureSpawner`: queue instead of `m_currentlySpawned`; `FindPrimaryCreature()` for triggers.
- [ ] `UnitSpawnEntry.dynamic_respawn` (20, default true) and the checkbox in both editors.
- [ ] Docs, hidden `[.perf]` test, E2E scenario `dynamic_respawn`, review, fast gate.

## Review focus

- A crowd arrives or leaves while a respawn is pending.
- A creature is revived before or after it has been replaced: never more vacancies than missing creatures.
- A replaced corpse is removed: must not cause a second respawn.
- Spawner switched off and on again (`SetSpawnState`, `SetRespawnState`) with corpses around.
- Nobody loots: corpses stay bounded.
