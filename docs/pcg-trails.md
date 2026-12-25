# PCG trails: authoring guide

How to lay a dirt path that looks walked on with the `Trail` control. Background and design decisions:
[the trail design](superpowers/specs/2026-12-25-pcg-trail-design.md). First used for the Old King's Road
between the West Gate of Oakenshire and Briarwatch.

## What a trail paints

A `Trail` is an open spline control (`Editor/Pcg/Biomes/FalwynForest/Controls/Trail.hctl`). A graph instance with
the `Trails` graph paints it with one node, **Paint Trail**:

- **The edge** wanders in and out, so the path has no straight border.
- **Two trodden tracks** in dry dirt, stronger and weaker along the way.
- **A thin cover of grass** beside the tracks (`growth`), which makes the tracks readable.
- **Dry spots** and **islands of grass**. Islands never grow on the tracks.
- **A strip of grass beside the path** (`verge`). It covers hand paint that is wider than the new path.
- **Gravel.** The tile material spawns small stones on the path layer, the same way it spawns grass on the grass
  layer. They have no collision and fade out in the distance.

Only paint and tile materials change. The ground height, props and navigation stay as they are, so nothing has to be
rebuilt on the server. Deleting the graph instance brings the old paint back.

| Property | Default | Meaning |
|---|---|---|
| `width` | 3.5 | Mean half width (m), per side |
| `verge` | 2 | Strip (m) beside the path that is repainted with grass |
| `endFade` | 6 | Distance (m) over which both ends fade into what is painted there; 0 = round ends |
| `clearance` | 5 | Distance (m) from the centre line that forests keep free |
| `tileMaterial` | `Models/Terrain/Oakenshire_Trail.hmi` | Material of the tiles the path touches |
| `wobble` | 1 | Largest distance (m) the edge wanders |
| `tracks`, `trackOffset`, `trackWidth` | 0.85, 1.3, 1.6 | Strength of the tracks, their distance (m) from the centre line and the width (m) of one |
| `spots`, `islands` | 0.25, 0.2 | Rough share of the path covered by dry spots and by grass |
| `growth` | 0.25 | Strength of the thin cover of grass beside the tracks; 0 = bare earth |

The node has more settings (textures, sizes, seed), which apply to all trails of the graph.

## Laying a trail

1. Place a `Trail` control along the path and a graph instance with `Trails.hpcgg` around it. Keep the border of the
   graph instance at least 15 m away from the path, because terrain changes fade out towards it. Where another
   graph instance is closer (areas must not overlap), lower `borderFade`; the Old King's Road uses 4 m.
2. Where paths meet, let one control start on the centre line of the other. Trails of one graph instance are joined
   before they are painted, so the junction stays open and the tracks run into each other.
3. At a plaza or a building, end the control on the old paint. `endFade` blends the two.
4. Rebuild the graph instance, then bake what shows the ground from afar:
   `mmo_edit --bake-terrain-lod <world>` and `mmo_edit --bake-minimaps <world> --region <pages>`.

Without the editor window: `mmo_edit --pcg-new-control`, `--pcg-new-graph-instance` and `--pcg-rebuild`.

## What to know

- Ground paint has one pixel per 0.53 m. Tracks narrower than about 1 m blur into the path.
- The path needs a tile material that has the grass, path and dry dirt textures as layers. Where the path or the grass
  layer is missing, nothing is painted. Where the dry dirt is missing, tracks are painted as path. The build reports both.
- The gravel belongs to the **material**, not to the trail: every tile with `Oakenshire_Trail.hmi` spawns it wherever
  the path layer is painted, also on other paths in the same 33 m tile.
- To change the gravel, edit the foliage list of the material in the material editor. The stones are
  `Models/Stones/SM_trail_gravel_01`, `_02` and `SM_trail_rubble_01`: small groups of domes with 18 triangles per stone
  and no underside.
