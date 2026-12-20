# Dynamic respawn

Status: approved by the user on 2026-12-20 ("so umsetzen", plus: counting players must be cheap).

## Why

With many players in one area there are not enough creatures to fight. A spawn point only starts its
respawn timer once the corpse is gone: 30 s without loot, 3 min with loot (even when looted), plus the
authored delay of 30-120 s. A creature is missing for 1 to 5 minutes.

## Behaviour

Each spawn point looks at the living players within 80 m (horizontal; invisible game masters do not count):

| Players | Timer starts | Respawn delay |
|---|---|---|
| 0-5 | when the corpse is gone (unchanged) | 100 % |
| 6-9 | at the death | 50 % |
| 10-19 | at the death | 25 % |
| 20+ | at the death | 10 % |

- The shortened delay is at least 5 s, but never longer than the authored delay.
- Waiting spawn points are re-evaluated every 3 s, so a crowd that arrives later helps creatures that
  are already dead, and one that leaves stops helping.
- A corpse whose creature has already been replaced stays lootable. Once there is nothing to loot it
  goes after 5 s.
- At most 5 replaced corpses lie around per spawn point; beyond that the point waits for one to go.
  Loot is never deleted for a respawn.
- Not affected: `respawn = false`, dungeon and raid maps, and points with `dynamic_respawn = false`
  (new field, default true, checkbox in both editors).
- Triggers that address a creature by spawn name get the living creature, not the corpse.

## Cost of counting players

- Only spawn points with a missing creature ask. No per-tick work, nothing per living creature.
- All of them share one index per world instance: a grid of 80 m cells, rebuilt from the player list at
  most every 2 s and only when somebody asks. A query reads 3x3 cells and stops at 20 players.
- With fewer than 6 players in the instance the count is skipped altogether.

## Approaches

1. **Players around the spawn point (picked):** matches the thresholds asked for, local, predictable.
2. Players per zone: also speeds up empty corners of the zone.
3. Kill rate: only reacts once everything is dead, harder to tune.

## Non-goals

World objects (chests, herbs), extra spawn points, tuning through data files.
