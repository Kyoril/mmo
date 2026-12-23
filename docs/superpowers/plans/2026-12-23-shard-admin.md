# Shard Admin Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Show shards, world nodes and dungeon instances in the admin panel and steer them there, without loading the realm.

**Architecture:** `ShardDirectory` learns which dungeon instance a player is in and describes the whole pool in one pass. `ClusterReport` turns that into
JSON and keeps the text for 5 seconds; `GET /cluster` returns it. The admin backend caches again and shares requests, the page asks only while visible.

**Tech Stack:** C++17, nlohmann/json, Catch2; Express, React 18, TypeScript, AdminLTE 3.

**Spec:** docs/superpowers/specs/2026-12-23-shard-admin-design.md

## Global Constraints

- No change on the wire between realm and node. Existing REST paths and their answers stay as they are.
- The realm calculates nothing without a request, and at most every 5 seconds. The page asks every 10 seconds, only while visible.
- Code style of CLAUDE.md: Allman braces, tabs, `m_camelCase`, Doxygen on public members.
- Orders for shards and nodes need a super admin, checked in the backend.
- Nothing is pushed.

## Review Focus

- A join fails or a player drops before the node reports the dungeon: no ghost entry stays (task 1).
- A character is held in another shard of the same node: counts once for the node, once for each shard (task 1).
- An order right after a cached answer: the next answer shows it (task 2).
- An older realm without `/cluster`, or one that is down: the page says which of the two (task 4).
- The browser tab is hidden or the page left while a request runs: no further requests, no state update (task 4).

### Task 1: Dungeon instances and one-pass description

**Files:** `src/realm_server/shard_directory.h/.cpp`, `shard_service.h/.cpp`, `player.cpp`; tests `test_shard_directory.cpp`, `test_shard_service.cpp`,
`test_node_retiring.cpp`, `test_shard_closing_service.cpp`

**Produces:**
- `struct DungeonInfo { InstanceId id; MapId mapId; NodeId node; uint32 players; }`
- `struct ClusterInfo { std::vector<NodeInfo> nodes; std::vector<ShardInfo> shards; std::vector<DungeonInfo> dungeons; }`
- `NodeInfo::hostedMaps` (`std::vector<MapId>`)
- `ClusterInfo ShardDirectory::Describe() const`; `List()` and `ListNodes()` return its parts
- `void ShardDirectory::EnterDungeon(uint64 characterGuid, NodeId node, MapId mapId, InstanceId instance, GameTime now)`
- `void ShardDirectory::RemoveDungeon(InstanceId id)`; `MarkOpen` also marks a dungeon as reported
- `ShardService::PlaceInDungeon(uint64 characterGuid, MapId mapId, InstanceId instance, std::optional<NodeId> existingNode)`

- [ ] Tests `[shard_directory]`: two players in one instance give one `DungeonInfo` with 2 players; it stays with 0 players after `MarkOpen` and goes with
  `RemoveDungeon`; without `MarkOpen` it goes with its last player; `RemoveNode` removes it; place in `a` and reservation in a second shard on node A
  give 1 player on the node and 1 in each shard.
- [ ] Implement, adapt callers, run `realm_server_tests.exe`: all pass. Commit.

### Task 2: ClusterReport and GET /cluster

**Files:** create `src/realm_server/cluster_report.h/.cpp`, `src/tests/realm_server_tests/test_cluster_report.cpp`; modify the test `CMakeLists.txt`,
`web_service.h`, `web_client.h/.cpp`, `program.cpp`, `database.h`, `mysql_database.h/.cpp`, `docs/realm_server_api.md`, `docs/world-shards.md`

**Produces:**
- `ClusterReport(const ShardService&, NodeLookup, MapLookup, std::function<GameTime()> now)` with `NodeLookup = std::function<ClusterNode(NodeId)>`
  (`name`, `isDirect`) and `MapLookup = std::function<ClusterMap(MapId)>` (`name`, `isDungeon`)
- `const String& Get()`, `void Invalidate()`, `void AddRegisteredNode(String name)`
- `std::optional<std::vector<String>> IWorldNodeDatabase::ListWorldNames()`

- [ ] Tests `[cluster_report]`: JSON as in the spec; limits `null` with one shard per map; a registered node that is not connected is `offline`, a connected
  one is listed once; `Get` keeps its answer for 4999 ms, recalculates at 5000 ms and after `Invalidate`.
- [ ] Implement, route, invalidate after every successful order, run the suite, build `realm_server`. Commit.

### Task 3: Admin backend

**Files (`H:/mmo-admin`, branch `feature/shard-admin` from `master` after merging `feature/realm-shutdown`):** create `backend/src/realmClient.ts`,
`backend/src/clusterCache.ts`; modify `backend/src/routes/realms.ts`

**Produces:** `GET /api/realms/:id/cluster` -> the realm's answer; 501 if the realm does not know the path, 503 if it cannot be reached, 409 without configuration.
`POST /api/realms/:id/proxy/{shards,nodes}/*` -> 403 without super admin, drops the cached answer.

- [ ] Implement, `npm run build`. Check with a counting stub realm: 20 parallel requests cause 1 request there. Commit.

### Task 4: Admin page

**Files:** create `frontend/src/hooks/useVisiblePolling.ts`, `frontend/src/api/cluster.ts`, `frontend/src/pages/RealmCluster.tsx`; modify `App.tsx`, `RealmDetail.tsx`,
`types/index.ts`, `CLAUDE.md`

- [ ] Implement the page of the spec, `npm run build`, check in the browser: normal, closing, no limit, offline node, refusal, old realm, hidden tab. Commit.

### Task 5: Console commands (own branch after 1 to 4)

`nodes`, `noderetire <name> [seconds]`, `noderetirecancel <name>`, `sharddrain <id>`; new game opcodes with `SeniorGm` rows in `client_opcodes.cpp`, bump of
`mmo::game::ProtocolVersion`, payload tests in `game_protocol_tests`. Planned in detail when it starts, because the version depends on what lands first.
