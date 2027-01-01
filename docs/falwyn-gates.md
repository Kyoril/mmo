# The gates of Oakenshire and Haven

Both town gates of Falwyn are world models of their own, built from the same kit, so that walls, towers and details can be
changed in one place. Neither is placed by hand: the props of each one are listed in a kit file that
`mmo_edit --apply-prop-kit` turns into the `.hwmo` and its placement (see [world-model-prop-kits.md](world-model-prop-kits.md)).

| Place | Kit file | World model |
|---|---|---|
| Oakenshire, west gate with its court | `data/world/kits/oakenshire_west_gate.json`, rock: `oakenshire_west_gate_cliffs.json` | `Models/Oakenshire/WestGate/Oakenshire_West_Gate.hwmo` |
| Haven, north gate | `data/world/kits/haven_north_gate.json` | `Models/Haven/NorthGate/Haven_North_Gate.hwmo` |
| Haven, island and forecourt | `data/world/kits/haven_waterfront.json` | `Models/Haven/NorthGate/Haven_Waterfront.hwmo` |

The shared pieces (towers, lookouts, portcullis, buttresses, arrow slits, lantern arms, tower doors, the pier that
closes the arch towards the round tower) lie in
`Models/Oakenshire/WestGate/`. What differs between the towns lies next to the gate that uses it: Oakenshire flies an oak on
its banners and has blue roofs, Haven a golden ship above white waves and the orange tiles of its own houses.

## Haven's gate and the town model

`Haven_Town.hwmo` is edited by hand and must not be generated again. `haven_north_gate.json` therefore takes only the old
gate out of it: `removeMeshRefs` names the two square towers, the arch, the two corner towers and three bushes, and its
`within` box keeps the ten other corner towers of the wall. Running the file again is harmless; the names are then logged as
misses and the town model is not written.

## The rooms of Haven's houses

Five houses can be entered: `Models/Haven/Buildings/Haven_House_03`, `07`, `08`, `13` and `16`. A camera inside one of their
room volumes sees only the room and what its portals show, so three rules keep things from vanishing:

- **One group per house.** `Interior` holds everything that can be seen from inside: walls, bays, floors, ceilings and stairs of
  all storeys. A floor is the ceiling of the storey below, so storeys must not be groups of their own. Floors and stairs belong
  to the house, not to `Haven_Town.hwmo`.
- **Volumes end at the inner faces of the walls**, one box per storey. A volume that reaches out of a wall hides the town from a
  camera in the street. A camera in no volume sees everything, so rather too small than too large. Do not use
  "Derive Room Volumes" or `--derive-rooms` on these houses: it follows the 4 m floor tiles, which reach through the walls.
- **A portal for every opening**: doors, windows without a pane, open bays. Window glass is opaque and needs none.

- **`Enclosed` on the room group.** Being inside a room has always hidden the other world models. With this flag
  (`WorldModelGroupFlags::Enclosed`, checkbox "Enclosed" in the world model editor) it also hides everything that is no world
  model: terrain, foliage, loose models, creatures, effects, the lights outside and the sea, unless they reach into a room in
  view or a portal shows them. Set it only when every opening of the room has a portal, and on every room of the model: where
  a portal is missing, the opening shows the bare sky. The culling is off while a room without the flag is in view. The rooms
  of the tunnel below the new city (`Models/Haven/Study/S2_Kg.hwmo`), of the Oakenshire inn, of the small farmhouse
  (`HouseTest.hwmo`) and of the Hollow Choir carry it as well. Shadow maps are not limited, or the sun would shine into the
  cellars.
- **`AlwaysDraw` on a house that is one mesh.** The inn (`Oakenshire_Inn_001.hwmo`) is a single mesh, inside and outside. It
  stays in the exterior group `Building` with `AlwaysDraw`, so it is drawn from inside as well, and `Interior` is a room with
  volumes and a portal but without a mesh. The volumes follow the storeys and get narrower below the roof: one box up to the
  ridge would reach out of the slopes, and a camera there would lose the world.

`tools/tests/test_haven_rooms_data.py` checks this against the geometry and lists the models that may carry the flag.
`tools/tests/test_haven_city_data.py` checks that no ground stands in the tunnel: its gates, stairs and halls need holes in
terrain page `30_34`.

## The banks before Haven

The island, its banks and the forecourt lie on terrain page `30_33`.

- **Material.** The tiles along the water use `Models/Terrain/Haven_HarbourMouth.hmi`: grass, churned dirt, slabs of the
  river bed, shore gravel. The two tiles with the paved road over the island use `Haven_HarbourRoad.hmi`, which has the
  cobbles in place of the dirt. Tiles further off keep `Haven_Waterfront.hmi` (grass, churned dirt, cobbles, shore
  gravel). At both ends of the harbour, from x −866 to −833 and from −600 to −566, the tiles have the material of the river
  (`Greenvale_RiverBed.hmi`), because the river paints its own shore there. Haven's streets (`Haven_Streets.hmi`) have
  paving on layers 2 and 3, so mud painted there shows as cobbles with square edges. Do not paint banks on a tile with
  that material.
- **Heights.** The banks rise about 0.1 m per metre at the waterline (−0.5, the level of the sea) and fall off below it. Two places are steeper on
  purpose: the bridge heads and the start of the landing stage. The river bed is kept at −3.55 under the stage, because its
  posts are 3.8 m long.
- **Below the water** no layer with grass foliage may be painted, or flowers grow on the river bed. The slabs begin right at
  the waterline: the water is clear, and pale gravel below it turns into a white rim.
- **The floor of the basin** gets its plants from the PCG instance `Haven Harbour` (graph `Lakes`), which leaves ground and
  water alone. The river meets the basin at x = -600 and -833.3, both on tile borders, see
  [the waters of Falwyn](pcg-rivers.md#the-waters-of-falwyn).
- **Vertex colours** carry the soft light: darker at the waterline, at the foot of walls and houses, lighter on the crest of the
  bank, ±5 % in the meadow.
- **The Haven Road** is a PCG trail ([pcg-trails.md](pcg-trails.md)) that ends on the north bridge. It stores the ground
  below it. To change that ground, delete the trail area first, change the ground, then create the area again.
- **The bridges** are one world model, `Models/FalwynPlains/Buildings/Bridge_01_HavenGate.hwmo`, with two pieces each. Both
  pieces of a bridge lie level at the same height and overlap by a hand's width; the ground at the heads meets the deck.
- **Plants and rocks** (`Shore_Reeds_*`, `Shore_Rock_*`) are placed foliage of page 7713, not part of a world model.

## The building site

West of the gate (x −760 to −700, z 900 to 948) masons renew a part of the north wall. The site is one world model,
`Models/Haven/Worksite/Haven_Worksite.hwmo`, from the kit `data/world/kits/haven_worksite.json`. Its footpaths are painted into page
`30_33`. Nothing of it belongs to the gate or to the town model, so it can be moved or taken away by itself: delete its placement on
page 7713, the spawns `Haven Worksite - …` and the instance trigger 383.

- **Two ramps** lead to the decks at 2.3 m and 4.6 m, and people and players walk on them. The lower ramp must not run
  under the upper one or under its landing: the navigation needs headroom over the whole ramp, or nobody finds the way up.
- **The boards are only seen.** Feet stand on one closed layer under them, because of the joints. The client puts a walking
  creature on the ground with a single ray from one metre above its feet: a ray through a gap drops it to the floor below, where it
  stays. The same happens when the ray meets something steep first, the side of a rail or the end face of a ramp that sticks out of
  its landing by a few millimetres. So a ramp ends below the landing, and creatures turn in the middle of a landing, never near the
  end of a rail with collision.
- **The inner handrail** of both ramps has collision where the edge of the stage above passes at head height. Without it a player
  gets wedged there.
- **Work motions.** `Work_Hammer` and `Work_Stir` are clips of both human rigs. The visuals 195 (stone), 196 (wood) and 197 (mortar)
  play them together with their sounds; a timer trigger on the spawn starts them. A hammer hits at a height of 1.1 m, 0.6 m in front
  of the feet, so what is worked on has to be there.
  Both thumbs point up the handle of the mortar hoe, so out of combat its display holds it the other way round (blade on the side of
  the little finger). A tool that points down like a sword forces the thumb down and breaks the wrist; the data test measures that.
- **Hours.** `Haven Worksite - Day/Night Routine` (trigger 383) sends everybody home from 19:00 to 07:00.
  `tools/tests/test_haven_worksite_data.py` checks that nobody is forgotten.

After a change of the ground: `--bake-terrain-lod`, `--bake-minimaps --region 30,33,30,33`, the navigation of the touched pages,
and the heights of the people standing there in `maps.data`.
