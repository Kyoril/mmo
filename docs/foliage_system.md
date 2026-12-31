# Foliage System Documentation

## Overview

The foliage system provides efficient rendering of grass, shrubs, rocks, and other vegetation using GPU instancing. It's designed to handle thousands of instances with minimal CPU overhead by batching instances into spatial chunks and rendering them with instanced draw calls.

## Architecture

### Core Components

1. **FoliageLayer** - Defines a single type of foliage (mesh + material + settings)
2. **FoliageChunk** - Manages a spatial region containing batched foliage instances
3. **Foliage** - Main system class that manages layers and chunks

### Class Hierarchy

```
Foliage (main system)
  └── FoliageLayer[] (foliage types)
  └── FoliageChunk[] (spatial batches)
        ├── MovableObject (scene integration)
        └── Renderable (rendering interface)
```

## Usage

### Basic Setup

```cpp
#include "scene_graph/foliage.h"

// Create foliage system
Foliage foliage(scene, graphicsDevice);

// Configure the terrain sample callback (height, normal, material, per-layer coverage)
foliage.SetTerrainSampleCallback([&terrain](float x, float z, FoliagePlacementSample& out) {
    out.height = terrain.GetSmoothHeightAt(x, z);
    out.normal = terrain.GetSmoothNormalAt(x, z);
    if (const MaterialPtr mat = terrain.GetBaseMaterialAt(x, z)) {
        out.baseMaterial = mat->GetBaseMaterial().get();
    }
    for (uint8 layer = 0; layer < 4; ++layer) {
        out.coverage[layer] = terrain.GetLayerValueAt(x, z, layer);
    }
    out.valid = true;
    return true;
});

// Set world bounds
foliage.SetBounds(AABB(
    Vector3(-500.0f, -100.0f, -500.0f),
    Vector3(500.0f, 200.0f, 500.0f)
));
```

### Adding Foliage Layers

```cpp
// Load a grass mesh
MeshPtr grassMesh = MeshManager::Get().Load("Models/Grass/grass_tuft.mesh");

// Create a layer with default settings
auto grassLayer = std::make_shared<FoliageLayer>("Grass", grassMesh);

// Configure layer settings
FoliageLayerSettings& settings = grassLayer->GetSettings();
settings.density = 2.0f;           // 2 instances per square unit
settings.minScale = 0.7f;          // Minimum random scale
settings.maxScale = 1.3f;          // Maximum random scale
settings.maxSlopeAngle = 30.0f;    // No grass on steep slopes
settings.fadeStartDistance = 40.0f;
settings.fadeEndDistance = 80.0f;
settings.castShadows = false;      // Disable shadows for performance

// Add to foliage system
foliage.AddLayer(grassLayer);
```

### Updating the Foliage System

Call `Update()` each frame with the current camera:

```cpp
void OnFrame(Camera& camera)
{
    foliage.Update(camera);
}
```

### System Settings

```cpp
FoliageSettings settings;
settings.chunkSize = 32.0f;              // Size of each chunk in world units
settings.maxViewDistance = 150.0f;       // Maximum view distance
settings.loadRadius = 5;                 // Chunks to load around camera
settings.frustumCulling = true;          // Enable frustum culling
settings.globalDensityMultiplier = 1.0f; // Global density scale

foliage.SetSettings(settings);
```

## Layer Settings Reference

| Setting | Type | Default | Description |
|---------|------|---------|-------------|
| `density` | float | 1.0 | Instances per square unit |
| `minScale` | float | 0.8 | Minimum random scale |
| `maxScale` | float | 1.2 | Maximum random scale |
| `alignToNormal` | bool | false | Align to surface normal |
| `maxSlopeAngle` | float | 45.0 | Maximum slope in degrees |
| `randomYawRotation` | bool | true | Random Y-axis rotation |
| `minHeight` | float | -10000 | Minimum placement height |
| `maxHeight` | float | 10000 | Maximum placement height |
| `fadeStartDistance` | float | 50 | Distance fade begins |
| `fadeEndDistance` | float | 100 | Distance fully culled |
| `castShadows` | bool | false | Enable shadow casting |
| `randomSeed` | uint32 | 0 | RNG seed (0 = position-based) |

## Performance Considerations

### Density

Higher density values create more instances. For grass, typical values are:
- Low quality: 0.5 - 1.0
- Medium quality: 1.0 - 2.0
- High quality: 2.0 - 5.0

### Chunk Size

Smaller chunks provide better culling but more draw calls:
- Small scenes: 16 - 32 units
- Large scenes: 32 - 64 units

### Simplified Models in the Distance

Trees, bushes and flowers placed in the editor (`InstancedFoliage`, not the scattered grass) can have up to three simplified
versions next to the mesh: `<name>_LOD1.hmsh` to `<name>_LOD3.hmsh`. The client loads them on its own and picks one for
each plant, by its distance from the viewer and its size (`FoliageLodGroup`). The choice is the same in the picture and
in the shadow maps, so a shadow always fits its tree. Only the shadow map of the fog always uses the coarsest version.

- Write them with `mmo_edit --build-foliage-lods <asset.hmsh> [--build-foliage-lods ...]` (from `bin/<config>`). Run it again after changing the mesh.
- A level is not a share of the triangles but an error the player cannot see: at the distance from which on it is drawn,
  leaves may have moved by 1.5 pixels (LOD1) or 2 pixels (LOD2, LOD3) on a screen of 1440 lines, trunks by 1, 1.5 and 2. Bent leaf
  cards get fewer bends, trunks fewer sides but keep their thickness, twigs of less than a pixel are left
  out where a dense crown hides them (`foliage_lod_builder.h`, rules in `foliage_lod_job.cpp`).
- Every leaf card, fir branch and palm frond stays. Only LOD2 drops half of the cards and LOD3 keeps 30 %, and only in dense
  crowns of 300 cards and more. The others grow by as much as it takes to keep the crown as dense as before, and stay within its outline.
  Never thin out plants of a few large cards: every missing one is a hole (the firs once lost 46 of 54 branches that way).
- LOD3 is for the far view: it starts at 120 m plus 22 times the radius of the plant, about 200 m for a bush and 450 m for a
  tall spruce. It matters on Ultra, which draws every plant up to the horizon, in the picture and in the shadow maps. It is
  not written where it would save less than 30 % of LOD2.
- `tools/tests/test_foliage_lods.py` checks these rules for the shipped files.
- It pays for plants with 500 triangles and more, and for smaller ones that cover the ground by the thousand: the ferns of the
  Falwyn ring (128 to 400 triangles) were the largest part of a view until they got levels (18 to 66). What counts is triangles times
  number. Flat cards without a bend gain nothing; the log `foliage_lods.log` shows it, delete the files then.
- The console variable `gxFoliageLodDistance` scales the distances: 2 keeps the detail twice as long, 0 turns it off.

A plant is not drawn at all from 150 m plus 500 times its radius on (`FoliageLodGroup::GetVanishDistance`): a tuft of 30 cm from
300 m, a fern from about 1000 m. It is four pixels large there at most, and it disappears like a change of the level. This holds for
every placed plant and stone, with or without simplified versions, and in the shadow maps too. Trees never get that small.

A plant changes its level within 0.6 seconds: the new version appears pixel by pixel in exactly the pixels the old one
gives up, so parts that look the same in both do not change at all. The share travels in the alpha of the instance tint
(`instance_coverage` in `mesh_instance_data.h`) and only materials of type Masked know it, in every pass including shadows
and the depth pre-pass. Opaque trunks change in the middle of it. A teleport or a camera cut changes the levels at once.

A cell has one object (`FoliageChunk`) for every mesh, level and submesh in it, and every pass visits every object of the scene
that is in view. Only the levels that draw something are therefore part of the scene (`InstancedFoliage::UpdateChunksInScene`);
the others return when a plant changes to them. On a meadow in the Holzwald 5147 of the 8635 objects in view were such empty levels,
and without them the CPU needs about 2.4 ms less for a frame. The coarsest level always stays, because the shadow map of the fog
draws every plant with it.

To look at it without the client, `mmo_edit --capture-view ... --foliage-lods` draws the levels like the client.
`--plant-distance 600` also leaves out plants as far away as the client does on High; without it they are drawn as on Ultra. With
`--warmup 0 --settle 60` and a list of viewpoints that lie a step apart, the pictures are consecutive frames.

### Trunks on Slopes

A trunk needs a root: its lower end has to lie so deep that it stays in the ground on the downhill side of a steep slope. The
generator puts the origin of a tree at the height of the ground or up to 0.5 m below it, and a trunk with a radius of 0.35 m that is
1.7 times as large then needs about 1 m on a slope of 60 degrees. Most trees ended 0 to 0.6 m below their origin, and about 490 of them
on map 0 hung in the air, up to 2.7 m. Since 2026-12-31 these have a root:

| Trees | Lower end below the origin (model units) |
|---|---|
| `FalwynPlains/Trees/Tree_03`, `Tree_05`, `Trees/Tree_01`, `Tree_02`, `SM_Tree_05`, `SM_tree_06`, all of `Dreamscape/Trees`, `Pine_Wind_*` | 1.2 |
| `Spruce_Old_02`, `Spruce_Old_03` | 2.0 |
| `Trees/Tree_03` (thick, mostly drawn small) | 2.2 |
| `Slim_*`, `Birch_0*`, `Birch_Group_*` (they stand on the steepest rocks) | 2.5 |
| `Spruce_Old_01` (one stands on a ridge of the highest mountain) | 4.2 |

- Make the root part of the model instead of moving the trees: nothing else has to be built again. The root is a ring of vertices that
  goes on in the direction of the stem, wider only for the first metre, with the texture running on (the foot of the birches has a
  texture of its own that ends there, it is mirrored). Write the simplified versions again afterwards (`--build-foliage-lods`). Do not rebuild the collision for it, the navigation depends on nothing else of the model.
- Before you make a root much deeper, check what lies under the trees: it must not come out in a cave, a cellar or below a floating island.
- Tell the placement tools with `root` in `tools/world/asset_tags.json` how much of the model belongs below the ground, or they
  stand the tree on the end of its root and the lint calls the other trees buried.
- `tools/tests/test_tree_feet_data.py` measures every one of them on map 0 against the ground. Add a new kind of tree there.
- Measure at the open lower end of the bark, not at the lowest vertices of the model: low branches and leaves look like a gap.
- The giants of the ring (`Giant_*`) are different: their roots are closed bodies that reach 5 m down and may bridge a hollow.

### Shadows of Placed Plants

- A part of a plant casts a shadow only if *Cast Shadows* is on in its material instance. Turn it off for low plants, and
  for the many cards of a dense plant that has a simple part to cast the shadow instead, like the roof of ears of the
  wheat in [falwyn-farms.md](falwyn-farms.md).
- Shadow maps leave out plants that are smaller than their texels. The biggest plant of a cell decides, not the cell.

### Measuring

`mmo_edit --capture-view ... --frames <n>` draws every view n times more and writes the mean CPU and GPU time of each render pass,
draw calls and triangles next to the picture (`<picture>.json`). Compare two states in alternating runs only, at least two of
each: single runs differ by 5 % and more. The GPU waits for the CPU in many views, its pass times then contain the waiting.

Add `--merged-terrain`: the ground is then drawn in as few calls as in the client. Without it the editor draws every tile on its
own, about a thousand calls more, and the CPU times are too high by a different amount in every view. Measure one view per run:
from the third place on that a single run visits, the editor needs about 5 ms more for every place, and stays that slow. The
client does not (checked by visiting Haven again after four other places).

### View Distance

Balance between visual quality and performance:
- Grass: 50 - 100 units
- Larger vegetation: 100 - 200 units

## GPU Instancing

The system uses GPU instancing via `DrawIndexedInstanced` to render all instances in a chunk with a single draw call. Each instance has a 4x4 world transform matrix passed to the shader via an instance buffer.

### Shader Requirements

Foliage materials should support instanced rendering:

```hlsl
// Vertex shader input
struct VSInput
{
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    
    // Per-instance data (slot 1)
    float4 instanceWorld0 : TEXCOORD1;
    float4 instanceWorld1 : TEXCOORD2;
    float4 instanceWorld2 : TEXCOORD3;
    float4 instanceWorld3 : TEXCOORD4;
};

float4x4 GetInstanceWorldMatrix(VSInput input)
{
    return float4x4(
        input.instanceWorld0,
        input.instanceWorld1,
        input.instanceWorld2,
        input.instanceWorld3
    );
}
```

## Extending the System

### Custom Terrain Samples

The system uses a callback to sample terrain data, making it flexible for different terrain implementations:

```cpp
// For custom terrain
foliage.SetTerrainSampleCallback([](float x, float z, FoliagePlacementSample& out) {
    // Query your terrain system
    out.height = myCustomTerrain.GetHeight(x, z);
    out.normal = myCustomTerrain.GetNormal(x, z);
    out.valid = true;
    return true;
});

// For entity-based placement (future feature)
foliage.SetTerrainSampleCallback([](float x, float z, FoliagePlacementSample& out) {
    // Ray cast against entities
    Ray ray(Vector3(x, 1000.0f, z), Vector3::NegativeUnitY);
    if (RaycastEntities(ray, out.height, out.normal))
    {
        out.valid = true;
        return true;
    }
    return false;
});
```

### Data-Driven Terrain Foliage

In the game client and world editor, foliage layers are not created by hand. Instead each terrain
material (`.hmat`) carries `MaterialFoliageEntry` definitions (mesh + per-layer scatter settings),
authored in the material editor's "Terrain Foliage" panel. As terrain pages stream in, the client
and editor read each tile's base material and register a `FoliageLayer` per entry, bound to a
terrain layer index (0-3). A `FoliageLayer` whose `terrainLayerIndex >= 0` is only scattered where
that layer's coverage meets `minCoverage`, and density tapers with coverage. See
`WorldState::RegisterPageFoliage`.

### Multiple Layers

Combine different foliage types:

```cpp
// Grass layer
auto grass = std::make_shared<FoliageLayer>("Grass", grassMesh);
grass->GetSettings().density = 3.0f;
foliage.AddLayer(grass);

// Flowers layer (less dense)
auto flowers = std::make_shared<FoliageLayer>("Flowers", flowerMesh);
flowers->GetSettings().density = 0.5f;
foliage.AddLayer(flowers);

// Rocks layer (sparse)
auto rocks = std::make_shared<FoliageLayer>("Rocks", rockMesh);
rocks->GetSettings().density = 0.1f;
rocks->GetSettings().castShadows = true;
foliage.AddLayer(rocks);
```

## API Reference

### Foliage Class

```cpp
// Creation
Foliage(Scene& scene, GraphicsDevice& device);

// Layer management
void AddLayer(const FoliageLayerPtr& layer);
bool RemoveLayer(const String& name);
FoliageLayerPtr GetLayer(const String& name) const;
const std::vector<FoliageLayerPtr>& GetLayers() const;

// Configuration
void SetSettings(const FoliageSettings& settings);
void SetTerrainSampleCallback(TerrainSampleCallback callback);
void SetBounds(const AABB& bounds);
void SetVisible(bool visible);

// Updates
void Update(Camera& camera);
void RebuildAll();
void RebuildRegion(const AABB& region);

// Queries
size_t GetActiveChunkCount() const;
size_t GetTotalInstanceCount() const;
bool IsVisible() const;
```

### FoliageLayer Class

```cpp
// Creation
FoliageLayer(const String& name, MeshPtr mesh);
FoliageLayer(const String& name, MeshPtr mesh, MaterialPtr material);

// Configuration
void SetMesh(MeshPtr mesh);
void SetMaterial(MaterialPtr material);
void SetSettings(const FoliageLayerSettings& settings);
void SetDensity(float density);
void SetScaleRange(float minScale, float maxScale);
void SetHeightRange(float minHeight, float maxHeight);
void SetFadeDistances(float startDistance, float endDistance);

// Queries
const String& GetName() const;
const MeshPtr& GetMesh() const;
const MaterialPtr& GetMaterial() const;
const FoliageLayerSettings& GetSettings() const;
bool IsValidPlacement(const Vector3& position, float slopeAngle) const;
```

## Props and buildings

Props have no simplified models; they are cheap one by one, and what they cost is draw calls. So they disappear earlier the
smaller they are: `GetPropViewDistance` (`world_model_merge.h`) lets everything go at about the same size on screen, some
twenty pixels at 1080p.

- The merged geometry of a world model has one draw per material and area. Clutter of a material is drawn as far as its
  largest piece, structural pieces as far as all of them together, so walls built from many small parts stay.
- Distances are measured to the nearest side of the geometry. Shadow casters are not cut off, shadows would pop.
- `gxPropDistance` (graphics option "Prop Distance", part of the quality presets) scales all of it: 0.6, 0.8, 1 and 1.5.
