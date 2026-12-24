# Realm Workers 2f: Operations as a Service Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Message of the day, time of day, announced shutdown and subsystem switches belong to a service, the REST API asks services by messages, and with that nothing on the session side knows a service any more.

**Architecture:** `OperationsService` owns the four things and announces changes as events. Every worker keeps a copy of them (`RealmState`), so a login reads them without asking. A REST request may be answered later, once the service has answered.
At the end the session code moves to `sessions/`, and the boundary test guards both directions.

**Tech Stack:** C++20, asio, Catch2 v2, nlohmann/json, Lua E2E scenarios.

**Spec:** `docs/superpowers/specs/2026-12-23-realm-workers-design.md`, last part of step 2 of its order; continues `2026-12-24-realm-workers-2e-placement.md`. Rules for services: `docs/realm-services.md`.

## Global Constraints

- Players notice nothing except the corrections below. Nothing changes on the wire: auth protocol 17, game protocol 57. No database migration.
- Paths, parameters, status codes and JSON fields of the REST API stay as in `docs/realm_server_api.md`. The deployer and the admin panel use them.
- A service has its own state and holds no pointer to another service or a session. Every message can be written and read. Every caller of a request handles "no answer".
- Texts for game masters stay as they are, word for word.
- No exceptions, Allman braces, tabs, `m_camelCase`, Doxygen on public members, copyright line.
- With 10,000 simulated clients the main thread stays at or below 42 %, and no save takes longer than a second.

Corrections, all to be named in the summary for the user:

- `POST /motd` reports success before the database was asked. It now answers when the text is stored, and with the documented 500 if it is not.
- A feature that belongs to the world nodes (`PETS`, for example) and was switched off comes back on a node that restarts or joins later. The realm now tells such a node every switch that was made since the realm started.
- If a service does not answer a REST request within five seconds, the answer is 503 `UNAVAILABLE`. Today that cannot happen.

Not part of this plan:

- Switches, a changed time of day and an announced shutdown in the database, so that they survive a restart (step 4).
- Verifying a client's session through the hub, `/workers`, more than one worker (step 3). `/create-world` and `/uptime` belong to the REST API itself and stay direct.

## Decisions

- **Copy on the worker.** `RealmState` is filled by one request at the start and kept up to date by events. Events that arrive before the answer are not lost: the bus delivers in order, so the answer is at least as new.
- **Clock.** The machines of hub and worker may differ, so a message carries the time of day itself, never an offset. The worker derives its own offset.
- **Shutdown.** The service counts down and announces. When it is due, the service first asks the workers to log everybody out and waits for the answer, at most five seconds. Then it tells the nodes to stop. Today's order stays: the saves of the logout
  travel before the order to stop.
- **World nodes.** Orders to nodes go through an interface, `IRealmNodes`, that the hub implements with its links, as `IShardNodeLink` does.
- **One description of the cluster.** `/cluster`, `/shards` and `/nodes` use the same answer of placement. Names of nodes and whether they are direct come from the node links, which will be in the process of the REST API as well. Names of players in
  dungeons come from the Directory.
- **Ids in REST orders** are parsed as complete ids before they are sent. The messages take a prefix, which is right for a game master who types it and wrong for a script.
- **`modules/` stays where it is.** The design puts it below `sessions/`, but the path is known from CLAUDE.md and every module, and moving it brings nothing.

## Review Focus

- `POST /shutdown` with `delay=0` on a realm without any world node: the caller still gets its answer before the web server closes. (Tasks 1, 4)
- The connection of a REST caller closes while its answer is on the way: nothing is written to it, nothing crashes. (Task 3)
- `countdown=0` in a REST order means "now", while 0 in a game master's command means "the configured time". (Task 4)
- A player who logs in while a shutdown counts down sees the time that is left; after a cancel, nobody who comes later sees anything. (Task 2)
- SIGTERM while an announced shutdown counts down, and a second one while the realm stops: characters are saved once, the process ends. (Tasks 1, 2)

## Files

- Move with `git mv` to `src/realm_server/services/operations/`: `motd_manager.*`, `time_of_day_manager.*`, `shutdown_manager.*`. Create there `operations_messages.h`, `operations_service.h/.cpp`.
- Create `sessions/realm_state.h/.cpp`, `modules/operations_module.h/.cpp`, `realm_node_link.h/.cpp` (`IRealmNodes` with `WorldManager`), `rest_forms.h/.cpp` (reading of parameters).
- Change `messaging/endpoint.h` (`ServiceId::Operations`), `messaging/message_bus.h` (block 700, `DescribeCluster` and `ClusterDescription` in 600, `NameCharacters` and `CharactersNamed` in 100), `player.*`, `player_manager.*`, `world.*`, `world_manager.*`,
  `cluster_report.*`, `web_client.*`, `web_service.*`, `program.cpp`, `src/shared/web_services/web_client.*`, `services/placement/placement_*`, `services/directory/directory_*`.
- Task 5 moves to `sessions/`: `player.*`, `player_manager.*`, `session_index.h`, `world.*`, `world_manager.*`, `world_entry.*`, `character_*.*`, `instance_override.h`, `join_callback_registry.*`, `shard_change.*`, `shard_move.h`,
  `realm_subsystem_table.h`, `bug_report_rate_limiter.h`. `node_id.h`, `database.*`, `login_connector.*`, the links to the nodes, the REST API and `program.*` stay.
- Tests in `src/tests/realm_server_tests/`: create `test_operations_service.cpp`, `test_realm_state.cpp`, `test_rest_forms.cpp`; adapt `test_cluster_report.cpp`, `test_tutorial_module.cpp`; extend `test_placement_service.cpp`, `test_directory_service.cpp`.
  In `src/tests/http_tests/`: create `web_client_tests.cpp`. In `tools/tests/`: extend `test_realm_service_boundaries.py`.

---

### Task 1: The service

**Interfaces (produces), in `operations_messages.h` and `operations_service.h`:**

```cpp
enum class ShutdownState : uint8 { None, Pending, ShuttingDown };
struct SwitchedSubsystem { uint8 id; uint8 isEnabled; };

struct RealmStateKnown                                                                          // answer to AskRealmState
{
	String motd;
	uint64 timeOfDay; uint64 systemTimeOfDay; uint64 offset; uint8 isTimeOverridden;              // milliseconds
	ShutdownState shutdown; uint32 remainingSeconds;
	std::vector<SwitchedSubsystem> switches;                                                     // every one that was switched since the start
};
struct AskRealmState { using Answer = RealmStateKnown; };

struct MotdStored { uint8 isStored; };
struct SetMotd { using Answer = MotdStored; String text; };
struct ChangeTimeOfDay { using Answer = RealmStateKnown; uint8 isReset; uint64 timeOfDay; uint32 transitionMs; };
struct ShutdownOrdered { uint8 isDone; ShutdownState shutdown; };                                // the state before the order
struct ScheduleShutdown { using Answer = ShutdownOrdered; uint32 seconds; };
struct CancelShutdown { using Answer = ShutdownOrdered; };
struct SwitchSubsystem { using Answer = SubsystemSwitchedDone; uint8 id; uint8 isEnabled; };
struct SubsystemSwitchedDone { uint8 isKnown; };

struct MotdChanged { String text; };                                                             // events
struct TimeOfDayChanged { uint64 timeOfDay; };
struct ShutdownAnnounced { uint32 seconds; };                                                    // or ShutdownCountdownCancelled
struct SubsystemSwitched { uint8 id; uint8 isEnabled; };                                         // realm-owned ones only

struct SessionsStopped {};
struct StopSessions { using Answer = SessionsStopped; };                                         // request of the service to a worker

class IRealmNodes                                                                               // orders to every world node that is logged in
{
public:
	virtual ~IRealmNodes() = default;
	virtual void SendTimeOfDay(GameTime timeOfDay, uint32 transitionMs) = 0;
	virtual void SwitchSubsystem(game::Subsystem subsystem, bool isEnabled) = 0;
	virtual void SendTimeOfDayTo(NodeId node, GameTime timeOfDay) = 0;
	virtual void SwitchSubsystemOf(NodeId node, game::Subsystem subsystem, bool isEnabled) = 0;
	virtual void StopAll() = 0;
};

class OperationsService final : public NonCopyable
{
public:
	OperationsService(MessageBus& bus, AsyncMOTDDatabase& database, IRealmNodes& nodes, ShutdownManager::Clock clock, ShutdownManager::Scheduler scheduler,
		TimeOfDayManager::SystemTimeOfDayProvider systemTimeOfDay = nullptr);
	void OnNodeReady(NodeId node);                                                               // it gets the time of day and the switches
	void StopNow();                                                                             // for SIGTERM: a shutdown without countdown
	signal<void()> stopping;                                                                    // due: no new players, leave the login server
	signal<void()> nodesStopped;                                                                // the nodes have their order, the process may end when they are gone
};
```

The two managers and `ShutdownManager` keep their rules and tests. `MOTDManager::SetMessageOfTheDay` gets a callback `std::function<void(bool isStored)>` instead of its return value and the `try`. `SetRealmOwned` stays with the table on the worker; the service only
remembers what was switched. `PlacementService` subscribes to `ShutdownAnnounced` and pauses merging itself; `SetMergingPaused` in `program.cpp` goes.

- [ ] **Step 1:** move the three managers, build, all existing tests green, boundary test green. Commit `refactor: the managers of operations live in the folder of their service`.
- [ ] **Step 2: Failing tests** `[operations_service]` on `MessageBusFixture`, with a recording `IRealmNodes` and a scheduler driven by the test:
  - `SetMotd` answers 1 only after the database stored it and then publishes `MotdChanged`; with a failing database it answers 0, publishes nothing and `AskRealmState` still has the old text.
  - `ChangeTimeOfDay` sends the time and the transition to the nodes once, publishes `TimeOfDayChanged`, and answers with the new state; a transition above the maximum is clamped; `isReset` ends the override.
  - `ScheduleShutdown` publishes the announcement and answers `isDone`; when due, in this order: `stopping`, `StopSessions` to the worker, its answer, `StopAll`, `nodesStopped`. A worker that never answers: the same after five seconds. `ScheduleShutdown`,
    `CancelShutdown` and `StopNow` while it is due change nothing and answer `ShuttingDown`; `CancelShutdown` with none pending answers `None`; a second `ScheduleShutdown` replaces the first; more than `MaxShutdownDelaySeconds` is refused.
  - `StopNow` during a countdown ends it now, and everything above happens once.
  - `ScheduleShutdown{0}`: its answer is delivered before `stopping` fires.
  - `SwitchSubsystem` for a world-owned one goes to the nodes, no event; for a realm-owned one an event, nothing to the nodes; an unknown id answers `isKnown` 0. Switching to the same value again publishes nothing.
  - `OnNodeReady` sends the current time and exactly the world-owned switches, the last value of each; without any switch only the time.
  - `[placement_service]`: `ShutdownAnnounced` pauses merging, `ShutdownCountdownCancelled` lets it go on.
- [ ] **Step 3:** `bash t.sh "[operations_service]"` fails to compile. **Step 4:** implement. **Step 5:** green.
- [ ] **Step 6: Commit** `feat: operations is a service`.

### Task 2: What a worker knows of it

**Interfaces (produces):**

```cpp
class RealmState final : public NonCopyable                                                     // sessions/realm_state.h; the worker's copy
{
public:
	explicit RealmState(std::function<GameTime()> systemTimeOfDay, std::function<GameTime()> now);
	void Fill(const RealmStateKnown& state);
	void SetMotd(String text);
	void SetTimeOfDay(GameTime timeOfDay);
	void SetShutdown(uint32 seconds);                                                           // or ShutdownCountdownCancelled
	bool SwitchSubsystem(game::Subsystem subsystem, bool isEnabled);                             // whether it changed
	[[nodiscard]] const String& GetMotd() const;
	[[nodiscard]] GameTime GetTimeOfDay() const;
	[[nodiscard]] std::optional<uint32> GetShutdownSeconds() const;                             // while one is announced
	[[nodiscard]] const RealmSubsystemTable& GetSubsystems() const;
};
```

`PlayerManager` owns no managers any more: its constructor takes `RealmState&` instead of `MOTDManager&`, `GetRealmState()` replaces `GetMessageOfTheDay`, `GetSubsystemTable`, `SetShutdownManager` and `GetShutdownManager`. `Player` and `World` lose
their `TimeOfDayManager&`. `WorldManager::SetSubsystemEnabled` and `BroadcastTimeOfDay` go; `RealmNodeLink` implements `IRealmNodes`, and `World` gets a signal `loggedIn(World&)` where it sends the time of day today.

`OperationsModule(MessageBus&, PlayerManager&, RealmState&)` asks for the state once, subscribes to the events, tells the players (message of the day and countdown: everybody with a character; subsystems: everybody on a node), answers `StopSessions` after
`DisconnectAll(RealmShutdown)`, and takes the commands `GmShutdown`, `CheatSetTimeOfDay` and `CheatSetSubsystem` with their rights and log lines out of `Player`. The last two stay inside `MMO_WITH_DEV_COMMANDS`.

- [ ] **Step 1: Failing tests** `[realm_state]`: the time of day runs on and wraps at midnight, also when the clock of the worker differs from that of the service by hours; `Fill` with a pending shutdown gives the seconds left later on, rounded up; none
  after a cancel or once the time is up; a realm-owned switch changes the table, a world-owned one in `Fill` does not; `SwitchSubsystem` reports a change once.
- [ ] **Step 2:** red. **Step 3:** implement both classes and the wiring in `program.cpp`: `stopping` closes the player port and leaves the login server, `nodesStopped` starts the existing wait for the nodes, SIGTERM calls `StopNow`. **Step 4:** green.
- [ ] **Step 5:** `python tools/shutdown_check.py --bin bin/Release --config-dir e2e/runtime/config`: all pass. E2E `friends_subsystem`, `guild_subsystem`, `node_gm_command_refused`, `retire_node_single_shard`: green.
- [ ] **Step 6: Commit** `feat: sessions know the state of the realm from messages`.

### Task 3: A REST answer may come later

**Interfaces (produces), in `src/shared/web_services/web_client.h`:**

```cpp
class PendingAnswer final : public NonCopyable                                                  // held by whoever will answer
{
public:
	explicit PendingAnswer(std::weak_ptr<WebClient> client);
	void Send(net::http::OutgoingAnswer::Status status, const String& type, const String& content); // once; does nothing if the client is gone
};
using DeferredHandler = std::function<void(const net::http::IncomingRequest& request, std::shared_ptr<PendingAnswer> answer)>;
void WebClient::RegisterDeferredRoute(net::http::IncomingRequest::Type method, std::string path, DeferredHandler handler);
```

`web::WebClient` becomes `enable_shared_from_this`. The answer carries the same headers as a direct one. A handler may answer during the call. The request is only valid during the call. While one request of a connection waits for its answer, another one on
the same connection closes it: we announce `Connection: close`, so no client of ours does that. The login server uses the same class and keeps its direct routes.

- [ ] **Step 1: Failing tests** `[web_client]` with a `WebService` on the loopback address and port 0, or the way `http_client_post_tests.cpp` finds a port: a deferred answer sent later arrives complete, with status, `Connection: close` and length; one sent
  during the call as well; a direct route is unchanged; the caller hangs up, then `Send`: nothing happens; `Send` after `WebService::Stop`: nothing happens; a second `Send` does nothing; a second request while the first waits closes the connection.
- [ ] **Step 2:** red. **Step 3:** implement. **Step 4:** green, also `login_server_tests`, and a build of the login server.
- [ ] **Step 5: Commit** `feat(web): a request may be answered later`.

### Task 4: The REST API asks the services

**Interfaces (produces):**

```cpp
struct DescribedNode { NodeId id; uint8 isRetiring; uint32 players; uint32 capacity; uint32 shards; uint32 instances; std::vector<uint32> maps; std::vector<uint64> dungeonPlayers; };
struct DescribedShard { InstanceId id; uint32 map; NodeId node; uint8 state; uint32 players; uint8 isClosing; uint32 closesIn; std::vector<LocalePlayers> languages; };
struct LocalePlayers { uint8 locale; uint32 players; };
struct DescribedLimits { uint32 maxShardsPerMap; uint32 softLimit; uint32 hardLimit; uint8 autoMerge; uint32 closeCountdown; };   // seconds
struct ClusterDescription { DescribedLimits limits; std::vector<DescribedNode> nodes; std::vector<DescribedShard> shards; std::vector<ListedDungeon> dungeons; std::vector<ListedQueue> queues; };
struct DescribeCluster { using Answer = ClusterDescription; };                                    // to placement

struct NameCharacters { using Answer = CharactersNamed; std::vector<uint64> characters; };       // to the directory
struct CharactersNamed { std::vector<String> names; };                                           // same order, empty for whoever is offline

constexpr uint32 ConfiguredCountdown = 0xffffffff;                                              // CloseShard::seconds and RetireNode::seconds; 0 now means at once
// OrderResult gets: uint8 isUnknown;                                                           // there is no such shard or node

class ClusterReport                                                                             // takes the bus instead of ShardService
{
	void Get(std::function<void(const String* report)> done);                                   // nullptr if placement does not answer
};

std::optional<InstanceId> ReadShardId(const Form& form);                                         // rest_forms.h; Form is the map of getPostFormArguments
std::optional<uint32> ReadCountdown(const Form& form);                                          // ConfiguredCountdown if missing, nullopt if it is no number
```

`WebService` loses `PlayerManager`, `ShardService`, `MOTDManager`, `TimeOfDayManager`, `ShutdownManager` and gets the bus, sender `Endpoint::Rest()` (new kind of endpoint: it sends requests and receives nothing else). `WorldManager` stays for names of nodes only.
Game masters type 0 for the configured time: `PlacementModule` turns it into `ConfiguredCountdown`. After this task `PlacementService::GetShards` is used by the node link only.

- [ ] **Step 1: Failing tests**
  - `[cluster_report]`: the existing cases keep their expected JSON, byte for byte, with the bus in between. New: three callers before the answer cause one request and all get the report; `Invalidate` while a request is on its way: the next `Get` asks again;
    no answer gives `nullptr`, and the next `Get` asks again.
  - `[placement_service]`: `DescribeCluster` with two nodes, a closing shard with two languages, a dungeon with players, a queue; `CloseShard` with 0 closes at once and with `ConfiguredCountdown` takes the time from the limits, `RetireNode` the same;
    `isUnknown` for an unknown shard and node, not for a refusal with another reason.
  - `[directory]`: `NameCharacters` with somebody online, offline and twice the same.
  - `[rest_forms]`: a complete id; missing, empty, half an id: none; countdown missing, `0`, `600`, `-1`, `1x`, one that does not fit into 32 bits, and `4294967295`: none.
- [ ] **Step 2:** red. **Step 3:** implement; every route except `/uptime` and `/create-world` becomes a deferred one. **Step 4:** green.
- [ ] **Step 5:** compare the REST API of the state before with the new one against a running stack: every path of `docs/realm_server_api.md`, each with good, missing and wrong parameters, status and body, apart from times and ids. Script in the workspace, not in
  the repository. Also `POST /shutdown` with `delay=0` with and without nodes: 200 arrives, exit code 0.
- [ ] **Step 6:** E2E `retire_node_single_shard`, `retire_node_dungeon`, `merge_mixed_nodes`, `shards_group_joins`, `node_gm_command_refused`: green. `python -m unittest discover deploy/deployer/tests`: green.
- [ ] **Step 7: Commit** `feat: the REST API asks the services by messages`.

### Task 5: Sessions in their folder, and a guard for both directions

- [ ] **Step 1: Failing test** in `test_realm_service_boundaries.py`: files in `sessions/` and `modules/` include nothing of `services/` but `*_messages.h`, and nothing of the REST API, `login_connector.h` excepted (session verification, step 3). Cases for
  allowed and forbidden includes as in the existing tests. Red for `player.cpp`, which includes `dungeon_entrances.h`.
- [ ] **Step 2:** move the files listed above with `git mv`, adapt includes, `CMakeLists.txt` of the tests and the paths in `docs/`. No other change in this commit. Before it, in a commit of its own, `StepOutOfTriggers` and what it returns move from
  `services/placement/dungeon_entrances.*` to `sessions/dungeon_exit.h/.cpp`: only `Player` uses the function, and it reads game data, not the state of placement. Its tests move along.
- [ ] **Step 3:** clean build of `realm_server` in Debug and Release, all realm tests, `test_bug_loop_guard` and the boundary test green.
- [ ] **Step 4: Commit** `refactor: the sessions of a worker live in one folder`.

### Task 6: Final measurement of step 2, documentation, landing

- [ ] **Step 1:** `docs/realm-services.md` (table, section "Operations", "Still direct" goes, the rule for sessions), `docs/realm_server_api.md` (503, switches reach nodes that join later), `docs/world-shards.md` and CLAUDE.md where they name moved files or managers.
- [ ] **Step 2:** all realm and web tests, mutation check of `OperationsService`, `RealmState` and `PendingAnswer`, one independent review, one fix pass.
- [ ] **Step 3:** the 17 E2E scenarios of 2e, `friends_subsystem`, `guild_subsystem`, and `shutdown_check.py`.
- [ ] **Step 4:** load on a quiet machine, with the state of 2e as base: 10,000 clients, new and base alternating, three and two runs; `reason` and `withoutGroup` of each run are read, not only the times. Then the new state once with 5,000 and once with 15,000
  clients, to see where one process ends now, and a sample of the main thread at 10,000 to see what is left. 15,000 is information and no condition.
- [ ] **Step 5:** `docs/realm-load.md`: the rows, and a short balance of step 2: what the messages cost compared with "places", the last state before the services.
- [ ] **Step 6:** merge the current `develop` into the branch, fast gate once on the final commit, ask the user for the merge.

## Execution

As agreed for 2a to 2e: inline in `H:/mmo-realm-services` on `feature/realm-operations`, with a ledger, one independent review at the end, and a report in German.
