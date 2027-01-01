# World editor performance

How the world editor stays usable while a large world loads, and how to measure it.

## Loading

`world_editor_streaming.cpp` brings pages in step by step:

- Reader threads read and parse terrain pages, entity files and plants, and read everything these reference into
  memory (`AssetRegistry::PrefetchReferences`).
- The main thread creates the objects in small steps: 6 ms per frame while the user holds a mouse button or types, 40 ms
  otherwise. Terrain comes first, then what is nearest to the camera. World models load through `WorldModelPreloader`.
- Outdated shaders compile on background threads (`MaterialShaderRefresher::Warm`) before the material is loaded. A page
  waits for its own materials only.

Code that needs the complete content of the loaded pages (saving, builds, bakes) calls
`WorldEditorInstance::FinishPendingPages()` first. Saving without it would lose plants that are still on their way.

## Procedural mode

Curves are cached and drawn only if they are in view, near enough ("View Distance") and large enough ("Min Size on
Screen"). What is not drawn is not picked either; the selected control is always drawn.

## Measuring

```powershell
bin/Release/mmo_edit.exe --benchmark-world Worlds/Development/Development.hwld --out result.json --seconds 4 --view "-685,60,940,0,-20"
```

It opens the world in a hidden window and reports the time to open it, the frames while it loads, and the frame times of
the plain view, the Procedural mode and the Procedural mode with live rebuild. For a cold start move
`data/client/Cache/Shaders` away first. Other programs using the GPU change the results considerably.
