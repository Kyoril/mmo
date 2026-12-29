# Realm Workers 5: Measured for 100,000 Players Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Know by measurement whether one hub carries 100,000 players, remove what grows faster than the number of players, and tell operators how to run and size a realm of several processes.

**Architecture:** `realm_load` gets a second way to play: instead of clients it plays whole workers and nodes against the real hub, with the hub's real messages over real links. So 100,000 sessions need 20 connections and not 100,000.
Placement then stops looking at all groups and at all players of a map for every single change. The login server and the database are measured on their own.

**Tech Stack:** C++20, asio, Catch2 v2, MySQL 8, PowerShell.

**Spec:** `docs/superpowers/specs/2026-12-23-realm-workers-design.md`, sections Load and Order (step 5). Before it: [4c](2026-12-26-realm-workers-4c-hub-returns.md). Results so far: `docs/realm-load.md`.

## Scope

| Part | Content |
|---|---|
| 1 to 4c (merged) | load tool, services, processes, failures |
| **5 (this plan)** | hub with 100,000 simulated players, placement without passes over everybody, limits of login server and database, documentation for operators |
| 6 (later, a design of its own) | services in processes of their own |
| 7 (later, a design of its own) | more than one database |

This is the last step of project 5. It ends with a recommendation for 6 and 7 that follows from the numbers, see [Afterwards](#afterwards).

**Not included:** movement and combat, which do not touch the realm with direct connections; more threads in the hub; changes to the production setup; raising `SHARDS_MAX_PER_MAP`.

## What is known already

Found by reading the code; none of it is measured yet. n is the number of players of the realm.

| Place | Work | Happens |
|---|---|---|
| `ShardService::GatherGroups` | every member of every group | at nearly every change of the map and every logout |
| `ShardDirectory::BuildInput` with relations | every player of the *map*, two lookups each, to count friends and guild mates per shard | at every login and change of the map |
| `ShardDirectory::BuildNodes` | nodes × shards | the same |
| `ShardDirectory::ConfirmArrival` | everybody who changed shards in the last 30 minutes | at every arrival |
| `ShardService::UpdateMerging` → `List` → `Describe` | every player of the realm | once a second |

The first four happen more often with more players and take longer with more players, so they grow with the square. The second one is worse than the known first one if many play on one map: 100,000 lookups for each of about 340 logins and map changes per second.

## Global Constraints

- **Targets (design):** the hub carries 100,000 simulated sessions on 20 simulated workers with 170 logins per second at no more than 50 % of its main thread, and 99 % of its answers arrive within 50 ms. A worker carries 5,000 players at no more than 50 %.
- Behaviour of placement stays: every existing test passes with its expectations unchanged. Freed places go to group members on their way first, then to the login queue.
- No change of messages between processes is planned: auth protocol stays 24, game protocol 60. If one is needed after all, raise it as in `CLAUDE.md`.
- Compare only builds from the same SSD on the same day on a quiet machine, alternating. A run disturbed by other programs is repeated and not reported.
- Never change settings of the installed MySQL server: other stacks use it. Settings are tried on an instance of its own.
- Everything listens on 127.0.0.1 only. Made-up accounts and passwords only. Allman braces, tabs, `m_camelCase`, Doxygen on public members, copyright line.

## Decisions

- **The tool uses the real `MessageBus` and `HubConnector`** (`src/realm_server/messaging`), compiled in like in `realm_server_tests`, one bus per played worker. A copy of the protocol would measure something else as soon as a message changes.
- **Played workers do not link to each other, and played nodes only to the hub.** Group updates and saves do not go through the hub, so they are left out. The tool's node for this mode is a small class on `LinkClient`, because `RealmLinks` would try to reach the workers and report every failure to the hub.
- **The tool is checked against reality first.** With 10,000 players the hub must need about what it needed with real workers (11.7 to 12.0 %). If it differs by more than 3 points, a message is missing or too much, and that comes before any larger number.
- **Groups, guilds and friends are in the database before the hub starts.** Founding 12,000 groups through invitations would measure something nobody asked for. 60 % of the players are in groups of five, 50 % in guilds of 100, everybody has 10 friends. The last two are new estimates; the runs so far had neither.
- **Worst case and usual case.** Half of the runs have the players on two maps, as now. One more with 100,000 has them on 20 maps. The target counts for two maps.
- **Groups concerned** are those of a character whose place, reservation, arrival or move changed, and those that wait for a place on a node where one became free. Everything that only time changes (a pause that is over, a shard that has opened) is found in the pass once a second, which looks at groups that are not together yet, never at all.
- **Relations are counted from the player's side:** its friends and guild mates are looked up in the places, instead of asking for every player on the map whether it is one. Languages are counted while players come and go.
- **After that, only measured problems are solved.** Whatever needs more than 5 points of the main thread at 100,000 *and* grows faster than the players is changed in task 5. What grows evenly stays, even if it could be faster.
- **Missing the target is a result, not a failure of this plan.** If the hub does not make it after task 5, the numbers and the heaviest service go into the recommendation for project 6, as the design says.

## Review Focus

- A group whose leader is offline, changes the map or is in a dungeon while others wait for a place: nobody is forgotten, and nobody is sent twice.
- A full shard: a place becomes free on the same node but in another shard. The waiting group member and the login queue both get what they got before.
- A friend who is a guild mate too, a reservation in one shard and a place in another one, the own place of the character: counted as before, never twice.
- A guild of 1,000 members or a player with several hundred friends logs in: no new pass that is as long as the old one.
- The tool itself is the limit: a run whose tool was late, or lost answers, is never written down as a result of the hub.

## Files

| File | Responsibility |
|---|---|
| `src/realm_load/hub_worker.*` (new) | plays one worker: sessions and what they ask the hub |
| `src/realm_load/hub_node.*` (new) | plays a node that only opens and closes shards |
| `src/realm_load/hub_run.*` (new) | plays workers and nodes from the first login to the report |
| `src/realm_load/login_run.*` (new) | password logins at the login server |
| `src/realm_load/load_options.*`, `load_statistics.*`, `main.cpp`, `CMakeLists.txt` | the new modes and their report |
| `tools/realm_load/run.ps1`, `social.sql` (new), `mysql_instance.ps1` (new), `README.md` | the runs |
| `src/realm_server/services/placement/shard_service.*` | groups concerned |
| `src/realm_server/services/placement/shard_directory.*`, `social_relations.*` | counts instead of passes |
| `docs/realm-load.md`, `docs/realm-operations.md` (new), `docs/realm-services.md`, `docs/world-shards.md` | results and the guide for operators |

---

### Task 1: The tool plays workers

**Files:** Create `hub_worker.*`, `hub_node.*`, `hub_run.*`; modify `load_options.*`, `load_statistics.*`, `main.cpp`, `src/realm_load/CMakeLists.txt`, `src/tests/realm_load_tests/CMakeLists.txt`; test `test_load_options.cpp`, `test_load_statistics.cpp`, new `test_hub_worker.cpp`.

**Interfaces – Produces:**
```cpp
// LoadOptions
enum class Mode : uint8 { Measure, CheckNode, Prepare, MeasureHub };   // --play-workers <n> chooses MeasureHub
uint32 playedWorkers = 0;
uint32 maps = 2;                                                       // --maps <n>
enum class HubRequest : uint8 { Verify, OpenSession, Claim, OpenGroup, OpenFriends, Place, Hold, Find, Count_ };
class HubWorker final : public NonCopyable {
public:
	explicit HubWorker(MessageBus& bus, LatencyByRequest& latencies, std::function<GameTime()> now);
	signal<void(uint32 client)> entered;                               // in the world, all answers there
	signal<void(uint32 client, const String& reason)> failed;
	void Login(uint32 client);
	void Logout(uint32 client);
	void ChangeMap(uint32 client, MapId map);
	void Whisper(uint32 client, const String& name);                   // only FindCharacter, the text goes from worker to worker
	void WriteToChannel(uint32 client, const String& text);
	[[nodiscard]] size_t GetOpenRequests() const;
};
```
The order of a login is that of `Player`: `VerifySession`, `OpenSession`, `ClaimCharacter`, then `OpenGroup` and `OpenFriendList`, `CharacterEntered`, `PlaceCharacter`, `CharacterArrived`, `CharacterReachedWorld`, `EnterChannels`. A logout is `LeavePlacement`, `CharacterLeft`, `ReleaseCharacter`, `CloseSession`.
A change of the map is `HoldPlace`, `PlaceCharacter`, `CharacterArrived`. `MoveCharacter` is carried out like a change to the wanted shard. `WorkerLoad` goes out once a second, and the events of `OperationsModule` and `PlayerManager` are subscribed.

- [ ] **Step 1: Write failing tests** (`[hub_worker]`, a `MessageBus` with answering stand-ins): "A login asks in the order of a worker" compares the ids of the received messages with the list above; "A logout gives everything back"; "A refused step ends the login and closes the session"; "A character that is sent to its group goes there"; "An answer that never comes is counted, not waited for"; options: `--play-workers 20 --maps 20` is read, `--play-workers 0` is an error. Statistics: "A run with an open request at the end is not valid".
- [ ] **Step 2: Run** `t.sh realm_load_tests`. Expected: does not compile, then FAIL.
- [ ] **Step 3: Implement.** Clients are spread as in `LoadOptions::GetRealmOf`, so members of a group are on different workers. The schedule is `LoadSchedule` without `Save`, `GroupUpdate` and `GroupChat`. Compare the message order with a trace of a real worker: count messages by id at the hub for one login of the E2E stack `workers`, and write both lists into the ledger.
- [ ] **Step 4: Run** the suite. Expected: PASS.
- [ ] **Step 5: Commit** `feat: realm_load plays whole workers against a hub`.

### Task 2: The run, and how the hub stands today

**Files:** Modify `tools/realm_load/run.ps1`, `README.md`; create `tools/realm_load/social.sql`.

**Interfaces – Produces:** `run.ps1 -PlayedWorkers 20 [-Maps 2]`. It starts login server and hub only, creates the logins of the workers over REST, and clones `characters` without items. Report: `requests` with count, 50 %, 99 % and maximum for each `HubRequest`. A run counts if everybody is in the world, no answer is missing, the tool was at most 50 ms late (99 %), and the tool used less than 80 % of a core.

- [ ] **Step 1: Write `social.sql`** (`{realm}`, `{template}`, `{clients}`, groups of 5 for 60 %, guilds of 100 for 50 %, 10 friends each) and the new parameters.
- [ ] **Step 2: Run** `-Clients 500 -PlayedWorkers 2`. Expected: exit code 0, and `GET /workers` shows 250 players each.
- [ ] **Step 3: Calibrate** with 10,000 players, 2 played workers, the profile and logins of the runs so far, and without guilds and friends. Expected: hub between 8.7 and 15.0 %. Otherwise find the difference first (messages by id, real against played).
- [ ] **Step 4: Measure the base** with 20 workers, guilds and friends, 170 logins per second and relogins that keep up that rate: 10,000, 20,000 and 50,000 players. Stop at the first size that is not valid, and sample the main thread there. Expected: the table above is confirmed or corrected in the ledger.
- [ ] **Step 5: Commit** `feat: measure a hub with played workers`.

### Task 3: Only the groups concerned

**Files:** Modify `shard_service.*`; test new `test_group_gathering.cpp`, `placement` suites unchanged.

**Interfaces – Produces (private in `ShardService`):**
```cpp
std::unordered_map<uint64, uint64> m_groupOf;             // group of every member
std::set<uint64> m_changedGroups;                         // to look at in the next ServeQueue
std::map<NodeId, std::set<uint64>> m_groupsWaitingFor;    // by the node of the shard they want to
std::set<uint64> m_scattered;                             // not together, looked at once a second
void OnCharacterChanged(uint64 characterGuid);            // place, reservation, arrival, move or departure
void OnPlaceFreed(NodeId node);
```
`ShardDirectory` reports both through two callbacks set in the constructor, fired by `Change`, the only place where places and reservations change. A group is scattered if a member is on the way or in a closing shard, or if the group's shard on its map is another one than its own, whatever the reason. `SwitchNow`, `FindClosingTarget` and `PlanPlaces` use `m_groupOf` instead of searching all groups. A group with nobody in the world stays forgotten as today.

- [ ] **Step 1: Write the characterization tests** (`[group_gathering]`): "Nothing is left to do for any group": 200 random runs with fixed seeds of 300 steps on 3 nodes, 6 shards with a limit of 8, 40 characters and 10 groups; steps are place, arrive, leave, hold, drop, change a group, close, drain and reopen a shard, order a move, let a move fail, lose a node, let time pass. After every step `Update` runs until no new order comes, then every group is reconciled again with the same members → no new move and no cancelled one. And by hand: "A free place on another shard of a full node lets the group in", "A pause that is over is noticed", "The group comes before the queue", "A leader who changes the map takes the target with it", "A group whose leader is offline or in a dungeon still gathers, and nobody is sent twice".
- [ ] **Step 2: Run** them on the old code. Expected: PASS, because they describe today's behaviour. If one fails, today's behaviour is another one: correct the test, not the code.
- [ ] **Step 3: Write the narrow version on purpose too narrow** (only the character's own group) and run. Expected: the random test and "A free place…" FAIL. This shows that they can catch what this task may break.
- [ ] **Step 4: Implement** it fully, and run all placement suites (the whole of `realm_server_tests`). Expected: PASS without changed expectations.
- [ ] **Step 5: Measure** 10,000 and 50,000 as in task 2, alternating with the base. Expected: lower; write how many groups are scattered on average.
- [ ] **Step 6: Commit** `perf: placement looks only at the groups a change concerns`.

### Task 4: Counts instead of passes over the map

**Files:** Modify `shard_directory.*`, `social_relations.*`, `shard_service.*`, `placement_service.cpp`; test `test_shard_directory.cpp`, `test_social_relations.cpp`.

**Interfaces – Produces:**
```cpp
typedef std::function<void(uint64 other, SocialRelation relation)> RelationVisitor;
typedef std::function<void(uint64 characterGuid, const RelationVisitor& visit)> RelationLookup;   // replaces the question about two characters
void SocialRelations::ForEach(uint64 character, const RelationVisitor& visit) const;              // each once, a friend in the guild is a friend
```
`ShardDirectory` additionally keeps: shards by map, number of shards by node and map, places by shard and language. `List()` takes its counts from the lists instead of `Describe()`; `Describe()` stays for the REST API. Expired entries of `m_changes` are removed once a minute from `Update`, `IsGroupRulePaused` checks the time itself already.

- [ ] **Step 1: Write failing tests:** `SocialRelations`: "Friends and guild mates are visited once", "Nobody visits itself", "Who left the guild is not visited", "A login in a guild of 1,000 visits every member once and nobody else". `ShardDirectory`: "Counts are right after any history": random steps with fixed seeds, after each the views of `BuildInput` equal those of a slow count written in the test (occupants, languages, friends, guild mates, own place and reservation left out), and `List()` equals `Describe().shards` in id, players and state; "A lookup visits only the relations", which counts the calls of the visitor on a map with 1,000 strangers → 0.
- [ ] **Step 2: Run** `t.sh realm_server_tests "[shard_directory],[social]"`. Expected: does not compile, then FAIL.
- [ ] **Step 3: Implement**, and adapt the lambdas of the fixtures to the new signature. No expectation changes.
- [ ] **Step 4: Run** the whole suite. Expected: PASS.
- [ ] **Step 5: Measure** as in task 3, step 5.
- [ ] **Step 6: Commit** `perf: placement counts relations from the player's side`.

### Task 5: 100,000 players

**Files:** whatever the samples show, within `src/realm_server/{services,messaging,nodes}`, each change with its own test; `docs/realm-load.md`.

- [ ] **Step 1: Measure** 10,000, 20,000, 50,000 and 100,000 players on 20 workers and 40 nodes with `-ShardsPerMap 1000`, 170 logins per second. 100,000 take ten minutes to come in, which is itself the case "everybody returns". Two runs for the largest size, and one with 20 maps. Expected: valid runs; the values for the targets.
- [ ] **Step 2: Sample** the main thread of the hub at 100,000 during the logins and afterwards, and write the shares into the ledger.
- [ ] **Step 3: Change** what the rule in Decisions names (more than 5 points *and* faster growth than the players), one commit each: a test that describes the behaviour, then the change, then the same measurement again. Everything else goes to the ledger as it is.
- [ ] **Step 4: Failures at this size,** one run each: a played worker with 5,000 players disappears; the hub is killed and restarted, and the 20 workers report 100,000 players. Expected: services open again within 10 seconds, and nobody waits longer than the times in the design (5, 30 and 120 seconds). If a report hits a limit of the links (9 MB per packet, 64 MB unconfirmed), it is divided.
- [ ] **Step 5: Real workers again:** 10,000 clients with `-Workers 2`, and one process, alternating with the base commit. Expected: a worker with 5,000 at most 18 %, one process at most 42 %.
- [ ] **Step 6: Commit** the results in `docs/realm-load.md`: table by size, share of each service, what grows how, and the row of the hub in "The assumptions of the design".

### Task 6: Login server and database

**Files:** Create `login_run.*`, `tools/realm_load/mysql_instance.ps1`; modify `load_options.*`, `main.cpp`, `run.ps1`, `README.md`, `docs/realm-load.md`; test `test_load_options.cpp`.

**Interfaces – Produces:** `--password-logins <per second>` plays complete logins with a password through `BotLoginConnector` until the realm list has arrived; `run.ps1 -PasswordLogins 170`, `-PoolSize <n>`, `-MysqlPort <port>`. `mysql_instance.ps1 -Port 23306 -FlushLogAtCommit 1|2 -BufferPoolMB <n>` starts and stops an instance of the installed `mysqld` with its own data in `artifacts/realm-load/mysql`.

- [ ] **Step 1: Write the failing test** for the options, implement, run `t.sh realm_load_tests`. Expected: FAIL, then PASS.
- [ ] **Step 2: Password logins** with 2,000 accounts created over REST, at 50, 170, 500 and 1,000 per second, 60 seconds each. Expected: the highest rate at which 99 % take less than a second, and the processor time of both threads.
- [ ] **Step 3: Saves:** 10,000 clients that save every 6 seconds (1,650 per second), 60 seconds each: 4, 16, 32 and 64 connections with the defaults of MySQL; then the best of them with 8 GB of buffer, and with that and `innodb_flush_log_at_trx_commit = 2`. Expected: which setting is enough for 1,700 saves per second, or how far the best one gets. Write what the last setting risks: up to a second of saves if the machine crashes.
- [ ] **Step 4: Look at the disk and the statements** if the best is below 1,700: time per save by statement (`performance_schema`), rows and bytes per save. Only describe it: fewer or smaller writes belong to project 7.
- [ ] **Step 5: Commit** `docs: limits of login server and database`.

### Task 7: The guide for operators, and the end

**Files:** Create `docs/realm-operations.md`; modify `docs/realm-services.md` ("Not measured beyond 10,000 players yet" is over), `docs/world-shards.md`, `docs/realm-load.md`, `README.md` (link).

The guide answers in this order, with commands that were tried:
1. One process or several? What each role does, and from how many players on it is worth it.
2. Sizing: a table for 1,000, 5,000, 10,000, 50,000 and 100,000 players with workers, nodes, connections to the database, memory and cores, each number from a measurement or marked as calculated.
3. From one process to hub and workers, step by step, and back. A complete `compose` example with one hub and two workers, which is *not* active in production.
4. Ports and which of them must never be public.
5. Adding and draining a worker, updating with and without a change of the protocol, restarting only the hub.
6. What to watch (`/workers`, `/nodes`, `/shards`, main thread, delay of saves), from which value on to act, and what helps.
7. A table of failures: what players notice, what happens by itself, what the operator does.

- [ ] **Step 1: Write it.** Try every command on an E2E stack of its own, and check the example with `docker compose config` if Docker is available; otherwise the guide says that it was not started.
- [ ] **Step 2: Update the architecture page** in `artifacts/wiki` (hub, workers, numbers). It is committed there and pushed by the user.
- [ ] **Step 3: Whole checks:** mutation check of the rules in tasks 3 and 4; an independent review and one fix pass; all suites; Linux build and suites; the whole E2E suite with `-AllOnWorkers` and in one process; shutdown check; fast gate on the final commit.
- [ ] **Step 4: Commit** `docs: how to run a realm of several processes`.

## Expected costs

- More memory in the hub: a few lists by map, language and group, below 50 MB for 100,000 players.
- Time on the machine: the runs in tasks 2 to 6 take about three hours together, most of it logins at a fixed rate. Nothing else may run meanwhile.
- `artifacts/realm-load` grows by about 10 GB for the database instance. It is deleted at the end of task 6.

## Afterwards

The final report says which of these applies. None of it begins without a design of its own.

| Result | Recommendation |
|---|---|
| Hub at most 50 % and answers within 50 ms at 100,000 | Project 6 is not needed for the target. It stays noted as the way beyond it |
| Hub above it | Project 6, with the heaviest service first |
| Database manages 1,700 saves per second with settings an operator can choose | Project 7 is not needed for the target |
| Database does not | Project 7; first see whether a save can write less |
