# Client performance

How the client's frame rate is measured, what keeps large towns fast, and what to look at when a place is slow.

The goal: **60 fps on Low, if possible on Medium, on a laptop with integrated graphics** (reference: Ryzen AI 9 HX 370
with Radeon 890M at 1920x1200). Haven is the hardest place: 364 world models, most of them in view from the bridge.

## Measuring

`tools/perf/run_route.ps1` starts a client, teleports the character from stop to stop, turns the camera once around it
at each and writes one report per stop to `tools/perf/results/`. It measures uncapped, at native resolution and without
dynamic resolution, because that would hide what a frame costs.

```powershell
# The whole route around Oakenshire, Briarwatch and Haven on Low
powershell -File tools/perf/run_route.ps1 -Label low

# Medium, only the stops in Haven
powershell -File tools/perf/run_route.ps1 -Label medium -Set gxQuality=1 -Only haven

# Running instead of standing: shows loading spikes
powershell -File tools/perf/run_route.ps1 -Label run -Route falwyn_run

# What a setting costs. The variants alternate, so heat and background load hit both
powershell -File tools/perf/run_route.ps1 -Label occlusion -Only haven_bridge -Compare "on=gxOcclusionCulling:1","off=gxOcclusionCulling:0"
```

- Stops are in `tools/perf/routes/*.json`. One with `run` lets the character run ahead at that speed; `Metres` shows how far it came, and a run that got stuck counts as failed.
- With VSync, `Repeated` is what the player sees: the percentage of display refreshes without a new picture. A long frame
  does not count as long as a finished one was still waiting.
- The character needs game master rights, the client has to be built with `MMO_WITH_DEV_COMMANDS`, in Release.
- Processor and integrated graphics share one power budget, so the same build measures up to 15 % apart between two
  runs. Judge small changes with `-Compare` only.
- Look at `cpu` and `gpu` first. Lower resolution only helps if `gpu` is the larger one; dynamic resolution
  (`gxTargetFpsEnabled`) covers that case. What the processor needs has to stay well below 16 ms by itself.
- `low1` is the frame rate of the slowest 1 % of the frames, which is what stutter feels like.

## What keeps a large town fast

| Mechanism | Where | Switch |
|---|---|---|
| **Occlusion culling**: after the solid objects are drawn, the graphics card tests the box around every house against the depth buffer. A house of which no pixel would be seen is left out until its box shows again. Boxes grow with the speed of the camera, shadows are not affected | `scene_graph/occlusion_culling.h` | `gxOcclusionCulling` |
| **Merged town geometry**: the outdoor parts of a world model are merged per material and cell of 64 m. Cells share their buffers, so neighbouring cells of one material are one draw call | `scene_graph/mesh_merge.h`, `world_model_instance_merge.cpp` | |
| **Shadow geometry**: a shadow needs no materials, so opaque parts of a model are drawn in one call | `AddShadowSubMeshes` | `gxModelShadowMerging` |
| **Light tiles**: every pixel only looks at the lights that reach its part of the screen | `deferred_shading/light_tiles.h` | `gxLightTiles` |
| **Fog shadow map** refreshed in slices over several frames | `deferred_shading/shadow_window.h` | |
| **Depth prepass** only close to the camera, where it saves more than it costs | `deferred_renderer.cpp` | `gxDepthPrepassDistance` |
| **Loading in steps**: terrain, water, merged geometry and objects of a page are set up over many frames. Houses are merged and textures are created on other threads, see [threading.md](threading.md) | `world_deserializer.cpp`, `terrain/page.cpp` | |
| **Loading takes only the time that is left**: what streams in is finished with up to 4 ms per frame, less if the frame would miss 60 fps, and the full time again after twelve seconds | `SpareTimeBudget` | `StreamingBudgetMs` |
| **Empty grass stays out of the scene**: every layer has a chunk everywhere in reach, and around a town 7000 of them are empty | `Foliage::UpdateChunkInScene` | |
| **Dynamic resolution**: lowers the 3D resolution while the graphics card cannot hold the target. On by default on Windows; not on macOS, where the client does not measure the time of the graphics card. Players who saved their settings before keep what they had | `DynamicResolutionController` | `gxTargetFpsEnabled`, `gxTargetFps` |

Rules for new code and content:

- What is drawn with a house belongs to its occlusion volume (`MovableObject::SetOcclusionVolume`), otherwise it is
  drawn behind every wall.
- Nothing may be computed per building and frame that stays the same: 364 houses times a few microseconds is a
  millisecond.
- A material more on a house is a draw call more for every house of its kind in view. Share materials between houses.
- Loading work on the main thread goes in steps of at most one or two milliseconds.
- What is never drawn says so (`MovableObject::IsDrawn`), and what is empty has no node. Thousands of objects that only
  say no in every pass cost several milliseconds per frame in front of Haven.
- Standing still hides loading. A change is fast only if it is also fast on `falwyn_run`. Run the whole route: with
  `-Only` the town is already there when the measurement begins, and nobody sees it being built.
- Memory for a whole town is not given back on the main thread either: freeing it took up to 20 ms in one step.

## Where it stands

Running at normal speed on the reference laptop, 1920x1200, VSync, dynamic resolution with a target of 60 (January
2027). Before is develop at `4a852f48b` with the same settings. Average fps of 16 seconds:

| Stretch | Low before | Low | Medium before | Medium |
|---|---|---|---|---|
| Oakenshire, west gate | 48.7 | 59.7 | 40.7 | 59.6 |
| South of Briarwatch | 57.6 | 60.0 | 56.5 | 60.0 |
| King's road | 52.1 | 60.0 | 48.9 | 59.3 |
| Valley road to Haven | 34.9 | 59.0 | 32.2 | 58.5 |
| Arrival at Haven | 21.1 | 60.0 | 19.2 | 58.5 |
| Gate of Haven | 19.8 | 57.8 | 19.0 | 60.0 |

- Around Haven the 3D scene is then drawn at 70 to 90 % of the resolution on Low and at 60 to 80 % on Medium.
- What is left: for two or three seconds after the valley road reaches the page of Haven, the town is merged and single
  seconds fall to 50 to 58 fps. Loading the model of a new kind of figure takes up to 26 ms once.
- Another program that starts at the same time takes power from both processors, and single seconds fall below 50 fps.
