# PCG River Network: forks, confluences and river templates

Date: 2026-12-25. Branch: `feature/pcg-river-network`.

## Why

The `River` node digs one flat trough per spline and fills it. Two rivers cannot meet: each one is computed
alone, the later one's bank dams the earlier one. And the bed is empty. Wanted: rivers that fork and join, templates
like the road sections, and a bed worth looking at through the water: plants, boulders, pools, shallows, mounds that
stay under the surface.

## Goals

- Draw several splines, get one river system: forks, confluences and islands come from where the splines touch.
- A river template is an asset, chosen per river, made of weighted modules that are laid along the course by a seed.
- Bed detail in three layers: terrain shape, ground paint, scattered meshes. All deterministic and removable.
- A sample river on map 0 in Greenvale Forest, about 4 km south of Falwyn.

Not goals: changing the existing `River` node (placed instances must rebuild byte for byte), runtime water simulation,
waterfalls, swimming plants.

## Approaches

1. **Extend the `River` node.** Each river stays its own op, a second pass repairs the junctions. Small change, but the
   repair has to undo what the ops already wrote, and old instances would change.
2. **Lay `.hsec` sections along the river, like a road.** Reuses everything, but a section has one width, one depth and
   straight ends. It cannot fork, and plants cannot follow the local water depth.
3. **A new node that solves all rivers of its input together** (chosen). One prepared network answers height, water,
   paint, props and flow. Templates carry modules as numbers; a module may add a `.hsec` for hand-built pieces.

## Parts

| Part | File | Task |
|---|---|---|
| River template | `src/shared/pcg/river_template.{h,cpp}` | The `.hriv` asset (JSON): modules, scatter rules, paint, bank |
| River network | `src/shared/pcg/graph/river_network.{h,cpp}` | Courses, junctions, levels, profile, paint, scatter, flow |
| Node `RiverNetwork` | `nodes_terrain.cpp` | One op per spline; the composer joins the ops of one node into one network |
| Composer | `terrain_compose.{h,cpp}` | Runs the network as one entry of the op stack |
| Editor | `graph_instance_builder`, template editor window | Loads templates, edits them |

### Junctions

The end of a course that lies in another course's channel (half width plus `snap`) attaches to it. Start attached: a
fork. End attached: a confluence. Both: an arm around an island. The course is extended to the other's centre line in a
curve that follows the current. Where two ends meet, the narrower one attaches. Circles are cut with a warning.

Direction comes from the ground: a course drawn uphill is turned around (0.5 m tolerance).

Water levels are solved from the main river outwards. A confluence ends at the main river's level there (backwater if
the bed would be lower, a short rapid if it would be higher), a fork starts at it. A surface never climbs downstream.
A free end in existing water takes over that water's level and stops writing water there.

### Shape

For every point, each course gives a target height: bed inside the waterline, bank outside. Beds are joined by a smooth
minimum, so channels merge without a dam and scour a little deeper where they meet. Banks only lift where no channel
is near. Within 4 m of the waterline the bed is linear, which keeps the shore smooth on the 4 m terrain grid.

Per metre of course the modules give: depth and width factor, bed shape, deepest line (moves to the outer side of a
bend, a point bar grows inside), noise, dunes, mounds. A minimum cover keeps every mound under water.

### Modules and scatter

Modules have a weight, a length range and places (`any`, `straight`, `bend`, `source`, `mouth`, `junction`). A river can
name its own order (`sequence`). Values blend over some metres. Scatter rules (per template and per module) choose
meshes by water depth, distance to the shore, clumps and spacing. Plants can be scaled to a share of the local depth,
stones keep a cover. Candidates sit on a world grid, so editing one end of a river leaves the other end alone.

### Water

A clear water instance is needed: `Water_River.hmat` is opaque from about 1.5 m on. Flow coordinates run on across
junctions (`ComputePageFlow` lines up a path that ends or starts on another one).

### Second round: composition

The user's verdict on the first sample was "overloaded and random". The cause was in the rules: each one scattered on its
own, so nothing had to do with its neighbour or with the water. Changes:

- Scatter rules can stand `around` an earlier one and form groups. Patches have a direction and a rim.
- Every point has a current (module value, weaker at the banks and inside bends). Silt, plants and logs follow it.
- Gravel reaches onto the inside of bends, banks change their steepness, a mouth opens like a funnel.
- The templates have one subject per module and bare ground between them. The sample has 40 % fewer placements.
- The water reads the scene colour linear. Before, the bed was brightened by a second tone curve.

### Third round: the waters of Falwyn

The sample river was accepted, so all waters in and around Haven and Falwyn Forest were rebuilt with the network. What
that needed on top:

- **Lakes.** A closed control is the shore of a lake (`RiverLake`). It is a course whose middle is the shore line, seen
  from one side only. Rivers may start and end in it. `fixedLevel` gives the level, `keepGround` dresses water whose
  ground is made by hand (Haven's harbour).
- **Areas that are no rectangles.** The overlap check compares the outlines, not their bounds: a trail can run along a
  river that winds around it.
- **Shared tiles.** Rules for a texture that lies on different layers in neighbouring tiles, see the guide.
- **Bed below the waterline only,** shore texture above it and at least 0.4 m of it everywhere. Grass under clear water
  shines light green.
- **Speed.** Placing the 60 000 things of the Falwyn waters took 71 s, now 18 s with the same result: the index for the
  nearest shore segment has cells of an eighth of its reach and lists only segments that can be the nearest there.

What did not work: rebuilding a harbour and a river with one graph. Each instance computes everything that reaches into
its area, so the result depended on the order of the builds. The harbour has a graph of its own that reads only lakes.

## Tests

`pcg_tests`: template read/write and errors; fork, confluence, island arm, circle; levels (never climbing, equal at the
junction); no dam at a junction; mounds stay under water; modules deterministic and local; scatter depth limits; node
and graph round trip. Flow offsets in `terrain_tests` or wherever `ComputePageFlow` is tested today.
