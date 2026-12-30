# Breath under water and swim speed

Status: design, 2026-12-30, waiting for the user's approval.

## Intent

Diving has no limit today. A character gets a breath that runs down under water, is shown as a bar, and can be
changed by spells. Spells can also change how fast a character swims, which today only slows do.

**Goals**

1. Breath runs down while diving and refills at the surface or on land; the player sees it in a bar.
2. The maximum breath is a server value that auras raise or lower. Another aura switches breath off.
3. Spells can raise and lower the swim speed.

**Non-goals:** elixir items with recipes, vendors or loot; breath for creatures and pets; new underwater
content; a sixth primary attribute.

**Would make it a failure:** a bar that appears while swimming at the surface; drowning because of lag right
after surfacing; a swim buff that gets its owner kicked as a speed hacker.

## Decisions by the user

- A bar that ticks down under water and refills when the character can breathe again, also while swimming at the surface.
- The maximum is changeable by game mechanics (buff, debuff); a spell can grant water breathing, without a bar.
- Empty breath: 10 % of maximum health every 2 seconds. It can kill.
- Swim speed can be influenced by spells.

Everything below is a proposal by the author.

## Values

| Value | Proposal |
|---|---|
| Maximum breath | 60 s for every character |
| Refill | from empty to full in 10 s, proportionally faster or slower for other maximums |
| First drowning damage | 2 s after breath is empty, then every 2 s |
| Under water | water surface more than 2.0 above the feet; breathing again at 1.8 or less |

A character floating at the surface has its feet 1.5 below it (`swim::SurfaceMargin`), so floating never starts
the bar. The two limits keep it from flickering.

## Approaches

1. **A tracker like Vigor (chosen).** `BreathTracker` settles the value at transitions (dive, surface, aura change),
   its owner arms one timer, the client predicts in between. Proven by `VigorTracker` and testable without a server.
2. **A new power type next to mana and rage.** Reuses the power fields, but powers tick, belong to classes and appear
   in cost and regeneration rules, none of which fits.
3. **A hidden debuff with a duration.** Little new code, but refilling and changing the maximum in mid-dive do not
   fit an aura, and dispels and aura limits would touch it.

There is one sensible way, so it was not put to the user as a separate choice.

## Breath on the server

- `BreathTracker` (`src/shared/game_server/objects/`): current, maximum, and whether it drains, refills or is off.
- `GamePlayerS` decides from its own position and `MapData::GetWaterSurface` whether the character is under water, in
  `ApplyMovementInfo`. The client's swimming flag is not used, so leaving it out gains nothing.
- Drowning uses `Damage` with the maximum health share and the existing `environmental_damage_type::Drowning` log entry.
- Death, login and a map change refill breath. A shard change carries it over in `CharacterTransit`.
- A changed maximum keeps the filled share, so an ending buff never drowns anyone at once.

New aura types, appended to `aura_type`:

| Id | Name | Effect |
|---|---|---|
| 55 | `ModMaxBreathPct` | base points are a percentage of the maximum (+100 = twice as long); several add up, never below 10 % |
| 56 | `WaterBreathing` | breath is off and full while active; when it ends under water, breath starts full |
| 57 | `ModSwimSpeed` | base points are a percentage; the strongest positive and the strongest negative one count |

## Swim speed

- Swimming forwards and backwards uses `ModSwimSpeed` and the general slows. Sprint, Dash and other land bonuses do not
  count. This fixes a present error: a slow during Sprint puts the Sprint bonus into the swim speed, where it can stay
  after Sprint has ended. A spell that should work in both places gets both effects.
- The movement check in `world_server/player.cpp` compares swimmers with their swim speed. Today it uses the run speed
  and would count a swim speed above about 9.4 as cheating. Entering and leaving water allows the higher of the two.
- The GM speed command scales swimming by the same factor as running.

## Client

- Three owner-only fields at the end of the player fields: `Breath`, `MaxBreath`, `BreathRate` (per second, negative
  while draining). The client only advances by the rate, so it needs no copy of the rules. `MaxBreath` 0 means no bar.
- `UnitBreath`, `UnitBreathMax` and the event `PLAYER_BREATH_CHANGED` for Lua.
- `BreathBar.lua/.xml`: a slim blue bar in the upper middle of the screen, away from the Vigor bar. Appears when breath is
  not full, turns red below 20 %, fades out shortly after it is full. Text key `BREATH` in all locales. Works in both themes.

```
                 [ minimap etc. ]
          +---------------------------+
          |#################   Breath |
          +---------------------------+
```

- Game protocol version 0x3d to 0x3e (fields, transit data), recorded in `docs/protocol_versions.md`.
- The spell editor offers the three new aura types.

## Content

Two spells to try it with, without an item or a source for players: Water Breathing (10 min) and Swift Current
(+50 % swim speed, 10 min), with texts in all locales. They are ready to be put on elixirs later.

## Tests

Unit tests only: the tracker (drain, refill, changed maximum, off, drowning rhythm), the surface limits, the aura
effects, swim speed with slows and Sprint, and the movement check for swimmers. The bar is checked in `ui_test`, and once
in the real client by diving. No new E2E scenario.

## Left to the builder

Exact position and size of the bar, names of the two spells, where the shared rules live.
