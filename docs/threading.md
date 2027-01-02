# Client Threading Model

This document describes the concurrency model of the game client. Servers and tools are
single-threaded (plus their DB thread) and are unaffected by everything below — the
`TaskSystem` stays uninitialized there, which keeps all thread-affinity asserts inert.

## The model: parallel islands inside a single-threaded frame

The **main thread owns the frame**. At explicit points it fans CPU work out to the
`TaskSystem` worker pool (`src/shared/base/task_system.h`) and **joins before proceeding**
(fork-join). There are no free-running gameplay threads and no cross-frame task lifetimes,
with two exceptions: the streaming worker and the merge thread (see below).

```
Main thread frame:
  OsInput → FlushBuffered logs → Idle (game logic  [ParallelFor islands])
          → Paint (culling + draw [ParallelFor islands]) → Present
Workers:   idle ──────┤ island ├────── idle ─────┤ island ├────── idle
```

Threads at runtime:

| Thread | Created by | Purpose |
|---|---|---|
| Main | OS | Everything not listed below: input, network poll, UI + Lua, gameplay, culling, all GPU work |
| `mmo_worker_N` | `TaskSystem::Initialize` (ClientApplication) | Fork-join islands: `ParallelFor` chunks, `Dispatch` jobs |
| Streaming worker | `WorldState` | `terrain::Page::PrepareParse` (disk read + parse) via the asio work-queue; results marshalled back through `m_dispatcher`. Also reads the files of pages and figures ahead and creates their textures |
| Merge thread | `ClientWorldInstance` | Merges the geometry of houses and towns (`WorldModelInstance::SetMergeExecutor`) |
| FMOD internal | FMOD | Audio mixing; opening, reading and winding of all looped sounds |

Worker count: `clamp(hardware_concurrency() - 2, 2, 8)` — one core is reserved for the
main thread and one for the streaming worker / FMOD / OS.

## Rules for worker code

Code running on a TaskSystem worker (or the streaming worker) must be self-contained CPU
work. It must **never** touch:

1. **`signal<>`** — connect, disconnect and emission are main-thread-only (unsynchronized
   intrusive list, non-atomic refcounts). Emission asserts thread affinity in Debug.
   To notify the main thread, post a completion (see "Completions" below) or collect
   events on the worker and emit after the join — the pattern the parallel clip advance
   uses (`AnimationState::SetNotifyDeferralEnabled` +
   `AnimationStateSet::FlushDeferredNotifies`, driven by `ObjectMgr::UpdateObjects`).
2. **`GraphicsDevice` / GPU resources** — the D3D11 immediate context is main-thread-only
   (`Render`, buffer `Map`/`Update` assert this). Workers stage CPU data; the main thread
   uploads after the join.
3. **Lua / FrameManager (UI)** — strictly main-thread.
4. **Resource managers** (TextureManager, MeshManager, MaterialManager, SkeletonMgr) —
   unsynchronized, main-thread-only.
5. **Logging is the exception**: `DLOG`/`WLOG`/`ELOG` are safe from any thread. Off-main
   entries are buffered (`Log::Emit`) and emitted by the event loop's per-frame
   `FlushBuffered()` — they appear at the next frame boundary.

Two jobs take longer than a frame and would hold up the main thread, so they are split into a part that only needs
data and a part for the main thread:

- **Merging world models** (`ClusterMerge` in `world_model_instance_merge.cpp`): the main thread loads the meshes and
  materials, the merge thread only reads index and vertex data and writes its own arrays, and the main thread creates the
  buffers. The thread holds references to meshes but releases none (`ReleaseSources` does, on the main thread), since the
  last reference to a mesh goes through the managers.
- **Creating textures ahead** (`TextureManager::CreateAhead`): only where the device can create resources while another
  thread renders (`GraphicsDevice::CanCreateTexturesOnAnyThread`, D3D11 drivers with concurrent creates). It never uses
  the immediate context. The result waits behind a lock of its own until `CreateOrRetrieve` takes it on the main thread;
  the rest of the manager stays main-thread-only.

`ASSERT_MAIN_THREAD()` (from `base/thread_checks.h`) enforces contracts 1 and 2 in Debug
builds. Sprinkle it into any new main-thread-only entry point you add.

## Searching the scene: find on workers, queue on the main thread

What the camera and the shadow maps show is searched by the workers, in two islands per frame:

| Island | Where | What it finds |
|---|---|---|
| Shadow casters | `OctreeScene::GatherShadowCasters`, before the first shadow map | For all shadow maps of the frame at once: every caster with one bit per map it belongs in |
| Visible objects | `OctreeScene::FindVisibleObjects`, after the portal culling | What the camera sees |

Both use `OctreeSearch` (`scene_graph/octree_search.h`). It cuts the octree into parts, gives every part a list of its own
and joins the lists in the order of the tree. So the result is the same as with one thread, **including the order**, which
decides between equal materials and between blended surfaces at the same distance.

- **Searching only reads.** Putting an object into the render queue changes the object and emits signals
  (`RenderQueue::ProcessVisibleObject`), so the main thread does that afterwards, object by object.
- **Values that are brought up to date on reading are not read.** World bounds are such a value: a worker asks
  `MovableObject::HasOutdatedWorldBounds` first and leaves the object to the main thread if they are. Camera planes are
  copied before the island starts (`CachedFrustumPlanes`).
- `gxParallelCulling 0` runs both searches on the main thread, to compare times and to rule the workers out.

## Sound files

All looped sounds, streams included, are opened with `FMOD_NONBLOCKING`: FMOD opens the file on its own
thread and calls our file callbacks there. These may only use the `AssetRegistry`, which is safe
from any thread. One-shots are small and still load on the calling thread.

- A sound that still loads or winds back **keeps the channel it was given**. `FMODChannelInstance`
  stores what the caller sets in the meantime and `FMODAudio::Update` starts the sound once the file
  is there. So every game state that plays loops has to call `IAudio::Update` each frame.
- **Never wait for a loop on the main thread.** `GetSoundLength` does so while the file loads. A random
  start needs no length: pass any offset up to `MaxLoopStartOffset`, it wraps into the loop.
- **FMOD deadlocks when a non-blocking stream is released while it plays, loads or winds back**, and
  stopping a stream winds it back. Release a sound only if `IsSoundLoading` is false and no channel uses it.
- **Long loops are OGG Vorbis**, short sounds stay WAV (`tools/tests/test_sound_files.py` draws the line at
  2 MB). An archive unpacks the whole file into memory, so a minute of WAV costs 10 MB while it plays. How to
  convert one: [tools/sfx_gen/README.md](../tools/sfx_gen/README.md#long-loops).

`fmod_audio_tests` covers this without an audio device (`FMODAudio(false)`), with an archive that
holds files back.

## Reference counting

The default `ref_count` policy in `base/intrusive_ptr.h` is non-atomic. Any type whose
`intrusive_ptr`/`ref_counted` handles cross a thread boundary must use `ref_count_atomic`.
Do not blanket-convert main-thread-only types.

## Completions: getting results back to the main thread

Two established mechanisms, pick by shape:

- **Fork-join (same frame)**: `TaskSystem::ParallelFor` blocks until all chunks are done —
  results are simply written into pre-sized output slots (one per index, no locking needed).
  The calling thread participates, so this cannot deadlock even with busy workers.
- **Cross-frame (streaming-style)**: post the completion into an `asio::io_service`
  drained by the main thread (`WorldState::m_dispatcher`, `≤20/frame` in `OnIdle`). This is
  the pattern the terrain three-phase page split uses (`terrain/page.h`), and the shape any
  long-running background work should follow.

## Profiling

`PROFILE_SCOPE` is safe on any thread; each thread accumulates locally and the main
thread merges at `PROFILE_END_FRAME`. The perf overlay (`gxPerf` cvar) shows which thread
a metric ran on ("Multiple" when a scope ran on several, e.g. ParallelFor bodies).

## What we deliberately do NOT do

- **No D3D11 render thread / deferred contexts** — drivers serialize command-list
  submission anyway; the win is not worth double-buffering the scene graph.
- **No thread-safe `signal<>`** — locking would tax every UI event, and cross-thread
  emission is semantically wrong (slots assume main-thread state).
- **No general async asset loading** — streaming workers touch parse-phase data only.
- **No lock-free queues / work stealing** — jobs are chunky (whole emitters, entities,
  tiles); a mutex+condvar queue is invisible in profiles and debuggable.

## World server: shared nav data

Not part of the client model above, recorded here because it constrains any future server
threading work. The world server loads nav mesh, static collision and water once per map
(`MapStaticData`, handed out by `WorldInstanceManager`'s `MapStaticDataRegistry`) and shares
them between all instances of that map.

- **Collision and water are loaded in the background.** `MapStaticDataRegistry::Prepare` reads them on
  a thread of its own, which spreads the files over a few reader threads (`ParallelLoad`). A node prepares
  its persistent maps when it starts, and a shard the realm orders opens in the first world tick after its
  map is there (`WorldInstanceManager::CreateInstanceWhenLoaded`). Dungeon instances still load with the
  first player, but wait for a running preparation. The threads touch only the asset registry and the log.
- **One `dtNavMeshQuery` per map, shared by every instance.** Nav queries are therefore world
  thread only. Raising the world tier's thread count needs a `dtNavMeshQuery` per thread.
- **Door state is per instance** in a `nav::InstanceQueryFilter`, which blocks the baked door
  polys of closed doors. The nav mesh itself never changes when a door opens or closes.
