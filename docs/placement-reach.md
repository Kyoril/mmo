# Buildings larger than their terrain page

Placements (`Worlds/<n>/<n>/Entities/<page>/<id>.wobj`) are stored with the terrain page (533 m) their origin lies in, and
client and editor load the 3 x 3 pages around the player. A building can reach far beyond its page: the town of Haven has
its origin 42 m north of a page border and its south gate 591 m south of it. With the page rule alone the town vanished
around a player who stood in that gate.

**Rule:** a world model placement that reaches 50 m or more over the border of its page (`MinimumPlacementOverhang`, child
models included) is loaded as long as one of the pages it stands on is loaded. Everything else (smaller world models, single
meshes, foliage) comes and goes with its own page; it is at least 480 m away when it goes.

| Part | Where |
|---|---|
| Rule, index and streaming decisions, no graphics | `src/shared/game_common/placement_reach.{h,cpp}` |
| Bounds of a world model with its child models | `src/shared/scene_graph/world_model_bounds.{h,cpp}` |
| Client | `ClientWorldInstance::LoadPageEntities`, `UnloadPageEntities`, `IsPlacementWanted` |
| Editor | `WorldEditorInstance::LoadPageEntities`, `UnloadPageEntities`, `SavePlacementReach` |
| Tests | `src/tests/game_client_tests/test_placement_reach.cpp`, `tools/tests/test_placement_reach.py` |

## The index

Which buildings stand on a page is not known before they are loaded, so the world has a small index of the far-reaching ones:
`Worlds/<n>/<n>/Entities/Reach.wrch`, with id, page of the origin and covered pages of each. A world without such buildings
has no file. It is kept up to date in three ways:

- The world editor checks all loaded world models when it saves the world.
- `mmo_edit --bake-placement-reach Worlds/<n>/<n>` builds it from the entity files. The jobs `--apply-prop-kit` and
  `--entities-to-wmo` do that themselves when they place a building. Run it by hand after another tool has written
  placements, or after a world model has grown. The log is `placement_reach.log`.
- `tools/tests/test_placement_reach.py` compares it with the placements and models of every world, as part of the gate. The
  client also logs a warning when it loads a building the index does not cover.

If the index names another page than the one a building is stored with, the building comes and goes with its page as if it
were not in the index. An index that cannot be read is ignored, and the editor does not write over it.

## What it costs

A far-reaching building stays loaded for longer: Haven until the player is two pages away from its outermost page. It is
culled like any other, so it only costs frame time where it is in view.

Measured in the client on Haven's south side (2026-12-26, RTX 2080 Ti, High, 2560x1440, four alternating rounds with and without the
index file, medians):

| | without index | with index |
|---|---|---|
| GPU time 70 m south of the gate, looking at the town | 4.5 ms, the town is missing | 6.0 ms, the town is there |
| GPU time there, turning round once | 4.9 ms | 5.5 ms |
| Frames over 25 ms when walking north over the page border | 12 to 31, 0.5 to 1.3 s together | 7 to 9, about 0.5 s together |

What is left of the hitches at the border are the terrain, the trees and the single houses of the next row of pages.

## Minimap and world map

The bakes load a page the way the editor does. Before the index, the tiles 30/35 and 31/35 had no south wall and a rock of
Korash was cut in half at 40/49. After an entry was added to the index, bake the pages it names again:
`mmo_edit --bake-minimaps Worlds/<n>/<n>.hwld --region minX,minZ,maxX,maxZ`.
