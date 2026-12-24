# World Node Memory Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A world node needs at most 460 MB for map 0 with 200 bots and 2 MB per further dungeon instance after stage 1, and at most 200 MB for map 0 after stage 2.

**Architecture:** Stage 1 (tasks 1 to 7) shrinks fixed tables that are almost empty and gives freed memory back to the system. Stage 2 (tasks 8 to 12) loads the nav pages of large maps around players and unloads them again. Each stage is a branch of its own with its own measurement.

**Tech Stack:** C++20, Detour, asio, glibc, Catch2 v2, bot swarm for the acceptance run.

**Spec:** `docs/superpowers/specs/2026-12-24-world-node-memory-design.md`. Numbers of sections below refer to it.

## Global Constraints

- Same bytes on the wire: no opcode, payload or framing changes, no protocol bump. No file format, database or nav builder change. `deps/recastnavigation` stays as it is.
- The client, the editor and the bots use `FieldMap` and `nav::Map` too and must behave as before.
- Memory is measured as `RssAnon` of the process or `anon` of the container, never as Portainer's number.
- No switch and no setting. A rollback is the previous image.
- No exceptions, Allman braces, tabs, `m_camelCase`, Doxygen on public members, copyright line `// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.`
- Suites run from `D:/mmo-node-memory/bin/Debug/<suite>.exe "[tag]"`. The gate runs once per branch, at the end.

## Review Focus

- A nav map whose page bitmap is empty: stays valid and answers every query with "nothing". (Task 2)
- A handler of `FindUnits` that moves a unit into a part of the map where no tile exists yet: no crash, no unit reported twice from its old tile. (Task 3)
- A water page with one deviating height in its last corner: is not taken for flat. (Task 4)
- Field counts around a word boundary (63, 64, 65), and a change mask whose padding bits are set: same bytes, no write outside. (Task 5)
- Dungeons that close every few seconds all day: memory still goes back every ten seconds, it is not put off forever. (Task 6)

---

# Stage 1, branch `feature/world-node-memory`

### Task 1: Tick time in the log (1.6)

**Files:** create `src/shared/game_server/world/tick_statistics.h/.cpp`; modify `world_instance_manager.h/.cpp` (`OnUpdate`); test `src/tests/game_server_tests/tick_statistics_test.cpp`.

**Interfaces (produces):**

```cpp
class TickStatistics final
{
public:
	using Clock = std::chrono::steady_clock;
	struct Summary { uint32 ticks; double averageMs; double longestMs; uint32 slowTicks; };
	/// Counts one tick. Returns the figures of the period and starts a new one once a minute has passed since its first tick began.
	std::optional<Summary> Add(Clock::time_point begin, Clock::time_point end);
};
```

A tick is slow above 30 ms (exactly 30 ms is not). `OnUpdate` measures the call of `Update` and logs
`World ticks of the last minute: <ticks>, average <x.x> ms, longest <x.x> ms, <n> over 30 ms` with `ILOG`.

- [ ] **Step 1: Failing tests** `[tick_statistics]`: no summary before the minute is over; ticks of 10, 30, 31 and 49 ms give 4 ticks, average 30, longest 49, 2 slow; the next period starts empty.
- [ ] **Step 2:** red (does not compile). **Step 3:** implement and wire. **Step 4:** green.
- [ ] **Step 5: Commit** `feat: the world server logs how long its ticks take`. The build of this commit is "before" in task 7.

### Task 2: Tile table by page count (1.1)

**Files:** modify `src/shared/nav_mesh/map.cpp` (constructor); test `src/tests/nav_mesh_tests/map_loading_tests.cpp`.

`maxTiles` = `max(1, pageCount) * TilesPerPage * TilesPerPage`.

- [ ] **Step 1: Failing tests** `[nav_mesh]`: a map with pages (31,32), (32,32), (33,32) has `GetNavMesh().getMaxTiles() == 3 * 256`; after `LoadAllPages() == 3` every one of the 768 tiles is found with `getTileRefAt(x, y, 0) != 0` and a path from the first to the last page arrives; a map with a page flag and an empty bitmap is valid, loads 0 pages and finds nothing.
- [ ] **Step 2:** red at the table size. **Step 3:** implement. **Step 4:** whole `nav_mesh_tests` green.
- [ ] **Step 5: Commit** `perf: the nav tile table is sized for the pages a map has`.

### Task 3: Sparse grids (1.2)

**Files:** create `src/shared/base/sparse_grid.h`; modify `solid_visibility_grid.h/.cpp`, `tiled_unit_finder.h/.cpp`; tests `src/tests/base_tests/test_sparse_grid.cpp`, `src/tests/game_server_tests/world_grid_bounds_test.cpp`.

**Interfaces (produces):**

```cpp
/// A two-dimensional grid of T of which only a few places are used. Not thread safe.
template <class T> class SparseGrid final : public NonCopyable
{
public:
	static constexpr size_t BlockLength = 32;
	SparseGrid(size_t width, size_t height);
	size_t GetWidth() const;   size_t GetHeight() const;
	size_t GetCount() const;                       // elements that exist
	T* Find(size_t x, size_t y) const;             // null if nothing is there or the place is outside
	T& GetOrCreate(size_t x, size_t y);            // the place must be inside
	template <class Handler> void ForEach(Handler&& handler) const;   // handler(T&); it may create elements
};
```

`TiledUnitFinder` gains `[[nodiscard]] size_t GetTileCount() const`. `FindUnits` uses `Find` and skips what is
missing; the watcher keeps creating tiles because it subscribes to them. `SolidVisibilityGrid::GetTile` keeps
creating and calls `SetPosition` for a new tile only.

- [ ] **Step 1: Failing tests** `[sparse_grid]`: empty grid finds nothing and counts 0; an element keeps its address when others are created around it and in other blocks; width 33 and height 1 work at x = 32; `ForEach` reaches every element once, also when the handler creates one; outside is null.
- [ ] **Step 2: Failing tests** `[world_grid]`: searching a circle of 100 m on an empty finder leaves `GetTileCount() == 0`; a handler that relocates another unit 5 km away and calls `UpdatePosition` does not disturb the search.
- [ ] **Step 3:** red. **Step 4:** implement. **Step 5:** `base_tests` and `game_server_tests "[world_grid]"` green.
- [ ] **Step 6: Commit** `perf: world grids only take memory where something is`.

### Task 4: Water pages with one height (1.3)

**Files:** modify `src/shared/game_server/world/server_water_map.h/.cpp`; test `src/tests/game_server_tests/server_water_map_test.cpp` (writes page files into a temporary folder, like `NavDataDirectory` in `map_loading_tests.cpp`).

`PageWater` becomes `std::array<uint64, 256> quadMasks{}`, `float flatHeight`, `std::vector<float> vertexHeights` (empty means flat). Heights are compared with `==`.

- [ ] **Step 1: Failing tests** `[server_water]`: on a flat page of height 12.3456f the surface at 200 positions is exactly 12.3456f; a tile index of 256 rejects the page (no water on it).
- [ ] **Step 2: Tests that hold before and after:** water only in the quads of the mask; a page with a slope interpolates as computed by hand; one deviating height in the last corner is seen there; a page without water has none; no page file is ocean at sea level.
- [ ] **Step 3:** the first two red, the others green. **Step 4:** implement. **Step 5:** all green.
- [ ] **Step 6: Commit** `perf: a water page with one height stores one height`.

### Task 5: Change bits by field count (1.4)

**Files:** modify `src/shared/game/field_map.h`; test `src/tests/game_tests/test_field_map.cpp`.

`m_changes` becomes `std::vector<uint64>` with `(numFields + 63) / 64` words. `IsFieldMarkedAsChanged` is false
and `MarkAsChanged` does nothing for an index at or beyond the field count.

- [ ] **Step 1: Failing test** `[field_map]`: `sizeof(FieldMap<uint32>) <= 64`.
- [ ] **Step 2: Tests that hold before and after**, for 1, 63, 64, 65 and 130 fields: the bytes of `SerializeChanges` after changing the first, the last and one middle field equal a byte string built by hand in the test, and reading them gives the same map; `MarkAllAsChanged` writes every field; first and last changed field are right; a mask with padding bits set reads as one without, `HasChanges` included.
- [ ] **Step 3:** red where new. **Step 4:** implement. **Step 5:** `game_tests` green.
- [ ] **Step 6: Commit** `perf: change bits take as much memory as an object has fields`.

### Task 6: Give memory back (1.5)

**Files:** create `src/shared/base/heap_memory.h/.cpp`, `src/shared/game_server/world/heap_release_timer.h`; modify `src/world_server/main.cpp`, `world_instance_manager.h/.cpp`; test `src/tests/game_server_tests/heap_release_timer_test.cpp`.

**Interfaces (produces):**

```cpp
void MapLargeBlocksSeparately();   // mallopt(M_MMAP_THRESHOLD, 64 * 1024) on glibc, otherwise nothing
void ReleaseUnusedHeap();          // malloc_trim(0) on glibc, otherwise nothing

class HeapReleaseTimer final
{
public:
	static constexpr GameTime Delay = 10000;
	void OnMemoryFreed(GameTime now);          // starts the delay unless it already runs
	[[nodiscard]] bool IsDue(GameTime now);    // true once per started delay
};
```

`main` calls `MapLargeBlocksSeparately()` first of all. The manager connects `OnMemoryFreed` to its own
`instanceDestroyed`, which both ways of destroying an instance fire, and calls `ReleaseUnusedHeap()` at the end of
`Update` when `IsDue`.

- [ ] **Step 1: Failing tests** `[heap_release]`: nothing is due without a closed instance; due after 10 s, not after 9,999 ms, and only once; several closed instances are one release; instances closing every 3 s for a minute give 5 releases or more.
- [ ] **Step 2:** red. **Step 3:** implement and wire. **Step 4:** green. The wiring itself is proven in task 7: `RssAnon` falls after closing instances.
- [ ] **Step 5: Commit** `perf: memory of closed instances goes back to the system`.

### Task 7: Measure, review, merge

**Files:** create `src/tests/game_server_tests/test_world_memory_benchmark.cpp` (hidden, `[.world_memory_benchmark]`, same environment variables as `test_map_data_load_benchmark.cpp` plus `MMO_PROJECT_BENCH_DIR` for the project data); update the spec's goals table with measured values, the memory notes.

- [ ] **Step 1:** The benchmark prints the private memory (`RssAnon`, `PrivateUsage` on Windows) after: project data, map 0, first, second and third Hollow Choir, closing the dungeons, closing map 0.
- [ ] **Step 2:** Linux Release build in WSL of task 1's commit and of the branch; benchmark on both, then 200 bots on both, one after the other.
- [ ] **Step 3:** Compare with the table "Passed when" in the spec: at most 460 MB, first dungeon at most 12 MB, further ones 2 MB, CPU within 10 %, not more ticks above 30 ms.
- [ ] **Step 4:** E2E scenarios for doors, evading and dungeons; code review by a fresh reviewer; gate.
- [ ] **Step 5:** Ask the user, then merge into the local `develop`.

---

# Stage 2, branch `feature/nav-pages-on-demand`

Starts after stage 1 has run in production for a night. Interfaces are checked against the code again at that point.

### Task 8: One buffer per nav page

**Files:** `src/shared/nav_mesh/map.h/.cpp`, `tile.h/.cpp` (goes away); tests `map_loading_tests.cpp`.

```cpp
struct PageData { struct Tile { int32 x, y; uint32 offset, size; }; int32 x, y; std::vector<uint8> content; std::vector<Tile> tiles; };
explicit Map(const std::string& mapName, uint32 maxLoadedPages = 0);      // 0: room for all pages of the map
enum class InstallResult : uint8 { Installed, Unfinished, Full, Failed };
InstallResult InstallPage(PageData& page, std::chrono::steady_clock::time_point deadline);   // goes on where the last call stopped
bool AddPage(PageData&& page);                                             // InstallPage without a deadline
```

- [ ] **Tests:** paths across a page border work after load, unload and load again; an unfinished page is not `IsPageLoaded` and finishes; a third page on a map limited to two is `Full` and leaves no tiles behind; a repeated tile is ignored; a tile Detour refuses makes the page `Failed` without tiles; unloading frees the content (its size is reported by `GetLoadedBytes()`).
- [ ] **Commit** `perf: a nav page is one block of memory`.

### Task 9: The streamer becomes a page store

**Files:** `src/shared/nav_mesh/page_streamer.h/.cpp`; tests `test_page_streamer.cpp`.

```cpp
enum class PagePolicy : uint8 { KeepAll, OnDemand };
PageStreamer(Map& map, PagePolicy policy);
void Request(float minX, float minZ, float maxX, float maxZ);              // OnDemand only
bool EnsureLoaded(float minX, float minZ, float maxX, float maxZ);         // true if it installed something
void Pin(float minX, float minZ, float maxX, float maxZ);
void Update(std::chrono::steady_clock::duration budget, std::chrono::steady_clock::time_point now);
```

Unused means five minutes without `Request`, `EnsureLoaded` or a path over the page. The reader thread sleeps on a
condition variable and never logs.

- [ ] **Tests:** requested pages arrive without a query; an unused one goes after five minutes, one that is requested, queried or pinned stays; at the limit a request waits, a query replaces the page unused for the longest time, never a pinned one or one of its own area, and tries again later if nothing can go; a broken file is reported once; stopping during a read ends; `KeepAll` behaves as the tests of today say.
- [ ] **Commit** `feat: nav pages can be loaded and unloaded while the map is in use`.

### Task 10: Queries on demand

**Files:** `map_static_data.h/.cpp`, `world_instance.cpp` (`NavMapData`), `src/shared/nav_mesh/map.h` (`FindPath` reports the pages of its polygons); tests `map_static_data_test.cpp`.

Maps with more than 64 pages are `OnDemand` with 512 pages at most; all others `KeepAll`. A query area of more than
36 pages loads 3 x 3 pages around the start and around the end. The second attempt only happens if widening the area installed a page.
`AddNavObstacle` pins its area.

- [ ] **Tests:** same path on a complete and on a demand map; an unreachable target is asked once; a target 60 pages away gives a partial path; a closed door blocks after its surroundings were unloaded and loaded again; door state stays per instance.
- [ ] **Commit** `perf: large maps keep only the nav pages that are used`.

### Task 11: Pages around players

**Files:** `world_instance.h/.cpp`, `map_static_data.h/.cpp`; test in `map_static_data_test.cpp`.

`void MapStaticData::RequestAround(const Vector3& position)` requests 640 m around it. `WorldInstance::Update` calls it for every player
once per second, and at once when a player enters or is teleported.

- [ ] **Tests:** a player entering has their surroundings requested in the same tick; two instances share the pages; nobody there and five minutes later they are gone.
- [ ] **Commit** `feat: nav pages are loaded ahead of players`.

### Task 12: Measure, review, merge

- [ ] Every leg of the 21 patrol routes of map 0 gives the same path on demand as on the complete map (one-off, hidden test).
- [ ] The acceptance run of the spec with 200 bots, the ports to the five largest pages and the flight across the map: at most 200 MB, longest tick after a port at most 100 ms.
- [ ] `CLAUDE.md` (Server Threading, nav mesh streaming), memory notes, E2E, review, gate, ask the user, merge.
