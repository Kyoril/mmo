# Kingsroad, Briarwatch and the Gale Eyrie

What stands between the West Gate and the Old Stone Bridge since 2026-12-24, and how its parts work.
Why it was built and where everything is: [the plan](superpowers/plans/2026-12-24-kingsroad-briarwatch.md).

## Places are world models

Each place is one world model written by a job file in `data/world/kits/`
(`briarwatch_village`, `kingsroad_waypost`, `kingsroad_plundered_wagon`, `kingsroad_watchtower`,
`gale_eyrie`, `falconers_ledge`) and placed with `mmo_edit --apply-prop-kit <file>`. Change the job file,
not the model. The ruined tower, its rubble, the felled logs and the clue props are own meshes under
`Models/FalwynPlains/Ruins` and `Models/FalwynPlains/Props`.

After moving anything with collision, rebuild the nav pages of the area.

## Light and effects on world objects

An entry of `object_displays.data` can carry a point light and a particle system:

- `light`: colour, `intensity`, `range`, offset `x y z`, `flicker` (0 to 1), `fog_scattering`
- `effect`: `particle_system` and an offset

They appear and vanish with the display. A `QuestObject` (type 3) names the display it changes to when it
was used in `data[1]`, so lighting a lantern swaps the dark display 15 for display 10, which has a light. A
used object without a display in `data[1]` despawns until it respawns.

## The marauder quests (135 to 138)

- Three signal lanterns use the same two displays the other way round: 10 while they burn, 15 when out.
- The beacon (object 66) runs trigger 330: Captain Vane calls out from the waypost, then three small groups
  come up the hill. They are summons, so they give no experience.
  A wave only attacks whoever lit the beacon if that player is still within 100 m of it
  (`CanSummonEngage`, all summons of triggers on persistent maps); otherwise it goes for what it meets.
- Quest 42 is retired. Vane still ends it for players who carry it; its id stays taken.

## Murrow, Queen of the Gale

Unit 232, a rare boss for five players around level 12.

- Her spawner `Gale Eyrie - Murrow` is off and has no respawn. Trigger 339 is an instance trigger of map 0:
  every 90 to 180 minutes it turns the spawner on if no Murrow lives, and tells the whole map.
  The timer only runs while players are on the map, and each world shard has its own.
- **Rending Talons** (2210): a cone of 12 m in front of her, 1.5 s. Only the tank should stand there.
- **Wingbeat** (2211): 12 m around her, 2 s, can be interrupted, slows.
- **Downdraft** (2212, 2213): under a random fighter every 11 to 14 s, lands after 2 s.
- **Storm-Called Crows**: three at 70 % and three at 40 %. Below 25 % she enrages.
- Loot: entry 73, one of five rares, a small chance for the epic glider.

She is a crow at scale 13. Positions and speeds of effects attached to a unit inherit its scale, sprite sizes and ribbon
widths do not; `murrow.py` in `tools/particle_gen/recipes` divides it out of the former (`BOSS_SCALE`). Change both together.

Boss actions with the target "random player" only pick players who take part in the fight when the map is
a persistent one. In an instance they still pick anyone inside.

## Rules checked by tests

`tools/tests/test_kingsroad_data.py`: townsfolk stay 24 m away from enemies, lit lanterns have a light,
no quest below level 10 needs a glider place, every glider place has an updraft, Murrow's spawner and
her loot.
