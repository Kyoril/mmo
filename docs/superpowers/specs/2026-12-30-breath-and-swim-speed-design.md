# Breath under water and swim speed

Status: design, 2026-12-30, approved by the user with the changes listed under "Decisions".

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
- 30 seconds instead of the proposed 60. No breath value is hard coded: they are game data and editable in the editor.
- A GM command sets the swim speed on its own, like the speed command does for running.
- God mode switches breath off.
- With the right mouse button held, the character takes over the pitch of the camera at once while swimming, as it does with
  the direction on land.
- A character must not get stuck when leaving the water at a steep shore.
- Polish: subtle bubbles and a slightly blurred picture under water; water runs down the lens from top to bottom after
  surfacing, and rises from bottom to top when going under.

Everything below is a proposal by the author.

## Values

| Value | Proposal |
|---|---|
| Maximum breath | 30 s for every character (user) |
| Refill | from empty to full in 10 s, proportionally faster or slower for other maximums |
| First drowning damage | 2 s after breath is empty, then every 2 s |
| Under water | water surface more than 2.0 above the feet; breathing again at 1.8 or less |

All of them are fields of `CombatSettings` (section "Breath" in the editor's Combat Settings window), the drowning share and
interval too.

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
- The GM speed command stays as it is for running. The new `swimspeed <value>` sets the base swim speed, backwards in proportion.

## Swim controls

Cause: `PlayerController` adds up mouse movement from zero and never looks at the camera, so camera and character drift apart.

- While swimming with the right mouse button held, the pitch is the camera's pitch, limited to 80 degrees (the camera itself stops at 60). Without it the
  character keeps its pitch; the left button only turns the camera.
- At the surface, looking down less than 25 degrees swims along the surface. The camera normally looks down on the character,
  and without this every stroke at the surface would be a dive.
- The camera no longer returns to its default pitch on its own while swimming; the next right click would dive.

## Steep shores

Cause, found with random shores (79 of 96 trapped the character, 0 after the fix): the surface cap in `HandleSwimming` set the
height without a collision test and pressed the body into the ground. It now sweeps down and slides.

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

- Game protocol version 0x3d to 0x3e (fields, opcode) and auth protocol version 0x19 to 0x1a (the transit data goes from the world to the realm), recorded in `docs/protocol_versions.md`.
- Health does not regenerate while a character drowns; at low levels it would outweigh the damage.
- The spell editor offers the three new aura types.

## Under water picture

The underwater pass (`PS_Underwater.hlsl`) gets a slight blur and sparse rising bubbles. A water film on the lens follows its own
phase: going under it rises from the bottom, after surfacing it runs off to the bottom within about 1.5 s with a few trails. The
pass therefore keeps running until the lens is dry, without fog and caustics. One console variable (`gxWaterLens`) turns bubbles,
blur and film off.

## Content

Two spells to try it with, without an item or a source for players: Water Breathing (10 min) and Swift Current
(+50 % swim speed, 10 min), with texts in all locales. They are ready to be put on elixirs later.

## Tests

Unit tests only: the tracker (drain, refill, changed maximum, off, drowning rhythm), the surface limits, the aura
effects, swim speed with slows and Sprint, and the movement check for swimmers. The bar is checked in `ui_test`, and once
in the real client by diving. No new E2E scenario.

## Left to the builder

Exact position and size of the bar, names of the two spells, where the shared rules live.
