# PCG trails: authoring guide

How to lay a dirt path that looks walked on with the `Trail` control. Background and design decisions:
[the trail design](superpowers/specs/2026-12-25-pcg-trail-design.md). First used for the Old King's Road
between the West Gate of Oakenshire and Briarwatch, now for all dirt paths of Falwyn (see [the list](#the-trails-of-falwyn)).

## What a trail paints

A `Trail` is an open spline control (`Editor/Pcg/Biomes/FalwynForest/Controls/Trail.hctl`). A graph instance with
the `Trails` graph paints it with one node, **Paint Trail**:

- **The course** swings beside its spline (`wander`), so even a straight spline gives a path that winds.
- **The edge** wanders in and out and frays into the grass, with bare patches where people step aside.
- **Two trodden tracks**, each with its own swing, width and gaps (`variation`). They close up, part again and fade
  out, and a footpath crosses between them here and there.
- **A thin cover of grass** beside the tracks (`growth`), which makes the tracks readable.
- **Dry spots** and **islands of grass**. Islands never grow on the tracks and keep away from the edge, so they
  cannot cut the path.
- **A strip of grass beside the path** (`verge`). It covers hand paint that is wider than the new path.
- **Gravel and tufts.** The tile material spawns small stones and short grass on the path, the same way it spawns
  grass on the grass layer. They have no collision and fade out in the distance.
- **Light and dark ground** (`shade`). The vertex colours are multiplied by a factor close to 1: hollows and tracks a
  little darker and warmer, dry ground a little lighter. Keep it subtle, 0.05 to 0.15.
- **Relief** (`sink`, `bumps`). The path lies slightly below the meadow and has gentle bumps and dips. Terrain
  vertices are 4 m apart (2 m with the inner ones), so this makes soft hollows, never ruts.

Deleting the graph instance brings back the old paint, colours and heights.

| Property | Default | Meaning |
|---|---|---|
| `width` | 3.5 | Mean half width (m), per side |
| `verge` | 2 | Strip (m) beside the path that is repainted with grass. 0 paints no grass at all: beside the path and on its islands the ground stays as it is |
| `endFade` | 6 | Distance (m) over which both ends fade into what is painted there; 0 = round ends |
| `clearance` | 5 | Distance (m) from the centre line that forests keep free |
| `tileMaterial` | `Models/Terrain/Oakenshire_Trail.hmi` | Material of the tiles the path touches |
| `wobble` | 1 | Largest distance (m) the edge wanders |
| `tracks`, `trackOffset`, `trackWidth` | 0.85, 1.3, 1.6 | Strength of the tracks, their distance (m) from the centre line and the width (m) of one |
| `spots`, `islands` | 0.25, 0.2 | Rough share of the path covered by dry spots and by grass |
| `growth` | 0.25 | Strength of the thin cover of grass beside the tracks; 0 = bare earth |
| `variation` | 0.7 | How unevenly the tracks run: 0 = two even tracks, 1 = they part, close up and vanish |
| `wander` | 1 | Largest distance (m) the whole path swings beside its spline |
| `shade` | 0.11 | Largest share by which the vertex colours lighten or darken the ground; 0 = leave them alone |
| `sink` | 0.16 | Depth (m) to which the path is trodden into the ground |
| `bumps` | 0.12 | Largest height (m) of the bumps and dips; 0 for `sink` and `bumps` leaves the height alone |

The node has more settings (textures, sizes, seed), which apply to all trails of the graph.

## Laying a trail

1. Place a `Trail` control along the path and a graph instance with `Trails.hpcgg` around it. Keep the border of the
   graph instance at least 15 m away from the path, because terrain changes fade out towards it. Where another
   graph instance is closer (areas must not overlap), lower `borderFade`; the Old King's Road uses 4 m.
   The border has to contain the whole course: what lies outside is not painted, without a message.
2. Where paths meet, let one control start on the centre line of the other. Trails of one graph instance are joined
   before they are painted, so the junction stays open and the tracks run into each other. Never let all of them end
   at the same point: every end fades out (`endFade`), and the fades together leave a gap of grass. Let one path run
   through, and the others end on it.
3. At a plaza or a building, end the control on the old paint. `endFade` blends the two.
4. Look at the props beside the path: posts and stones on the path itself sink or float by up to `sink` + `bumps`.
   Under world models that lie on the ground (paving, fire places) set `sink` and `bumps` to 0. In a yard of bare earth
   also set `verge` to 0, or the path gets a strip of grass on both sides and the paths draw green bands across the yard.
5. Rebuild the graph instance, then bake what shows the ground from afar:
   `mmo_edit --bake-terrain-lod <world>` and `mmo_edit --bake-minimaps <world> --region <pages>`.
6. With `sink` or `bumps` the ground height changes, and the world server knows it from the navigation data: build it with
   `nav_builder` into a scratch folder and copy the `.nav` files of the touched pages to `data/editor/nav`.

A new graph instance gets a new seed, so the same settings look different: check the pictures again, or pass `--seed`.

Without the editor window: `mmo_edit --pcg-new-control`, `--pcg-new-graph-instance` and `--pcg-rebuild`.

## What to know

- Ground paint has one pixel per 0.53 m. Tracks narrower than about 1 m blur into the path.
- The path needs a tile material that has the grass, path and dry dirt textures as layers. Where the path or the grass
  layer is missing, nothing is painted. Where the dry dirt is missing, tracks are painted as path. The build reports both.
- The tracks use `Textures/Tilesets/Trail_Worn_C` on the fourth layer of `Oakenshire_Trail.hmi`. The second and third
  layer keep the textures of `Oakenshire_Boars_Enhanced.hmi`, because older paint on them crosses the borders of the
  tiles: another texture there would show the border as a straight line.
- The gravel belongs to the **material**, not to the trail: every tile with `Oakenshire_Trail.hmi` spawns it wherever
  the path layer is painted, also on other paths in the same 33 m tile.
- Where a path comes close to a river, both need their textures in the same tile. `Falwyn_RiverTrail.hmi` has the path
  and the river bed, `Falwyn_PondBed.hmi` the path and the silt of a pond. Set it on those tiles before building, see
  [the river guide](pcg-rivers.md#ground-and-water-materials).
- On the border of two tiles a texture is painted only if both have it on the same layer.
- To change the gravel, edit the foliage list of the material in the material editor. The stones are
  `Models/Stones/SM_trail_gravel_01`, `_02` and `SM_trail_rubble_01`: small groups of domes with 18 triangles per stone
  and no underside.

## The trails of Falwyn

Each area is one graph instance. The seed belongs to the look: create an area anew with the same `--seed` and the same
controls, and it looks the same again. The hand paint below these paths was erased, so deleting an area leaves a meadow.

| Graph instance | Course | Seed |
|---|---|---|
| Old Kings Road | West Gate of Oakenshire, Briarwatch, river bridge, abbey turning, tarn landing | 10534138060616972776 |
| Briarwatch South Path | South gate of Briarwatch | 101 |
| Haven Road | River bridge to the north bridge of Haven | 202 |
| Lake Path | Down to the lake and along the shore | 303 |
| South Bridge Path, West Bridge Path (each with a second instance "/ other bank") | The banks of the bridges in the south and west | 404, 505 |
| North Path | Valley to the mountain lake | 606 |
| Oakenshire Road | Court of the West Gate, both arches, road to the old tree, inn, town hall and houses | 707 |

The path below the ridge south of Briarwatch is a PCG road of its own (`TestRoadBriarwatch`), not a trail. The paved
road at the mountain lake has a stone material and stays painted by hand.

The gates at both ends and the banks before Haven are described in [falwyn-gates.md](falwyn-gates.md).

The roads of the land around the old zone are not trails: the graph `RingLand` paints them together with the plants
beside them, see [falwyn-ring.md](falwyn-ring.md).
