# World Shards (Project 1) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** One realm runs several shards of a persistent map on a pool of world nodes and assigns players to them by group, last shard, friends, language and fill level, with a login queue when the pool is full.

**Architecture:** All decisions live on the realm in small classes without network or database: pure planning functions, a directory of nodes, shards and places, a login queue, and a `ShardService` that ties them together behind an `IShardNodeLink` interface. `Player` asks the service for a place at login and on each map transfer. World nodes only carry out orders: create the shard with this id, move this player when they are free.

**Tech Stack:** C++17, asio, Catch2, Lua (Glue UI, E2E scenarios), PowerShell (E2E stack).

**Spec:** `docs/superpowers/specs/2026-12-21-world-shards-design.md`, Part B. Part A is the frame only.

## Global Constraints

- Defaults: `maxShardsPerMap` 1, `softLimit` 150, `hardLimit` 200, `emptyShardTimeout` 10 min, node `playerCapacity` 400.
- With `maxShardsPerMap = 1` no limit applies and no queue exists; players notice no difference to today.
- A character already in the game always gets a place, never a queue. The in-game result type has no "queued" value.
- A node never picks or creates a shard of a persistent (`GLOBAL`) map on its own.
- Players see no shard ids, names or lists. Player-facing strings are keys present in all four locales (`deDE`, `enUS`, `frFR`, `ruRU`); German addresses the player with Ihr/Euch.
- Realm and node stay single-threaded. Everything new runs on the io thread.
- No exceptions, Allman braces, tabs, `m_camelCase`, Doxygen on public members, the copyright header.
- Bump `mmo::auth::ProtocolVersion` (now `0x0D`) and `mmo::game::ProtocolVersion` (now `0x30`) once each on this branch, run `python tools/protocol_version_check.py --update`, and extend that one row in `docs/protocol_versions.md` with each later task.
- New opcodes go at the end of their enum.
- No database migration.
- Work on `feature/world-shards` in `D:/mmo-world-shards`. UI and locale files are in the `data/client` submodule: commit there on a branch of the same name first, then commit the pointer. Never push.
- Build and test: `cmake --build build --config Debug -t realm_server_tests`, then `./bin/Debug/realm_server_tests "[tag]"`.

## Review Focus

1. A player relogs within a second and lands on another node while the old one is still saving: they must get the newest state and the old node must not overwrite it. (Task 3)
2. A node dies while players are joining it: they must reach character selection instead of an endless loading screen. (Task 2)
3. A whole group logs in at the same moment while its shard is still being created: all must end up in that one shard. (Task 9)
4. A queued player gets a place but their client is gone: the place must go to the next in line. (Task 9)
5. A player logs out or leaves the group while a group move is pending: no move and no leaked reservation. (Task 11)

## File Structure

| File (`src/realm_server/`) | Responsibility |
|---|---|
| `character_snapshot.h/.cpp` | copies a node's character state into the realm's cached `CharacterData` |
| `character_ownership.h/.cpp` | which node still owns a character; callers wait for the release |
| `shard_assignment.h/.cpp` | pure rules: which shard, which node |
| `shard_directory.h/.cpp` | nodes, shards, places, reservations, last shard, change limiter |
| `login_queue.h/.cpp` | first come, first served per map |
| `shard_service.h/.cpp` | runs assignment, creation, closing, queue and group moves |
| `world_shard_link.h/.cpp` | `IShardNodeLink` on top of `WorldManager` |

Each gets `src/tests/realm_server_tests/test_<name>.cpp`; add the `.cpp` files except `world_shard_link.cpp` to `target_sources` there.

---

### Task 1: Character data survives a map transfer

**Files:**
- Create: `src/realm_server/character_snapshot.h`, `.cpp`
- Modify: `src/realm_server/player.cpp:2800-2870` (`NotifyCharacterUpdate`)
- Test: `src/tests/realm_server_tests/test_character_snapshot.cpp`, `e2e/scenarios/transfer_keeps_character.lua`

**Interfaces:**
- Produces: `void ApplyCharacterSnapshot(CharacterData& data, const GamePlayerS& character);`

- [ ] **Step 1: Set up the worktree** (submodules from the local repositories, `-DMMO_BUILD_CLIENT=ON -DMMO_BUILD_BOTS=ON -DMMO_WITH_DEV_COMMANDS=ON`). Check that `realm_server_tests` builds and passes unchanged.
- [ ] **Step 2: Write the failing test** `"A snapshot carries bank slots, emotes, mood and poses"` `[character_snapshot]`. Create the `GamePlayerS` the way `test_character_spell_cache.cpp` does.

```cpp
character.Set<uint32>(object_fields::BankBagSlotCount, 3);
character.Set<uint32>(object_fields::MoodEmote, 11);
character.Set<uint32>(object_fields::IdlePoseEmote, 12);
character.Set<uint32>(object_fields::SitPoseEmote, 13);
character.Set<uint32>(object_fields::SleepPoseEmote, 14);
character.SetKnownEmotes({ 21, 22 });
ApplyCharacterSnapshot(data, character);
CHECK(data.bankBagSlotCount == 3);
CHECK(data.moodEmote == 11);
CHECK(data.idlePoseEmote == 12);
CHECK(data.sitPoseEmote == 13);
CHECK(data.sleepPoseEmote == 14);
CHECK(std::set<uint32>(data.emoteIds.begin(), data.emoteIds.end()) == std::set<uint32>{ 21, 22 });
```

- [ ] **Step 3: Run it.** Expected: does not compile, `ApplyCharacterSnapshot` is missing.
- [ ] **Step 4: Implement.** Move the plain field copies out of `NotifyCharacterUpdate` into the function and add the fields above. Class switch, action bars, `isGameMaster`, map and instance stay in `Player`.
- [ ] **Step 5: Audit the rest of `CharacterData`** (`src/shared/game_server/character_data.h:120-187`): for `timePlayed`, `rewardedQuestIds`, `repeatableQuestResets`, `questStatus`, `configuration` and `guildId`, find the code that updates the realm's copy. For each field without one, add the assertion and the copy.
- [ ] **Step 6: Run** `"[character_snapshot]"`. Expected: PASS.
- [ ] **Step 7: E2E scenario.** Buy a bank slot, `GM.Worldport` to map 1 and back to map 0 twice, assert that the slot count is unchanged. Add a bot API function for the count if there is none. Expected: exit 0.
- [ ] **Step 8: Commit** `fix(realm): keep bank slots, emotes and poses across map transfers`

### Task 2: No endless loading screen when a node is lost

**Files:**
- Modify: `src/realm_server/join_callback_registry.h/.cpp`, `src/realm_server/world.cpp` (`Destroy`), `src/realm_server/player.cpp` (`OnWorldDestroyed`, `OnWorldTransferAborted`)
- Test: `src/tests/realm_server_tests/test_join_callback_registry.cpp`

**Interfaces:**
- Produces: `size_t JoinCallbackRegistry::FailAll();` answers every pending request with `success = false` and returns their number; `void Player::ReturnToCharacterSelection(game::player_login_response::Type reason);`

- [ ] **Step 1: Write the failing tests**: `"FailAll answers every pending join once"` (two characters, both callbacks get `false`, a second `FailAll()` returns 0) and `"A callback may register a new join during FailAll"` (the new request stays pending).
- [ ] **Step 2: Run** `"[join_callback_registry]"`. Expected: does not compile.
- [ ] **Step 3: Implement `FailAll`.** Move the map out under the lock and invoke outside it. `World::Destroy` calls it after the world has left the `WorldManager`, so a retry cannot pick the dead node.
- [ ] **Step 4: Move the body of `Player::OnWorldDestroyed` into `ReturnToCharacterSelection`**, which sends `EnterWorldFailed`; the client already handles that packet while in the world. `OnWorldTransferAborted` calls it instead of sending `TransferAborted`, which no client reads.
- [ ] **Step 5: Run the suite.** Expected: PASS.
- [ ] **Step 6: Commit** `fix(realm): answer pending joins and aborted transfers when a node is lost`

### Task 3: One node owns a character at a time

**Files:**
- Create: `src/realm_server/character_ownership.h`, `.cpp`
- Modify: `src/realm_server/player.cpp` (`OnEnterWorld`, both `World::Join` call sites), `src/realm_server/world.cpp` (`OnPlayerCharacterLeft`, `Destroy`), `src/realm_server/program.cpp`
- Test: `src/tests/realm_server_tests/test_character_ownership.cpp`

**Interfaces:**
- Produces:

```cpp
using NodeId = uint64; // World::GetWorldId(), new getter for m_worldId

class CharacterOwnership final : public NonCopyable
{
public:
	void Acquire(uint64 characterGuid, NodeId node);
	/// Ignored unless node is the current owner.
	void Release(uint64 characterGuid, NodeId node);
	void ReleaseNode(NodeId node);
	/// Calls released at once if nobody owns the character, otherwise after the release.
	void WhenReleased(uint64 characterGuid, std::function<void()> released);
	[[nodiscard]] std::optional<NodeId> GetOwner(uint64 characterGuid) const;
};
```

- [ ] **Step 1: Write the failing tests**: free character calls back at once; an owned one only after `Release`; `Release` by another node changes nothing; `ReleaseNode` frees all of its characters and no others; a callback may call `Acquire`.
- [ ] **Step 2: Run** `"[character_ownership]"`. Expected: does not compile.
- [ ] **Step 3: Implement the class.**
- [ ] **Step 4: Wire it.** `Acquire` right before `World::Join`; `Release` in `OnPlayerCharacterLeft` before the player lookup, because the session may already be gone; also on a failed join; `ReleaseNode` in `World::Destroy`. `OnEnterWorld` wraps its database request in `WhenReleased`. The node sends the character data before `PlayerCharacterLeft`, and database work of one character runs in order, so the load sees the final save.
- [ ] **Step 5: Run the suite and the E2E scenario `duplicate_login`.** Expected: PASS.
- [ ] **Step 6: Commit** `fix(realm): load a character only after its previous node released it`

### Task 4: A node that loses the realm discards everything

**Files:**
- Modify: `src/world_server/realm_connector.h/.cpp` (`connectionLost`, `connectionMalformedPacket`), `src/shared/game_server/world/world_instance_manager.h/.cpp`
- Test: `src/tests/game_server_tests/world_instance_manager_test.cpp` (create, or extend the existing test of that class)

**Interfaces:**
- Produces: `void WorldInstanceManager::DestroyAllInstances();` fires `instanceDestroyed` for each.

- [ ] **Step 1: Write the failing test** `"DestroyAllInstances removes every instance and reports each"`: two instances, two signals, `GetInstanceById` returns null for both.
- [ ] **Step 2: Run it.** Expected: does not compile.
- [ ] **Step 3: Implement**, then add `RealmConnector::DiscardWorld()`: remove all players without sending anything, then `DestroyAllInstances()`. Both connection callbacks post it to the io context instead of running it inline, because they can fire from inside a packet handler. It must finish before the reconnect logs in.
- [ ] **Step 4: Check by hand.** Start the E2E stack, enter the world, restart only the realm. Expected: the node logs the discard, reconnects, and a new login works without the "stale" warning in `OnPlayerCharacterJoin`.
- [ ] **Step 5: Commit** `fix(world): discard characters and instances when the realm link drops`

### Task 5: Assignment and placement rules

**Files:**
- Create: `src/realm_server/shard_assignment.h`, `.cpp`
- Test: `src/tests/realm_server_tests/test_shard_assignment.cpp`

**Interfaces:**
- Produces:

```cpp
struct ShardLimits { uint32 maxShardsPerMap = 1; uint32 softLimit = 150; uint32 hardLimit = 200; GameTime emptyShardTimeout = 10 * constants::OneMinute; };
enum class ShardState : uint8 { Creating, Open, Draining };

/// One shard of the requested map, seen by the requesting player.
struct ShardView { InstanceId id; ShardState state; uint32 players; bool nodeFull; uint32 friends; uint32 guildMates; uint32 sameLanguage; };
struct NodeView { NodeId id; uint32 players; uint32 capacity; uint32 instances; bool hostsMap; bool hasShardOfMap; };
struct AssignmentInput { std::vector<ShardView> shards; std::vector<NodeView> nodes; InstanceId groupShard; InstanceId lastShard; ShardLimits limits; };

enum class AssignmentRule : uint8 { Single, Group, Return, Score, NewShard, Overflow };
struct JoinShard { InstanceId id; AssignmentRule rule; };
struct OpenShard { NodeId node; AssignmentRule rule; };
struct NoNode {};
struct WorldFull {};
using InGamePlan = std::variant<JoinShard, OpenShard, NoNode>;
using LoginPlan = std::variant<JoinShard, OpenShard, NoNode, WorldFull>;

[[nodiscard]] InGamePlan PlanInGame(const AssignmentInput& input);
[[nodiscard]] LoginPlan PlanLogin(const AssignmentInput& input);
/// minFreePlaces 0 = ignore the capacity (dungeons, first shard of a map).
[[nodiscard]] std::optional<NodeId> ChooseNode(const std::vector<NodeView>& nodes, uint32 minFreePlaces);
/// The leader's shard if on this map, else the one with most members, on a tie the smallest id; nil if none.
[[nodiscard]] InstanceId FindGroupShard(uint64 leader, const std::map<uint64, InstanceId>& memberShards);
```

- [ ] **Step 1: Write the failing tests**, one `TEST_CASE` per line, tag `[shard_assignment]`, limits 150/200 and `maxShardsPerMap` 3 unless noted:

| Case | Expected |
|---|---|
| no shard yet, one node, even at full capacity | `OpenShard` on it, both plans |
| no node hosts the map | `NoNode`, both plans |
| `maxShardsPerMap` 1, 500 players inside, node full | `JoinShard`, rule `Single`, both plans |
| group shard has 199 players / 200 players | rule `Group` / a later rule |
| group shard `Draining`, below the hard limit | rule `Group` |
| last shard has 199 players and other shard has 5 friends | last shard, rule `Return` |
| last shard `Draining` | not chosen |
| group shard and last shard differ | group shard |
| 1 friend in A, 1 guild mate in B | A (friend 2 points, guild mate 1) |
| 2 guild mates in A, 1 friend in B, equal language share, B fuller | tie on points: B |
| no friends; A 10 of 20 same language, B 10 of 100 | A (share, not number) |
| no friends, equal share; A 40, B 90 players | B |
| 6 German players, one shard of 30 English players | that shard, no new one |
| all shards at 150, 2 of 3 shards exist | `OpenShard`, rule `NewShard` |
| all at 150 or more, 3 of 3 exist: 180, 160, 170 | the one with 160, rule `Overflow` |
| all at 200, 3 of 3 exist | `PlanLogin`: `WorldFull`; `PlanInGame`: least full shard |
| shard with 10 players on a full node, no other node | `PlanLogin`: `WorldFull`; `PlanInGame`: joins it |
| shard `Creating` with free places | may be chosen like `Open` |
| only `Draining` shards left, node available | `OpenShard`, even at `maxShardsPerMap` |

  And `[shard_placement]` for `ChooseNode`: 100/400 before 50/100; 100/400 and 120/400 (within 10 percentage points) prefers the one without a shard of the map; the same with equal shards prefers fewer instances; a node with 74 free places is skipped at `minFreePlaces` 75; a node that does not host the map is never chosen.
- [ ] **Step 2: Run.** Expected: does not compile.
- [ ] **Step 3: Implement.** Both plans share the rules through one internal function and differ only when nothing is below the hard limit. `NewShard` uses `minFreePlaces = softLimit / 2`. The first shard of a map uses 0. "Similar load" means within 10 percentage points of the lowest load. Draining shards do not count towards `maxShardsPerMap`.
- [ ] **Step 4: Run** `"[shard_assignment],[shard_placement]"`. Expected: PASS.
- [ ] **Step 5: Commit** `feat(realm): shard assignment and node placement rules`

### Task 6: Shard directory

**Files:**
- Create: `src/realm_server/shard_directory.h`, `.cpp`
- Test: `src/tests/realm_server_tests/test_shard_directory.cpp`

**Interfaces:**
- Consumes: the types of Task 5.
- Produces:

```cpp
struct ShardInfo { InstanceId id; MapId mapId; NodeId node; ShardState state; uint32 players; std::map<LocaleIndex, uint32> languages; GameTime emptySince; };
enum class SocialRelation : uint8 { None, GuildMate, Friend };
using RelationLookup = std::function<SocialRelation(uint64 characterGuid, uint64 otherGuid)>;

class ShardDirectory final : public NonCopyable
{
public:
	void SetNode(NodeId node, std::vector<MapId> hostedMaps, uint32 playerCapacity);
	std::vector<InstanceId> RemoveNode(NodeId node);
	InstanceId AddShard(MapId mapId, NodeId node, GameTime now); // new random id, state Creating
	void MarkOpen(InstanceId id);
	bool SetDraining(InstanceId id);
	void RemoveShard(InstanceId id);
	/// Takes a place: replaces the character's previous place and uses up its reservation.
	void Enter(uint64 characterGuid, InstanceId shard, LocaleIndex locale, GameTime now);
	void EnterDungeon(uint64 characterGuid, NodeId node); // counts for the node only
	void Leave(uint64 characterGuid, GameTime now);
	void Reserve(uint64 characterGuid, InstanceId shard);
	void ClearReservation(uint64 characterGuid);
	[[nodiscard]] InstanceId GetReservation(uint64 characterGuid) const;
	[[nodiscard]] InstanceId GetShardOf(uint64 characterGuid) const;
	[[nodiscard]] InstanceId GetLastShard(uint64 characterGuid, MapId mapId) const;
	/// True after 3 shard changes on this map within 30 minutes.
	[[nodiscard]] bool IsGroupRulePaused(uint64 characterGuid, MapId mapId, GameTime now) const;
	[[nodiscard]] AssignmentInput BuildInput(uint64 characterGuid, MapId mapId, LocaleIndex locale, const ShardLimits& limits, const RelationLookup& relation) const;
	/// Empty shards to close: Draining at once, others after the timeout, never the last of a map.
	[[nodiscard]] std::vector<InstanceId> CollectClosable(GameTime now, const ShardLimits& limits) const;
	[[nodiscard]] std::vector<ShardInfo> List() const;
	[[nodiscard]] std::optional<ShardInfo> Find(InstanceId id) const;
};
```

- [ ] **Step 1: Write the failing tests** `[shard_directory]`: places count from `Enter`; a reservation counts as a player and `Enter` does not count it twice; `BuildInput` leaves out the requesting character's own place and reservation; a second `Enter` frees the first place; the last shard survives `Leave` and is forgotten with `RemoveShard`; `RemoveNode` removes shards, places and reservations; dungeon players raise the node's load but no shard's; friends, guild mates and languages are counted per shard; the 3rd change within 30 minutes pauses the group rule, returning to the same shard does not count, the pause ends 30 minutes after the first of the three; `CollectClosable` for an extra shard at 9:59 and 10:00 minutes, a draining one at once, never the last shard of a map, never one with a reservation.
- [ ] **Step 2: Run.** Expected: does not compile.
- [ ] **Step 3: Implement.** Time is always a parameter; the class has no clock.
- [ ] **Step 4: Run.** Expected: PASS.
- [ ] **Step 5: Commit** `feat(realm): shard directory`

### Task 7: Login queue

**Files:**
- Create: `src/realm_server/login_queue.h`, `.cpp`
- Test: `src/tests/realm_server_tests/test_login_queue.cpp`

**Interfaces:**
- Produces:

```cpp
class LoginQueue final : public NonCopyable
{
public:
	uint32 Join(uint64 characterGuid, MapId mapId); // 1-based position; an existing entry keeps its position
	bool Leave(uint64 characterGuid);
	[[nodiscard]] std::optional<uint64> Front(MapId mapId) const;
	[[nodiscard]] uint32 GetPosition(uint64 characterGuid) const; // 0 = not queued
	[[nodiscard]] uint32 GetLength(MapId mapId) const;
	[[nodiscard]] std::vector<MapId> GetMaps() const;
	/// Entries whose position changed since the last call.
	std::vector<std::pair<uint64, uint32>> TakeChangedPositions();
};
```

- [ ] **Step 1: Write the failing tests** `[login_queue]`: order and positions; leaving in the middle moves only those behind; two maps do not affect each other; joining twice keeps the position; joining for another map leaves the first queue; `TakeChangedPositions` reports each change once.
- [ ] **Step 2: Run** (does not compile), **implement, run again** (PASS).
- [ ] **Step 3: Commit** `feat(realm): login queue`

### Task 8: Nodes carry out shard orders

**Files:**
- Modify: `src/shared/auth_protocol/auth_protocol.h`, `src/shared/game_server/world/world_instance.h/.cpp`, `world_instance_manager.h/.cpp`, `src/world_server/realm_connector.h/.cpp` (join at 630-680, `PropagateHostedMapIds`), `src/world_server/configuration.cpp:21`, `src/realm_server/world.h/.cpp`
- Test: the `WorldInstanceManager` test of Task 4

**Interfaces:**
- Produces, protocol:
  - `realm_world_packet::CreateShard`: `InstanceId`, `uint32 mapId`. Success is the existing `InstanceCreated`.
  - `world_realm_packet::ShardCreateFailed`: `InstanceId`.
  - `world_realm_packet::PropagateMapList` gains a trailing `uint32 playerCapacity`.
  - Closing uses the existing `ResetInstance`, which the node refuses while players are inside.
- Produces, code:

```cpp
WorldInstance* WorldInstanceManager::CreateInstanceWithId(MapId mapId, InstanceId id); // null if the id is nil or exists, or the map is unknown; CreateInstance(MapId) stays
void World::RequestShard(InstanceId id, MapId mapId) const; // replaces RequestMapInstanceCreation
uint32 World::GetPlayerCapacity() const;
const std::vector<MapId>& World::GetHostedMaps() const;
signal<void(World&)> World::hostingChanged;
signal<void(World&, InstanceId)> World::instanceCreated, World::instanceDestroyed, World::shardCreateFailed;
```

- [ ] **Step 1: Write the failing tests**: an instance created with an id has it; a duplicate id gives null; an unknown map gives null and fires no `instanceCreated`.
- [ ] **Step 2: Run** (fails), **implement** the manager part, **run again** (PASS).
- [ ] **Step 3: Node side.** Handle `CreateShard`: refuse with `ShardCreateFailed` if the map is not in `hostedMaps` or creation returns null. In `OnPlayerCharacterJoin`, a `GLOBAL` map requires an existing instance with the given id, otherwise `PlayerCharacterJoinFailed`. Dungeon maps keep their behaviour. Remove `GetInstanceByMap`. The default of `playerManager.maxCount` becomes 400 and is what the node reports.
- [ ] **Step 4: Realm side.** Read the capacity, add the methods and signals.
- [ ] **Step 5: Bump the auth protocol**, run `protocol_version_check.py --update`. All targets build, `all_tests` passes. Entering the world does not work between this commit and Task 10.
- [ ] **Step 6: Commit** `feat(world): create shards only on the realm's order`

### Task 9: Shard service

**Files:**
- Create: `src/realm_server/shard_service.h`, `.cpp`
- Modify: `src/realm_server/configuration.h/.cpp` (table `shards`: `maxPerMap`, `softLimit`, `hardLimit`, `emptyTimeoutSeconds`)
- Test: `src/tests/realm_server_tests/test_shard_service.cpp`

**Interfaces:**
- Consumes: Tasks 5 to 7.
- Produces:

```cpp
class IShardNodeLink
{
public:
	virtual ~IShardNodeLink() = default;
	virtual void RequestShard(NodeId node, InstanceId id, MapId mapId) = 0;
	virtual void CloseShard(NodeId node, InstanceId id) = 0;
	virtual void RequestMove(NodeId node, uint64 characterGuid, InstanceId target) = 0; // Task 11
	virtual void CancelMove(NodeId node, uint64 characterGuid) = 0;                       // Task 11
};

struct PlacementRequest { uint64 characterGuid; MapId mapId; LocaleIndex locale; uint64 groupLeader = 0; std::vector<uint64> groupMembers; bool isGameMaster = false; };
struct Placement { NodeId node; InstanceId shard; bool groupShardFull = false; bool groupRulePaused = false; };
using InGameCallback = std::function<void(std::optional<Placement>)>; // nullopt = no node hosts the map
struct Queued { uint32 position; };
using LoginResult = std::variant<Placement, Queued, NoNode>;

class ShardService final : public NonCopyable
{
public:
	ShardService(ShardLimits limits, IShardNodeLink& link, RelationLookup relation, std::function<GameTime()> now);
	void PlaceInGame(const PlacementRequest& request, InGameCallback callback);
	void PlaceAtLogin(const PlacementRequest& request, std::function<void(LoginResult)> callback);
	/// GM follow: ignores rules and limits. False if the shard does not exist.
	bool PlaceInto(uint64 characterGuid, InstanceId shard, LocaleIndex locale);
	std::optional<NodeId> PlaceInDungeon(uint64 characterGuid, MapId mapId, std::optional<NodeId> existingNode);
	void OnLeft(uint64 characterGuid, bool connectionLost);
	void OnJoinFailed(uint64 characterGuid);
	void CancelQueue(uint64 characterGuid);
	void OnNodeChanged(NodeId node, std::vector<MapId> maps, uint32 capacity);
	void OnNodeLost(NodeId node);
	void OnShardOpened(InstanceId id);
	void OnShardFailed(InstanceId id);
	void OnShardClosed(InstanceId id);
	bool Drain(InstanceId id);
	void Update(); // once per second
	[[nodiscard]] const ShardDirectory& GetDirectory() const;
	[[nodiscard]] uint32 GetQueueLength(MapId mapId) const;
	signal<void(uint64 characterGuid, uint32 position)> queuePositionChanged;
	signal<void(uint64 characterGuid)> queuePlaceReady;
};
```

- [ ] **Step 1: Write the failing tests** `[shard_service]` with a recording fake link and a settable clock:
  - The first login orders a shard; the callback runs only after `OnShardOpened`. Five group members logging in before that all get this shard and there is one order.
  - `OnShardFailed` assigns the waiting players once more; a second failure gives `NoNode` / `nullopt`.
  - `OnNodeLost` while players wait assigns them to another node.
  - With `softLimit` 1, `hardLimit` 2, `maxShardsPerMap` 2: players 1 to 4 get in, player 5 gets `Queued{1}`.
  - In that full world `PlaceInGame` still gives a `Placement`.
  - `OnLeft` of one player fires `queuePlaceReady` for player 5; their next `PlaceAtLogin` gives the reserved place even if somebody else logs in between.
  - A reserved place not used within 60 seconds goes to the next in the queue. `CancelQueue` also gives it back.
  - After `OnLeft(guid, true)` a login within 5 minutes skips the queue, after 5 minutes it does not; after `OnLeft(guid, false)` it never does. A game master always skips it.
  - `Update` closes an empty extra shard after 10 minutes and orders it again each time until `OnShardClosed`; a new player is not assigned to it meanwhile.
  - `maxShardsPerMap` 1: 1000 logins, one shard, no queue.
- [ ] **Step 2: Run.** Expected: does not compile.
- [ ] **Step 3: Implement.** `Creating` shards accept places, so waiting callbacks are kept per shard. "Skips the queue" means the login is planned with `PlanInGame`. The queue is worked off whenever a place, node or shard becomes free: plan the front entry with `PlanLogin`, reserve, notify. `queuePositionChanged` fires at most every 3 seconds per entry. Log each assignment with its rule at info level.
- [ ] **Step 4: Run.** Expected: PASS.
- [ ] **Step 5: Commit** `feat(realm): shard service`

### Task 10: Login and map transfer use the service

**Files:**
- Create: `src/realm_server/world_shard_link.h`, `.cpp`
- Modify: `src/realm_server/program.cpp`, `src/realm_server/player.h/.cpp` (`OnMoveWorldPortAck`, `OnCharacterData`, `OnWorldLeft`, `Destroy`, `OnCheatSummon`), `src/realm_server/world_manager.h/.cpp`, `src/realm_server/web_client.h/.cpp`
- Test: the full existing E2E suite; `docs/realm_server_api.md`

**Interfaces:**
- Consumes: `ShardService`, `CharacterOwnership`, the `World` signals of Task 8.
- Produces: `std::shared_ptr<World> WorldManager::GetWorldById(NodeId id);` `GetIdealWorldNode` is removed.
- Produces, REST: `GET /shards` returns `{"shards":[{"id","map","node","state","players","languages":{"deDE":3}}],"queues":[{"map","length"}]}`. `POST /shards/drain` with form field `id` returns 200, or 404 for an unknown id.

- [ ] **Step 1: Wire the service in `program.cpp`.** Relation: `friendMgr.AreFriends` gives `Friend`, an equal non-zero guild id of two online characters gives `GuildMate`. `Update` runs once per second on the timer queue, which the shutdown handler already stops. Node and instance signals feed the service.
- [ ] **Step 2: One join function.** Merge the two `World::Join` blocks into `void Player::JoinWorldNode(const Placement& placement, bool login);`. If the node refuses the join, call `OnJoinFailed` and place once more; the second refusal ends in `ReturnToCharacterSelection` or `OnWorldJoinFailed`.
- [ ] **Step 3: Choose the place.** Persistent maps: GM override, else `PlaceAtLogin` or `PlaceInGame`. Dungeons: the bound instance's node if it exists, else `PlaceInDungeon`. Every asynchronous callback holds a `weak_ptr` and checks that the character guid is still the same.
- [ ] **Step 4: Release places.** `OnWorldLeft` with `Logout`: `OnLeft(guid, false)`. A lost connection: `OnLeft(guid, true)`. `Teleport` keeps the place until the next `Enter`. `Destroy` also calls `CancelQueue`.
- [ ] **Step 5: GM summon** passes the game master's instance and sets the target's `m_pendingInstanceOverride`, as teleport-to-player does. Ghosting stays unchanged.
- [ ] **Step 6: Add the REST routes** and document them.
- [ ] **Step 7: Run** `all_tests`, `python tools/shutdown_check.py` and the full E2E suite with one node. Expected: all green. Until Task 13 a queued login is answered with `EnterWorldFailed`.
- [ ] **Step 8: Commit** `feat(realm): place characters through the shard service`

### Task 11: Groups come together

**Files:**
- Modify: `src/shared/auth_protocol/auth_protocol.h`, `src/realm_server/shard_service.h/.cpp`, `player.cpp` (`OnGroupAccept`, `OnGroupLeave`, `OnGroupLoaded`), `player_group.h/.cpp`, `world_shard_link.cpp`, `src/world_server/realm_connector.cpp`, `src/world_server/player.h/.cpp`, `player_npc_handlers.cpp`
- Test: `test_shard_service.cpp`, `src/tests/game_server_tests/shard_move_rules_test.cpp`

**Interfaces:**
- Produces, protocol: `realm_world_packet::MoveToShard` (`uint64 characterGuid`, `InstanceId target`), `realm_world_packet::CancelMoveToShard` (`uint64 characterGuid`).
- Produces:

```cpp
void ShardService::ReconcileGroup(uint64 groupId, uint64 leader, const std::vector<uint64>& members);
void ShardService::ForgetGroup(uint64 groupId);
void ShardService::OnLeftGroup(uint64 characterGuid);

// src/shared/game_server/shard_move_rules.h
struct ShardMoveState { bool alive; bool inCombat; bool trading; bool looting; bool inCutscene; bool mailPending; GameTime lastNpcInteraction; bool npcInRange; };
[[nodiscard]] bool CanChangeShard(const ShardMoveState& state, GameTime now); // NPC: in range and less than 30 s ago
```

- [ ] **Step 1: Write the failing service tests**: a new member in another shard of the leader's map gets one `RequestMove` with a reserved place; a member on another map gets none; the leader never moves while on the map; a full group shard gives no move, and one as soon as a place becomes free; a paused group rule gives none; `OnLeftGroup` and `OnLeft` send `CancelMove` and clear the reservation; a second `ReconcileGroup` sends no second request; `ForgetGroup` cancels all pending moves.
- [ ] **Step 2: Write the failing tests for `CanChangeShard`**: each flag alone blocks; NPC interaction 29 s ago in range blocks, 30 s ago or out of range does not.
- [ ] **Step 3: Run** (does not compile), **implement both, run again** (PASS).
- [ ] **Step 4: Realm triggers.** Call `ReconcileGroup` after a member was added, a leader changed, a member entered a persistent map, and a group finished loading. `PlayerGroup::Disband` calls `ForgetGroup`.
- [ ] **Step 5: Node side.** `Player::RequestShardMove(InstanceId)` stores the target and checks `CanChangeShard` once per second with a `Countdown`; when free it calls `BeginMapTransfer` with the current map, position and facing. The NPC handlers and mailbox use record guid and time of the last interaction. A character that leaves the instance drops the request.
- [ ] **Step 6: Run** `all_tests`. Expected: PASS.
- [ ] **Step 7: Commit** `feat: bring group members into one shard`

### Task 12: Party display, notices and GM tools

**Files:**
- Modify: `src/shared/game/group.h`, `src/shared/game_protocol/game_protocol.h`, `src/realm_server/player.h/.cpp`, `src/mmo_client/systems/party_info.h/.cpp` and its users on minimap and world map, `src/mmo_client/net/realm_connector.h/.cpp`, `src/mmo_client/game_states/world_state*.cpp`, `src/shared/bot_core/bot_realm_connector.h/.cpp`, `src/e2e_client/scenario_engine.cpp`; `data/client`: GameUI Lua, `Locales/*/Localization.txt`
- Test: `src/tests/game_client_tests` or `client_ui_tests`, whichever covers `PartyInfo`; E2E in Task 14

**Interfaces:**
- Produces, protocol:
  - `group_member_status::OtherShard = 1 << 3`, set in `PartyMemberStats` when viewer and member are on the same map in different instances. The packet is therefore built per viewer: `BuildPartyMemberStatsPacket(packet, flags, const Player& viewer)`.
  - `realm_client_packet::WorldNotice`: `uint8` (`0 GroupWorldFull`, `1 GroupMovePaused`).
  - `client_realm_packet::GmShardList` (no payload) and `GmShardGoto` (`uint8`-prefixed id or unique id prefix), both from `gm_level::SeniorGm`, handled by the realm.
  - `realm_client_packet::GmShardListResult`: own shard id, `uint16` count, then per shard id, `uint32` map, `uint8`-prefixed node name, `uint8` state, `uint32` players, then `uint16` count of (`uint32` map, `uint32` queue length).
- Produces, bot API: `GM.GetShards() -> { own = id, shards = {...}, queues = { [map] = length } }`, `GM.GotoShard(id)`.

- [ ] **Step 1: Client.** `bool PartyMember::IsOnMap(uint32 mapId) const` is false with `OtherShard`; every place that compares a member's `mapId` uses it, so such a member looks like one on another map. Write its test first.
- [ ] **Step 2: Notices** become the Lua event `WORLD_NOTICE` and a chat system line:

| Key | enUS | deDE |
|---|---|---|
| `WORLD_NOTICE_GROUP_FULL` | There is no room in your group's world right now. You will join them as soon as there is. | In der Welt Eurer Gruppe ist gerade kein Platz. Ihr kommt zu ihr, sobald einer frei wird. |
| `WORLD_NOTICE_MOVE_PAUSED` | You have changed worlds too often. You will join your group later. | Ihr habt die Welt zu oft gewechselt. Ihr kommt später zu Eurer Gruppe. |

  frFR and ruRU get translations as well. The realm sends a notice once per placement, from `groupShardFull` and `groupRulePaused`.
- [ ] **Step 3: GM console commands** `shards` and `shardgoto <id>`. `shardgoto` uses `PlaceInto` through the pending instance override.
- [ ] **Step 4: Bump the game protocol**, build all, run `all_tests`. Expected: PASS.
- [ ] **Step 5: Commit** (submodule first) `feat: party members in other shards, notices and GM shard commands`

### Task 13: Queue and realm choice in the client

**Files:**
- Modify: `src/shared/game_protocol/game_protocol.h`, `src/realm_server/player.cpp`, `src/mmo_client/net/realm_connector.h/.cpp`, `src/mmo_client/game_states/login_state.h/.cpp` (150-160, 360-393), `world_state.cpp`, `src/shared/bot_core/bot_session.cpp`; `data/client`: `GlueUI/GlueDialog.lua`, `AccountLogin.lua`, `Locales/*`; `tools/ui_test/scenarios/`

**Interfaces:**
- Produces, protocol: `realm_client_packet::LoginQueueStatus` (`uint32 position`), `realm_client_packet::LoginQueueReady` (no payload), `client_realm_packet::LeaveLoginQueue` (no payload).
- Flow: `EnterWorld` → `LoginQueueStatus` → client returns to character selection with the dialog → `LoginQueueReady` → client sends `EnterWorld` for the same character → the reserved place is used. The realm keeps no character data while someone waits.

- [ ] **Step 1: Realm.** Send the packets from `Queued`, `queuePositionChanged` and `queuePlaceReady`; `LeaveLoginQueue` calls `CancelQueue`. While waiting, `EnterWorld` stays accepted; entering with another character cancels the queue entry.
- [ ] **Step 2: Client.** New `LoginReturnReason::Queued`. `LoginState` remembers the queued character's guid and re-enters with it on `LoginQueueReady`, whatever is selected in the list by then. Lua event `LOGIN_QUEUE_STATUS` with the position.
- [ ] **Step 3: Dialog `LOGIN_QUEUE`** in `GlueDialogs`, one button `CANCEL`, updated in place. `LOGIN_QUEUE_TEXT` enUS "The world is full.\nYour position in the queue: %d", deDE "Die Welt ist voll.\nEure Position in der Warteschlange: %d", plus frFR and ruRU. Add a `ui_test` scenario and look at the picture in German.
- [ ] **Step 4: Bots.** `BotSession` waits in the queue instead of failing and re-enters when ready.
- [ ] **Step 5: Realm choice.** In `OnRealmListUpdated`, with `autoConnect` set: the last realm if it is listed, else the only realm if exactly one is listed, else the list. Without `autoConnect` (the player opened the list to switch) the list is always shown. Storing `lastRealm` stays as it is. Put the choice into the free function `std::optional<uint32> ChooseAutoConnectRealm(const std::vector<uint32>& realmIds, int32 lastRealmId)` and test it in `client_ui_tests`: last realm listed; not listed with one realm; not listed with two; no realm.
- [ ] **Step 6: Build all, run** `all_tests`. Expected: PASS.
- [ ] **Step 7: Commit** (submodule first) `feat(client): login queue and automatic choice of a single realm`

### Task 14: E2E with two nodes

**Files:**
- Modify: `tools/e2e/e2e_common.psm1`, `e2e_up.ps1`, `e2e_down.ps1`, `e2e_run.ps1`, `e2e/README.md`
- Create: `e2e/scenarios/shards_group_joins.lua`, `shards_login_queue.lua`, matching files in `e2e/companions/`

**Interfaces:**
- Produces: `e2e_up.ps1 -Shards` starts a second node `E2EWORLD2` and writes `maxPerMap 2`, `softLimit 1`, `hardLimit 2`. Scenario header `-- e2e-stack: shards`: `e2e_run.ps1` runs those after the normal ones on a stack brought up with `-Shards`. Header `-- e2e-companions-gm: 0` gives companions ordinary accounts, because game masters skip the queue.

- [ ] **Step 1: Extend the scripts.** `e2e_down.ps1` stops the second node by its recorded pid.
- [ ] **Step 2: `shards_group_joins.lua`** with one companion at the same spot: they do not see each other and `GM.GetShards` shows two shards on two nodes. The scenario player enters combat, then the companion's invitation is accepted: no move during combat. After combat both see each other within 15 s. Before and after the move the scenario player has the same inventory, auras, a running cooldown (less remaining time), pet, bank slots, emotes, mood and pose. After relogging they are in the same shard as before.
- [ ] **Step 3: `shards_login_queue.lua`** with four ordinary companions: the queue for map 0 has length 1. The scenario player goes to the dungeon on map 1, the waiting companion takes the place, and the return to map 0 succeeds within 30 s although the world is full. A fifth companion then waits and gets in after another one leaves.
- [ ] **Step 4: Run the complete suite.** Expected: exit 0, both stacks.
- [ ] **Step 5: Commit** `test(e2e): shards on two world nodes`

### Task 15: Operation and gate

**Files:**
- Create: `docs/world-shards.md`
- Modify: `docker/realm_server/run_server.sh`, `docker/world_server/run_server.sh:35`, `compose.yml`, `docs/deployment.md`, `CLAUDE.md`, `docs/protocol_versions.md`

- [ ] **Step 1: Docker.** Realm: `SHARDS_MAX_PER_MAP` (1), `SHARDS_SOFT_LIMIT` (150), `SHARDS_HARD_LIMIT` (200). Node: `maxCount = ${WORLD_MAX_PLAYERS:-400}` instead of the fixed 100, which would now take effect.
- [ ] **Step 2: Document** adding a node to the pool: register it with `POST /create-world`, set its maps and capacity, start it, add it to the deployer's `WAIT_SERVICES`. Also the settings, `GET /shards`, draining, and what stays open: before `maxShardsPerMap` is raised in production, `bot_swarm` has to measure the capacity of a shard and of a node, and project 3 has to be live. Add a short entry to `CLAUDE.md`.
- [ ] **Step 3: Run** `tools/gate/verify.ps1 -Tier full`. Expected: green, including the Linux build and E2E.
- [ ] **Step 4: Commit** `docs: operating world shards`. Do not merge or push.
