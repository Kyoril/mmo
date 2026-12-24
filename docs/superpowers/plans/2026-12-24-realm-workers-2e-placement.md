# Realm Workers 2e: Placement as a Service Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Which world node, shard or dungeon a character gets is decided by a service that sessions reach by messages only.

**Architecture:** `PlacementService` wraps today's `ShardService` and owns everything around it: dungeon bindings and entrances, the login queue, who visits whom. A session sends one request to enter a map and gets back where to go; everything
else are orders and notices. The worker keeps a copy of the one move its character was told to make, so changing the shard needs no look-up. `ShardService` keeps its rules and its tests.

**Tech Stack:** C++20, asio, Catch2 v2, Lua E2E scenarios.

**Spec:** `docs/superpowers/specs/2026-12-23-realm-workers-design.md`, step 2 of its order; continues `2026-12-24-realm-workers-2d-directory.md`. Rules for services: `docs/realm-services.md`.

## Global Constraints

- Players notice nothing except the corrections below. Nothing changes on the wire: auth protocol 17, game protocol 57. No database migration.
- A service has its own state and holds no pointer to another service or a session. `tools/tests/test_realm_service_boundaries.py` stays green.
- Every message can be written and read. Every caller of a request handles "no answer".
- Texts for game masters stay as they are, word for word.
- No exceptions, Allman braces, tabs, `m_camelCase`, Doxygen on public members, copyright line.
- With 10,000 simulated clients the main thread stays at or below 48 %, and no save takes longer than a second.

Corrections, all to be named in the summary for the user:

- A player without a group who loses the connection *outside* of a dungeon gets a new instance today, although the old one still runs. The way back now stays known as long as the instance exists. Whoever wants a new one resets it, as today.
- Resetting a dungeon looks only at who has arrived in it. A member who is still on the loading screen loses the instance. It now counts as inside.
- Waiting for a place has no end today if a node never answers. After 30 seconds a login now fails like without a node, and a map change ends in the character selection.

Not part of this plan:

- Reserving the place *before* the character leaves its map: step 4 of the design, with the lost hub it is meant for.
- The REST API and `ClusterReport` keep reading `ShardService` directly. They will run in the same process as placement, but the rule has no exceptions in the long run, so 2f moves them together with the rest of the REST API.
- Bindings and entrances in the database (step 4). Workers that disappear (step 4).

## Decisions

- **Nodes.** Orders about shards (create, close, end, resume) go from the service to an interface, `IShardNodeLink`, which the hub implements with its own link to every node. Orders about a character (`RequestMove`, `CancelMove`) go to its worker, which has
  the character's link to the node. The reports of a node about instances go to the service only; the worker no longer keeps lists of them.
- **Sessions.** Everything placement hears about a character carries the session number. An order with another number than that of the last `PlaceCharacter` is ignored. The answer goes to the worker that asked. The login queue outlives the claim of
  the character, so the worker keeps the number it queued with.
- **Attempts.** A session numbers its requests for a place. An answer, or a time limit that runs out, for an older attempt changes nothing.
- **Groups.** Placement uses what `GroupPlacement` knows from the group service; the worker no longer sends members along.
- **Adopting.** When a character has left its node for a seamless change, the worker sends it to the new node at once and tells placement by an order. If the shard is gone by then, the node refuses and the existing way with a loading screen follows. Asking
  first would leave the character without a node while the answer travels.

## Review Focus

- A player logs out, or loses the connection, while the shard it waits for is still being created, and logs into another character at once: no place stays taken, the second character goes where it belongs. (Tasks 1, 4)
- The move of a character is taken back while the node already said that it may go, or while it is between two nodes. (Tasks 3, 4)
- A dungeon whose node reports it after its only player left again; one whose node dies while a member is on the loading screen. (Task 2)
- Somebody in the login queue gets its place and does not take it, connects again, or enters another map's queue with another character. (Tasks 1, 4)
- A visiting game master in the dungeon of a group: does not bind the group, blocks a reset, and comes back as a visitor after a refused join. (Task 2)

## Files

- Move to `src/realm_server/services/placement/` with `git mv`, includes adapted: `shard_service.*`, `shard_directory.*`, `shard_assignment.*`, `shard_closing.*`, `login_queue.*`, `dungeon_entrances.*`, `dungeon_bindings.h`, `instance_reset.h`.
  `node_id.h`, `shard_change.*`, `world_entry.*` and `instance_override.h` stay: they belong to the worker or to both.
- Create `services/placement/placement_messages.h`, `services/placement/placement_service.h/.cpp`, `services/placement/dungeon_places.h/.cpp`.
- Create `sessions/shard_moves.h/.cpp` (the move of each character of a worker) and `modules/placement_module.h/.cpp` (reset of dungeons, commands of game masters, "switch now", notices). They take these parts out of `Player`.
- Change `messaging/message_bus.h` (block 600), `services/placement/group_placement.*`, `world_shard_link.*`, `world.*`, `world_manager.*`, `player.*`, `player_manager.*`, `program.cpp`, `web_client.cpp`, `cluster_report.cpp`.
- Tests in `src/tests/realm_server_tests/`: create `test_placement_service.cpp`, `test_dungeon_places.cpp` (takes the cases of `test_dungeon_bindings.cpp`, which goes), `test_shard_moves.cpp`; extend `test_shard_directory.cpp`, `test_shard_service.cpp`.

---

### Task 1: Entering and leaving by message

**Interfaces (produces), in `placement_messages.h`:**

```cpp
struct MapPlace { uint32 map; float x, y, z, facing; };                                          // facing in radians

struct PlaceCharacter                                                                           // request of a worker; waits up to PlacementLimit
{
	using Answer = CharacterPlaced;
	uint64 character; uint64 session; uint32 map; uint8 locale; uint8 isLogin; uint8 isGameMaster;
	InstanceId wanted;                                                                          // the instance to visit whatever the rules say, or nil
	uint8 hasEntrance; MapPlace entrance;                                                       // set when a dungeon is entered from outside
};
constexpr GameTime PlacementLimit = 30 * constants::OneSecond;

enum class PlacementResult : uint8 { Placed, Queued, NoNode };
struct CharacterPlaced
{
	PlacementResult result; NodeId node; InstanceId instance;
	uint8 isVisitor; uint8 isGroupFull; uint8 isGroupRulePaused;                                 // with Placed
	uint8 isMoved; MapPlace place;                                                              // with Placed: the dungeon is gone, the character enters here instead
	uint32 position;                                                                            // with Queued
};

struct CharacterArrived { uint64 character; uint64 session; };                                   // the node has the character in the world
struct PlacementFailed { uint64 character; uint64 session; };                                    // the node refused it, the place is free again
struct LeavePlacement { uint64 character; uint64 session; uint8 isConnectionLost; };             // out of the world, or no longer interested in an answer
struct LeaveQueue { uint64 character; uint64 session; };
struct QueueMoved { uint64 character; uint64 session; uint32 position; };                        // to the worker; position 0: a place is held for the character

class PlacementService final : public NonCopyable
{
public:
	using IsDungeon = std::function<bool(MapId map)>;
	PlacementService(MessageBus& bus, const ShardLimits& limits, IShardNodeLink& nodes, IsDungeon isDungeon, std::function<GameTime()> now);
	void Update();                                                                              // once per second
	[[nodiscard]] ShardService& GetShards();                                                    // for the node link, the REST API and ClusterReport only
};
```

The service creates `SocialRelations` and `GroupPlacement` itself. `CharacterArrived` does what `OnEntered` and `GroupPlacement::OnArrived` do today. `InGameCallback` and `LoginCallback` stay as they are.

- [ ] **Step 1:** move the files, build, all existing tests green, boundary test green. Commit `refactor: placement lives in the folder of its service`.
- [ ] **Step 2: Failing tests** `[placement_service]`, on `MessageBusFixture` with `RecordingShardLink` and two workers: a login gets node and shard after the shard is open, and its place counts; two requests of a character on two workers: only the newer one
  gets a place, and what the older one sends afterwards changes nothing; `LeavePlacement` while the shard is created: no answer, no place taken, and the shard closes when it stays empty; a full world answers `Queued` with the position,
  `QueueMoved` goes to the worker that asked, 0 when a place is held, and a login with a *new* session number uses that place; `LeaveQueue` of the older session does not take it away; the group rule applies without the worker naming the
  group; `wanted` names a shard that is gone: the rules decide and `isVisitor` is not set; no node for the map: `NoNode`.
- [ ] **Step 3:** `bash t.sh "[placement_service]"` fails to compile. **Step 4:** implement. **Step 5:** green.
- [ ] **Step 6: Commit** `feat: characters get their place by message`.

### Task 2: Dungeons belong to placement

**Interfaces (produces):**

```cpp
// ShardDirectory
[[nodiscard]] std::optional<NodeId> FindDungeonNode(const InstanceId& instance) const;           // also one that was reported after its last player had left
[[nodiscard]] InstanceId GetDungeonOf(uint64 character) const;                                   // nil outside of dungeons
[[nodiscard]] std::vector<uint64> GetPlayersInDungeon(const InstanceId& instance) const;         // on the way included

class DungeonPlaces final                                                                       // which dungeon a character belongs in, and where it went in
{
public:
	struct Choice { InstanceId instance; bool isVisitor; std::optional<DungeonEntrance> outside; };   // outside: do not enter, go there
	DungeonPlaces(ShardDirectory& directory, GroupPlacement& groups);
	Choice Choose(const PlaceCharacter& request);                                               // never a nil instance unless outside is set
	void OnPlaced(uint64 character, MapId map, const InstanceId& instance, bool isVisitor);     // binds the group, or the character without one; a visitor binds nobody
	void OnOutside(uint64 character);                                                           // got a place on a persistent map
	void RemoveInstance(const InstanceId& instance);
	[[nodiscard]] std::map<MapId, InstanceId> GetBindings(uint64 character) const;
};

struct ResetInstances { uint64 character; uint64 session; };                                     // order of a worker
struct InstancesReset { uint32 map; uint8 result; std::vector<uint64> recipients; };             // to every worker with a recipient; result: game::instance_reset_result
```

`Choose` keeps today's order: the instance named by `wanted`; the group's; the one the leader is in, unless as a visitor, which then binds the group; the character's own; at a login the one in its entrance if it still runs. A login whose dungeon is gone gets
`outside`. Else a new id. A binding to an instance the directory does not know counts as none.

- [ ] **Step 1: Failing tests** `[shard_directory]`: `FindDungeonNode` for one on the way, reported, reported after its last player left, closed, and on a lost node. `[dungeon_places]`: every step of the order above, each with the next one present as well, so
  that the order is what is tested; a visiting leader; two members at the same moment get the same instance; own bindings survive `LeavePlacement` and end with the instance; another character never sees them; the entrance of a character that comes
  from a persistent map is kept across dungeons. `[placement_service]`: a reset by the leader, by a member, from inside, with nothing bound, with somebody inside, with somebody on the way in; the results reach the right characters on two workers; a
  free instance gets `CloseShard` and the next entry a new id; a login into a dungeon that is gone answers `isMoved` with the entrance and a shard there.
- [ ] **Step 2:** red. **Step 3:** implement; `PlanInstanceReset` stays as it is. **Step 4:** green, plus the mutation check of `Choose` and the reset (each condition once).
- [ ] **Step 5: Commit** `feat: placement knows the dungeons of groups and characters`.

### Task 3: Moves and closing shards by message

**Interfaces (produces):**

```cpp
enum class MoveKind : uint8 { WhenFree, Forced, ForcedLoadingScreen, Now };                      // Now: a game master asked for it
struct MoveCharacter { uint64 character; uint64 session; uint64 move; InstanceId target; NodeId node; MoveKind kind; };   // to the worker; move: new for every attempt
struct CancelMove { uint64 character; uint64 session; uint64 move; };                            // to the worker
struct MoveEnded { uint64 character; uint64 session; uint64 move; uint8 isGivenUp; };            // to placement; anything but the current attempt is ignored
struct TakeReservedPlace { uint64 character; uint64 session; InstanceId instance; };             // to placement: the character has left its node for this shard
struct OrderMove { using Answer = MoveOrdered; uint64 character; uint64 session; InstanceId target; };
struct MoveOrdered { uint8 isMoving; };                                                         // set: MoveCharacter with Now was sent before
struct SwitchNow { uint64 character; uint64 session; };
struct ShardClosing { uint64 character; uint64 session; uint8 kind; uint32 seconds; uint64 other; };   // to the worker; kind: ClosingNotice::Kind, or Ended

class ICharacterMover                                                                           // implemented by PlacementService, used by ShardService
{
public:
	virtual ~ICharacterMover() = default;
	virtual void RequestMove(uint64 character, uint64 move, InstanceId target, NodeId targetNode, MoveKind kind) = 0;
	virtual void CancelMove(uint64 character, uint64 move) = 0;
};

class ShardMoves final                                                                          // sessions/: what placement last told the characters of this worker
{
public:
	void Set(const MoveCharacter& move);
	bool Cancel(uint64 character, uint64 move);                                                 // false if it is about an older move
	[[nodiscard]] const MoveCharacter* Find(uint64 character) const;
	std::optional<MoveCharacter> Take(uint64 character);                                        // the move ends
};
```

`IShardNodeLink` loses `RequestMove` and `CancelMove`. `ShardService` numbers the attempts, and `OnMoveFailed` and `OnMoveGivenUp` take the number. `MoveKind` replaces `MoveUrgency`. After `CharacterArrived` a character in a closing shard gets `ShardClosing`.

- [ ] **Step 1: Failing tests** `[shard_moves]`: a newer move replaces the older one; cancelling an older move leaves the newer one; taking ends it. `[placement_service]`: a group gathers across two workers, each told once; `MoveEnded` of an older attempt
  does not touch the newer one; given up means asked again with a new number, failed means later; `CancelMove` when the member leaves the group; `TakeReservedPlace` turns the reservation into a place, and does nothing for a shard that is gone;
  `OrderMove` to the own shard or an unknown one answers `isMoving` 0; closing: countdown for everybody inside and for who arrives later, `SwitchNow` with and without a place, and a second one while moving says nothing.
- [ ] **Step 2:** red. **Step 3:** implement. The fixtures of `test_shard_service.cpp` and `test_shard_closing_service.cpp` record moves through `ICharacterMover`; no case changes what it expects. **Step 4:** green.
- [ ] **Step 5: Commit** `feat: placement moves characters by message`.

### Task 4: Sessions use the service

- [ ] **Step 1: Entering.** `EnterMap` sends `PlaceCharacter` with an attempt number and handles the answer: `JoinWorldNode`, `WaitInLoginQueue`, `OnEnterMapFailed`; with `isMoved` it takes over map and position first. No answer: `LeavePlacement`, then
  `OnEnterMapFailed`. Go: `ResolveDungeonInstanceId`, `StoreDungeonBinding`, `IsVisitingInstance`, `IsBoundToInstance`, `m_dungeonBindings`, `m_groupPlacement`, `PlayerManager::GetDungeonEntrances` and `OnInstanceDestroyed`,
  `World::ExpectInstance`, `ForgetExpectedInstance`, `HasReportedInstance`, `WorldManager::GetWorldByInstanceId`. `InitializeTransfer` leaves the node the character is on (`m_world`).
- [ ] **Step 2: Leaving.** One `LeavePlacement` per end of a session's character: `Destroy`, `FinishLogout`, `ReturnToCharacterSelection`, `AbandonCharacter` unless it was queued. A refused join sends `PlacementFailed`.
- [ ] **Step 3: Queue.** `PlacementModule` knows the queued characters of the worker and passes `QueueMoved` to their sessions; the two signals of `ShardService` have no listener outside of the service any more.
- [ ] **Step 4: Moves.** `OnShardMoveReady`, `OnShardMoveRefused`, `RunShardChange`, `AdoptCharacter` and `ReenterMap` use `ShardMoves` and send `MoveEnded` or `TakeReservedPlace`. The worker chooses between seamless and loading screen, as
  `WorldShardLink::RequestMove` does today, because it knows the nodes and the subsystem switch.
- [ ] **Step 5: Wiring.** `program.cpp` creates `PlacementService` before the groups are loaded; `WorldShardLink` implements only the orders about shards and reports to `GetShards()`. `Player` loses `ShardService&` and `GroupPlacement&`.
- [ ] **Step 6:** full `realm_server_tests`; Release E2E in parallel on separate stacks where they allow it: `shards_login_queue`, `shards_group_joins`, `relog_in_dungeon`, `node_group_enters_dungeon`, `crash_in_group_dungeon`, `node_change_of_route`,
  `node_logout_while_entering`, `node_quick_relogin`, `seamless_group_moves`, `seamless_interrupted`, `seamless_unreachable`, `retire_node_dungeon`, `merge_mixed_nodes`, `transfer_keeps_character`. `relog_in_dungeon` gets one more assert: after
  losing the connection outside, the player comes back into the same instance.
- [ ] **Step 7:** `grep -n "ShardService\|ShardDirectory" src/realm_server/player.* src/realm_server/player_manager.* src/realm_server/modules` finds nothing.
- [ ] **Step 8: Commit** `feat: sessions get their place from the placement service`.

### Task 5: Reset, "switch now" and commands of game masters

**Interfaces (produces), all requests to placement:**

```cpp
struct FindShard { using Answer = ShardFound; String prefix; };
struct ShardFound { InstanceId id; uint32 map; NodeId node; };                                   // nil: none, or more than one
struct ListShards { using Answer = ShardList; };                                                // shards with map, node, state and players; queues with their length
struct ListNodes { using Answer = NodeList; };                                                  // nodes with state, players, capacity and shards; dungeons with map, node and players
struct CloseShard { using Answer = OrderResult; String prefix; uint32 seconds; };                 // 0: the time from the configuration
struct DrainShard { using Answer = OrderResult; String prefix; };
struct RetireNode { using Answer = OrderResult; NodeId node; uint32 seconds; };
struct KeepNode { using Answer = OrderResult; NodeId node; };
struct OrderResult { uint8 isDone; String refusal; uint32 seconds; uint32 players; uint32 newShards; };
```

Names of nodes and whether clients connect to them directly are added by the worker, which knows every node. The name in "a group member switches" comes from the group roster.

- [ ] **Step 1: Failing tests** `[placement_service]`: every request once granted and once refused, with the refusal text of `DescribeRefusal`; a prefix that fits two shards finds none; `seconds` 0 takes the configured time.
- [ ] **Step 2:** red. **Step 3:** implement; `PlacementModule` takes the handlers of `ResetInstances`, `SwitchWorldNow`, `GmShardList`, `GmShardGoto`, `GmShardClose`, `GmShardDrain`, `GmNodeList`, `GmNodeRetire` and `GmNodeRetireCancel` out of
  `Player`, with the same rights. Without an answer the game master reads "The realm did not answer.". **Step 4:** green.
- [ ] **Step 5:** `grep -n "GetPlayerBy\|ForEachPlayer" src/realm_server/player.cpp` finds only the name query. Release E2E `seamless_shardgoto`, `retire_node_single_shard`, `node_gm_command_refused`.
- [ ] **Step 6: Commit** `feat: shard commands and dungeon resets go through placement`.

### Task 6: Documentation and measurement

- [ ] **Step 1:** `docs/realm-services.md`: placement in the table, a section "Placement" (who asks when, what a session number protects, what happens without an answer, how a move runs), "Still direct" reduced to the REST API. `docs/world-shards.md`: file names
  and the first correction.
- [ ] **Step 2:** `realm_load` with 10,000 clients on a quiet machine, `develop` and this branch alternating, three valid runs each: main thread at or below 48 %, `enterWorldMs` p99 not above 400 ms. Row in `docs/realm-load.md`; this also repeats the
  measurement of 2d that was disturbed.
- [ ] **Step 3:** `shutdown_check.py`, `test_realm_service_boundaries.py` green. **Step 4: Commit** `docs: placement is a service`.

Then an independent review of the branch, one pass of fixes, the E2E scenarios named above on the final commit, the fast gate once, and the user decides about the merge.
