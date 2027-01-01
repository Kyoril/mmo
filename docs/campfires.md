# Campfires

Every campfire in the world is the world model `Models/FalwynPlains/Props/Camp/Campfire.hwmo`: the
old mesh `SM_hc_CampFire_A.hmsh` (which brings the crackling sound), the particle systems
`Particles/Campfire_Body.hpar` (the flames) and `Particles/Campfire.hpar` (licks, embers, smoke plume) and a flickering point light. Each one also has an area trigger that burns
players standing in the flames. Do not place the bare mesh; it is dark.

## Adding or moving a campfire

1. Place `Campfire.hwmo`, in the world editor or with `mmo_edit --apply-prop-kit` and an entry in the
   `place` list of `data/world/props/campfire.json`.
2. Put an area trigger on it: radius 1, `Hazard Spell` 1450 (Burning), `Hazard Interval` 1000, name
   `Campfire - <place>`. When you move a fire, move its trigger too.

`tools/tests/test_campfire_data.py` fails when a fire has no trigger or a trigger has no fire.

Both effects come from `tools/particle_gen/recipes/campfire.py`. The flame flipbook is a baked gas simulation,
`campfire` in `tools/particle_gen/make_sprites.py`.

## Hazards

Any area trigger with a `hazard_spell` hurts the players inside it. `hazard_interval` is the time
between two casts on the same player (default 1000 ms).

- The world server finds out by itself who stands in a hazard (`HazardField`,
  `src/shared/game_server/world/hazard_field.h`). The client reports nothing, so a modified client
  cannot avoid the damage.
- A hazard has no object, aura or timer. Twice a second the world instance asks its unit
  finder which players stand in each hazard. Players in regions without hazards cost nothing, and
  instances without hazards or without players skip the check entirely.
- The player casts the spell on themselves as a proc. Creatures and invisible game masters are never
  affected.
- Spell 1450 uses the `EnvironmentalDamage` effect: 5 % of the maximum health per cast, logged as fire
  damage. It also stops health regeneration for three seconds, which would otherwise outpace the fire
  at low levels. Damage a unit deals to itself this way has no instigator, so it does not count as an attack
  and, like all environmental damage, gives no rage.

## Flickering lights

`WorldModelLight::flicker` (0 to 1, `flicker` in the job, a slider in the world model editor) is the
share of a light's strength that flickers. The authored intensity is the upper bound. Each light gets
its phase from its position, so neighbouring fires are out of step. The value is stored in a former
padding byte of the light entry in `.hwmo` and `.hkit`: old files load as steady lights and the file
versions did not change.

## Approaches considered

- Spawned objects that apply an aura: permanent cost per fire, even with nobody near.
- Area triggers reported by the client: cheap, but a modified client could skip the report.
- Server-side hazard areas, looking up the hazards around each player: the cost follows the number of
  players, most of whom are nowhere near a hazard. With 1000 players and 14 fires a check took about
  60 µs, against about 1 µs the other way round. It only wins with few players and hundreds of fires.
- Server-side hazard areas, looking up the players around each hazard: chosen.
