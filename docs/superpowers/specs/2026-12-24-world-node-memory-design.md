# World node memory: host more maps and instances per node

Status: approved by the user on 2026-12-24.

Decisions marked **(user)** were made by the user. Everything marked **(call)** is a proposal by the
author of this document that the user has not explicitly decided.

## Why

A world node with map 0, 200 players and a few dungeon instances shows about 1.2 GB in Portainer. A
full MMO needs many more shards and dungeon instances per node. **(user)** The node should be as
economical as is still sensible, so that the game scales with as little hardware as possible.

The memory does not follow the players (about 0.1 to 0.2 MB each). It is fixed cost per map and per
instance, and most of it is empty tables or data for places where nobody is.

## Goals

| Measured on Linux, Release | Today | After stage 1 | After stage 2 |
|---|---|---|---|
| Map 0 with 200 bots, no dungeon | 585 MB | at most 460 MB | at most 200 MB |
| First instance of a dungeon map | 129 MB | at most 12 MB | at most 12 MB |
| Every further instance of it | 17 MB | at most 2 MB | at most 2 MB |

Measured after stage 1 (2026-12-24, Linux release build, both builds at the same time on one machine):

| | Before | After stage 1 |
|---|---|---|
| Map 0 with 200 bots, `anon` | 584 MB | 438 MB |
| First instance of the Hollow Choir | 128 MB | 5.8 MB |
| Every further instance of it | 17 MB | 0.8 MB |
| All instances closed | 482 MB stay | 19 MB stay |
| CPU use with 200 bots, 150 s | 12.4 to 9.0 % | 12.2 to 9.0 % |
| Ticks after the login phase | 0.1 to 0.2 ms, longest 3.0 ms | 0.1 ms, longest 2.9 ms |

- Memory of closed instances and maps goes back to the system.
- The game plays as before: same doors, same swimming, same bytes on the wire, and the same paths. The
  one accepted difference is very long detours on large maps, see "Detours" in stage 2.
- No visible hitches, see the limits under "Testing and measuring".

## Non-goals

- Collision data on demand (66 MB on map 0). It is the next candidate after stage 2.
- Smaller nav files or another nav builder output. No map has to be rebuilt.
- Memory of the login and realm server.
- Showing real memory in the admin panel.
- Patching Detour. `deps/recastnavigation` stays as it is.

## Anti-goals

- A creature that walks through a closed door, or stands still, because a nav page was not there.
- Memory saved by making the world thread wait for the disk during normal play.
- A setting that has to be tuned per map or per server for the node to work.

## Today

Heap profile of a node with map 0 and three instances of the Hollow Choir, 2026-12-24:

| What | Size | Why |
|---|---|---|
| Nav tile data, map 0 | 236 MB | all 1449 pages stay loaded; every spawn lies in 9 of them |
| Detour tile table | 104 MB per map | `nav::Map::Map` sizes it for the full 64 x 64 page grid: 1,048,576 tiles of 104 bytes. Map 0 has 370,943 tiles, the dungeon 4,096 |
| Tile bookkeeping, map 0 | 43 MB | per tile one `Tile` object, one hash node and one heap block |
| Collision, map 0 | 66 MB | triangle trees of all meshes |
| Water, map 0 | 49 MB | 16,641 heights per page; 679 of 699 pages have one single height |
| Grids | 16 MB per instance | `SolidVisibilityGrid` and `TiledUnitFinder` are arrays of 1024 x 1024 pointers, almost all null |
| Change bits | 8 KB per object | `FieldMap::m_changes` is a `std::bitset<65536>`; an object has a few hundred fields. An item is 8.5 KB, a creature 10.9 KB, a player 12.4 KB |

Freed memory stays with the process: after all instances were destroyed, glibc kept 400 MB, which
`malloc_trim` returned in 15 ms.

Portainer subtracts the file cache only under cgroup v1. Under v2 its number contains file pages the
kernel can drop at any time, up to 550 MB after a cold start of map 0. The measure for this work is
`anon` from the container's `memory.stat`, or `RssAnon` of the process, never the Portainer number.

## Approaches

1. **Fixed costs first, then nav pages on demand** (picked by the user, both stages planned
   together). Two branches, each measured and shipped on its own. The first is simple and gives the
   most for many dungeon instances; the second gives the most for map 0 and builds on it.
2. Only the fixed costs. Less work, but map 0 stays at about 450 MB, and every node that hosts a
   shard of it pays that.
3. Share the nav data between processes through read-only file mapping. Detour writes links into the
   tile data when it installs a tile, so the pages would be copied anyway.

# Stage 1: fixed costs

Five independent changes and one measurement on one branch, `feature/world-node-memory`. Each has its own commit and test.

## 1.1 Tile table by page count

`nav::Map` counts the pages of the map while it reads the page bitmap. `maxTiles` becomes that count
times 256 (`TilesPerPage` squared) instead of the whole grid. A page can never hold more: `ReadPage`
already rejects a file with a higher tile count.

Map 0 goes from 104 to 37 MB, the Hollow Choir (16 pages) to half a megabyte. The client-side bots, the
editor and `nav_query` use the same class and gain the same.

## 1.2 Sparse grids

A new `SparseGrid<T>` in `src/shared/base/` replaces `Grid<std::unique_ptr<Tile>>` in both classes. It
keeps 32 x 32 blocks of 32 x 32 slots and allocates a block when something is first stored in it. A
lookup stays two array accesses, no hashing. An empty grid costs 8 KB instead of 8 MB.

`TiledUnitFinder::FindUnits` creates a tile for every place it looks at. It must stop doing so and skip
missing tiles. `VisibilityGrid::GetTile` keeps its contract (it creates the tile), because subscribers
and code that compares tile pointers rely on it.

Order of iteration in `ForEachExistingTile` changes from rows to blocks. Nothing may depend on it; the
two callers (searching a lost object, collecting subscribers) do not.

## 1.3 Water pages with one height

A page of `ServerWaterMap` whose heights are all the same float stores that one value and no array. The
comparison is exact, so every answer stays bit-identical except for rounding inside the interpolation,
which disappears. The hash map of quad masks per page becomes an array of 256 masks. A tile index from
the file of 256 or more is rejected with the page; today it lands harmlessly in the hash map.

## 1.4 Change bits by field count

`FieldMap::m_changes` becomes a vector of 64-bit words sized in `Initialize`. The class is also used by
the client and the bots, and the wire format must not change:

- asking for an index beyond the field count returns false, as it does today;
- `DeserializeChanges` may set bits up to the next multiple of eight; the words cover that.

## 1.5 Give memory back

- At start the world server sets glibc's mmap threshold to a fixed 64 KB (`mallopt`) **(call)**. Without
  that, glibc raises it after the first large free, and large blocks then stay in the heap for good. A
  nav page has about 100 KB or more, so in stage 2 a page is usually a mapping of its own, no matter which
  thread read it, and goes back to the system when it is unloaded. If the heap has a free piece that is
  big enough, the page lands there; so stage 2 also has to ask for a trim after it unloaded pages.
- The price of the threshold: a block of 64 KB or more costs system calls and fresh pages every time.
  zlib took four of them for every compressed object update, which raised the CPU use of a node with 200
  bots from about 12 to 15 percent. So the server keeps one zlib stream for all updates
  (`game::UpdateCompressor`); the bytes on the wire stay the same.
- After instances were destroyed, `WorldInstanceManager` calls `malloc_trim(0)` once, 10 seconds later,
  so that several closing instances cost one call. This has to cover both places that destroy instances:
  `DestroyInstance`, and `CheckEmptyDungeonInstances`, which erases them itself. Measured: 1 to 2 ms with
  map 0 loaded, 15 ms when the last map was freed. **(call)** That runs on the world thread.
- Both live in one small function pair in `src/shared/base/` that does nothing on other platforms.

## 1.6 Tick time in the log

Nothing measures today how long a world tick takes, so "no hitches" could not be checked.
`WorldInstanceManager` measures every `Update` and logs one line per minute: average, longest, and the
number of ticks above 30 ms. **(call)** It costs two clock reads per tick. This is the first commit of the
branch, so that the build it is compared with can have it too.

# Stage 2: nav pages on demand

Own branch, `feature/nav-pages-on-demand`, started after stage 1 is merged.

## Behaviour

- **Small maps load completely, as today.** Up to 64 pages **(call)** nothing changes: all pages are
  streamed in when the first instance opens, and they stay. That covers every dungeon.
- **Large maps load what is needed.** Pages within 640 m of a player are requested ahead of time and
  read on the background thread. That distance covers a creature fighting near the player, the 64 m margin
  of a path query and the wider second attempt (one page, 533 m), so none of them has to wait for a file.
  It is about 11 pages per place. All places of map 0 with a spawn together need 32 pages, 23 MB.
- **A query never sees a hole.** Every path, random point and door query first makes sure the pages of
  its area are installed, and reads missing ones on the spot. This rule exists today (`EnsureNavLoaded`)
  and stays the safety net. With the requests ahead of time it only has work to do where no player is, or
  in the moment after a teleport.
- **Unused pages go away.** A page nobody was near and no query touched for five minutes is unloaded.
  The pages a found path crosses count as touched, even outside the query's area. Creatures that wander
  without players keep their pages loaded by asking for paths, 10 pages and 11 MB on map 0.
- **Pages with a door stay.** Doors remember polygons, and Detour gives them new numbers when a page
  is loaded again. A page is pinned for the life of the map data as soon as a door was looked up in it.
  Map 0 has no door today.

## Parts

**`nav::Map`: one buffer per page.** `ReadPage` keeps the file's content as one block, and the tiles
point into it. The map stores per loaded page the block and its tile references; `Tile` and the hash map
of all tiles disappear. Tested with every page of map 0: all 370,943 tiles install, 240 MB instead of
279 MB, and unloading returns the memory at once.

How many pages can be loaded at once is an argument of the `Map` constructor. By default it is all pages
of the map; the bots, `nav_query`, the editor and the benchmarks load whole maps and need that. Only the
page store of a large map passes a limit: 512 pages **(call)**, 14 MB of tile table. `AddPage` must check
whether Detour took each tile. Today a full table would leave a page marked as loaded without its tiles.

When the limit is reached:

- a request ahead of time only takes the place of a page unused for five minutes, otherwise it waits;
- a query takes the place of the page unused for the longest time, but never of a pinned page or one of
  the same query;
- if nothing can go, the page stays absent and is tried again by the next query. That is not the same as
  a broken file, which is logged once and never tried again.

**`nav::PageStreamer`: from a one-time stream to a page store.** Its reader thread stays alive for large
maps and sleeps while there is nothing to read. States per page: absent, requested, read, installing,
installed, failed. New next to the existing methods:

- `Request(area)`: ask for pages ahead of time. Cheap when they are there; also marks them as used.
- `EnsureLoaded(area)`: as today, marks pages as used, and returns whether it had to install anything.
- `Pin(area)`: never unload these.
- `Update(budget, now)`: installs what was read and unloads what is no longer used.

The reader thread still must not log.

**Installing in slices.** The largest page of map 0 (18.8 MB) takes 44 ms to install, more than a tick
of 30 ms. Today that happens once after the start; on demand it would happen while people play. So
installing stops between tiles when the 4 ms budget is used up and goes on in the next tick.
`EnsureLoaded` finishes a half-installed page at once. Until then the page does not count as loaded. The
median page takes 0.1 ms, so this only matters for a handful of pages.

**`WorldInstance` tells where players are.** Once per second every instance passes the positions of its
players to `MapStaticData`, which forwards them as requests. All shards of a map on the node share the
pages. A player who enters the map or is teleported is passed at once.

**`NavMapData::CalculatePath`: the second attempt.** While pages are streaming, a path that stops short
is asked again with one more page around. On a large map that condition would become permanent and double
the cost of every unreachable target, such as a player on a rock. New rule for all maps: ask again only
if widening the area really installed a page. Near players the wider area is already there, so nothing is
read and nothing is asked twice.

**Far-away targets.** If the area of a query covers more than 36 pages (more than about 2.5 km both ways)
**(call)**, only the pages around the start and around the end are loaded, 3 x 3 each, with one warning.
The end is needed because `FindPath` gives up without a polygon there; with it, the unit walks towards
the target as far as it gets, as today.

**Detours.** Today every page is loaded after a while, so a path may lead anywhere within its 256 polygons.
On demand, a way that leaves the box around start and target by more than one page is only found if those
pages happen to be loaded. **(call)** That is accepted: it would be a detour of more than a kilometre, for
example to a far bridge. A creature that chases someone gives up after five seconds without a way, long
before it would walk that far. Fixed routes are checked once before stage 2 is merged: every
leg of every patrol route of map 0 must give the same path on demand as on the complete map.

## What gets slower

- The first query in an area without players may read pages on the world thread: 0.2 ms for the median
  page, about 3 ms for one in a hundred, 60 ms for the largest one, from the file cache. From a cold
  disk it takes longer. It happens right after a teleport, or when a spawn or script sends a creature
  into an area without players. A path that stops short there also reads the ring of pages around it.
- Opening the first instance of map 0 gets faster: 241 MB of nav files are no longer read at start,
  which also shrinks the file cache in Portainer's number.

# Testing and measuring

Unit tests, written before the code:

- `nav_mesh_tests`: table size follows the page count; a map takes all its pages; pages load, unload
  and load again, and paths across the border work after each step; an unused page goes and a used, near
  or pinned one stays; the three rules at the limit; without a limit every page fits;
  a sliced install is finished by `EnsureLoaded`; a broken page is reported once; stopping during a read ends cleanly.
- `game_server_tests`: a closed door still blocks after its surroundings were unloaded and loaded again;
  a creature gets the same path on a map loaded completely and on demand; an unreachable target is not
  asked twice; a target beyond 36 pages still gives a partial path; the unit finder does not create tiles
  by looking; flat and uneven water pages answer as before; the memory is given back after an empty
  dungeon timed out as well as after an ordered close.
- `base_tests`, `game_tests`: `SparseGrid`; `FieldMap` serializes the same bytes as before.

Hidden benchmark in `game_server_tests` (next to `[.map_data_benchmark]`): prints the memory after map
0, after a dungeon, after further instances and after closing them, on Linux and Windows. It replaces the
throwaway probe used for this document.

Before each merge, the build before and the new one run side by side, once each, on this setup:

- login and realm server on Windows, the world node as a Linux Release build in WSL, map 0;
- 200 bots of the bot swarm that quest, fight and travel, spread over the starting areas the way they
  spread themselves. Numbers are read two minutes after the last bot is in;
- in stage 2 additionally one game master character that is ported once to each of the five largest nav
  pages, and one that flies across the map.

| Passed when | Stage 1 | Stage 2 |
|---|---|---|
| `RssAnon` | the table under "Goals" | the table under "Goals" |
| CPU use of the node | within 10 % of the build before | within 10 % of the build before |
| Ticks above 30 ms per minute with 200 bots | not more than before | not more than before |
| Longest tick after a port to the largest page | - | at most 100 ms, once per port |

E2E scenarios for doors, evading and dungeons run once per branch; no new scenario.

# Rollout

Stage 1 ships alone and is watched for a night in production before stage 2 is merged. There is no
switch to turn it off: a rollback is the normal one, the previous images. Neither stage changes files,
databases or the protocol, so nodes of both versions work next to each other.

`CLAUDE.md` (Server Threading, nav mesh streaming) is updated with stage 2.

# Left to the builder

- Names, file layout inside the libraries, and the internal form of the page states.
- How five minutes without use are tracked, as long as tests can drive the clock.
- Whether 1.2's block size changes after measuring.
