# Realm Workers 3c: Hub and Workers as Processes Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** One realm can run as a hub and any number of workers, and the login server sends every player to the worker with the most room.

**Architecture:** `program.cpp` is divided into `Hub` (services, nodes, login server, REST) and `Worker` (client connections, modules, characters). A setting chooses which of the two a process creates; by default it creates both around one message bus, as today.
A new service `Gate` verifies clients for the workers and knows how full they are. The links of plans 3a and 3b carry everything else.

**Tech Stack:** C++20, asio, Catch2 v2, MySQL 8, PowerShell and Python for the test stack.

**Spec:** `docs/superpowers/specs/2026-12-23-realm-workers-design.md`, sections Roles, Logging in and Operation; last part of step 3. Before it: [3a](2026-12-25-realm-workers-3a-links.md), [3b](2026-12-25-realm-workers-3b-nodes.md). Rules for messages: `docs/realm-services.md`.

## Scope

After this plan a distributed realm works as long as nobody fails. It is **not yet for players**. Production stays one process with today's configuration.

Left for step 4: a lost worker (its accounts stay locked at the hub until the hub restarts), playing on while the hub is away, session numbers in the database, stored switches, `POST /worker/drain` and the state in `/workers`. Step 5 measures against the targets.

## Global Constraints

- Role `all` is the default. It needs no new setting, opens no new port and does not change `compose.yml` or `run_server.sh`'s result.
- The packet with the realm list and the game protocol do not change. `auth::ProtocolVersion` rises to 21 (the next free number at that time): `python tools/protocol_version_check.py --update`, row in `docs/protocol_versions.md`.
- REST stays at the hub, with the same paths and answers.
- Only the hub applies migrations. Hub and workers have to be updated together.
- The main thread of the one-process realm stays at or below 42 % with 10,000 simulated clients, the 99th percentile of saves below 250 ms.
- Tests and stacks listen on 127.0.0.1 only. No exceptions, Allman braces, tabs, `m_camelCase`, Doxygen on public members, copyright line.

## Decisions

- **A worker connects to the hub before it opens its database.** The hub opens its port only after its migrations and after loading guilds and groups. So a worker never sees an old schema, and nothing has to be compared.
- **How the login server gets its numbers.** The hub sends the list of its workers when it changed, at most once a second. The ping comes every 30 seconds, which is 5,000 logins at the planned 170 per second. Between two lists the login server counts every address it hands out as one player.
- **No list at all** means one process: the address from the database is used, as today. **An empty list** means a hub without workers: the realm is hidden, because nobody could take the player.
- **All workers full:** the login server names one all the same, that worker refuses the connection, and the realm stays in the list.
- **A kick must not miss a session on its way.** Between the verification at the hub and the worker's `OpenSession`, the Directory does not know the session yet. So every verification gets a rising number, a kick by the login server carries the last one given out, and the Directory refuses
  older sessions for a minute. Today the gap is one turn of the message loop; between processes it is a network round trip.
- **A worker without a hub ends** with exit code 1, after saving what its nodes still send. Docker starts it again. Playing on without a hub is step 4.
- **Shutdown of the realm:** hub → `StopSessions` → workers close their port and log everybody out → nodes stop → workers stop when their last node is gone → hub stops when nodes and workers are gone, after 20 seconds at the latest.
  **SIGTERM to a single worker:** it logs its players out and stops when all their characters are written, after 15 seconds at the latest. The nodes stay.
- **Addresses of a worker:** `clientAddress` is what players get and has to be set. `internalAddress` is for nodes and other workers; if it is empty, the hub uses the address the worker connects from.

## Review Focus

- An account is banned in the moment it logs in on a worker: it does not stay online.
- The login server is away or slow: a client on a worker is disconnected after a limit, and an answer that comes later harms nobody.
- A worker is started before the hub, or while the hub is still loading: it waits and joins, without an error a restart has to fix.
- A worker or hub gets SIGTERM while it waits for the hub or loads: it ends, instead of hanging.
- Two workers use the same session and connection numbers (each counts from 1): a kick or logout on one never touches the other.

## Files

| File | Responsibility |
|---|---|
| `src/realm_server/realm_databases.h/.cpp` (new) | the pool and the narrow async wrappers of both sides |
| `src/realm_server/hub.h/.cpp` (new) | all services, `NodeServer`, `HubServer`, `LoginConnector`, `WebService`, `ClusterReport` and their updates |
| `src/realm_server/worker.h/.cpp` (new) | `PlayerManager`, `WorldManager`, `NodeLinks`, `PeerLinks`, modules, the port for players |
| `src/realm_server/program.cpp` | configuration, log, crash handler, game data, role, order of start and stop |
| `src/realm_server/services/gate/` (new) | `gate_service.*`, `gate_messages.h`: who comes in, and how full the workers are |
| `src/realm_server/login_connector.*` | only the connection; knows neither players nor workers |
| `src/login_server/realm_workers.h/.cpp` (new) | the choice of the worker |
| `src/shared/auth_protocol/realm_worker_list.h` (new) | the list the hub sends |
| `tools/e2e/`, `tools/realm_load/`, `tools/shutdown_check.py` | the distributed realm in the test tools |

---

### Task 1: The gate

**Files:** Create `services/gate/gate_service.*`, `gate_messages.h`; modify `endpoint.h` (`ServiceId::Gate` before `Administration`), `message_ids.h` (block 1000), `login_connector.*`, `sessions/player.*`, `player_manager.*`, `services/directory/account_registry.*`, `directory_messages.h`, `program.cpp`; test `test_gate_service.cpp`, `test_directory_claims.cpp`, `test_two_workers.cpp`.

**Interfaces – Produces:**
```cpp
enum class VerifyResult : uint8 { Verified, Refused, Unavailable };
struct VerifySession { String account; uint32 clientSeed, serverSeed; SHA1Hash clientHash; using Answer = SessionVerified; };       // worker -> Gate
struct SessionVerified { VerifyResult result; uint64 account; uint8 gmLevel; std::vector<uint8> sessionKey; std::vector<String> features; uint64 verification; };
struct WorkerLoad { uint32 players; uint32 maxPlayers; String clientAddress; uint16 clientPort; };                                  // worker -> Gate
constexpr GameTime VerifyLimit = constants::OneSecond * 15;

class ILoginServer {                               // implemented by LoginConnector
public:
	using Verified = std::function<void(bool succeeded, uint64 account, uint8 gmLevel, const BigNumber& sessionKey, const std::vector<String>& features)>;
	[[nodiscard]] virtual bool VerifySession(const VerifySession& request, Verified verified) = 0;   // false: not connected
};

class GateService {
public:
	GateService(MessageBus& bus, ILoginServer& loginServer);
	void AddWorker(WorkerId worker, String name);
	void RemoveWorker(WorkerId worker);
	void OnAccountKicked(uint64 account, std::optional<auth::SessionKickReason> reason);   // sends KickAccount
	[[nodiscard]] uint32 GetPlayerCount() const;                                           // of all workers, for the ping
};
```
`KickAccount` gets `uint64 verifiedUpTo = 0`, `OpenSession` gets `uint64 verification = 0`; 0 means "does not count". `AccountRegistry` keeps `verifiedUpTo` per account for one minute and answers an older `OpenSession` with `isOpen = false`. `LoginConnector` loses `PlayerManager&` and `MessageBus&` and gets the signals
`accountKicked(uint64, std::optional<auth::SessionKickReason>)` and a function for the player count. `Player` loses `LoginConnector&` and asks the Gate with `Request(…, VerifyLimit)`. The worker's side (`PlayerManager`, driven by the timer in `program.cpp`) sends `WorkerLoad` at the start and once a second if it changed.

- [ ] **Step 1: Failing tests**, tag `[gate]`, with the packet round trip and a fake `ILoginServer`:
  - `A verified client gets its account, key and features`: every field arrives, `verification` is 1, then 2.
  - `A client the login server refuses is refused`, and `Without a login server the answer is unavailable`.
  - `An answer after the limit reaches nobody`: the fake answers after 15 s; the request has ended once, with nothing, and does not end again.
  - `A kick names the last verification given out`: after two verifications the Directory receives `verifiedUpTo == 2`.
  - `[directory]` `A session that was verified before a kick is not opened`: `KickAccount{7, verifiedUpTo 2}`, then `OpenSession{7, verification 2}` → `isOpen` false; verification 3 → true; verification 2 after 60 s → true.
  - `[two_workers]` `A kick reaches only the worker of the session`: both workers have connection 1 for different accounts; one `KickSession` arrives, at the right one.
  - `The players of all workers are counted, those of a removed one are not`.
- [ ] **Step 2:** `cmake --build build --config Debug -j -t realm_server_tests` → fails to compile, `gate_service.h` missing.
- [ ] **Step 3:** Implement. `Unavailable` and no answer close the connection as `QueueClientAuthSession() == false` does today; `Refused` sends `FailNoAccess` as today. When the login connection breaks, `LoginConnector` drops the waiting requests.
- [ ] **Step 4:** `bin/Debug/realm_server_tests.exe` and `python tools/tests/test_realm_service_boundaries.py` → all pass. Scenarios `smoke` and the one for a second login of the same account → green.
- [ ] **Step 5:** Commit `refactor: sessions are verified through a service`.

### Task 2: The program in two halves

**Files:** Create `realm_databases.*`, `hub.*`, `worker.*`; modify `program.cpp`, `character_claims.*`, `operations_module.*`, `operations_messages.h`. No change of behaviour.

**Interfaces – Produces:**
```cpp
struct RealmContext { asio::io_service& io; TimerQueue& timers; const Configuration& config; const proto::Project& project; MessageBus& bus; LinkPort& port; asio::ip::address bindAddress; };

class Hub {
public:
	Hub(const RealmContext& context, RealmDatabases& databases);   // registers every service, starts nothing
	[[nodiscard]] bool Load();      // guilds and groups; runs the io service until they are there or the start was cancelled
	[[nodiscard]] bool Open();      // login server, REST, and with role hub the login of workers
	void StopNow();                 // the shutdown without a countdown
	void Close();                   // everything at once, the end of the sequence
	signal<void()> finished;        // nodes and workers are gone, or the time is up
};
class Worker {
public:
	Worker(const RealmContext& context, RealmDatabases& databases);
	[[nodiscard]] bool Open();      // accepts players
	void LogOutAll();               // closes the port for players, then PlayerManager::DisconnectAll
	void StopWhenSaved();           // LogOutAll, then finished
	void Close();
	signal<void()> finished;        // the last node is gone or no character is claimed any more, or 15 seconds are up
};
```
`RealmDatabases::Open(config, project, io, bool appliesMigrations)` returns `nullptr` on failure. `CharacterClaims::IsEmpty()`. `StopSessions` is answered by `Worker` with `LogOutAll`. `RealmStateKnown` gets `String realmName`, so a worker needs no realm configuration; `RealmState` hands it out for bug reports.

- [ ] **Step 1: Failing tests:** `[character_claims]` `Claims are empty again when the last character is written` (not after `EndUse` alone, but after the write, with `pending_writes.h`); `[operations]` `Workers learn the name of the realm`; `[realm_state]` keeps the name.
- [ ] **Step 2:** Run both → red.
- [ ] **Step 3:** Move the code. Order in role `all`: `Hub`, `Worker`, `Hub::Load`, `Hub::Open`, `Worker::Open`. `NodeLinks` has to exist before `Load` lets the io service run, because a node may log in then. `Hub::Close` and `Worker::Close` keep the order of today's `stopRealm`, database pool last.
- [ ] **Step 4:** All realm suites; `python tools/shutdown_check.py` → every tier stops cleanly; scenarios `smoke`, one per special stack kind and the ones that restart or shut down a server → green.
- [ ] **Step 5:** `program.cpp` has no knowledge of a service, module or session any more: extend `test_realm_service_boundaries.py` with `test_program_knows_only_hub_and_worker` (allowed includes from `services/`, `sessions/`, `modules/`: none), and let `hub.*` include nothing from `sessions/` and `modules/`, `worker.*` from `services/` only `*_messages.h`.
- [ ] **Step 6:** Commit `refactor: the realm server is made of a hub and a worker`.

### Task 3: The setting, and processes that find each other

**Files:** Modify `configuration.*`, `program.cpp`, `hub.*`, `worker.*`, `messaging/hub_server.*`, `docker/realm_server/run_server.sh`; test `test_configuration.cpp` (new), `test_realm_links.cpp`.

**Interfaces – Produces:** section of the configuration, all optional:
```
cluster =
(
	role = "all"                  // all, hub, worker
	hubAddress = "10.0.0.1"       // worker: where the hub listens for world nodes (its worldManager port)
	hubPort = 6280
	name = "WORKER1"              // worker: as created with POST /create-worker
	passwordHash = "<sha1>"
	clientAddress = "play.example.net"   // worker: what players are given; the port is playerManager.port
	clientPort = 0                // 0: playerManager.port
	internalAddress = ""          // worker: for nodes and other workers; the port is worldManager.port
)
```
`HubServer::workerJoined` becomes `signal<void(const LinkMember& worker)>`; `publicAddress` there and in `SendPeers` is the address of the connection if the worker named none. `program.cpp` ends with exit code 1 on `hubLost`.

- [ ] **Step 1: Failing tests:**
  - `[configuration]` `Without a cluster section the realm is one process`; `An unknown role is refused` (load fails, the log names the three roles); `A worker needs hub, name, password and client address` (one case each).
  - `[realm_links]` `A worker that names no address is reached where it comes from`: peer list and `workerJoined` contain `127.0.0.1`.
  - `[realm_links]` `A worker that starts before the hub joins later`: `Login` without a listener, then the `HubServer` is created, `Update` pumped → `ready` once.
- [ ] **Step 2:** Run → red.
- [ ] **Step 3:** Implement. A worker: game data, `LinkPort`, `HubConnector::Login`, io service until `ready` or cancelled, then `RealmDatabases::Open(…, false)`, `PeerLinks`, `Worker`. A hub: `SetHub()` on the bus, migrations, `Load`, `HubServer`, `Open`; `workerJoined` → `GateService::AddWorker` and `NodeServer::AddWorker`, `workerLost` → both remove it.
  `hubLost` → `Worker::StopWhenSaved`. The signal handler is installed before any waiting. `run_server.sh` writes the section from `REALM_ROLE`, `HUB_ADDRESS`, `WORKER_NAME`, `WORKER_PASSWORD_HASH`, `WORKER_CLIENT_ADDRESS`, `WORKER_INTERNAL_ADDRESS`, only if `REALM_ROLE` is set.
- [ ] **Step 4:** Unit suites. Extend `tools/shutdown_check.py` by three cases: hub alone, signalled as soon as its log starts, so while it loads; worker that waits for a hub; hub and worker, where the hub gets the signal and **both** log "stopped cleanly" with exit code 0. Run → all pass.
- [ ] **Step 5:** Commit `feat: the realm server can run as a hub or a worker`.

### Task 4: The login server chooses the worker

**Files:** Create `src/shared/auth_protocol/realm_worker_list.h`, `src/login_server/realm_workers.*`; modify `auth_protocol.h` (`realm_login_packet::Workers = 0x05`), `login_server/realm.*`, `login_server/player.cpp`, `login_connector.*`, `gate_service.*`, `docs/protocol_versions.md`; test `test_realm_workers.cpp` (login), `test_gate_service.cpp`.

**Interfaces – Produces:**
```cpp
struct RealmWorker { String address; uint16 port; uint32 players; uint32 maxPlayers; };   // auth::, with operator<< and >> for a list

class RealmWorkers {                     // login server, safe to use from every io thread
public:
	void Set(std::vector<RealmWorker> workers);
	[[nodiscard]] bool IsDistributed() const;      // a list was received on this connection
	/// The worker with the smallest (players + handed out) / maxPlayers, the first of equals. Counts it as handed out.
	[[nodiscard]] std::optional<RealmAddress> Choose();
};
```
`GateService::workersChanged` (signal with the list) fires from `Update()` at most once a second, only in role `hub`, and again after every login at the login server.

- [ ] **Step 1: Failing tests:**
  - `[realm_workers]` `The worker with the most room in proportion is chosen`: 100 of 1000 and 60 of 500 → the first.
  - `Whoever was sent to a worker counts until the next report`: two empty workers → first, second, first; after `Set` with 1 and 0 players → second.
  - `A worker with a limit of 0 is never chosen`, `Full workers are still named`, `The largest limit does not overflow` (`maxPlayers` 0xFFFFFFFF).
  - Realm list of a player session (`recording_connection.h`): without a list the address from the database; with a list the one of the worker; with an empty list the realm is missing; after a new connection of the realm the old list is forgotten.
  - `[gate]` `The list is reported once a second at most and only when it changed`, `A worker is listed once it has told its address`.
- [ ] **Step 2:** Run → red.
- [ ] **Step 3:** Implement; protocol version 21, table and `--update`. A malformed list ends the connection like every other packet of a realm.
- [ ] **Step 4:** `login_server_tests`, `realm_server_tests`, `auth_protocol_tests`, `protocol_version_check.py` → all pass.
- [ ] **Step 5:** Commit `feat: the login server sends players to the worker with the most room`.

### Task 5: `/workers`

**Files:** Modify `gate_messages.h` (`ListWorkers` → `WorkerList`), `web_client.cpp`, `rest_forms.*`, `docs/realm_server_api.md`, `bruno/mmo-dev/`; test `test_gate_service.cpp`, `test_rest_forms.cpp`.

**Interfaces – Produces:** `GET /workers` → `[{"id":1,"name":"WORKER1","address":"127.0.0.1","port":8130,"players":12,"max_players":5000}]`, by id. In role `all` one entry with empty `name` and `address`.

- [ ] **Step 1: Failing tests:** `The workers are listed with name, address and players`; the JSON of two workers, exactly; a name with a quotation mark is escaped.
- [ ] **Step 2:** Red. **Step 3:** Implement as a deferred route. **Step 4:** Suites green; `curl` against a running stack shows the entry.
- [ ] **Step 5:** Commit `feat: list the workers of a realm`.

### Task 6: A distributed stack for tests

**Files:** Modify `tools/e2e/e2e_up.ps1` (`-Workers`), `e2e_common.psm1` (`Worker1/2PlayerPort` 18150/18151, `Worker1/2LinkPort` 16290/16291, plus offset), `e2e_run.ps1` (stack kind `workers`, switch `-AllOnWorkers`), `e2e/README.md`; create `e2e/scenarios/workers_social.lua`, `workers_takeover.lua`.

The stack: login server, hub, two workers with `maxCount = 20`, two nodes with direct connections. It is up when `/workers` lists both and both nodes are logged in.

- [ ] **Step 1:** `workers_social`, with one companion, under 20 seconds: both check through REST that each worker has one player; whisper in both directions; group; both see each other in one shard; founding a guild, invitation, guild message; the companion logs out and is shown as offline in the group. Header: only real processes show the way over hub, peers and nodes.
- [ ] **Step 2:** `workers_takeover`: a player walks and earns money; the same account logs in again and lands on the other worker; the first is disconnected with the reason for a second login; the second has position and money.
- [ ] **Step 3:** Run both on a stack of role `all` with `-Workers` missing → red at the first check. Then with the stack → green, three times in a row.
- [ ] **Step 4:** Once, by hand and not in the gate: the whole existing suite with `-AllOnWorkers`, which brings up every kind of stack with a hub and two workers. Every red scenario is either a bug that gets fixed with a test, or belongs to step 4 and is listed in the report with its reason.
- [ ] **Step 5:** Commit `test: a realm of a hub and two workers`.

### Task 7: Load

**Files:** Modify `src/realm_load/load_options.*`, `load_run.cpp`, `tools/realm_load/run.ps1`, `README.md`; test the options in the existing suite of the tool.

**Interfaces – Produces:** `--realm` takes several addresses, separated by commas; client *i* connects to address *i mod n*, so neighbours who form a group are on different workers. `run.ps1 -Workers <n>` starts a hub and *n* workers and reports the processor time of each process.

- [ ] **Step 1: Failing test:** `--realm 127.0.0.1:1,127.0.0.1:2` gives two addresses; an empty part is an error.
- [ ] **Step 2:** Implement, run with 1,000 clients and two workers → the run counts.
- [ ] **Step 3:** On a quiet machine: role `all`, 10,000 clients, new and `develop` alternating, two runs each → at most 42 %, p99 of saves below 250 ms. Then 10,000 clients on a hub and two workers, twice; record hub, workers and saves in `tools/realm_load/README.md`. These numbers are for information; the targets belong to step 5.
- [ ] **Step 4:** Commit `test: measure a realm of several processes`.

### Task 8: Documentation, checks and gate

- [ ] **Step 1:** `docs/realm-services.md`: roles, start and stop, the Gate, which process writes which tables; "not in use yet" goes. `docs/world-shards.md`: the picture with hub and workers. `docs/realm_server_api.md`: `/create-worker` with the steps to add a worker, ports that must stay internal, **not for players before step 4** and why. `CLAUDE.md`: two sentences on the roles.
- [ ] **Step 2:** Audit, result in the ledger: every write of the hub to rows that a worker reads or writes. They used to share one ordered queue per key and no longer do. Each one is covered by a claim, by `CloseAccount`, or corrected by a message; otherwise it is a bug with a test.
- [ ] **Step 3:** Mutation check of `gate_service.cpp`, `realm_workers.cpp`, the refusal in `account_registry.cpp` and `Worker::StopWhenSaved`.
- [ ] **Step 4:** Linux: `tools/gate/linux_gate.sh` with all servers and tests → green.
- [ ] **Step 5:** One independent review of the whole branch, with the Review Focus; one round of fixes.
- [ ] **Step 6:** Fast gate on the final commit. Commit `docs: running a realm as hub and workers`. Report; merge only on the user's word.
