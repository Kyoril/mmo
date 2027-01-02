# Kingsroad, Briarwatch and the Gale Eyrie

What stands between the West Gate and the Old Stone Bridge since 2026-12-24, and how its parts work.
Why it was built and where everything is: [the plan](superpowers/plans/2026-12-24-kingsroad-briarwatch.md).

## Places are world models

Each place is one world model written by a job file in `data/world/kits/`
(`briarwatch_village`, `briarwatch_felled_ash`, `kingsroad_waypost`, `kingsroad_plundered_wagon`,
`kingsroad_watchtower`, `kingsroad_lookout_east`, `kingsroad_lookout_west`, `kingsroad_tarn_landing`, `gale_eyrie`,
`falconers_ledge`) and placed with `mmo_edit --apply-prop-kit <file>`. Change the job file,
not the model. The ruined tower, its rubble, the felled logs and the clue props are own meshes under
`Models/FalwynPlains/Ruins` and `Models/FalwynPlains/Props`.

After moving anything with collision, rebuild the nav pages of the area.

## Traders in Briarwatch

| Unit | Vendor list | Goods |
|---|---|---|
| 53 Quartermaster Harlan Pike | 8 | bags, scrolls, potions, thread, leather armour |
| 234 Osbert Fenwright, smith | 9 | weapons, bucklers, chain armour |
| 235 Tilda Marsh, cook | 10 | food and drink |

Each has a gossip menu (52 to 54) with the option that opens the shop. A trader without one opens the shop on the first
click, and his quests cannot be reached.

## The village and its people

The settlers built Briarwatch themselves, so nothing there comes from Haven's kit: a log cabin that can be entered, a
log store, a plank shack, the unfinished log house of quest 139, the pigsty and the gate are own meshes in
`Models/FalwynPlains/Buildings/Rough`. Wells, buckets and troughs use `Props/Village/Water_Vessel.hmi`, still water
tuned for a depth of a few centimetres.

- **The gate collides with simple shapes**, not with its logs: a block for each pair of posts, boxes for the palisade, the beams
  and the board, wedges for the braces and the roof (collision recipe of `Village_Gate_01.hmsh`). Between the single logs a
  jumping player came to stand on a cross rail and could not get out. Whoever builds the mesh again has to set the shapes again;
  `movement_tests "[village_gate]"` jumps at the gate from all sides.
- **Training dummies** are creatures (unit 40, cannot die) and face away from the fence. Five stand in the practice yard, two are free for players.
  Their mesh `Training_Dummy.hmsh` is the mannequin turned a quarter, because a unit looks along another axis than it.
- **Recruits** (unit 236) strike on a timer: trigger 344 picks one of 340 to 343.
  The strikes are spell visualizations 193 and 194, played with `PlaySpellVisual`; no fight takes place. Their sword
  (item display 478) has the hand as its sheathed place too, because creatures only draw in combat.
- **Day and night**: instance trigger 349 runs 347 from 6 to 21 o'clock and 348 otherwise. By day settlers walk between
  well, cabin, sawyer's yard, stalls and paddock and the recruits practise; by night two sleep at the tents, two sit at
  the fire and a watchman walks his round. Whoever joins needs an entry in both triggers.

## Light and effects on world objects

An entry of `object_displays.data` can carry a point light and a particle system:

- `light`: colour, `intensity`, `range`, offset `x y z`, `flicker` (0 to 1), `fog_scattering`
- `effect`: `particle_system` and an offset

They appear and vanish with the display. A `QuestObject` (type 3) names the display it changes to when it
was used in `data[1]`, so lighting a lantern swaps the dark display 15 for display 10, which has a light. A
used object without a display in `data[1]` despawns until it respawns.

## The marauder quests (135 to 138)

- What 135 and 139 ask for lies in chests (objects of type 0 with a loot entry and `requiredquest`): 60, 61, 62 at the
  wagon, 67 beside the trunks. Use a `QuestObject` only where something changes for good, like a lantern that goes out.
- The gang watches the road from two hides (east 268/466, west 340/398) and moves the loot by boat from the landing on
  the tarn below the tower. Each has a signal lantern; that is why Vane wants them out (136).
- The gang stands at least 20 m apart, so that a pull brings one or two. Only the pair at the tower's fire is closer.
- The signal lanterns use the same two displays the other way round: 10 while they burn, 15 when out.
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
the gang stands spread out,
quest items lie in chests that hold them, Briarwatch has traders whose quests stay reachable,
the dummies can be used,
the archery targets face the weapons master, day and night swap the same people,
no quest below level 10 needs a glider place, every glider place has an updraft, Murrow's spawner and
her loot.
