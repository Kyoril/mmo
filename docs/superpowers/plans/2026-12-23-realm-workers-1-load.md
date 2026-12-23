# Realm Workers, Step 1: Load Tool and Session Indexes

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** We know how many players one realm process carries today, and finding a player no longer costs time in proportion to their number.

**Architecture:** `realm_load` is one headless process that plays all clients and all world nodes against a real login server, a real
realm server and a real database. Sessions and characters are written to the database beforehand, so nobody has to log in with a
password. A script starts the stack, runs the tool and reads the processor time of the servers. Then `PlayerManager` gets indexes, and the
same measurement shows what they bring.

**Tech Stack:** C++20, asio, Catch2 v2, PowerShell, MySQL.

**Spec:** [design](../specs/2026-12-23-realm-workers-design.md), sections "Load", "Structure" and "Order" (step 1). Steps 2 to 5 get
their own plans; each one builds on what the step before measured or defined.

## Global Constraints

- Nothing on the wire changes; `tools/protocol_version_check.py` stays green without a bump. The realm behaves as before.
- Players in the measurement cause no proxied game traffic: the played nodes send none.
- `realm_load` never touches a database or server other than those started by its script (own ports and databases, like the E2E stack).
- The tool is built with `MMO_BUILD_BOTS`; it is in no release and no gate step runs a load. Its unit tests run in the gate.
- One measurement takes about a minute after the logins, longer only where a number is not stable otherwise. No other build, gate
  or E2E run at the same time on the machine; say so in the results if there was one.
- Allman braces, tabs, `m_camelCase`, Doxygen on public members, copyright line, tests first.

## Review Focus

- Two sessions of one character or account exist for a moment (relogin): lookups return the older one until it is gone, then the newer.
- A session disconnects in the middle of entering or leaving the world: no index entry stays behind.
- `realm_load` itself is the bottleneck: it must notice and say so, otherwise the numbers are about the tool.
- The realm refuses or drops part of the clients: the report shows it and the run counts as failed.
- A world node logs in with a salt or key that has a leading zero byte.

## Files

- Create `src/shared/auth_protocol/srp_client.h/.cpp`: the client side of the login calculation. Modify `src/world_server/realm_connector.*`.
- Create `src/realm_load/`: `load_options.*`, `load_schedule.*`, `load_statistics.*` (pure), `load_node.*`, `load_client.*`, `load_run.*`,
  `main.cpp`, `CMakeLists.txt`. Tests in `src/tests/realm_load_tests/`.
- Create `tools/realm_load/run.ps1`, `tools/realm_load/seed.sql`, `tools/realm_load/README.md`.
- Create `src/realm_server/session_index.h`. Modify `src/realm_server/player_manager.*`, `player.*`.
- Create `docs/realm-load.md` with the results.

---

### Task 1: One login calculation for links between servers

`LoginConnector` of the realm, `RealmConnector` of the node and later the worker need the same calculation. The tool is the reason to take it
out now. The realm's copy is left for step 3, which touches that link anyway.

**Interfaces:**
- Produces: `class auth::SrpClient final`: `SrpClient(const String& authName, const SHA1Hash& authHash)`;
  `void Calculate(const BigNumber& B, const BigNumber& s)`; `[[nodiscard]] const BigNumber& GetA() const`, `const SHA1Hash& GetProof() const` (M1),
  `const SHA1Hash& GetExpectedAnswer() const` (M2), `const BigNumber& GetSessionKey() const`.

- [ ] **Step 1: Failing test** in `src/tests/auth_protocol_tests/test_srp_client.cpp`, tag `[srp]`. The test plays the server with the formulas of
  `World::OnLogonProof` (`v = g^x`, `B = 3v + g^b`, `S = (A * v^u)^b`, session key interleaved from the two halves):
  `"Client and server calculate the same session key"` checks key, M1 and M2, 50 random logins;
  `"A salt with a leading zero byte works"` uses a 32-byte salt whose most significant byte is 0;
  `"A wrong password gives another proof"`.
- [ ] **Step 2:** Build `auth_protocol_tests`; expected: does not compile, `srp_client.h` missing.
- [ ] **Step 3:** Move the body of `RealmConnector::DoSRP6ACalculation` into `SrpClient::Calculate`; the connector holds an `SrpClient` and loses its
  members `m_a`, `m_x`, `m_v`, `m_u`, `m_A`, `m_S`, `M1hash`, `M2hash`.
- [ ] **Step 4:** `bin/Debug/auth_protocol_tests.exe "[srp]"` passes; `world_server` builds; one E2E scenario (`login_enter_world` or the simplest
  that enters the world) passes, which proves the node still logs in.
- [ ] **Step 5:** Commit `refactor: one login calculation for links between servers`.

### Task 2: Options, schedule and statistics of the load tool

**Interfaces:**
- Produces:
  - `struct LoadProfile { GameTime save = 60s, groupUpdate = 3s, whisper = 120s, groupChat = 60s, channelChat = 600s, mapChange = 600s,
    relog = 1800s; uint32 groupedPercent = 60, groupSize = 5; }` in milliseconds. These are estimates of real play, all adjustable.
  - `std::optional<LoadOptions> ParseOptions(int argc, const char* const* argv, String& error)` with `--clients` (default 1000), `--nodes` (4),
    `--logins-per-second` (50), `--seconds` (60), `--realm host:port`, `--world host:port`, `--data <folder>`, `--report <file>`, one option per
    profile field (`--save-seconds` and so on, 0 switches the action off).
  - `enum class LoadAction : uint8 { Save, GroupUpdate, Whisper, GroupChat, ChannelChat, MapChange, Relog, Count_ }`
  - `class LoadSchedule`: `LoadSchedule(const LoadProfile&, uint32 clients, uint32 seed)`; `void Start(uint32 client, GameTime now)`;
    `void Stop(uint32 client)`; `std::vector<std::pair<uint32, LoadAction>> TakeDue(GameTime now)`. The first time of each action lies at a random point of its
    interval, so load is even from the start; the next is one interval after the planned time, not after the actual one.
  - `class LatencyStatistics`: `void Add(GameTime milliseconds)`, `GetCount()`, `GetPercentile(double)`, `GetMaximum()`.
  - `struct LoadReport` with counts per action, failures by reason, latencies (whisper, entering the world, map change), schedule delay, and
    `String ToJson(const LoadReport&)`; `[[nodiscard]] bool IsValid(const LoadReport&, String& reason)`.
- `IsValid` is false if fewer than 99 % of the clients were in the world for the whole measurement, if any whisper stayed unanswered for
  5 s, or if the 99th percentile of the schedule delay is above 100 ms ("the tool itself is too slow").

- [ ] **Step 1: Failing tests** in `src/tests/realm_load_tests/` (`CMakeLists.txt`: `mmo_add_test(realm_load_tests base log)` plus the three sources, one
  `add_subdirectory` line in `src/tests/CMakeLists.txt` inside `if (MMO_BUILD_BOTS)`):
  `"1000 clients spread their saves over the minute"` (every 1 s slice of the simulated minute holds 5 to 35 of 1000 saves, sum exactly 1000);
  `"A late caller gets every action once and keeps the rhythm"`; `"A stopped client has nothing due"`; `"Zero switches an action off"`;
  `"Percentiles of 1 to 100"` (p50 = 50, p99 = 99, max = 100, empty = 0); `"Unknown and malformed options are refused with a reason"`;
  one test per reason of `IsValid`. Time is a parameter, no test waits.
- [ ] **Step 2:** Run; expected: does not compile. **Step 3:** Implement. `TakeDue` uses a priority queue; stopped clients are recognized by a generation number.
- [ ] **Step 4:** `bin/Debug/realm_load_tests.exe` passes. **Step 5:** Commit `feat: schedule and statistics for a realm load tool`.

### Task 3: The played world node

**Interfaces:**
- Consumes: `auth::SrpClient`, packets of `auth::world_realm_packet` / `realm_world_packet` (reference: `src/world_server/realm_connector.cpp`).
- Produces: `class LoadNode final : public auth::Connector, auth::IConnectorListener`:
  `LoadNode(asio::io_service&, const proto::Project&, String name, const SHA1Hash& passwordHash, std::vector<uint64> maps, uint32 capacity)`;
  `void Connect(const String& host, uint16 port)`; `bool HasCharacter(uint64 guid) const`; `void Save(uint64 guid)`; `void SendGroupUpdate(uint64 guid)`;
  `void RequestMapChange(uint64 guid, uint32 mapId)`; `signal<void()> ready`; `signal<void(const String&)> failed`.

Behaviour, each as the real node does it:

| From the realm | Answer |
|---|---|
| `CreateShard` | `InstanceCreated` |
| `EndShard` | `InstanceDestroyed` when nobody is inside |
| `PlayerCharacterJoin` (no public address is announced, so always `Proxied`) | keep `CharacterData`, `PlayerCharacterJoined`; an unknown dungeon instance is created first |
| `PlayerCharacterLeave` | `CharacterData`, then `PlayerCharacterLeft` with the same reason |
| `ProxyPacket`, `PlayerGroupChanged`, everything else | read and ignored; group membership is remembered for updates |

- `Save` sends `CharacterData` and one `SaveInventoryItems` with the character's items; the `InventoryOperationResult` counts as its answer.
  The `GamePlayerS` for `CharacterData` is filled from the join data the way `RealmConnector::SpawnCharacter` does it up to the powers,
  without instance and without `Player`. It is built for the save and discarded, so 5,000 characters stay small.
- `RequestMapChange` does what the real node does on a transfer (`BeginMapTransfer`): save, leave with the transfer reason and target; the client's
  `MoveWorldPortAck` brings the character back.

- [ ] **Step 1:** Implement; there is no unit test, because everything here is a conversation with a real realm. The check is step 2.
- [ ] **Step 2:** Temporary `main.cpp` path `--check-node`: connects one node to a running E2E realm (`tools/e2e/e2e_up.ps1`, node registered over
  `/create-world`) and exits 0 after `GET /nodes` of the realm lists it with its maps. Expected: exit 0; realm log without errors. Keep the
  option, `run.ps1` uses it as a self-test.
- [ ] **Step 3:** Commit `feat: realm load tool plays world nodes`.

### Task 4: The played client and the run

**Interfaces:**
- Produces: `class LoadClient final`: `LoadClient(asio::io_service&, uint32 index, String account, const BigNumber& sessionKey)`; states
  `Connecting, Authenticating, CharacterList, Entering, InWorld, Closed`; `void Connect(host, port)`; `void Leave()`;
  `void Whisper(const String& target, uint64 stamp)`; `void SendGroupChat()`; `void SendChannelChat()`; `void InviteToGroup(const String&)`; signals
  `enteredWorld`, `whisperReceived(uint64 stamp)`, `closed(reason)`.
- `class LoadRun`: owns nodes, clients, schedule and report; phases *log in* (rate-limited), *form groups*, *measure* for `--seconds`, *log out*.
- Reference for the handshake: `BotRealmConnector::OnAuthChallenge`, `OnAuthSessionResponse`, `EnterWorld`, `SendMoveWorldPortAck`. The bot class itself is too heavy
  for thousands of clients (object manager, movement, spells).

Rules: accounts are `LOAD00001` and up with the session key fixed in `seed.sql`; client *n* whispers to client *n* + clients/2 (modulo); the stamp in the
text gives the latency; groups are formed by invite and accept among neighbours; a relog closes the connection and connects again. One thread runs
the io loop; `TakeDue` is called every 10 ms and the delay of each action recorded.

- [ ] **Step 1:** Implement. **Step 2:** With an E2E realm and accounts seeded by hand, `realm_load --clients 20 --nodes 2 --seconds 20` ends with exit 0, a
  report with 20 clients in the world, whispers answered, groups formed, saves confirmed, at least one map change and relog
  (`--map-change-seconds 10 --relog-seconds 15`). **Step 3:** Check in the realm database that `characters.zone` or `timePlayed` data changed, and in the realm log that
  no error and no unknown packet was reported.
- [ ] **Step 4:** Commit `feat: realm load tool plays clients`.

### Task 5: One command for a measurement

**Produces:** `tools/realm_load/run.ps1 -Clients 1000 [-Seconds 60] [-BuildConfig Release] [-Repeat 1] [profile options]`, result as a table and as JSON in
`artifacts/realm-load/`.

- Starts login and realm server only, with `e2e_common.psm1`, own port offset and own databases (`mmo_login_load`, `mmo_realm_load`), capacities raised
  above the number of clients, `shards.maxPerMap = 64`, log level such that logging per packet does not dominate (same as production).
- Seeding: `realm_load --prepare` creates one character through the real client packets, so it has all rows of a real one. `seed.sql` copies this template
  for every account: `characters` and every `character_*` table in which the template has rows. Names consist of letters only and are unique.
  5,000 characters take less than 30 seconds.
- Measures processor time of `login_server`, `realm_server` and `mysqld` between start and end of the measurement phase (the tool prints a line at both), and memory of the
  realm. Reports percent of one core per process, latencies, and the logins per second reached.
- Stops exactly the processes it started, also after an error or Ctrl+C.

- [ ] **Step 1:** Write script, SQL and README. **Step 2:** `run.ps1 -Clients 20 -Seconds 15 -BuildConfig Debug` ends green, no process and port is left over; the same
  while an E2E stack runs. **Step 3:** A run with a stopped realm process in the middle ends red with a reason.
- [ ] **Step 4:** Commit `feat: one command measures the load of a realm`.

### Task 6: What a realm carries today

- [ ] **Step 1:** Build Release of login, realm, `realm_load`. Runs with 250, 500, 1000, 2000 and 5000 clients, 60 s each, three times for the largest that is valid.
- [ ] **Step 2:** For the largest valid run, find where the time goes (Visual Studio's or the existing stack sampler, see `tools/perf`), top ten functions.
- [ ] **Step 3:** Write `docs/realm-load.md` (English): machine, build, profile, table, what limits first, login server and database numbers. Commit
  `docs: what one realm process carries`.

### Task 7: Finding players through indexes

**Interfaces:**
- Produces: `template<typename T> class SessionIndex final` in `src/realm_server/session_index.h`:
  `void SetAccount(T&, uint64 id, const String& name)`, `void SetCharacter(T&, uint64 guid, const String& name)`, `void ClearCharacter(T&)`, `void Remove(T&)`;
  `T* FindByCharacter(uint64) const`, `T* FindByCharacterName(const String&) const`, `T* FindByAccountName(const String&) const`,
  `std::vector<T*> GetByAccount(uint64) const`. Several sessions per key are kept in the order they were set; `Find…` returns the first. Names compare exactly, as today.
- `PlayerManager` gets `void OnAuthenticated(Player&)`, `void OnCharacterChanged(Player&)` and answers all its `Get…` and `Kick…` methods from the index;
  `PlayerDisconnected` removes the player without a search.

- [ ] **Step 1: Failing tests** `src/tests/realm_server_tests/test_session_index.cpp`, tag `[session_index]`, with a plain struct as `T`:
  `"A session is found by guid, name and account"`; `"The older of two sessions of a character is found until it leaves"`;
  `"Clearing the character keeps the account"`; `"Setting another character forgets the first"`; `"Removing forgets every key"`;
  `"Removing an unknown session changes nothing"`.
- [ ] **Step 2:** Run; expected: does not compile. **Step 3:** Implement with `std::unordered_map<Key, std::vector<T*>>` and a map from session to its keys.
- [ ] **Step 4:** `Player` sets and resets `m_characterData` in one place, `SetCharacterData(std::optional<CharacterData>)`, which reports to the manager; replace
  the direct assignments (`player.cpp`, today lines 3441, 3542, 3568, 3583, 3592, 4193, 4324). `InitializeSession` reports the account. Debug builds check in every
  lookup by guid that the found session really has this character (`ASSERT`).
- [ ] **Step 5:** `realm_server_tests` complete; E2E scenarios for relogin, duplicate login, group, guild, friends and whisper pass.
- [ ] **Step 6:** Commit `perf: the realm finds players through indexes`.

### Task 8: Measure again, decide

- [ ] **Step 1:** The same runs as in task 6, and a new second column in `docs/realm-load.md`. **Step 2:** Loops over all players that the profile still shows are listed there as
  input for step 2 of the project, not fixed here.
- [ ] **Step 3:** Write down which of the assumptions of the design hold (5,000 players per worker at half a core, saves, logins of the login server) and tell the user.
- [ ] **Step 4:** Commit, then the fast gate once on the final commit, and ask for the merge.
