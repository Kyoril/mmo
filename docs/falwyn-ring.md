# The land around Falwyn Forest

The ring of land around the old zone on map 0, built on 2026-12-26 for levels 10 to 15. It holds landscape, roads and
landmarks. There are no creatures, quests or buildings yet; the places for them are laid out and kept free. All names
are working titles. The reasons behind the land are in the
[design](superpowers/specs/2026-12-26-falwyn-ring-design.md).

[`superpowers/specs/falwyn-ring/plan.json`](superpowers/specs/falwyn-ring/plan.json) is the plan of the ring: outlines of
the regions, courses of roads and waters, bridges, fords and the plots for later places.
`tools/tests/test_falwyn_ring_data.py` checks the world against it. If you move a road or a plot, change the plan as well.

## Regions

| Region | Zone | Where | Leading plants | Ground (tile material) | Light profile |
|---|---|---|---|---|---|
| Nordwald | 31 Northwood | north, both sides of the Nordstraße | tall spruces, ferns | `Ring_Nordwald` | 7: cool, mist between the trunks |
| Kornland | 32 The Grainlands | west | field oaks, poplars along the road | `Ring_Kornland` | 8: warm and clear |
| Seenland | 33 The Meres | south | willows, alders, reeds | `Ring_Seenland` | 9: fresh green, low mist over the water |
| Silberhain | 34 Silvergrove | south-east | birches | `Ring_Silberhain` | 10: pale and still |
| Windschatten | 35 Leeward Heath | east | groves of oaks in the west, gold grass and pines bent by the wind in the east | `Ring_Windschatten` | 11: far views, strong wind, green towards Oakenshire and golden towards the plains |

The zones are children of Falwyn Forest (zone 1). The strips along the outer edge already belong to the neighbours
(Whispering Woods, Dawnbreak Plains, Silvermere, Greenvale Forest, Valemarch), so the name on the screen and the light change
there.

Every region has its own plants in `Models/FalwynRing/<region>`. Use them only there; they are what makes the regions
differ.

## Plots

A plot is level ground without trees, laid out for one purpose (`plots` in the plan). Build a village, mine or fort on
its plot and nothing has to be moved. Each one is reached by a road or path. Before you place anything, look up what the
plot is for in section 7 of the design.

## Landmarks

Each site is one world model `Models/FalwynRing/Wonders/Site_*.hwmo`, made by a job in
`data/world/props/falwyn_ring_wonder_*.json`. To change a site, edit the job and run
`mmo_edit --apply-prop-kit <job.json>`.

The props keep their heights when the ground under them changes: after shaping land anew, seat the sites on it again. The
five groups of large mushrooms once hung in the air this way; `test_the_mushroom_troops_stand_on_the_ground` watches them now.

| Site | Position | A traveller |
|---|---|---|
| Root Gate | −634 / −1219 | walks under a root that spans the Nordstraße |
| Silent Grove Elders | 780 / −1500 | stands among four trees as high as a tower |
| The Sleeper | −1287 / 470 | walks 250 m towards the face of a giant |
| Willow Mother, Lilies | −1221 / 2431 and the bays of both lakes | can cross the bays on the lily pads |
| Torn Ground | 1350 / 1560 | looks up at the meadow that a spell tore out of the ground, see [The torn meadow](#the-torn-meadow) |
| Dragon of the Heath | 1160 / 690 | passes between the ribs of a dragon, see [The Dragon's Rest](#the-dragons-rest) |
| Wind Gate | 1650 / 330 | passes through an arch on the way to the old fortress |

Rules for another one: a road leads towards it, one sentence says why it stands there, it uses one family of materials,
and it leaves the road open. The test measures the last point.

## Places where people work

Five small places show that somebody lives in this land. They hold no creatures. Each is one world model
`Models/FalwynRing/Life/Site_*.hwmo` with a job `data/world/props/falwyn_ring_life_*.json`; its models lie beside it and
are made for this one use, so do not build anything else from them.

| Place | Position | What a traveller understands |
|---|---|---|
| Hand Scale | −1266 / 435, at the hand of the Sleeper | grain is weighed in the shade of the giant's fingers |
| Bell Rack | −624 / −1209, before the Root Gate | you hang up your animal's bell before you enter the wood |
| Jetty of Doors | −1224 / 2409, below the Willow Mother | the jetty is made of the doors of the drowned village |
| Rib Forge | 1154 / 682, inside the dragon | a smith uses the ribs as a wind break, see [The Dragon's Rest](#the-dragons-rest) |
| Sail Meadow | −1226 / 1018, crest west of Haven | Haven dries its sails here; the wind comes from the west-north-west |

- `Ring road / Platz …` controls are the trodden ground of such a place. They are painted like a path and lead nowhere.
- The sails are visible from the Königsstraße before their frames are. Keep the crest between them free of trees.
- Cloth does not move in the wind. It is shaped as if the wind stood in it, with two layers whose normals lean to the sky,
  or it would turn black against the light.
- The jetty lies in no sector of `RingLand`: bushes and reeds there come with the graph of the waters.

## Light, fog and colour

Ordinary land stays calm. The landmarks have an air of their own, made of four parts that share one hue:

- **A light profile.** Zones 36 to 43 are sub-zones of the regions with the profiles 12 to 19. The strips of the neighbours
  use 20 to 24.
- **Local fog volumes.** `Development.hfog` holds 93 for the ring: in the Misty Gorge, over both lakes (thicker from 18 to 9
  o'clock), along the border river and at every landmark.
- **Lights** in the world models of the sites. They show at dusk and at night.
- **Particles** in `Particles/FalwynRing`, built by `tools/particle_gen/recipes/falwyn_ring_places.py`. The Rib Forge has the only
  fire and the only light inside the dragon.

| Region | Leans towards | Places |
|---|---|---|
| Nordwald | moss and teal | Silent Grove (33), Root Gate (34), Misty Gorge (35), umbrella mushrooms |
| Kornland | hay | The Sleeper (36) |
| Seenland | reed green | The Willow Mother (37) |
| Silberhain | violet, the one place that stands out | The Torn Ground (38) |
| Windschatten | dry rose | The Dragon's Rest (39), The Wind Gate (40) |

Rules for changes:

- Start from the profile of the region and shift it a little. Places close together must not differ strongly: a first version
  with a free colour for each place looked like a row of filters.
- Keep `transition_seconds` at 14 to 16, so the light changes over about 100 m of walking. The test checks this.
- Keep the moon out of the fog. On wide flat land, fog lit at full strength (alpha of `sun_scatter` at night) makes a white
  band of everything far away. The profiles of the ring use a sixth of the usual value and a `distance_fog_sky_band` of 0.1.
- Look at a change by day, at dusk and at night (`--view …,0.45`, `0.74` and `0.92`). Fog that looks right at night often
  hides the place by day.

## Land made with PCG

- Roads and paths are controls named `Ring road / <name>`. The graph `RingLand` paints them and clears the plants beside
  them. One instance (`Ring / Nordwald 01` …) covers one sector of about two pages, so a change rebuilds only its sector.
- Woods are controls named after their kind (`NorthwoodGrove`, `ForestGrove`, `BirchGrove` …). A `Glade` inside a grove
  stays open.
- `RingPlot` controls keep plots and landmarks free of trees.
- Waters belong to the instances `Falwyn Waters` and `Ring Waters North`. Their graph does not know `RingPlot`: the
  plants on a bank come with the template of the water, so keep plots and landmarks a few metres back from the shore.
- A road stops where it enters the area of another graph: a few metres before a bridge or a ford, and at the old paths.
  There its look is painted by hand (a mask for layer 1 and one for layer 3, imported with `terrain_tool`). Take the real
  ground of the road further on, not an average of it: with a third of grass left in the mix the grass wins and the road
  vanishes. Layers are painted one over the other, so divide the strength of layer 1 by what layer 3 leaves. Tiles with a
  river bed material (`…RiverBed`) have gravel and silt in these layers; leave them out.
- Plants that stood in the way at a bridge or a ford were taken out of `Falwyn Waters` and `Ring Waters North`. They come
  back when one of the two is rebuilt. The painted ground stays.

`mmo_edit --pcg-batch <world.hwld> <job.json>` applies many controls and instances in one run without a window. The job
has `controls` (type, name, points and overrides; a third number of a point is its width, for a river the half width
there) and `graphs` (graph, name, seed, outline and overrides). An entry with
the name of an existing one replaces it.

After a change of land, plants or paths, bake in this order:

1. `--pcg-batch` for the sectors that changed, for the neighbours it names in its log ("seams changed"), and for every
   neighbour whose land the change raised or lowered. The log does not name those, and their plants keep the old height.
2. `--bake-terrain-lod Worlds/Development/Development.hwld`
3. `--bake-minimaps Worlds/Development/Development.hwld --region 26,27,37,37` (also writes the world map)
4. `nav_builder` into an empty folder, then copy the pages that differ to `data/editor/nav/Development`.
   Build the program first: one that is older than a model's file format leaves that model out. It then ends with exit
   code 1; do not copy its pages.

A new model that blocks people needs its collision baked: `mmo_edit --rebake-collision <mesh>`. Without it the model looks
right in every picture, but people fall through it and the navigation does not know it. The bridges had this fault until
somebody walked over them in the client (`test_mesh_collision_baked.py` finds it now). So walk every new way in the client.

Two faults hide where a way or a brook comes into tiles and pages that held something else before
(`test_waters_look_the_same_across_tiles_and_pages` finds both):

- A way that crosses an existing river gives the tile the material of a path. The river bed then shows path textures, with a
  straight edge under water. Such a tile needs `Falwyn_RiverTrail.hmi`, see [the river guide](pcg-rivers.md#ground-and-water-materials).
- A page without water can still name an old water material (four had the one of the sea). The first brook on it takes it
  over. `setWaterMaterial` in the metadata of `terrain_tool import` corrects it.

The land ends at pages 26 to 37 (x) and 27 to 37 (z). What changes there has to meet the untouched pages beyond in height,
type of water and ground colour: the ring is darker (`FF888888`) and fades to white over the last 300 m.
`test_terrain_pages_data.py` finds steps in the ground, nothing but your eyes finds an edge in the colour.

Look at the finished world map. It shows mistakes in the ground that nobody notices on foot: the minimap bake divides the
ground by the fill of a page, its most frequent vertex colour (`FindPageFill` in `minimap_shading.h`). On a page that is
painted from edge to edge, shade the ground lighter and darker around `FF888888`, or the page turns dark on the map. Where nothing of
the fill is left the bake takes that of the pages around, up to three pages away: five pages of the old core had only painted
neighbours and came out as dark squares until it did. It follows a fade only if the second colour covers a whole edge of the page, as at the outer border; any other fade stands out
as a dark square. Apart from that border all pages of the ring use `FF888888`. `untouchedColor` of a terrain import only replaces points nobody has
painted; an old fade has to be taken out by hand, in the page and in the records of the paths that cross it. `vertexColorMap` sets single
vertices (RGBA, two pixels per vertex spacing, alpha 0 leaves a vertex alone): the light tops and dark grooves of the cushions
in the composed forest come from it.

## The composed forest along the Nordstraße

The Northwood is being rebuilt piece by piece as a composed forest: rooms and lanes to play in, bounded by land, with few
giant trees, small trees and shrubs in front of them and the density behind the bounds. The rules are in
`docs/world/art-direction.md`. The pieces from south to north:

| Piece | Area (x, z) | What is there |
|---|---|---|
| Root Gate | −856…−540, −1296…−872 | hollow ways round the landmark, seven rooms |
| Forest lake | −790…−345, −1774…−1262 | Stille Halle, the open plot of the Waldwacht, a rock with a view, a lake 76 m wide and 13 m deep with a giant tree on its peninsula, a way all round it |
| Border bridge | −528…−150, −2112…−1748 | the king's bridge, wide border river, both banks |
| Spring wood | −600…−232, −1300…−880 | a pool below a waterfall at the foot of the mountain, its brook down to the road, nine rooms, the way to the Needle |
| Tower lake | −140…260, −1260…−880 | the crater of the mages' tower: a lake 16 m deep, a way all round it, walls of rock with a trail along the Westhorn, a waterfall, the tower's island and the floating islands |
| Mountain path | −110…235, −950…−545 | the climb from the Northroad to the lake: three bends in one wooded hillside, a pulpit with a wall and a view, a glade, a high meadow, the bridge over the gorge, the eastern shoulder, the second bridge and the cleft into the crater |

Every piece is one world model of rocks, roots and logs (`Models/FalwynRing/Urwald/Site_*.hwmo`) and controls named after the
piece, which only take effect inside its outline. Things to know before you build another one:

- **A lake needs an instance of its own** (graph `Lakes`), and the areas of two instances must not overlap. Cut its area, about
  10 m wider than the water, out of the sectors around it. Wider, and no forest grows at the shore.
- **The land falls towards the water.** Banks, knolls and lips flatten within 30 m of the shore, otherwise nobody sees the lake
  from the road.
- **A road built after a lake takes the shore tiles back** (`Oakenshire_Trail` has worn path where the river bed has silt), and
  the bed gets a straight edge under water. Give those tiles `Falwyn_RiverTrail`, turn their bed into slabs and let the silt
  beside them fade to slabs. With `terrain_tool`, add the new layer first and remove the old one after it: removing fills up
  with grass.
- **Check the zone of every tile.** The meadow south of the lake still belonged to the mages' tower: fog and darkness began in
  the middle of the grass. Pictures do not show it when their camera stands elsewhere; a walk in the client does.
- **`--rebake-collision` takes one mesh.** Repeat the option for every mesh. With a list behind one option only the first
  one got its collision, and nobody would have noticed on a picture.
- **Building plots stay level** (`plots` in the plan, less than 6 degrees): no cushions there.
- **Check every way for solid things with their real surface**, between knee and head height. Rocks set into a bank reach
  further out than their middle suggests: three of them stood almost in the middle of the road at the lake.
- **The ground swells in soft cushions with darker grooves between them**, for the eye and for the minimap. Giant trees stand on
  the cushions, young ones gather around them, no trunk stands in a groove. Ground and trees depend on each other: when the
  wood changes, lay the ground again.
- **Rebuilding an instance with rivers touches all of its rivers.** `Ring Waters North` cut its beds into banks that the
  neighbouring pieces had raised, on pages far from the change, up to 4.8 m deep. Compare all pages with the state before and
  put back what does not belong to the change.
- **Rivers and lakes only join within one instance.** The pool of the spring wood is a lake control in `Ring Waters North`.
  Names of controls have to be unique, `--pcg-batch` finds them by name.
- **The id of a graph node is its random seed.** Give nodes that you add to a finished graph ids of their own above all others,
  otherwise the whole wood moves.
- The rocks of the mountain lake (`Bergsee_Cliffs_*.hwmo`), its ground (`Ring_Bergsee.hmi`) and its wood (`MountainLake.hpcgg`)
  use the warm stone and the trees of the ring. Its inner side is the piece "Tower lake" (`Site_Urwald_Turm.hwmo`, controls
  `Bergsee / …`, ground `Ring_Kessel*.hmi`). The Needle has a mantle of rock (`falwyn_ring_needle.json`); it stays a place
  for gliders, no block may make a way up.

- **What flies has to stay free.** Six updrafts, two trails to the ledges and the glide lines from the Westhorn cross the tower
  lake. Trees stay out of the updrafts through plot controls (`Bergsee / Aufwind 31` to `33`). After a change play
  `e2e/playtests/bergsee_glides.lua`; it flies all of them with the real server.
- **Never put back a `.hfol` without the `.hpcg` that goes with it.** An instance knows its plants by their ids, and every run
  gives new ones. When the spring wood was finished, page 32_29 got its old plants back while the generator had new ones: the
  old bright wood stood in the new one and no rebuild could remove it (18,856 plants, gone since the tower lake). The river
  plants on the pages 30_28 and 31_28 (about 11,000) lost their owner the same way. They look right, but remove them before
  `Ring Waters North` runs again, otherwise they stand there twice. On the same two pages 14,776 forest plants already stood
  twice; the copies are gone and `test_falwyn_ring_data.py` counts them now.
- **A Glade control works about 45 m beyond its outline** and thins the generators next to it. If a neighbour has to keep its
  density, exclude the tag `glade` in the graph of the neighbour.
- **Bare terrain turns almost black in the shade**, much darker than the rock models beside it, which have an ambient fill.
  Steep faces that never see the sun need rocks of their own.
- **Look below the water, too.** Rocks at a shore hang in the air where the lake drops away under them. The tower's island has
  ledges 2.2 m below the surface that carry its rocks.
- **Tell the generator about every trail.** A trail that is only painted on the ground is unknown to it: trees and high flowers
  grew on the way round the tower lake. Such a trail gets a `RingWay` control (tag `ringWay`), which the wood keeps free. The
  tag `trail` is for the road generator, it would build a road there. Giants keep 6 m from both: before that rule, four of them
  stood in the Holzweg and the Nordstraße.
- **Walk every way once in the real client** before a piece is done. The walk through the tower lake found what no picture had
  shown: the bridge to the tower ended 12 m short of the island, a root lay across the mountain path, a knob of ground stood in a
  trail. The bridge now has five parts, stands on a sill of rock and is flush with both shores
  (`data/world/props/tower_lake_bridge_long.json`).
- **The mountain path is a piece of its own** (`Site_Urwald_Pfad.hwmo`, area `Ring / Bergpfad 01`). Its hillside was calculated
  as one smooth slope between the way, the meadows and the land around; before that the way ran over heaped dams. The three
  stone bridges share the parts `Models/FalwynRing/Bergweg/Bridge_01` to `05`, copies of the ruin parts with warm, mossy
  stone; the wing walls and the loose paving at their ends belong to the pieces, not to the bridges. Below both gorge bridges
  a plot control (`Bergsee / Unter der Bruecke 1` and `2`) keeps trees away: the crown of a giant from the bottom of the gorge
  hung over the second one.
- **Rock in the gorge must not take the gliders' ground**: the ledge of the grotto (x 114 to 126, z −784 to −770, height 52)
  with its open side to the east, the three shelves of the updrafts and the launch shelf at the cleft.
- **A bend needs a gentle inner corner.** On the trail up to the Westhorn the ground inside the bend fell 2 m over 2 m. Who cut the
  corner slid down to the lower leg; the walk in the client showed it, the check of the middle line did not.
  Rule: within 1.3 m beside the middle line no ground steeper than 43 degrees. The way round the lake broke it at the foot of a bank.
- **No grass inside buildings that stand on terrain**: their ground gets the texture of a trail (`MageTower`, radius 7).

## The composed fields of the Grainlands

The Grainlands are rebuilt the same way, but bounded by hedges, field edges and terraces instead of rock and wood. The first
piece, "Kornland Mitte", is the sample for the region (x −2046…−1452, z 446…1318): the crossroads with the granaries, the
way up to the mill, the threshing floor and the fields between them.

| Room | At (x, z) | What to look at |
|---|---|---|
| Crossroads | −1600 / 1150 | a signpost under an old oak, three granaries, a hay wagon |
| Mill way | −1700 / 990 | a lane between hedges with a poplar row, the mill always ahead |
| Threshing floor | −1835 / 905 | the barn, its trodden yard, a wagon with hay |
| Terraces | −1780 / 700 | grain on steps that follow the hill, dry stone walls below them |
| Mill hill | −1908 / 628 | the great mill, 51 m tall on a hill 40 m above the crossroads; the landmark of the region |

The rest of the region (x −2400…−1040, z 0…2120) follows it, 144 fields. Each place is one world model
`Models/FalwynRing/Kornland/Site_Kornland_<name>.hwmo`:

| Place | At (x, z) | What to look at |
|---|---|---|
| Farm (`Hof`) | −1424 / 690 | farmhouse, stable and dovecote round a trodden yard, a fenced kitchen garden, the hay meadow with its stacks, a gate to the pasture |
| Border guard (`Kaserne`) | −2136 / 1296 | a palisade, the gate over the king's road, a watch tower that sees the road to Valemarch, a drill ground south of the road |
| Deserted farm (`Wuestung`) | −1702 / 168 | an oak grew through the house; its fields run wild, the walls have fallen, the wood returns |
| Flax farm (`Flachshof`) | −1504 / 1456 | blue fields down to the lake, sheaves on racks; the flax rets in the shallows at −1240 / 1665 (`Roeste`) |
| Straw king (`Strohkoenig`) | −1859 / 1570 | the villages bind him from the last sheaves of the year, 11 m tall at a crossing of field ways |
| Shepherd (`Schaeferei`) | −2090 / 390 | a round fold of dry stone and a cart to sleep in, on the high pasture |

New ways join them, as `Paint Trail` controls: farm to ford, farm to a lone oak with a view of Haven, along the edge of the
wood, to the shepherd, down the west side to the border guard, past the straw king to the lake, and to the flax farm.

- **A field is a control** (`WheatField`, `GreenWheatField`, `StubbleField`, `SunflowerField`, `PloughedField`) with a soil of its
  own (`Ring_Korn_*.hmi`). `HedgeLine` and `DryWallLine` draw its bounds, `FieldMeadow` is the grass with flowers between
  fields. All of them are nodes of `RingLand` and rebuild with their sector.
- **Keep fields inside the polygon of their sector.** The graph of the waters owns a corridor along the brook, where
  `RingLand` plants nothing: grain ends there in a stepped line. The bank belongs to the waters.
- **A tile has one ground material.** Two fields never meet in one tile without a way or a meadow between them. Yards are
  painted on the layer of the ways (layer 3 of the `…_Weg` materials), dry earth on layer 1 stays invisible under grass.
- **Every way ends in the middle of the way it leaves**, and its first metres point along the slope. The lower way first
  turned back on itself at the mill and became steeper than a path may be.
- **Walls, wood and plaster of the town turn black in the shade.** The buildings here use `Dreamscape_Opaque.hmat` with
  `AOIntensity` 0. The stone of the Königsstraße (`Ring_Kingstone_*.hmi`: bridges, milestones, border stones, signposts) uses
  it now as well, everywhere in the ring.
- **The light belongs to the look.** Profile 8 has a stronger, warmer sun. A picture of a zone shows the light of the zone the
  camera came from for 14 s; shorten `transition_seconds` for the picture, never in the data that is committed.
- **A piece must not show its box on the map.** Shading of the meadows and edges of the fields end in a line that wanders up to
  130 m. On the ground nobody noticed that the first version stopped at a straight line, on the minimap it was a rectangle.
- **`FlaxField`, `FallowField`, `BrokenWallLine` and `RingYard`** are the controls that came with the rest of the region. A
  fallow field is wheat that sowed itself in drifts, thistles, bushes and the first young trees. On a `RingYard` nothing flowers.
- **Which crop grows where follows the tiles**: a tile holds a way and one soil, or wheat and one other soil. The generator
  picks the crops so that neighbours sharing a tile go together. Before that, every tenth field edge had the wrong ground.
- **Patches of four metres tear on a sharp bend.** Fields stay below 14.5 degrees and lie softly inside; the patches of the flax
  overlap by 0.4 m, on blue every gap shows.
- **Pieces along a line lie on the ground with `followSurface`** (setting `orientation` of `TransformPoints`): they keep the
  heading of the line and tilt with the slope. With `keep` the narrow strips at the edge of a field hung in the air where a
  slope begins; `alignToTerrain` forgets the heading.
- **Points along a line have the height of the line, not of the ground.** Between two control points that was up to 2 m off, and
  2,500 strips of wheat hung more than 30 cm above the ground. Set `toGround` in `TransformPoints` for everything that comes
  from `SampleSpline`; the vertical offset then counts from the ground, for things that shall sink in a little.
- **Look for what a place shares its ground with.** Seen from above, haystacks of the first piece stood in new wheat and a field
  grew inside the palisade. At eye height neither was noticed.
- **Wheat outside a field needs its own plant.** `Wheat_Tuft` is a patch cut out of a field; alone on a meadow it looks like a
  small bale with a cut base. `Wheat_Wild_01..03` are loose clumps of the same painted ears that lean outwards.
- **An outline needs evenly growing sides.** The controls draw a uniform Catmull-Rom curve. Where a side of 3 m at a rounded
  corner meets one of 40 m, the curve makes a tiny loop, and the strips along the edge land outside the field: 109 of 144 fields
  had such a corner. No side is longer than 2.4 times its neighbour now.
- **Hedges have no far levels.** They consist of few large cards, a simplified version saved no triangle.
- Remove the old instances of a sector before its ground changes. The generator refuses to delete plants whose ground no longer
  matches its record.
- **A trunk on a slope needs a root.** The generator does not sink a tree further where the ground is steep. A new kind of tree has to
  reach 1.2 m below its origin, on the steep rocks 2.5 m, see [trunks on slopes](foliage_system.md#trunks-on-slopes).

## The composed lakes of the Meres

The first piece of the Meres, "Schilfsee", is the sample for the region (x −1700…−850, z 2020…2720). The story behind it: the
sea once reached this far. It left the lake, the old beaches with their dunes, a harbour without water and a ship on dry land.

| Room | At (x, z) | What to look at |
|---|---|---|
| Crest of the dune | −1560 / 2230 | the road comes over the old coast and shows the whole lake with the Willow Mother |
| River bridge | −1524 / 2314 | the Seestraße crosses the border river, 25 m wide and 4 to 7 m deep |
| Fisherman (`Site_Schilfsee_Fischer`) | −1476 / 2424 | house with lit windows, smoke house, nets, a pier into the bay |
| Old harbour (`Site_Schilfsee_Hafen`, `_Wrack`) | −1352 / 2155 | wreck, quay, mooring piles and an anchor in the dunes, 45 m from today's shore |
| Drowned village (`Site_Schilfsee_Dorf`) | −1268 / 2352 | roofs and a bell tower rise out of the lake, the rest stands on a shelf 3.6 m down |
| Willow Mother | −1221 / 2431 | the landmark, on a peninsula; at its tip the Jetty of Doors |
| Outflow (`Site_Schilfsee_Steg`) | −928 / 2346 | a footbridge closes the way round the lake |

The lake covers 11 hectares and is 13 m deep. A way of 1.1 km leads round it, two side ways to the peninsula and along the
southern shore.

- **`meres(g)` in `RingLand` plants by the height above the water**: reed at 0.7 to 2.3 m below, sedge on the waterline, iris and
  loosestrife on the wet strip, scrub in islands farther out. The controls `ReedLake`, `WetMeadow`, `BeachRidge` and `PollardRow`
  say where.
- **Every `DensityNoise` node has a seed of its own.** Two nodes with the same frequency make different waves. Bands that lie side
  by side (low reed, high reed, cattail) need one noise node and several `DensityFilter` behind it. The first version had 390
  plants twice at the same spot, and holes in the reed.
- **The areas of neighbouring instances have to touch.** A way is painted only inside an area. Between the lake and the sectors
  round it lay a strip of 3 m that belonged to nobody, and the way round the lake had gaps of up to 14 m where it ran along it.
  Outlines have sharp corners, so two areas can share an edge exactly.
- **The banks of a river belong to the river net**, which paints no ways. At both ends of the footbridge the way is part of the
  painted ground.
- **Walk every way in the client before you call it done.** All pictures and data tests were fine, and still the figure stuck on
  the footbridge: its posts stood inside the deck and left 1.6 m. Posts now stand outside a deck of 2.2 m, and a smooth guide runs
  along both sides. The fisher's pier began 0.6 m above the ground; it starts 4 m inland now, flush with the meadow.
- **Paint trodden ground under the first boards of a pier or bridge**, otherwise the grass grows through the deck.
- **One soil for a whole beach.** The weights of the layers live on the vertices two tiles share. Where one tile called its
  second layer sand and the next one meadow, a straight line ran through the grass. All tiles of the shore use
  `Ring_Meres_Strand.hmi` now, and the meadow layer fades out before them.
- **The water is `Worlds/Water_Meres.hmi`, on the linear graph** (`Models/Haven/Fountain_Water.hmat`, see
  [rendering-atmosphere.md](rendering-atmosphere.md)). The graph of the other rivers reads a picture that is already tone mapped:
  its shallows are pale by day and glow green at night.
- **Glass glows only with an `EmissiveTexture`.** Without it, the material takes a texture that has nothing to do with it. A
  lantern lights its surroundings with an intensity of about 5.5 and a range of 14 to 15 m.
- **Old fog adds up.** 26 volumes of "Lake mist" lay over each other and turned the air turquoise. Five thin, warm ones replaced
  them. Look for old volumes before you add a new one.
- **A new shore needs a look at everything that floated there.** Two groups of water lilies were under the ground of the new
  peninsula, and nobody saw it, because there was nothing to see.
- **Update the prop job in `data/world/props`** when a place moves. The tests check the road against that file, not the world.

Frame times at 2560 x 1440 (median of three rounds, ms), against the market square of Haven:

| | Haven | Road | Crest | Wreck | North bay | Willow Mother | Jetty | Fisherman | East shore | South shore |
|---|---|---|---|---|---|---|---|---|---|---|
| GPU | 18.6 | 6.8 | 11.0 | 7.7 | 11.2 | 12.3 | 10.5 | 12.2 | 7.7 | 11.0 |
| CPU | 18.3 | 8.4 | 14.9 | 10.1 | 13.8 | 15.1 | 12.9 | 15.0 | 10.0 | 13.4 |

### The rest of the region

The same story goes on to the east (x −960…460, z 1940…2950). Haven pushed the sea back with a dyke. North of it lies fresh
water and a peat moor, south of it the Meres, and the cliff at which the waves once broke stands in a meadow.

| Room | At (x, z) | What to look at |
|---|---|---|
| Sea dyke with two tide gates (`Site_Meres_Siel_West`, `_Ost`) | −810 / 2133, −590 / 2133 | gate houses on the crown, 7 m above the meadow |
| Reed moor (`Site_Meres_Moor`) | −810 / 2036 | black pools, cotton grass, a peat cutter's hut, a plank way, eel weirs in the river |
| Old coast (`Site_Meres_Kliff_West`, `_Mitte`, `_Ost`) | −340…280 / 2160…1960 | cliff with heather and wind-bent pines, stacks, a sea arch over the path |
| River | −600 / 2400 | 45 to 80 m wide with a wooded island |
| Drawbridge and stone bridge | −624 / 2599, −459 / 2493 | the lake road and the south road cross the water |
| Rohrsee with the reed village (`Site_Meres_Schilfdorf`) | −115 / 2441 | huts and a great hall of reed on platforms over the lake |
| Fishing harbour (`Site_Meres_Hafen`, `_Leuchtturm`) | −528 / 2690 | weigh house, net loft, treadwheel crane, boats, a lighthouse at the end of the mole |
| Dunes and beacon (`Site_Meres_Bake`) | −283 / 2787 | way along the beach |
| Water mill (`Site_Meres_Wassermuehle`) | −482 / 1843 | on Haven's outflow |

- **A dyke solves the seam between two waters.** One page has one water material. The gates stand exactly on the page border
  z 2133.33, so the clear water of the old land and the dark water of the Meres never touch.
- **A tile takes a new kind of water only when it was dry before.** Where a river became sea, the first import cleared the water
  (`clearWaterMask`) and the second one filled it again as ocean.
- **Pools can be a mesh.** The page of the moor carries Haven's bright river water. The pools have none of it: `Moor_Water` is a
  flat sheet with `Worlds/Water_Peaty.hmi`, the still water of the lake in the brown of peat. Nobody can swim there, so the
  pools are at most 1.2 m deep.
- **Boards need bare ground.** Under every deck and at both ends of a bridge the ground is painted as earth in a rectangle, and a
  `RingYard` of the same shape keeps the reed away. The paint of a road is taken out where the road itself is drawn; the
  rectangles must not be.
- **Rocks take their colour from the terrain beside them.** `Dreamscape_Rock` has no tint of its own. The coast uses copies of its
  textures in the sandy tone of the cliff layer (`T_Ring_Coast_*`).
- **A stack on a lawn looks lost.** Sand at its foot, dune grass and two low beach ridges in front of the cliff tell why it stands
  there.
- **Ground that belongs to no instance shows as a gap in a path.** Two more turned up here: the banks of the old rivers and a strip
  south of Haven's foreland. Look at every way from above.
- **New ground cuts old ways.** The pools of the moor swallowed the last 40 m of the old trail from the ship, and the figure would
  have waded. A way that stays has to be known to everything that digs (`TRAIL2` in the generator).
- **Ground has to meet the boards of a quay.** The shore falls away over one cell of the terrain, 4 m. Behind the first quay of
  3.6 m lay a ditch of half a metre, no picture showed it, and the figure could not step up. The boards are 5.6 m deep now and
  the ground is held at their height from 0.8 m behind the edge.
- The generator puts back an older state of the world first. The distant land it brings along then looks newer than its tile, and
  the bake skips the page. `touch` the tiles before `--bake-terrain-lod`.
- The bridges are jobs in `data/world/props` (`falwyn_ring_draw_bridge_67.json`, `falwyn_ring_stone_bridge_45.json`); the number is
  the length, the tests use it to find both ends.

Frame times at 2560 x 1440 (median of three rounds, ms), against the market square of Haven:

| | Haven | Harbour | Quay | Reed village | Entrance | Moor | Dyke | Sea arch | Cliff top | Beach | River |
|---|---|---|---|---|---|---|---|---|---|---|---|
| GPU | 18.5 | 6.3 | 7.8 | 7.4 | 7.2 | 10.2 | 8.0 | 6.5 | 7.1 | 8.7 | 12.2 |
| CPU | 18.1 | 6.3 | 5.3 | 7.6 | 7.1 | 12.2 | 8.5 | 7.0 | 7.6 | 8.3 | 14.1 |

The moor and the river look towards Haven, that is where their share comes from. A figure walked all eleven ways of the region in
the client (6.2 km). About 80 frames took longer than 33 ms on the way, mostly from loading pages and plants.

Built plots name their world model in the plan (`"built"`); the test no longer asks for a clearing there.

## The Misty Gorge

The sample piece for the rest of the Nordwald (x −1290…−840, z −1330…−970). The story behind it: the forest brook has cut
through the plateau. On the northern rim a tarn runs over, its water falls 30 m into the gorge, and long ago a giant fell
across it. The brook itself has almost no fall here (its level drops by 1.2 m on the whole way), so the big drop comes from the
side.

| Room | At (x, z) | What to look at |
|---|---|---|
| East entrance | −858 / −1037 | the walls close in, the fall is heard before it is seen |
| Lookout (Kanzel) | −989 / −1064 | a ledge at half height, view of the fall, the pool and the trunk |
| Fall and pool | −1062 / −1122 | 30 m of water in front of a grotto; a trail leads through behind it |
| Fallen giant | −1106 / −1083 | the bridge between both rims, 28 m above the brook, 3 to 3.5 m wide |
| Cauldron and green ground | −1140…−1240 / −1120…−1210 | giants on the floor, tree ferns, butterbur |
| Tarn on the northern rim | −1050 / −1172 | the water that feeds the fall |
| Ford of the southern rim | −941 / −995 | stepping stones through the forest brook |

Three ways: along the bottom, the round over both rims and the trunk, and the short climb to the lookout. The walls and the
trunk are world models (`Site_Gorge_NW`, `_NO`, `_SW`, `_SO`, `_Fall`, `_Stamm`, `_Steine`), the plants come from `gorge(g)` in
`RingLand` with the controls `GorgeFloor`, `GorgeRock` and `GorgeWater`.

- **Steep faces are rock models, the terrain only fills them from behind.** A rock wall has an open back. The ground is drawn up
  to the back of every wall, and it is kept under the skin of the rock at the front. Otherwise it shows as dark holes between
  the stones, because steep terrain in the shade is almost black. The materials of the rock are two-sided for the places
  where one can look over the edge.
- **Keep the line of sight free on purpose.** Raised ground and two walls had closed the view from the lookout to the fall. Below
  a viewpoint stand only low ledges, and two plots keep the trees away.
- **Water and ground of two levels in one place need a mask.** The tarn is filled by a second import. Without a mask at the edge its
  quads stood as white slivers over the grotto.
- **A ford is a flat stretch in the bed.** The height of the ground is held at 0.4 to 0.55 m below the water, 3 to 6 m to each side of
  the way. Both fords are in `plan.json`, so the test wades through them.
- **A mask that depends on the water level must end at the bank.** The trail faded out wherever the ground lay below the level of
  the nearest water, even far away from it. Three gaps in the ways came from that.
- **Clear the plants of the old brook before you build a new one.** The pages kept 1,200 reeds, stones and black bushes that no
  generator owned any more.
- **The names of the ways start with "Ring road / "**, so that the tests for grade, gaps and obstacles follow them.

Frame times at 2560 x 1440 (median of three rounds, ms), against the market square of Haven (18.4 to 20.2 GPU, 18.1 to 20.6 CPU):

| | East entrance | From afar | Lookout | Fall | Pool | Behind the fall | Trunk from below | On the trunk | Cauldron | Green ground | West exit | Tarn |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| GPU | 11.3 | 11.0 | 9.4 | 9.3 | 13.9 | 12.2 | 9.6 | 9.0 | 14.1 | 12.9 | 11.6 | 10.0 |
| CPU | 13.1 | 14.2 | 12.0 | 11.9 | 18.8 | 14.4 | 12.2 | 10.8 | 17.8 | 15.8 | 12.0 | 12.2 |

A figure walked all ways in the client with collision and real servers (1.3 km) and arrived everywhere without getting stuck.

## The Greycrown

The mountain in the west of the Nordwald (x −2080…−870, z −1040…−40, working title "Graukrone"). It is there for two reasons:
from Haven's hill, the mill hill, the Grainlands and the Holzweg the horizon was a straight line, and the Kornbach had no source.
Now the range stands behind the fields, and the brook comes from a tarn below its summits.

| Room | At (x, z) | What to look at |
|---|---|---|
| Valley mouth | −1375 / −187 | the brook leaves the mountain, spruces on both sides |
| Pool below the fall | −1404 / −350 | the tarn runs over a wall of 30 m in two steps |
| Tarn | −1402 / −424, level 86 m | the summits stand behind the water, walls all along its northern shore |
| High pasture (Hochalm) | −1216 / −408, 102 m | an open plot for later content, lupines round it |
| Shoulder | −1188 / −524 | the view over the Nordstraße to the Bergsee |
| Himmelstor | −1390 / −545, 156 m | a natural arch on the saddle; south the Grainlands and the sea, north the gorge |

One way, the `Graukrone Steig`: 1.3 km from the Holzweg to the arch, nowhere steeper than 13 degrees. Everything else is
steeper than 40 degrees or wood; the summits (up to 273 m) cannot be climbed.

The land comes from ridges and valleys that were drawn by hand, then twenty steps of erosion and cliff bands. The rock is the
generator of the gorge's walls with other seeds, less moss and a lighter stone (`Models/FalwynRing/Berg`): two summits that
stand free on all sides, two slabs, the arch and the two-step fall. The plants are nodes in `RingLand` (`berg(g)`) with the
controls `BergWood`, `BergGlade`, `BergMeadow` and `BergScree`.

- **From far away only the terrain is drawn.** Models and trees end with the loaded pages. The ground inside a summit model has
  the same outline as the model, so the peak looks the same from 2 km and from 200 m, and the wood is painted into the vertex
  colours of the slopes.
- **A peak is a group, never a cone.** Single round cones looked like hats on a hill. Three to five tops of different height that
  touch each other, with edges that run down into the crest, read as a mountain.
- **Seat a slab by its real lower edge.** Slabs lean back as far as the slope does, otherwise a gap opens behind them. In front the
  ground falls away, and a guessed depth left dark gaps under every third slab. The generator now tries places and angles for
  each slab, lowers it until its whole lower edge is in the ground, and takes the one that shows most of its front.
- **No tree near a way that is meant for looking.** The lowest branches of an old spruce reach out 5 m. Old spruces keep 9.5 m from the way,
  above 100 m the wood keeps 20 m, and five wedges from the viewpoints stay free of trees.
- **A brook that joins another one follows the ground.** The river tool allowed 7 % of fall before a junction, on the whole
  length. It cut a gorge of 17 m into the valley. It now takes the slope of the ground where that is steeper
  (`kSteepGroundGain` in `river_network.cpp`).

Frame times at 2560 x 1440 (median of three rounds, ms), against the market square of Haven (21.3 GPU, 20.6 CPU in the same run):

| | Valley mouth | Pool | Path below the arch | Tarn | High pasture | Shoulder | Saddle | Arch | From the Nordstraße | From the south |
|---|---|---|---|---|---|---|---|---|---|---|
| GPU | 14.4 | 11.9 | 11.1 | 10.0 | 7.0 | 12.4 | 8.8 | 9.0 | 15.0 | 9.2 |
| CPU | 16.3 | 13.3 | 13.8 | 12.3 | 7.7 | 16.9 | 10.3 | 11.5 | 17.8 | 11.2 |

A figure walked the path, to the pool and to the tarn in the client with collision and real servers and arrived everywhere
without getting stuck.

## The rest of the Northwood

Five pieces close the gaps between the forest road, the gorge, the lake mountain and the edge of the ring. Four of them are
composed forest and come from one set of scripts, the fifth is the second mountain range of the ring.

| Piece | Area (x, z) | What is there |
|---|---|---|
| Timber forest (Holzwald) | −1066…−196, −905…−100 | the sawmill at its raft pond, the felled slope above it, the charcoal burners, a plantation, a windthrow |
| Border forest (Grenzforst) | −1596…−537, −1925…−900 | a hall of giants, a hollow of umbrella mushrooms, the beacon of the forest watch on the Falkenstein, boundary stones along the river |
| The Greystones | 656…2075, −1385…−10 | the eastern mountains: tilted beds of rock one behind the other, like fallen books |
| Silent Grove (Stiller Hain) | −343…1062, −1978…−1072 | the four Old Ones at the quiet brook, two root gates, the ridge above the border river, the deer hollow |
| Eastwood (Ostwald) | 506…972, −1158…−300 | a still pool below the rock wall, a rockfall, a lookout over the valley, a long valley meadow |

### Who lives here

The spruces are felled on the slope at −868 / −748, slide down to the mill and wait in the raft pond. The mill at −840 / −640
runs on a brook from the Greycrown; a flume on trestles carries its water over the Holzweg to the wheel. The waste goes to the
charcoal burners at −776 / −768, whose coal goes to Haven. The forest watch walks a round from its clearing through the hall of
giants to the gorge, and keeps dry wood on the Falkenstein. Nobody cuts, camps or shouts in the Silent Grove.

The models for this (mill, wheel, flume, slide, kilns, hut, rafts, stacks, stumps, beacon, boundary stones, footbridge) are in
`Models/FalwynRing/Holz` and are made for these places only.

### Ways

| Way | Length | From … to |
|---|---|---|
| Köhlerpfad, Uferpfad, Wackelsteinpfad, Windwurfpfad | 140, 317, 604, 303 m | side ways of the Holzweg: charcoal burners, raft pond, rocking stone, quiet clearing |
| Wachtpfad | 931 m | clearing of the forest watch to the northern rim of the gorge |
| Falkensteig | 452 m | from the Wachtpfad up to the beacon |
| Grenzpfad, Lupinenpfad, Zwillingspfad | 1.2 km, 233, 184 m | along the boundary stones and down to them |
| Kammpfad | 666 m | over the ridge south of the border river |
| Uferpfad Ost, Bachpfad | 884, 379 m | along the border river, up the quiet brook into the grove |
| Quellpfad, Talpfad, Hangsteig | 374, 770, 339 m | the valley floor from the Greystoneweg to the grove, and the link up to the Eastwood path |
| Greystones Rundweg | 1.85 km | from the Eastwood path over the high pasture and the notch at 156 m to the pass |

### The Greystones

The Greycrown in the west is a crown of spires. This range is built differently, so that a player knows from the horizon which
way is east: beds of rock that all lean the same way, with steep walls to the west and long grassy backs to the east. The summits
rise to 308 m. The Greystoneweg runs through a gap between two walls at the southern end; the open ground behind it at 931 / 52
is the plot "Greystone-Pass".

### Lessons

- **Every piece takes over the land that belonged to nobody.** The old sectors left strips of several hectares round the lake
  mountain without an owner, and no tree grew there. A piece now claims its whole field and fits its outline to its neighbours.
- **Do not raise land to meet an old step.** The rim of the old Bergsee blockout is a straight step of up to 10 m. New land that
  joined it at the same height turned it into a wall. The new land runs out flat before it, and the step is a slope now.
- **The river tool does not know about ways.** It plants trees on its banks and lays grass over them. A path that crosses a brook
  bends round the trees behind the bridge; roads and paths are painted again after the river.
- **Earth paint is pebbles on a tile of the brook bed.** Tiles that the river tool will take over get no earth away from the
  water, or a square of gravel lies in the meadow.
- **The river's own ground has no trodden earth.** `Greenvale_RiverBed` holds gravel, slabs and silt, and a path painted there
  is not to be seen. The tiles that a path crosses become `Ring_Bachbett` (`mend.py`, run after all pieces are built).
- **A path gets its height last.** Cushions of moss and rock bands were added on top of the finished path and made parts of it
  steeper than 25 %.
- **A piece that raises the land of its neighbour buries the neighbour's trees.** The gorge raised the hill of `Ring / Norden 02`
  (page 29_29) by up to 11 m and the rest of the Northwood a strip of `Ring / Quellwald 01` (page 31_30). Only the crowns of 103
  trees looked out of the ground. `test_tree_depth_data.py` fails now when a tree of map 0 stands more than 1.5 m deep. On
  2026-12-31 the 321 plants on the changed ground were moved by as much as the ground under them, in the plant pages and in the
  records of the two instances alike. Four trees of `Quellwald 01` were taken out, because the space above them belongs to a giant
  or a spruce by now. A rebuild of that sector may plant these four again.
- **Kinds of trees that share a raster have to keep away from each other.** The kinds of a wood are drawn from the same
  candidate points, and `SelfPrune` ranks them by the seed of the point. Each kind only thins out itself, so two kinds won the
  same point: 2534 trees of map 0 stood exactly in the trunk of another one. The kit's `apart.py` now puts two nodes in front of
  every spawner of trees (`toTree`, at least 1 m to the kinds that rank before). They come last, behind the pruning, so nothing
  else moves. Who stays: giants, tall trees, the firs of Oakenshire, golden trees (few, an accent), slim trees, young growth.
  `test_tree_spacing_data.py` fails when two trees stand closer than 0.8 m.
- **Write `RingLand` only with the kit's `fullgraph.py`.** On 2026-12-31 the graph in the repository was the one of 2026-12-26:
  a script of the kit had written its base over it, without the nodes of all composed woods, fields and lakes. The world looked
  right, because plants are only grown on a rebuild; the next one would have emptied every sector it touched. The kit refuses to
  write a graph that loses nodes now, and the same test finds kinds of areas that no graph knows. A rebuild of `Turmkessel 01`
  with the restored graph gave back the living wood, tree by tree.
- **Rocks are not in the plant files.** The data test sees trees, not the stones of a site. `wald/walkcheck.py` measures every way
  against the triangles of all models beside it; it found the ledge that the Wachtpfad touched, and the client confirmed it.
- **A piece of land must not end in a wall.** The hills of the Holzwald rose right up to the edge of their pages and left a
  straight drop of 13 m next to the Greycrown's meadow; the shades of the ground ended there as well. `wald/kanten.py` finds cut
  slopes at page borders, `wald/farbnaht.py` finds colour edges. Run both after every piece. Real rock faces show up in the
  first one, too: look at each place once.
- **Building a forest section again gives its ground back as it was before the section.** The brook at the sawmill lost its river bed
  that way. Compare materials and paint with the state before and put back what is missing.
- **Look where a new path runs past an old landmark.** The first brook path led straight through one of the four Old Ones. The
  data test found it, the pictures did not.
- **World models have no simpler levels for the distance.** The walls of the Greystones brought 13 million triangles into every view
  of the eastern wood, from more than a kilometre away. `stein/leicht.py` puts a lighter model where nobody comes close: more than
  15 m from the nearest way, clearing or camp a fifth of the triangles, beyond 160 m 6 %. Same shape, material and collision. The
  Silent Grove went from 20.1 to 16.4 ms, the hollow from 20.4 to 16.7 ms (GPU, ground drawn tile by tile).

A player walked all 21 ways of the piece in the real client on 2026-12-30.

Frame times at 2560 x 1440 on 2026-12-30, Ultra with grass and fog, in ms: the lowest of one to five rounds, because other programs
disturbed some. Measured with `--merged-terrain` and one run per view (see [foliage_system.md](foliage_system.md#measuring)), so
these values are lower than those of the older tables and compare only with each other.

| View | Haven's square | sawmill | charcoal piles | rest place | forest meadow | hall of the giants | mushroom hollow | beacon hill | lake shore | Greystone Pass |
|---|---|---|---|---|---|---|---|---|---|---|
| GPU | 12.7 | 8.2 | 10.1 | 9.7 | 12.0 | 10.1 | 7.9 | 11.6 | 7.5 | 7.5 |
| CPU | 9.8 | 8.4 | 10.8 | 10.6 | 14.7 | 11.7 | 9.8 | 10.7 | 9.6 | 6.1 |

| View | Haven's square | high pasture | west wall | Silent Grove | pine stand | hollow | deer hollow | wood pond | beech hall | valley way | view over the valley |
|---|---|---|---|---|---|---|---|---|---|---|---|
| GPU | 12.7 | 6.4 | 9.0 | 11.8 | 8.6 | 11.5 | 11.0 | 11.5 | 10.5 | 11.5 | 11.9 |
| CPU | 9.8 | 5.5 | 9.6 | 11.2 | 9.5 | 11.6 | 12.4 | 9.4 | 9.9 | 12.2 | 11.1 |

What a frame takes is the higher of the two. Every view stays below Haven's square (12.7) except the forest meadow of the Holzwald: its
CPU time is 2 ms higher. The CPU looks at every group of plants there, each level of detail being a group of its own, and most of
them draw nothing (`FindVisibleObjects`, 5.7 ms). In the client on Ultra the meadow took
12.1 ms and Haven 14.1, best values of one visit on a busy machine: a hint, not a measurement.

## The torn meadow

The first piece of the Silvergrove (pages 34 and 35 / 34 and 35, x 1072…1768, z 1070…1838). It replaces the first Torn Ground and
its Plumb Field: islands of a kit over a round pit.

A spell of the academy tore a meadow with its spring out of the ground. The meadow hangs almost 40 m above the rim, the spring
still runs, and its water falls 55 m into the crater and has filled a lake. The brook that the spring once fed is dry: its bed of
pebbles runs on under a small stone bridge that nobody needs any more. The academy measures from the rim how the pieces still
move (plumb lines, survey table, shelter).

| What | Where |
|---|---|
| Lake in the crater | level 6 m, bottom −5.5 m; the Abstieg leads down to its shore |
| Hanging meadow with spring, trees and one half of a field wall | 1350 / 1552, the other half of the wall stands on the rim |
| Birch hall | 1250 / 1424, white trunks around a giant birch |
| Silberwand | the range north of the wood: level steps of stone, up to 90 m above the meadow |
| Plot "Brückenwiese" | 1552 / 1712, level and free of trees, for a later place |

Ways: Silber Krater (joins the old crater path at both ends), Rundweg round the crater, Abstieg to the lake, Ostwiese to the plot,
Wandpfad along the foot of the Silberwand.

### How it is built

- **The rim is a model that carries on the ground.** `Rim_*` follow the edge of the hole, take heights and shades from the terrain and
  use its own material (`Ring_Silber_Rand`), `Rim_Grass_*` stand over the seam. Build them again after every change to the land.
- **The three ranges of the ring differ on purpose**: Greycrown = spires, Greystones = tilted beds, Silberwand = level steps.
- **The land and its shades run out before a page that belongs to a neighbour.** The range ends in a slope over the last 90 m
  before z 1067, the shades of the ground over 46 m.
- **A road from outside keeps its parts outside.** The control of the old crater path is split where the new way joins it. Two
  controls on top of each other painted two trails, and one of them ran over the edge of the crater.

Frame times at 2560 x 1440 on 2026-12-31, Ultra with grass and fog, in ms (median of 3 to 4 rounds, `--merged-terrain`, one run per
view). The last three views show rebuilt cliffs.

| View | Haven's square | survey place | birch hall | dry brook | Silberwand | stone bridge | gate in the west | gorge waterfall | Greystones from above | gorge floor |
|---|---|---|---|---|---|---|---|---|---|---|
| GPU | 12.2 | 8.0 | 8.0 | 8.1 | 6.2 | 8.4 | 8.4 | 7.9 | 6.8 | 10.0 |
| CPU | 8.9 | 7.5 | 4.8 | 6.7 | 6.1 | 5.7 | 6.9 | 7.3 | 3.7 | 8.2 |

A player walked all five ways in the real client on 2026-12-31 without getting stuck, and after the cliffs were rebuilt also the gorge,
the passage behind its waterfall, the Graukrone Steig and the round way of the Greystones.

## The rest of the Silvergrove

Two composed pieces, built with the scripts of the Northwood, between the king's road, the crater and the fields in the south. The
Silver Road leads through both.

| Piece | Area (x, z) | What is there |
|---|---|---|
| Star academy | 342…1072, 1250…2020 | gate, court, hall, two houses and the bent tower on a terrace, lane of birches from the Oststraße, round pond |
| Silver Road (Silberweg) | 376…1964, 1780…2626 | Vale's farm with three orchards and a lake, the garden of nets, the toll castle, the warm spring with its white basins, the brook between them |

The Silberwand goes on to the east and west of the torn meadow; the king's road passes it through a gate of rock.

### Who lives here

The masters who study the fallen star built where the lane from the king's road meets the Silver Road. Everything they hung or
built plumb leans to the east since then: the tower, the armillary in the court, the bob at the turning. Orren Vale grows apples
for them. On the slope closest to the crater the apples fall upwards, so his people stretch nets over the trees and pick the
harvest from below. He pays his toll at the castle in cider. Behind the castle a warm spring leaves stone wherever its water runs
and has built a stair of 89 basins; from the castle pond the Silver Brook runs 800 m through its valley into the farm's lake.
Nobody is there yet: doors are closed, lamps are lit, crates are half full.

| Place | Where | For later |
|---|---|---|
| Academy | 951 / 1700, terrace at 30 m | teachers, quests about the star |
| Vale's farm | 526 / 2320, yard at 9.9 m | first inn of the south, supplies |
| Garden of nets | 1130 / 1962 | |
| Toll castle | 1562 / 2354, yard at 40.5 m | garrison; the Silver Road passes its west and south gate |
| Warm spring | 1758 / 2402, 56 m | lookout over castle and wood |

Ways: Gutsweg, Bachpfad along the brook, Gartenweg to the young orchard, Netzpfad, Burgpfad from the torn meadow, Quellpfad to the
spring; at the academy the Akademieweg from the king's road, Hof, Nordpfad to the crater and Perlpfad to the pond. The Kammweg climbs
the Silberwand to a lookout (1445 / 1253, 84 m) over the crater, the floating meadow and the academy.

### How it is built

- **Orchards are a control** (`OrchardRow`, an open spline): a tree every 6.4 m, now and then a young one, windfall and daisies below.
- **The basins are one model in place** (`Zoll_Sinter_*`, origin at the spring, heights as in the world). The ground goes down below
  every pool, a sheet of stone covers it and dips into the grass along its rim. Build the model again after every change to the land.
- **Water templates carry their trees.** `SilverBrook` and `SilverPond` are Saw Brook and Raft Pond with birches on the bank.
- **The road tool puts its own ground (`Oakenshire_Trail`) under a road.** Our moss is brown earth there, which draws a straight edge at
  the next tile. The tiles get the ground of the piece back as the last step of a build; what is painted stays.
- **After a build of the Silver Road piece** these steps follow, in this order: `wald/strasse.py` for the pieces `akad`, `silber` and
  `weg`, then `wald/nachzug.py`. The last one closes what the pieces leave open at their borders: gaps in painted ways, plants that
  stand on a way, the grade of the Kammweg, the way of the road through the castle, and the bridge heads.
- **Old and young apple trees came from two different noises**, so 55 young ones stood in the trunk of an old one. The kit's `apart.py`
  knows apple trees now; the young ones were taken out (`wald/doppelt.py`). The hill at the Akademieweg had buried 15 old trees up to
  their crowns; they are gone, because the birches of the hill are composed without them (`wald/tief.py`). Run
  `test_tree_spacing_data.py` and `test_tree_depth_data.py` after every piece, not only the tests of the ring.
- **Bridge heads.** A river template lays its banks lower than the land it was drawn on, so a bridge set on the old land ends in the
  air, up to 1.7 m above the way. The ground rises to both ends of the deck over 16 m. Look at both ends of every bridge from the
  way; no test sees this.
- **Roofs need an underside.** Seen from the court, a cone of shingles without one shows the sky through the roof.
- **Building a model again drops its baked collision.** The gate of the academy could be walked through until `--rebake-collision` ran
  again; `tools/tests/test_mesh_collision_baked.py` finds such models.
- **A pond template brings its own bed** (`Greenvale_RiverBed`), whose trodden layer is dark mud. The Bachpfad along the farm's lake
  turned black at the edge of a tile. `wald/strasse.py` gives these tiles the ground of the piece as well.
- **The zone ends behind the piece, not in it.** The border to Silvermere (zone 21) ran right behind the castle, so the spring lay in
  the dull light of the neighbour. The Silvergrove (34) now reaches to the end of the composed land (`wald/zone_sued.py`).

## The Dragon's Rest

The sample piece of the Leeward Heath (pages 33 and 34 / 32 and 33, x 982…1468, z 494…918). It replaces the first Dragon of the
Heath and its Rib Forge: a few bones on flat ground.

A dragon fell out of the sky here. It came from the east, tore a furrow of 450 m into the heath, and the earth piled up before its
skull. The Oststraße takes the furrow because no wind blows in it. That explains the rest: it is green only where the wind does not
come (the floor, the shore of the lake); on the heights grow gold grass, heather and pines that all bend to the east.

| What | Where |
|---|---|
| Dragon, about 230 m from the skull to the tip of the tail, the road runs between its ribs | 1095…1322 / 690 |
| Rib Forge, closed by a cloth between two ribs | 1154 / 682 |
| Dragon lake, torn by the claw | 1184 / 748, level 26.1 m, 7.5 m deep |
| Finger bones of the broken wing on the northern crest, seen from far away | 1190 / 604 |
| The other wing in the heather of the southern heath | 1150 / 864 |
| Mushroom stones, worn by the wind | 1306 / 572 |
| Grove of old pines in the lee of the southern bank | 1306 / 786 |

Ways: Heide Fluegelsteig over the northern crest to the wing, Heide Seeweg round the lake, Heide Hainweg from there to the grove. All
start and end at the road.

### The dig

The bones did not always lie open. Over the centuries the earth slid back into the furrow until only the spine, the ribs and the wing
stood out of the ground. Then people began to dig the dragon free, and they are not finished:

| What | Where |
|---|---|
| Large pit round the skull, goes on along the southern ribs, 1.75 m deep, three ramps | 1071…1206 / 694…731 |
| Two smaller pits round the northern ribs; the bay of the smith between them stays as it was | 1116…1138 / 676 and 1166…1207 / 674 |
| Trench along the tail with boards against the bank and a tripod that lifts one vertebra after the other | 1247…1308 / 697…710 |
| The end of the tail still sticks in the ground; pegs and strings mark the next stretch | 1302…1322 / 701 |
| Spoil heaps where barrows can reach them, table with drawings and two cleaned bones beside the road | five heaps, 1108 / 683 |

The king's road was not allowed to be interrupted. It runs through the middle at its old height, the pits lie to its left and right.

`heide/grabung.py` holds the shape of the pits. The terrain is lowered (`delta`), but its grid of 4 m cannot show a cut edge, so each pit
gets one mesh along its outline (`Dig_Rim_*`): thrown-up earth outside, the cut with turf, loam, pebbles and clay inside. It collides as
it looks. The skeleton follows the new ground by itself because every bone asks for the height below it. Bare earth needs one ground
material: tiles of the trail and of the lake's bed in the dig became ground of the heath, otherwise straight seams appear.

The user found the first version broken: the banks were darker than the ground and ended like a cut brick. Now the tint of the two
materials (`GT` in `heide/altholz.py`) is measured against the terrain in a picture from above, a bank gets narrower and lower over
its last 7.5 m until it ends in a point, and planks lie only where a ramp is straight enough for both ends to touch.

### How it is built

- **Wind is a rule, not a decoration.** Gold or green, heather or meadow follow from the distance to the edge of the furrow. No plant
  stands upright on the heights.
- **Walls come out of the land.** 100 pieces of rock, their tops end at the height of the land behind them and take its gold
  ground. Narrow pieces close what the large ones leave open. A piece whose front the slope would cover moves
  forward until it stands free (`covered()`), one that comes within 2.7 m of a way moves along the wall or shrinks.
- **The high grass takes its colour from the ground below it.** `Gold_*` uses the grass shader of the engine, so the blades need their
  height in the alpha of the vertex colour. Without it whole clumps turn grey or black. They cast no shadow.
- **The ground belongs to the whole region.** `Ring_Windschatten` got gold grass, ochre earth and rock. Ways outside the piece had
  tiles with the brown ground of the trails, which now stood out as squares; they took the ground of the heath. Growing the ways again
  brings the old tiles back, so `heide/wege.py` and `heide/ufer.py` run after it.
- **New kinds of trees go to the end of the order in `RingLand`**, so nothing that stands already moves.

Frame times at 2560 x 1440 on 2027-01-01, Ultra with fog, in ms (median of 3 rounds, all views in turns). Another game client ran on the
same graphics card and took 30 to 45 % of it, so compare only within the table. The garden of nets in the Silvergrove is the measure: it
took 9.9 ms on a free machine when Haven took 13.0.

| View | garden of nets | northern heath | claw lake | crest | road before the skull |
|---|---|---|---|---|---|
| GPU | 17.0 | 16.5 | 13.7 | 14.0 | 11.3 |
| CPU | 18.3 | 20.1 | 16.9 | 17.3 | 13.0 |

The northern heath draws 9.6 million triangles, more than any other view measured so far. Most of its plants are high
grass: thin out `Gold_*` first if something has to be saved there.

A player walked the three ways and the Oststraße from z 1194 to x 1414 in the real client on 2027-01-01 without getting stuck.

## The rest of the Leeward Heath

The whole region round the Dragon's Rest (pages 33…36 / 31…34, x 642…2462, z −112…1306), built on 2027-01-01 from one plan
(`wald_rest`). It replaces the blockout: trees in even rows on flat ground and four empty circles.

The wind comes from the west, and it made the land. Beds of rock stand up like fallen books: a wall to the west, a long slope of grass
to the east. One gate is blown through the longest of them. What people left tells how the dragon fell: it came from the east, melted the
fortress on its rock, was hit by the great bolt-throwers on the field before the gate and came down half a mile further west in the
furrow.

**Green in the west, golden in the east.** Oakenshire and the plains lie on both sides of this region, so it changes from one to the
other: west of about x 1250 the ground is green and oaks stand in groves, with gold grass only in small patches; then the gold takes over and
the bent pines remain. `heide/gruen.py` holds this rule for the ground and the groves (control `HeathGrove`), both pieces ask it. The
oaks have their own models (`heide/eichen.py`: `Oak_Grove_01`…`03`, `Oak_Young_01`/`02`, 2,600 triangles): the first try used the two
trees of Oakenshire, and the smaller one of them (`Tree_01`) shows the sky through its crown from far away. The first version was golden everywhere; the user found that it did not fit Falwyn.

| What | Where |
|---|---|
| Eastern range, two ridges with a pass for the king's road between them | x 2190, z −60…480, peak 166 m; x 1936…2106, z 752…1222, peak 150 m |
| Iron ridge, border to the Eastwood | x 710…776, z 140…1016, 95 m |
| Wind Wall with the Wind Gate | x 1640…1676, z 20…596; gate at 1655 / 331 |
| Burnt fortress on the edge of its rock, upper and lower ward | 2010 / 124 (105 m) and 2070 / 142 (88 m) |
| Old battlefield: three bolt-throwers, all aimed at the same piece of sky, and the stone for the fallen | 1556 / 384 |
| Barrows, heads to the west | 1571 / 220 |
| Riders' post: house, stable, pasture, lookout on the bank | 1586 / 948, pasture 1660 / 944, lookout 1572 / 848 |
| Iron mine in the back of the ridge, wind smelters on its crest | 884 / 640 and 752 / 640 |
| House on the Greystone Pass, cairns with poles along the way | 938 / 54 |
| Crooked pine that the wind has laid over the way | 1206 / 174 |
| Needles, worn to blades by the wind | 1768…1826 / 646…722 |

### Ways

| Way | From | To |
|---|---|---|
| Windheide Torweg | Oststraße 1473 / 709 | through the battlefield and the gate to the foot of the fortress |
| Windheide Burgweg | Torweg 2022 / 374 | round the back of the rock into both wards |
| Windheide Grenzweg | Burgweg 2096 / 320 | Oststraße 2149 / 659 |
| Windheide Heideweg | pass road 902 / 104 | below the crooked pine to the battlefield |
| Windheide Gräberpfad | Heideweg 1526 / 282 | barrows |
| Windheide Mittelweg | wing of the dragon 1226 / 598 | Heideweg 1262 / 206 |
| Windheide Passpfad | pass road 902 / 104 | Greystones, past the house on the pass |
| Windheide Erzweg | pass road 947 / 640 | mine and smelters |
| Windheide Postenweg, Hofweg | Oststraße 1502 / 713 | riders' post and on to the Silver Wall 1326 / 1041 |

### How it is built

- **The finished sample piece stays as it is.** A plan names finished neighbours that have no outline of their own (`THEIRS` in
  `wald_rest`). Without it the rest levelled the furrow again, filled the pits and painted grass over the road; `heide/gleich.py`
  compares both states.
- **Tilted beds.** The land is a sum of beds: a line of points with heights, a wall towards the west, a slope of grass towards the east.
  High ranges are two or three beds behind each other. Three large faces (`Wind_Wall_06…08`, 24 to 42 m high) stand where a step is
  higher than 15 m; rows of small walls in front of a high mountain looked like stacked bricks from afar. Every wall is seated by its
  foot and its back: no edge shows from above, and beside a way it is pulled forward until no earth looks through the stone.
- **No wall hangs, no wall sticks out.** Three rules after the seating (`heide/walls.py`): a wall whose lowest stone stands over falling
  ground at one flank turns, moves or reaches deeper (`rest`); a wall that is wider than the face it covers, so that one end stands free
  and shows its flat side, moves into the slope or gives way to a narrower stone of the same height (`trim`); what that uncovers is closed
  like every other gap. `heide/luft.py` and `heide/frei.py` list what is left.
- **Level ground that people made** (wards, yards, the floor of the smelters) has a fixed height, and no rock may stand higher than it.
  Where a ward is higher than its surroundings, it gets a face of rock like a bed. The rooms, ways and banks that are laid later can tilt
  such a yard again, so the yards with buildings, rails or carts (`YARDS`) are levelled once more at the very end. `heide/schwebt.py`
  lists every model set by hand whose foot does not stand on the ground.
- **Walls of a castle step back from the brink** until their whole foot finds ground, up to 9 m into their ward.
- **Gold and green.** Gold grass grows where the wind blows, green grass in the lee of the rock; the ground below has the same colour.
- **Borders.** `heide/saum.py` runs after the land: on both sides of the border to the Nordwald and the Silver Grove it puts the shade of
  the cushions, the shade of the wood and its moss into the rim where both pieces had faded out. `RIM` lets the heath's own relief run up to
  its border. The bank in the north, 5 m high and straight for 1200 m, steps forward and back now (`heide/boeschung.py`: the ground is
  taken from up to 20 m beside; the neighbour's plants and their records go up and down with it). Two causes of golden squares: tiles that
  carried `Ring_Windschatten` since the blockout kept the paint of its old second layer (`old2` in `wald/land.py` takes it away), and
  `heide/wege.py` gave way tiles of a neighbour the ground of the heath (they now get the neighbour's). The gold itself begins in
  bays between 0 and 130 m behind the two borders (`inland` in `heide/gruen.py`). Gold on a tile with the ground of a brook
  (`Ring_Bachbett`) is dark rock: `heide/ufer.py` keeps the two apart at the lake.
- **Cutting a neighbour's area grows the whole neighbour again.** The generator `Ring / Silberhain 02` lost a strip to the heath and planted
  the finished Silvergrove anew: birches stood on a path and on a viewpoint that had been cleared by hand. `heide/silber.py` brings the
  committed plants back inside the area that is left, in the pages and in the record. Compare the plants of a neighbour with the committed
  state after every cut.
- **Stone is warm.** Field stones, cairns and hearths of the heath use `Ring_Heide_Forge`, the warm shade of its rock. The pale grey stones of
  the other regions stood out like chalk. They lie in uneven heaps where they have a job, not in a row along a wall.
- **Old wood is grey.** The war machines are made of the farms' timber without its red (`Ring_Heide_AltTimber`): a battlefield of
  long ago does not look freshly built. Houses that are lived in keep the warm wood.
- **The mine** is a yard cut into the back of the ridge. Its mouth lies out of the wind; the smelters stand on the crest with their
  mouths to the west, because the wind is their bellows. The red ground is ore.
- **A way and the yard it enters share one height.** The grade of a way is set by pins (`TRAILS`). A pin one metre too high beside the mine
  left a cone of earth in front of its rocks, although every check was green: no check measures ground that hides the foot of a wall. Look
  at the yard from the height of a player after every change to its way.
- **Corners of earth over a rock** are cut off one by one (`NOSES` in `wald_rest`). Beside the gate a spike of grass looked over the wall.

## The ground of the old core

Briarwatch and Oakenshire were built before the ring and had flat, evenly textured ground. Their ground gets the ring's: cushions
of light and dark grass with slight rises, moss under the trees, trodden earth in the yards. The first piece (2027-01-01, the land
between the river bridge and Briarwatch) was approved on 2027-01-02 and then rolled out over everything between the Falwyn River and
the ring: 322 ha on the pages 31_29 to 33_35, from the Oststraße in the north to the Seenland in the south, Oakenshire, the abbey and
the shore of the lake included. The land west of the river (Haven Road, Haven's foreland) is not part of it.

The area is full of gameplay, so the generator asks first what stands where: models, every part of a world model, spawns, the way
points between them, quest objects and trigger volumes. Below each of them, and around it, the height stays exactly as it was.
Between them the ground moves by up to 5 m in the widest meadows and mostly less than 1 m elsewhere, and the plants there move with it.
No model, spawn or quest was touched. The walls around Oakenshire and the land around the mountain lake (north of z −500) keep every
height: ledges, updrafts and glide lines are measured for them.

- `Falwyn_Kernland.hmi` is the ground: meadow, churned earth, moss, worn trail. Slopes up to about 38 degrees stay green, where the old
  ground turned into grey haze. `Falwyn_Kernland_Teich.hmi` is the bed of the pond in the same manner.
- **Plants have a lowest height.** The grounds of the ring let grass grow down to −0.2 m only, which keeps it out of lakes and rivers.
  The new hollows lie deeper and were bald on 17 ha until `Falwyn_Kernland` lost that limit. Tiles with water have the ground of the
  pond instead. No measurement of heights finds this; the walk in the client did.
- Real rocks keep their stone: the tiles below them have the same ground as `…_Fels.hmi`, which shows rock from the same slope on as the
  old core and with the same stone (`Cliff_02`), and no grass grows out of it. Every tile a rock touches gets it, or the rock ends in a
  straight line at the border of a tile.
- **The ring keeps what it has.** Where its pattern begins is read from the vertex colours; the new one ends over the same 30 m, so
  no seam shows. Flat ground of the ring that was laid there but never composed became `Falwyn_Kernland` too.
- **Oakenshire is the measure, so it gets half.** Full strength made its wood dark and blotched. In closed woods the moss keeps gaps,
  is lifted and warmed: it is darker and colder than the grass it replaces, and the shade swallows the rest.
- **Lighter and darker, not darker.** Grooves, moss and hollows all darken, and together they took 11 % of the light; in a wide groove a
  player stood on ground that was a third darker than before, and saw a dark place, not a pattern. The dark side of the pattern is
  softened by a third and the ground evened over 80 m, so it is on average as bright as the old one (vertex colour 137 against 136).
  Only the first piece stays as it was approved.
- **Moss carries as much grass as the meadow.** With half of it, as in the ring's own old wood, the user missed the foliage below the
  trees at once. The grass now stands as densely as before (93 to 105 % of the old one, counted from paint and ground material), the
  flowers at 80 to 90 %.
- **Wide meadows need quiet parts.** One strength everywhere looks like a giraffe from above: strength changes over about 120 m, and
  long waves of 2 to 3 m run below the cushions.
- A trunk on a steep slope ends in a flat cut that stands free on the lower side. 85 old trees were put up to 1.3 m deeper.
- Three steep backs got a steeper flank, a flatter crest and foot. Small steep spots in the meadow were smoothed until they are green.
- The outline of the new ground is a polygon with straight sides. A smooth curve through corners 200 m apart swung out beyond the
  pages that were painted and left a seam in the colour there. Compare colour, height and paint along every page border after a build.
- The importer lays paint entries one over the other. A lower layer stays whole below the later ones, or grass shows through: the
  road became thin and green that way.
- Check after every build: the height below everything that stands there, every plant against the ground, doubles, and the way from
  the square of Briarwatch to every spawn and quest object on the old and on the new navigation (`nav_query`). Of 892 places all stand
  on walkable ground and the same ones are reachable as before, over ways between 8 % shorter and 6 % longer. One deer north-east of
  Oakenshire is only found from its side: the search gives up at about 680 m, the way itself is there.

## Cliffs

All rock walls of the ring (Greycrown, Misty Gorge, Greystones, Silberwand, crater) were built again on 2026-12-31, because they were
open at the back and their textures looked cut up. How it should look is in the
[art direction](world/art-direction.md); this is how it is made:

- Every wall is closed: face, shoulder, flank, back. Shoulder and flank carry the green of the meadow as a second model
  (`Green_*`). The back must stay below the ground, also where a ridge is thin: such a wall is turned, sunk or left out.
- The face has a few large, upright texture islands. The painted stone `Ring_Fels` lies over it in world space
  (`Dreamscape_Rock`, detail texture), at the same size as the cliff layer of the terrain (`Ring_Berg`, `Ring_Silber` and the others).
- `bias_blend` of a terrain material says from which slope on its stone shows. Too high a value paints pale stripes on
  slopes of 50 to 60 degrees; 6.0 to 6.4 keeps them green.
- The lighter models (`_Light`, `_Far`) must keep the edges of the texture islands. The simplifier for plants welds them, and
  green and smeared patches appear on the rock at a distance.
- A rock mesh with new collision changes the navigation of every page it stands on.

## Frame times

GPU time in ms, measured on 2026-12-26 with `mmo_edit --capture-view … --frames 90` at 2560x1440 on an RTX 2080 Ti: the median
of 3 rounds, by day (time 0.45). High has `--plant-distance 600`. Haven is the measure: no place of the ring may cost more.

| View | Ultra | High |
|---|---|---|
| Haven, from the north (not part of the ring) | 14.8 | 13.2 |
| Nordstraße, first wood | 14.2 | 12.8 |
| The Willow Mother | 13.9 | 13.0 |
| The Root Gate | 13.9 | 11.9 |
| Its bells, from close by | 13.3 | 11.2 |
| Jetty at the willow | 13.2 | 11.9 |
| The crater | 12.4 | 11.1 |
| The Silent Grove | 11.6 | 10.6 |
| Windmill hill | 10.8 | 10.0 |
| The Meres | 10.7 | 10.0 |
| The Dragon's Rest | 10.6 | 10.4 |
| The Wind Gate | 9.8 | 9.6 |
| The Misty Gorge | 8.8 | 8.6 |
| Border in the north | 8.5 | 8.7 |
| The Sleeper | 8.1 | 8.3 |

The forest lake, measured the same way on 2026-12-27 (that day Haven itself took longer, so compare only within the table):

| View | Ultra | High |
|---|---|---|
| Haven, from the north | 17.5 | 16.8 |
| Forest lake, from the western shore | 14.9 | 13.5 |
| Stille Halle | 14.8 | 12.4 |
| Fork of the ways | 14.7 | 13.2 |
| Rock with a view | 12.5 | 11.1 |
| Forest lake, from the road | 12.2 | 12.1 |
| Gravel shore in the north | 12.1 | 12.4 |

The spring wood on 2026-12-27, Ultra without grass and fog, another game was running, so compare only within the table:

| View | GPU |
|---|---|
| Haven, from the north | 13.8 |
| Pool below the waterfall | 16.2 |
| View to the Needle | 16.2 |
| Old hollow | 16.3 |
| Spring clearing | 16.9 |
| Brook at the road | 19.1 |
| High wood | 19.5 |

These views cost more than Haven, against the rule above. They cost still more before the piece was built (34 instead of 43
million triangles in the high wood), because all of them look east: behind the mountain lie 2 to 3 km of wood with 11,000 old
spruces, which are drawn although the mountain hides them. Give what stands behind the mountain a simpler far level, or do not
draw it, before you add anything there. `--capture-view` counts the triangles, they do not depend on what else is running.

The mountain path on 2026-12-27, Ultra with grass and fog, nothing else running (median of 3 rounds of 60 frames):

| View | Before | Now |
|---|---|---|
| Haven, from the north | | 16.8 |
| First and third leg of the climb, high meadow | | 13.3 to 13.8 |
| Hall behind the crater, wall at the second bridge | | 14.5 and 16.4 |
| Pulpit | | 17.5 |
| In front of the first bridge | 13.9 | 14.9 |
| In front of the second bridge | 14.6 | 15.2 |
| Third leg, looking east | 15.5 | 17.3 |
| Eastern shoulder | 16.5 | 17.8 |
| Foot of the mountain, at the road | 15.9 | 18.7 |
| East of the foot, looking up the mountain | 19.5 | 22.0 |

Five of these views cost more than Haven. The two at the foot look through the whole mountain at the old wood behind it, which was
the larger part before, too: 12.5 of 13.6 and 14.1 of 15.2 million triangles. The client on real servers showed 72 to 179 frames a
second on all ways of the mountain and the lake, mostly 110 to 140.

The Grainlands on 2026-12-29, Ultra with grass and fog (median of 3 rounds of 60 frames):

| View | GPU |
|---|---|
| Haven, from the north | 19.4 |
| Crossroads | 9.2 |
| Threshing floor | 9.6 |
| Mill way, looking up at the mill | 9.0 |
| Terraces | 9.4 |
| Bank of the brook, looking up the hill | 11.1 |

Half of Haven, because there is no wood in the distance. The CPU needed 10 to 13 ms there against 19 in Haven.

The rest of the region on the same day (Haven 18.2 in this run):

| View | GPU | CPU |
|---|---|---|
| Viewpoint at the lone oak, towards Haven | 10.5 | 12.1 |
| Fields in the south, from above | 10.3 | 13.4 |
| Border guard, before the gate | 8.7 | 10.0 |
| Farm | 8.6 | 11.9 |
| Deserted farm | 8.6 | 10.2 |
| Flax farm | 8.3 | 10.9 |
| Straw king | 6.9 | 9.0 |
| Drill ground of the border guard | 6.8 | 8.4 |
| Shepherd | 6.8 | 7.7 |

A walk with collision and real servers along the 17 ways and across the fields (16 minutes, 7.8 km) arrived everywhere. The only
stop was a young tree off the ways, on a line right through the old fields. 59 frames took longer than 33 ms; most of them
come from pages and plants being loaded at 11 m/s, one and a half times the speed of a running player.

The most expensive part is the wood in the distance: the G-buffer and the last shadow cascade draw 7 to 17 million triangles
there. Before you make a wood denser, give its trees a far level (`_LOD3`) or a simpler one.

The rest of the Silvergrove on 2026-12-31, Ultra with grass and fog (median of 2 rounds, milliseconds):

| View | GPU | CPU |
|---|---|---|
| Haven, from the north | 13.0 | 10.4 |
| Orchard, looking along the rows | 9.9 | 10.2 |
| Castle court | 9.8 | 8.5 |
| Birch lane to the academy | 9.7 | 9.3 |
| Basins, from above | 9.2 | 6.1 |
| Academy court | 9.0 | 9.6 |
| Academy gate | 8.9 | 9.6 |
| Valley of the brook | 8.7 | 6.7 |
| Academy across the meadow | 8.6 | 8.9 |
| Garden of nets | 8.3 | 8.1 |
| Vale's farm | 8.1 | 8.5 |
| Castle and wood, from above | 7.4 | 5.1 |
| Castle, from the rest | 6.9 | 5.3 |
| Basins, from the pond | 6.6 | 3.5 |

The rest of the Leeward Heath on 2027-01-01, the same settings on a free machine (median of 3 rounds). The garden of nets took 10.1 and
9.1 ms in this run, so the heath stays below Haven everywhere:

| View | GPU | CPU |
|---|---|---|
| Mine yard, from the way | 11.0 | 5.7 |
| Western edge beside Oakenshire, towards the iron ridge | 11.0 | 7.7 |
| Foot of the eastern range | 8.7 | 4.4 |
| Fortress, from the way below | 8.1 | 3.3 |
| Wind Gate, from the battlefield | 6.9 | 5.5 |
| Riders' post | 6.7 | 5.1 |
| Eastern plain, towards the fortress | 6.5 | 3.0 |
| Oststraße at the eastern border | 6.2 | 3.4 |

The ground between the river bridge and Briarwatch on 2027-01-02, the same settings (two to three rounds per view). The garden of nets
took 10.1 and 9.0 ms in this run:

| View | GPU | CPU |
|---|---|---|
| Briarwatch, from the meadow | 9.1 | 6.8 |
| Rocks above the meadow | 7.1 to 9.1 | 6.7 |
| Whole piece, from 40 m above the ground | 7.7 | 7.5 |

The whole rolled-out ground later that day, old and new in turn (new, old, new, old, two rounds each, median), because other programs
shared the machine. The new ground with its full grass costs nothing that can be measured:

| View | GPU before | GPU now | CPU before | CPU now |
|---|---|---|---|---|
| Oakenshire, from the west | 9.6 | 9.4 | 7.1 | 6.9 |
| Oakenshire, second view | 10.4 | 10.4 | 8.8 | 8.8 |
| East side | 7.0 | 7.6 | 5.4 | 5.8 |
| Southern wood | 7.0 | 7.4 | 8.8 | 8.9 |
| Haven's garden of nets, unchanged, for comparison | 10.1 | 9.8 | 9.6 | 10.5 |

The GPU timer gave a value in one of four rounds only for the southern wood.

Three more views between the bridge and the village took 7.0 to 7.8 ms on the CPU. Their GPU timer jumped between rounds and gave
impossible values (below 0.2 ms) in some, so they have no GPU time here; the highest reading was 9.4 ms. The old ground was not
measured before the change.

## Test rides

On 2026-12-26 a scripted client rode along the ways with collision and real servers: the six main roads (14.6 km), the 14
smaller ways and all bridges in both directions. Every ride arrived, none got stuck. The first ride fell through the new
bridges, which had no collision yet; no other check had noticed. On the 14.6 km of main roads 41 frames took longer than
33 ms, the longest 106 ms on the old land of the Greystoneweg. They come from pages and plants being loaded and from the
sounds of water, which the client loads whole on the main thread everywhere in the world, not only here.

On 2026-12-31 the scripted client walked the 14 ways of the rest of the Silvergrove at 5.5 m/s, a little over 6 km: the Silver Road
east of the king's road through the castle, the ways of the farm, the castle and the spring, those of the academy, the Kammweg and
the Bachpfad. All arrived, none got stuck, both new bridges carry. About 40 frames took longer than 33 ms, all of them below 80 ms and
all from pages and plants being loaded. The walk showed what no picture had: the dull light at the spring and the black way at the lake.

On 2027-01-01 it ran along the ten ways of the rest of the Leeward Heath and the Oststraße from the riders' post to the eastern plains at
8 m/s, 6.2 km. All arrived. Where the Oststraße leaves the king's road it missed a point at the sharp bend and ran one round before it went
on; nothing stood in its way. 39 frames took longer than 33 ms while it ran, the longest 98 ms, all from pages and plants being loaded.

On 2027-01-02 it ran over the new ground at Briarwatch: along the road from the river bridge, over the backs and across the meadow,
1.7 km. All three ways arrived. The client's log showed what no picture had: the ground material named two plants by a wrong path, so
ferns and ground cover were missing. They are in now, and `tools/tests/test_terrain_pages_data.py` checks such paths.

Later that day it ran over the whole rolled-out ground at 11 m/s, 4.7 km on three ways: from Briarwatch through Oakenshire and its boar field
to Grimtusk; across the northern meadow and down the land between Oakenshire and the heath; from Briarwatch round the lake to the
southern woods. All arrived. Three times it ran into a tree and went on after a jump. This walk found the bald hollows and, on the minimap in
the corner, the dark squares of five pages. It passed the steps of the inn only after its own route was moved off the railing.

## Cost for the world server

Private memory of one instance of map 0, measured on 2026-12-26 with `game_server_tests "[.world_memory_benchmark]"`
(Release, Windows):

| Data | Memory |
|---|---|
| Before the ring | 426 MB |
| With the ring | 492 MB |

Of the 66 MB, 51 are navigation. Most of that lies in the pages with woods, where every trunk is an obstacle: 1.2 to
1.9 MB a page, against 0.1 MB for an open one. The design allows 60 MB before the world server has to load navigation on
demand (stage 2 of the [memory plan](superpowers/plans/2026-12-24-world-node-memory.md)). Before you add another wood,
give the thin trees no collision.
