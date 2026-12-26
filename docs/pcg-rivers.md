# PCG rivers: authoring guide

How to draw rivers that fork and join, and how to make new kinds of river. Design decisions:
[the river network design](superpowers/specs/2026-12-25-pcg-river-network-design.md).

![Where the brook joins the Greenvale river](superpowers/specs/2026-12-25-pcg-river-network.jpg)

A river is drawn like a road: a line with a template. The template says which stretches the river has (pool, riffle,
weed bed, boulder garden, ...), and the seed lays them along the course. All rivers of one graph instance are solved
together, so they may touch.

The sample is on map 0 around (-380, 4600) in Greenvale Forest: a river with an island, a fork to a second mouth and
two brooks that join it. The waters around Haven and in Falwyn Forest are built the same way, see
[the waters of Falwyn](#the-waters-of-falwyn).

## Drawing a river

1. In the Procedural mode choose the biome **Rivers**, then **New Control** and `RiverCourse`. Draw the line where the
   river shall run. It does not matter which end is up: the river always runs downhill.
2. Draw a graph instance area with the graph `Rivers` around it, or rebuild the one that is there.

| Property | Default | Meaning |
|---|---|---|
| `template` | `Editor/Pcg/Biomes/Rivers/Templates/ForestRiver.hriv` | The kind of river |
| `width` | 9 | **Half** width (m) of the water |
| `depth` | 2.6 | Depth (m) at the deepest line of an ordinary stretch; the modules scale it |
| `surfaceOffset` | -0.6 | Water surface relative to the ground along the line |
| `modules` | empty | Module names in the order they are laid, separated by commas. Empty: the seed chooses |
| `seed` | 1 | Another number gives another river of the same kind |
| `clearance` | 18 | Distance from the line kept free of generated forest. Rule of thumb: half width + bank + 2 m |

| Template | For | Half width |
|---|---|---|
| `ForestRiver` | Woodland river with rapids, pools and drowned trees | 6 to 14 m |
| `LowlandRiver` | Broad, calm river through open land | 15 to 30 m |
| `StonyBrook` | Brook with a stony bed | 3 to 5 m |
| `ForestLake`, `ForestTarn` | Lakes and ponds, see below | |
| `HarbourBed` | Plants and a few boulders on ground that keeps its shape (`keepGround`) | |

## Lakes and ponds

The control `RiverLake` is a closed line: the shore of a lake. It belongs to the network like a course.

- A river whose end lies inside the line runs into the lake, one whose start lies there leaves it. Draw the first or
  last point well inside. The river's bed, paint and plants dissolve over 20 m, those of the lake take over.
- Rivers take over the level of the lake. It lies at `surfaceOffset` relative to the ground along its line, or at `level`
  with `fixedLevel`.
- `depth` is reached `width` metres from the shore. Further in the bed is level, with the relief of the modules.
- With `keepGround` neither ground nor water changes; the control only adds paint and things. That is how a harbour
  basin that was made by hand gets a living floor.
- Draw the outline with coves and points. A line of six points looks like a bath tub.
- An instance builds every river and lake that reaches into its area. For a basin that a river of another instance flows
  into, use the graph `Lakes`: it reads only the lakes, so the result does not depend on what was built first.

## Forks, confluences, islands

There is no control for a junction. It comes from where a line ends:

| To get | Draw |
|---|---|
| **Confluence** | A river whose last point lies in the water of another one |
| **Fork** | A river whose first point lies in the water of another one |
| **Island** | A river that starts and ends in the same other one |

- "In the water" means within the other river's half width plus the node's `snap` (6 m). Take an end point inside the
  channel to be sure.
- The end is led to the middle of the other river in a curve that follows the current, and the water arrives at the same
  level. Where two rivers meet end to end, the wider one goes on and the narrower one joins it.
- A river that ends in a lake or in the sea takes over that water's level and leaves its water alone. With the
  template's `mouthFlare` it widens like a funnel there, see [Ground and water materials](#ground-and-water-materials).
- Rivers only see each other within one graph instance.
- A line that crosses another one without ending there is not a junction. Split it into two.

The build warns about a river that ends on dry ground, about ground that climbs too much along the line, and about
rivers that hang on each other in a circle.

## Templates

A `.hriv` file opens in its own window from the asset browser. **Create New River Template** in its
context menu makes one. The window lists
the modules, the scatter rules and shows a cross section; every field has a help text.

A template has values for the whole river (textures, tile and water material, slopes, `cover`), scatter rules that run
along the whole river (reeds, shore stones, bank plants) and **modules**. A module is one kind of stretch:

| Part | Fields | Notes |
|---|---|---|
| Where | `places`, `weight`, `length` | `straight`, `bend`, `source`, `mouth`, `junction`; none = anywhere |
| Channel | `width`, `depth`, `shape`, `shift` | Factors on the river's own values. `shape` 1 is a wedge, 2 a bowl, 6 a flat floor |
| Relief | `roughness`, `dunes`, `bar`, `mounds`, `moundRadius`, `moundHeight` | Nothing of it comes closer to the surface than the template's `cover` |
| Water | `current` | 0 still, 1 fast. The current is weaker near the banks and on the inside of a bend |
| Ground | `silt`, `bedTexture` | Silt settles where the current is weaker than this value, so it follows the bends |
| Things | `scatter`, `section` | Meshes by rule; a `.hsec` section for hand-built pieces |

A **scatter rule** places meshes by water depth (`depth`) and distance from the waterline (`shore`, negative = on the
bank). The ones that need explaining:

- `cover`: water that must stay above the top of the mesh. A rock that would come too close to the surface is made
  smaller or left out. A negative value lets it stand out of the water by that much (reeds, lilies, shore stones).
- `fitDepth`: scales a plant to a share of the local depth, so pondweed almost reaches the surface everywhere. The
  mesh should be about 1 m tall.
- `height` of a mesh: its height above the pivot at scale 1. `cover` and `fitDepth` depend on it.
- `radius` of a mesh: how far it reaches around its pivot at scale 1. Give it to groups of stones that are one mesh.
  They then follow the slope over their whole width and keep off edges of the bed where stones at their rim would hang
  in the water. 0 (the default) means small and not checked.
- `align` 1 turns +Z of the mesh downstream, so grass lies in the current.
- `clump` leaves that share of the area empty and lets the rest grow in patches. A bed looks grown with 0.4 to 0.7.
  `clumpSize` is the size of a patch, `stretch` draws it out along the current, `taper` makes the plants smaller
  towards its rim.
- `current` and `bend` keep a rule where it belongs: `current` is a range (0 to 1), `bend` runs from -1 (outside of a
  bend) to 1 (inside).
- `around` names an earlier rule of the same list. The rule then sets companions around each thing that rule placed:
  `count` of them, `gap` metres from its edge, `lee` 1 downstream of it, -1 upstream. `density` and the patches do not
  apply. This is how a rock gets smaller stones in its lee and a tree its shrubs.
- `slope` lays a mesh onto the slope of the ground. Stones and logs want 1, plants stand upright.
- `turn` swings a mesh from downstream towards the middle of the river (a stranded log), `lean` tips it that way (a
  tree over the water).
- Rules run in order and keep `spacing` from what is there already: large things first.
- `foliage` on: drawn in batches, no collision. Off: map entities, which can collide. Use entities for boulders and
  logs only. Cobbles as entities cost the waters of Falwyn 2100 of them.
- Boulders in deep water want a dark, overgrown material (`RiverStone_Sunken.hmi`). Bright stone looks like a pale disc
  from above.

## Composing a stretch

The first templates scattered eight kinds of plants and stones evenly. Every spot was full and every spot looked alike.
What works better:

- **One subject per module.** A module is a weed bed, or a drowned tree, or a boulder with its train of stones. Two
  kinds of plants at most.
- **Leave most of it empty.** Bare gravel and sand between the subjects is what makes them visible.
- **Place groups, not things.** One anchor rule with a low `density`, everything else `around` it.
- **Let the water explain it.** Crowfoot stands in the current, tape grass where it is slower, lilies and reeds in still
  water, logs strand on the outside of a bend, gravel lies on the inside (`pointBar`).
- **Groves instead of rows** on the bank: few trees with a large `clumpSize`, shrubs around them, open meadow between.
- **Bed stones into the ground** with `sink`. A pebble that lies on top of the bed shows its black underside.
- **No black joints.** Dark gaps between the slabs of a bed texture read as dirt under water. Keep the texture's
  darkest tones close to its middle.

Look at the result from the bank, from above and from the middle of the river before changing the next number.

## Ground and water materials

A terrain tile (33.3 m) has one material with four paint layers. Tiles the river touches change to the template's
`tileMaterial`, which must have the template's bed, silt and shore textures as layers. `Greenvale_RiverBed.hmi` is the
Greenvale ground with the river bed in place of the layer the ground does not use there. **For another landscape make
an instance of its own ground material** and set it in a copy of the template, or the tiles along the river stand out.

Tiles that already have the bed texture keep their material. That allows for tiles that several things share:

| Material | Layers 2, 3, 4 | For tiles with |
|---|---|---|
| `Greenvale_RiverBed.hmi` | gravel, slabs, silt | river only |
| `Falwyn_RiverTrail.hmi` | churned dirt, slabs, worn path | river and trail |
| `Falwyn_PondBed.hmi` | churned dirt, silt, worn path | pond and trail |
| `Haven_HarbourMouth.hmi` | churned dirt, slabs, shore pebbles | river and harbour |
| `Haven_HarbourRoad.hmi` | road tiles, slabs, shore pebbles | paved road over the harbour |

The surface of the water has one material per page (`waterMaterial` of the tile file). The generator keeps the one a page
names already, also when the page had no water so far. If the current stops at a straight line, compare the two pages there.

Give a shared tile its material before the first build. Otherwise the generator that comes last sets its own, and the
paint of the other one shows in the wrong texture.

**The border between two tiles.** Neighbouring tiles share the row of paint pixels on their border. If a texture lies on
layer 3 in one and on layer 4 in the other, a line of the wrong texture appears there. So:

- All river materials have the slabs on layer 3. Keep that in new ones.
- On a border the generators paint a texture only if all tiles there have it on the same layer. Otherwise the ground
  stays as it is.

- The shore needs its texture too. On a tile whose material does not have it, nothing is painted and the grass runs into
  the water. Where a river leaves a hand-made basin, give the last tiles of the basin the river's material.

The bed texture begins at the waterline. What lies dry, bank and gravel bars, gets the shore texture.

A tile also has one water type. Where a river meets the sea, the tiles that hold sea water keep it. If the shore lies
well inside such a tile, a stretch of the river between two banks is sea water and ends in a straight line. `mouthFlare`
widens the river from that line to the shore, so the change of water lies at the narrowest point of an open mouth. The
line itself stays visible from close by.

`Water_River_Clear.hmi` is the river water (`Water_River.hmat`) with a longer view into the depth. The bed is only worth
its work in clear water. It brightens pale ground in shallow water a lot: light pebbles below the waterline turn into a
white rim. Paint pebbles on the dry bank only and let the bed begin at the water. A page has one water material, so all
waters on it should use the same.

## After building

- Bake what depends on the ground: `--bake-terrain-lod`, `--bake-minimaps`, `--bake-worldmap` and the nav mesh.
  Beyond the loaded pages (about 1 km) a river is a flat colour in those distant tiles: the base colour of
  `Editor/MinimapWater.hmat`, tuned to clear water seen at a low angle. The minimap does not use it. After changing it,
  run `--rebuild-material` and bake the distant terrain of all pages with rivers or lakes again.
- Rebuild after changing a template: rivers keep the state of their last build.
- Rebuild one instance after the other (`--pcg-rebuild <world> --id <instance>`). The log lists the time for ground,
  things and writing.
- Deleting the instance gives ground, paint and water back. Normals along the river may differ by rounding.
- Only pages whose current changes get new flow data. A page that belongs to another river stays as it is.

## The waters of Falwyn

| Graph instance | Waters |
|---|---|
| Falwyn Waters | Falwyn River from its spring to the harbour, forest brook, West Arm, West Lake, South Arm, Haven Lake and the outflow to the sea |
| Haven Harbour | The basin and the arms around the island, built with the graph `Lakes`. Ground and shape are the hand-made ones (`keepGround`) |
| Mirewater, Backwater | The tarn below the Old Kings Road and the pond beside the river |
| Ring Waters North | The border river in the north (Grenzfluss Nord) and its brooks Waldbach and Stiller Bach, see [falwyn-ring.md](falwyn-ring.md). The waters of the other regions belong to Falwyn Waters |
| Greenvale_Rivers | The sample river |

- Everything from the harbour to the sea lies at -0.5, the level of the sea.
- Bridges, jetties and the landing stage stand where they stood; the courses go through below them. When you move a
  course, check the bridge decks at (-470, 374), (-340, 1430) and (-1072, 1300) and the ferry at (-307, 693).
- The shore wanders up to `wander` metres around the line you draw. Beside a trail keep the line 8 m from the trail's
  middle, or the water runs out of the area of its instance and ends in steps.
- After a rebuild the spawns, props and quest objects at the banks have to follow the ground: sunken crates of Thornhand
  Landing (bed), both ferry landings, the jetty of Backwater, the mallow at the herbwife's hut. `tools/world/lint.py
  --map 0` finds the spawns.
- Areas of graph instances must not overlap, so the trails end at the banks and go on behind the bridge as an instance
  of their own.

## In code

`src/shared/pcg/river_template.{h,cpp}` is the asset, `src/shared/pcg/graph/river_network.{h,cpp}` solves the network
(courses, junctions, levels, profile, paint, scatter, flow), the node is `RiverNetwork`. The old `River` node is
unchanged; rivers built with it stay as they are. Tests: `pcg_tests "[river_network]"`, `"[river_template]"`.
