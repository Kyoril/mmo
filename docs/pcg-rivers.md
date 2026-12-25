# PCG rivers: authoring guide

How to draw rivers that fork and join, and how to make new kinds of river. Design decisions:
[the river network design](superpowers/specs/2026-12-25-pcg-river-network-design.md).

![Where the brook joins the Greenvale river](superpowers/specs/2026-12-25-pcg-river-network.jpg)

A river is drawn like a road: a line with a template. The template says which stretches the river has (pool, riffle,
weed bed, boulder garden, ...), and the seed lays them along the course. All rivers of one graph instance are solved
together, so they may touch.

The sample is on map 0 around (-380, 4600) in Greenvale Forest: a river with an island, a fork to a second mouth and
two brooks that join it.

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

Two templates exist: `ForestRiver` (half width 6 to 14 m) and `StonyBrook` (3 to 5 m).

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
- A river that ends in a lake or in the sea takes over that water's level and leaves its water alone.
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
| Ground | `silt`, `bedTexture` | Silt is painted over the bed texture in patches |
| Things | `scatter`, `section` | Meshes by rule; a `.hsec` section for hand-built pieces |

A **scatter rule** places meshes by water depth (`depth`) and distance from the waterline (`shore`, negative = on the
bank). The ones that need explaining:

- `cover`: water that must stay above the top of the mesh. A rock that would come too close to the surface is made
  smaller or left out. A negative value lets it stand out of the water by that much (reeds, lilies, shore stones).
- `fitDepth`: scales a plant to a share of the local depth, so pondweed almost reaches the surface everywhere. The
  mesh should be about 1 m tall.
- `height` of a mesh: its height above the pivot at scale 1. `cover` and `fitDepth` depend on it.
- `align` 1 turns +Z of the mesh downstream, so grass lies in the current.
- `clump` leaves that share of the area empty and lets the rest grow in patches. A bed looks grown with 0.4 to 0.7.
- Rules run in order and keep `spacing` from what is there already: large things first.
- `foliage` on: drawn in batches, no collision. Off: map entities, which can collide. Use entities for boulders and
  logs only.

## Ground and water materials

A terrain tile (33.3 m) has one material with four paint layers. Tiles the river touches change to the template's
`tileMaterial`, which must have the template's bed, silt and shore textures as layers. `Greenvale_RiverBed.hmi` is the
Greenvale ground with the river bed in place of the layer the ground does not use there. **For another landscape make
an instance of its own ground material** and set it in a copy of the template, or the tiles along the river stand out.

A tile also has one water type. Where a river meets the sea, the tiles that hold sea water keep it.

`Water_River_Clear.hmi` is the river water with a longer view into the depth. The bed is only worth its work in clear
water.

## After building

- Bake what depends on the ground: `--bake-terrain-lod`, `--bake-minimaps`, `--bake-worldmap` and the nav mesh.
- Rebuild after changing a template: rivers keep the state of their last build.
- Deleting the instance gives ground, paint and water back. Normals along the river may differ by rounding.
- Only pages whose current changes get new flow data. A page that belongs to another river stays as it is.

## In code

`src/shared/pcg/river_template.{h,cpp}` is the asset, `src/shared/pcg/graph/river_network.{h,cpp}` solves the network
(courses, junctions, levels, profile, paint, scatter, flow), the node is `RiverNetwork`. The old `River` node is
unchanged; rivers built with it stay as they are. Tests: `pcg_tests "[river_network]"`, `"[river_template]"`.
