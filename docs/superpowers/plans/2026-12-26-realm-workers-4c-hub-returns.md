# Realm Workers 4c: The Hub Returns Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** When the hub crashes or is restarted, a new hub process takes over the running sessions, nodes and shards, and nobody who is in the world notices more than some refused requests.

**Architecture:** Workers and nodes keep their numbers and their links to each other. They greet a new hub with their number, are adopted, and report what they have. The hub gathers these reports, at most 30 seconds, and opens its services then.
What nobody else can report is in the database: group, guild and friend data as today, and new the dungeon bindings and entrances, an announced shutdown, a changed time of day and the subsystem switches.

**Tech Stack:** C++20, asio, Catch2 v2, MySQL 8, PowerShell and Lua for the scenario.

**Spec:** `docs/superpowers/specs/2026-12-23-realm-workers-design.md`, section When something fails, "The hub returns". Before it: [4b](2026-12-25-realm-workers-4b-hub-away.md). Rules for messages: `docs/realm-services.md`.

## Scope

| Part | Content |
|---|---|
| 4a, 4b (merged) | a lost worker; the hub is away |
| **4c (this plan)** | the hub returns and takes over; restarting only the hub on purpose |
| 5 | measurement with larger numbers, `GatherGroups` limited to the groups concerned, documentation for operators |

**Forgotten on purpose (design):** open invitations, the order of the login queue, running countdowns of closing shards (they open again and are closed anew by the rules), the retiring of a node, the draining of a worker.

**Not included:** two hubs at once (nothing fences off an old hub that still runs, the operator has to stop it first), a supervisor that starts processes, services in processes of their own (project 6).

## Global Constraints

- One process (role `all`) adopts nobody and behaves as before: nodes discard their world when it restarts.
- `auth::ProtocolVersion` rises to 24 (the next free number at that time): `python tools/protocol_version_check.py --update`, row in `docs/protocol_versions.md`. The game protocol keeps its number.
- The migration is additive, the previous build works on the new schema. `realm_db_schema_full.sql` gets the tables, the column and the history INSERT. `history.id` has 32 characters.
- Gathering: at most 30 seconds for everybody. A node that is missing then has until two minutes after the start of the hub, and counts as lost afterwards.
- Load: not slower than the base commit `79e887a92` measured the same day from the same disk; one process with 10,000 clients on a quiet machine at or below 42 % of the main thread.
- Tests and stacks listen on 127.0.0.1 only. Allman braces, tabs, `m_camelCase`, Doxygen on public members, copyright line.

## Decisions

- **Everybody keeps the number.** Workers, nodes and kept saves know each other by worker number, node number and link number, and their links are up. New numbers would mean cutting links that work.
- **Numbers never come twice.** The hub stores the next free worker and node number, and counts its starts. Link numbers and the numbers of ordered moves begin at `starts << 32`, so they are later than all of any hub before.
- **The hub remembers who was logged in** (table `hub_member`), and waits for exactly those. The design says "all registered"; a registered worker that has not been running for weeks would cost 30 seconds at every start. After an orderly end of the realm the table is empty and nothing waits. A fresh process with the same name counts as returned, because the old one is gone then.
- **Only somebody in this table is adopted**, with the same name and number. Everybody else has to start anew, as today. So has somebody the *same* hub has given up: its characters are free already.
- **Reports replace what got lost.** What a worker told the old hub in vain (a logout, a character given back) is simply missing in its report. So nothing is kept for a new hub or sent again.
- **Each service gets its own report**, in the messages it already understands where that is possible, instead of one large message that all have to take apart. Modules get one new hook, `OnHubReturned(Player&)`.
- **The services open all at once.** Until then a worker treats the hub as away: requests of players are refused, logins wait (`HubWait`, unchanged 30 seconds). That is the behaviour of 4b, so there is no third state to handle.
- **Nobody "comes online".** Events of returned characters carry a mark. Services take them in without telling friends and guild members. When the services open, they send friend lists and rosters once, because somebody may have left meanwhile.
- **A place without its shard waits.** Workers may report before nodes. Returned places are applied when the services open, and those on a missing node when it returns or is lost.
- **A missing worker is lost after 30 seconds**, through the same path as in 4a: the hub first learns from the nodes which characters it had there, and only then declares it lost. So its kept saves are written before anybody logs in with them. That closes the gap 4b left ("both away").
- **`characters.session_node`** is needed only for a character whose worker *and* node are both missing: nobody can report it. The claim waits then as the design says. It is written when a character is sent to a node and cleared when it is given back.
- **Stored state is for a realm that goes on.** Shutdown, time of day and switches are restored only if the member table is not empty. A realm that starts afresh begins with the normal settings, as today; otherwise a crash during a countdown would shut down the next start. Dungeon entrances are always kept.
- **SIGTERM to the hub ends only the hub.** It closes its connections without saying goodbye, and the others wait for the next one. That is how a hub is updated without throwing out players. The realm ends with `POST /shutdown` as today, or by stopping each process. *This reverses 4b, where an orderly stop of the hub took the realm along.*
- **REST and the login server come last.** The hub begins to answer REST and shows itself at the login server when the services open, so no command meets half a state.

## Review Focus

- The hub crashes again while it gathers: the next one takes over the same workers and nodes, none is refused because it was adopted but not reported yet.
- A player logs out, disconnects or changes the shard between greeting and the end of the report: the character is not online forever, and can log in again.
- A shard gets empty, a dungeon loses its last player or a group leader is offline during the gathering: nothing is closed, merged or handed over on the strength of half the reports.
- A worker or node with 3,000 characters reports: no link reaches its limits (9 MB per packet, 64 MB unconfirmed), and the hub does not spend quadratic time on it.
- A hub starts with a table full of members that no longer exist (the whole machine was off): it opens after 30 seconds, and everybody can log in, at the latest after two minutes.

## Files

| File | Responsibility |
|---|---|
| `shared/realm_link/link_server.*`, `link_client.*`, `realm_links.*` | adopting: keep number and links |
| `realm_server/gathering.*` (new) | who is missing, when the services open, when a node is lost |
| `realm_server/hub_records.*` (new) | the stored counters and members, on top of `IHubDatabase` |
| `shared/realm_link/node_report.*` (new) | what a node reports, `Write`/`Read` |
| `world_server/realm_connector.*`, `shared/realm_link/save_keeper.*` | send the report, keep the world |
| `realm_server/nodes/node_server.*` | take in nodes with their links and shards |
| `services/directory/*`, `sessions/session_presence.*`, `character_claims.*`, `player_manager.*` | sessions, characters and claims return |
| `services/{friends,groups,guilds,channels,placement,operations}/*`, `modules/*` | take in returned characters |
| `services/placement/dungeon_records.*` (new) | load and store bindings and entrances |
| `messaging/message_bus.*`, `hub_connector.*`, `hub_server.*` | services that are connected but not open |
| `data/realm/updates/20261228_1_hub_returns.sql` (new) | see task 1 |
| `tools/e2e/e2e_common.psm1`, `e2e/shared/kill_node.lua`, `e2e/scenarios/hub_returns.lua` (new) | restart the hub in a scenario |

---

### Task 1: What the hub remembers about itself

**Files:** Create the migration, `hub_records.*`, `test_hub_records.cpp`; modify `database.h`, `mysql_database.*`, `realm_databases.*`, `realm_db_schema_full.sql`, `mock_databases.h`.

```sql
CREATE TABLE `hub_state` (`id` TINYINT UNSIGNED NOT NULL PRIMARY KEY, `starts` BIGINT UNSIGNED NOT NULL, `next_worker` BIGINT UNSIGNED NOT NULL,
  `next_node` BIGINT UNSIGNED NOT NULL, `shutdown_at` BIGINT UNSIGNED NOT NULL DEFAULT 0, `time_offset` BIGINT UNSIGNED NOT NULL DEFAULT 0,
  `is_time_changed` TINYINT UNSIGNED NOT NULL DEFAULT 0);
CREATE TABLE `hub_member` (`kind` TINYINT UNSIGNED NOT NULL, `number` BIGINT UNSIGNED NOT NULL, `name` VARCHAR(64) NOT NULL, PRIMARY KEY (`kind`, `number`));
CREATE TABLE `subsystem_switch` (`subsystem` TINYINT UNSIGNED NOT NULL PRIMARY KEY, `is_enabled` TINYINT UNSIGNED NOT NULL);
CREATE TABLE `dungeon_binding` (`owner_kind` TINYINT UNSIGNED NOT NULL, `owner` BIGINT UNSIGNED NOT NULL, `map` INT UNSIGNED NOT NULL,
  `instance` CHAR(36) NOT NULL, PRIMARY KEY (`owner_kind`, `owner`, `map`));
CREATE TABLE `dungeon_entrance` (`character_id` BIGINT UNSIGNED NOT NULL PRIMARY KEY, `map` INT UNSIGNED NOT NULL, `x` FLOAT NOT NULL,
  `y` FLOAT NOT NULL, `z` FLOAT NOT NULL, `facing` FLOAT NOT NULL, `instance` CHAR(36) NOT NULL);
ALTER TABLE `characters` ADD COLUMN `session_node` BIGINT UNSIGNED NOT NULL DEFAULT 0;
```

**Interfaces – Produces:**
```cpp
struct HubMember { LinkKind kind; uint64 number; String name; };
class HubRecords {
	explicit HubRecords(AsyncHubDatabase& database, bool isTakingOver); // false in role all: Load empties hub_member
	void Load();                       // counts the start, before anything is accepted
	[[nodiscard]] bool IsLoaded() const;
	[[nodiscard]] uint64 GetFirstLink() const;            // starts << 32 | 1, also for ordered moves
	[[nodiscard]] uint64 GetNextNumber(LinkKind kind) const;
	[[nodiscard]] const std::vector<HubMember>& GetMembersBefore() const;
	void OnJoined(const HubMember& member);               // stores member and next number
	void OnLost(LinkKind kind, uint64 number);
};
```

- [ ] **Step 1: Write failing tests** (`[hub_records]`): "Every start has later links" (two loads → second `GetFirstLink()` ≥ first + 2^32); "A number is not given out again" (join 7, load anew → `GetNextNumber` = 8, also after `OnLost(7)`); "Who was lost is not waited for"; "Role all forgets the members"; "A failed load stops the start" (throws like `GroupService::Load`).
- [ ] **Step 2: Run** `t.sh realm_server_tests "[hub_records]"`. Expected: does not compile, then FAIL.
- [ ] **Step 3: Implement**; writes go under one key, so they stay in order.
- [ ] **Step 4: Run** the tag, then the migration twice against a throwaway database: the full schema and the updates give the same tables. Expected: PASS, no difference.
- [ ] **Step 5: Commit** `feat: the hub stores its numbers and who is logged in`.

### Task 2: A new hub adopts a worker or node

**Files:** Modify `link_server.*`, `link_client.*`, `realm_links.*`, `hub_connector.*`, `hub_server.*`, `node_server.*` (constructors); test `test_link_login.cpp`, `test_realm_links_of_node.cpp`, `test_realm_links.cpp`.

**Interfaces – Consumes:** `HubRecords`. **Produces:**
```cpp
// LinkServer::Settings: decides whether somebody from another hub is taken over. Empty: nobody.
std::function<bool(const String& name, uint64 number)> isKnown;
// LinkServer
signal<void(const LinkMember& member)> adopted;   // instead of joined
// LinkClient, HubConnector (WorkerId), RealmLinks (no argument)
signal<void(uint64 number)> adopted;              // instead of ready / loggedIn, after lost / hubLost
```
The greeting gets the number behind `hubToken` (0 without one). An adopted link starts with fresh counters on both sides.

- [ ] **Step 1: Write failing tests:** "A new hub takes over a known process": number 5 stays, `lost` then `adopted` fire once each on the client, `ready` and `replaced` do not; "also if the new hub is there before the old one is given up"; "Another name or number is refused" → `replaced`, as today; "The same hub does not adopt whom it gave up"; "A number that is taken is refused"; "New numbers begin behind the stored one". For nodes: "The links to the workers survive a new hub": after `adopted` `IsConnected(worker)` holds without a reconnect, and a packet sent while the hub was away arrives. Review focus: "Adopted twice": a second new hub with the same table adopts again.
- [ ] **Step 2: Run** `t.sh realm_link_tests,realm_server_tests "[link_login],[realm_links_of_node],[realm_links]"`. Expected: FAIL.
- [ ] **Step 3: Implement.** `RealmLinks::OnRealmReplaced` stays for the refused case. A `Workers` packet is compared by link number, as today.
- [ ] **Step 4: Bump** the auth protocol to 24, run the suites. Expected: PASS, protocol check in sync.
- [ ] **Step 5: Commit** `feat: a new hub takes over workers and nodes with their numbers`.

### Task 3: Gathering, and services that open

**Files:** Create `gathering.*`, `test_gathering.cpp`; modify `message_bus.*`, `bus_route.h`, `message_ids.h`, `hub.*`, `hub_connector.*`, `worker.*`; test `test_message_routes.cpp`, `test_hub_wait.cpp`.

**Interfaces – Produces:**
```cpp
class Gathering {
	static constexpr GameTime Limit = constants::OneSecond * 30;
	static constexpr GameTime NodeLimit = constants::OneMinute * 2;
	explicit Gathering(const std::vector<HubMember>& expected, std::function<GameTime()> now);
	void OnReported(LinkKind kind, const String& name);   // report complete, or a fresh process with this name
	void Update();
	[[nodiscard]] bool IsOpen() const;
	[[nodiscard]] bool IsAwaited(LinkKind kind, uint64 number) const;  // isKnown of task 2
	[[nodiscard]] std::vector<uint64> GetMissingNodes() const;
	signal<void(uint64 worker)> workerMissing;  // before opened
	signal<void()> opened;                      // once
	signal<void(uint64 node)> nodeMissing;      // after NodeLimit
};
// Hub to each worker, once: when the services open, or at its login if they are open.
struct ServicesOpen { static constexpr MessageId Id = MessageId::ServicesOpen; };
// MessageBus, worker side
void SetServicesOpen(bool isOpen);   // AreServicesReachable() needs route, connection and this
```

- [ ] **Step 1: Write failing tests** (`[gathering]`): "Without members it is open at once"; "It opens with the last report" (one of two → closed; both → open, once); "It opens after 30 seconds without a report", with `workerMissing` before `opened`; "A node has two minutes": awaited at 119 s, `nodeMissing` at 120 s, not awaited after it; "A worker is not awaited after 30 seconds"; "A fresh process counts as returned". Bus: "Connected but not open is not reachable, and reports still arrive"; "A new hub closes the services again"; `HubWait`: "A login goes on when the services open".
- [ ] **Step 2: Run** `t.sh realm_server_tests "[gathering],[routes],[hub_wait]"`. Expected: FAIL.
- [ ] **Step 3: Implement** and wire in `Hub`: the order is load, accept links, gather, `opened` → services open, `ServicesOpen` to the workers, login server, REST. Updates of placement and groups do not run before `opened`.
- [ ] **Step 4: Run** the suite. Expected: PASS.
- [ ] **Step 5: Commit** `feat: the hub opens its services when everybody has reported`.

### Task 4: Nodes report links, shards and characters

**Files:** Create `node_report.*`, `test_node_report.cpp`; modify `auth_protocol.h` (`world_realm_packet::NodeReport`), `world_server/realm_connector.*`, `save_keeper.*`, `node_server.*`, `node_links.*`, `shard_directory.*`, `shard_service.*`, `character_registry.*`, `kept_characters.*`; test `test_node_server.cpp`, `test_shard_service.cpp`, `test_directory_claims.cpp`, `test_save_keeper.cpp`, `test_node_links.cpp`.

**Interfaces – Consumes:** `adopted`, `Gathering`. **Produces:**
```cpp
struct NodeReport {
	struct Link { WorkerId worker; uint64 link; game::NodeKey secret; };
	struct Instance { InstanceId id; MapId map; };
	struct Character { uint64 character; WorkerId worker; CharacterStay stay; };
	std::vector<Link> links; std::vector<Instance> instances; std::vector<Character> characters;
	std::vector<std::pair<uint64, CharacterStay>> kept;
	uint8 isLast; // at most 1,000 characters or kept entries per packet
};
struct WorkerNodes { /* worker to Placement: */ std::vector<std::pair<NodeId, uint64 /*link*/>> nodes; };
void ShardDirectory::AddReturned(InstanceId id, MapId map, NodeId node, bool isDungeon, GameTime now);
void CharacterRegistry::OnNodeCharacter(uint64 character, WorkerId worker, NodeId node, const CharacterStay& stay);
```
Order on `adopted`: map list as today, then the report. The node does not clear its saves and does not discard its world. Shards that were told to end continue (`EndShard` false), because countdowns are forgotten.

**Links:** a pair whose link number both sides report stays, without a message. If only one side has it, the pair gets a new link when both are there. No `Workers` packet leaves before the services open, because a missing entry means "gone".

- [ ] **Step 1: Write failing tests:** "A report survives writing and reading", also with 3,000 characters in packets below 9 MB (review focus); "A link both know stays": no `NodeKnown`, no new link number; "A link only one side knows is replaced"; "Returned shards are open and keep id, map and node", and a login goes there instead of a new shard; "A dungeon returns as a dungeon"; "What a node keeps is written before the character is free"; "A character of a missing worker": node reports it for worker 2, worker 2 is missing → claim waits until the node has reported the lost link and `KeptWritten` came, then it is granted; "Saves are not cleared by a new hub". Worker side: "A known node with the same link is left alone", "After `nodeMissing` the workers hear `NodeGone`".
- [ ] **Step 2: Run** `t.sh realm_link_tests,realm_server_tests "[node_report],[node_server],[shard_service],[directory_claims],[save_keeper],[node_links]"`. Expected: FAIL.
- [ ] **Step 3: Implement.** `RealmConnector::DiscardWorld` stays for `realmReplaced`.
- [ ] **Step 4: Run** `t.sh realm_link_tests,realm_server_tests,world_server_tests`. Expected: PASS.
- [ ] **Step 5: Commit** `feat: nodes bring their shards and links to a new hub`.

### Task 5: Workers report sessions, characters and claims

**Files:** Modify `directory_messages.h`, `directory_service.*`, `account_registry.*`, `character_registry.*`, `player_manager.*`, `session_presence.*`, `character_claims.*`, `worker.*`, `database.h`, `mysql_database.*`; test `test_directory_service.cpp`, `test_directory_claims.cpp`, `test_character_claims.cpp`, `test_two_workers.cpp`.

**Interfaces – Produces** (all to the directory, at most 200 entries per message):
```cpp
struct SessionsReturned   { std::vector<OpenSession> sessions; };
struct CharactersReturned { struct Entry { uint64 character, session; CharacterProfile profile; uint8 isInWorld; }; std::vector<Entry> characters; };
struct ClaimsReturned     { struct Entry { uint64 character, claim, session; NodeId node; }; std::vector<Entry> claims; };
struct WorkerReported     { };  // last of all, to the gate; ends the report for Gathering
void PlayerManager::ReportTo(MessageBus& bus);  void SessionPresence::Report();  void CharacterClaims::Report();
// CharacterOnline and CharacterInWorld get: uint8 isReturning = 0;
// Character database: void SetSessionNode(uint64 character, uint64 session, uint64 node); std::optional<uint64> GetSessionNode(uint64 character);
```
`SetSessionNode` carries the session number and changes nothing for an older one. The worker writes the node in `SetNode`, and 0 before it gives a character back without a keeper, both under the key of the character.

- [ ] **Step 1: Write failing tests:** "Returned sessions count": the same account at another worker is kicked at the next login, as always; "Two workers report one account": the second is kicked with a reason; "A returned claim is held": another claim waits and is granted after the release; "Two workers report one character": the higher session number stays, the other session is kicked; "A character nobody reports is free", also if its worker had released it in vain; "A character on a missing node waits" (`session_node` 3, node 3 missing → granted when node 3 reports without it, or at 120 s); "Not on a missing node" → granted at once; "The database is asked only while a node is missing". Review focus, with two real buses: a character that leaves between adoption and report is neither online nor claimed afterwards.
- [ ] **Step 2: Run** `t.sh realm_server_tests "[directory],[directory_accounts],[directory_claims],[character_claims],[two_workers]"`. Expected: FAIL.
- [ ] **Step 3: Implement.** The worker reports in one go when `adopted` fires, so nothing can change in between.
- [ ] **Step 4: Run** the suite. Expected: PASS.
- [ ] **Step 5: Commit** `feat: workers bring their sessions and characters to a new hub`.

### Task 6: The services take in returned characters

**Files:** Modify `modules/realm_module.h` and the friend, group, guild, channel and placement modules, `player.*`, the services of the same names and `placement_messages.h`, `channel_messages.h`, `channel_rooms.*`; test their suites.

**Interfaces – Produces:**
```cpp
virtual void RealmModule::OnHubReturned(Player& player) {}   // sends the module's report, before WorkerReported
struct PlaceReturned { uint64 character, session; InstanceId instance; NodeId node; uint8 locale; uint8 isInWorld; };
// EnterChannels gets: std::vector<std::pair<uint32 /*channel*/, uint32 /*room*/>> current;
void ShardService::AddReturned(const PlaceReturned& place);  void ShardService::Open();
```

- [ ] **Step 1: Write failing tests:** friends and guilds: "A returned character is not announced", and going offline later is; "When the services open, each list is sent once". Groups: "The group has its members and who is online", the leader's time away begins when the services open. Channels: "A returned member keeps its room", others in the room are in it again. Placement: "A place that arrives before its shard counts"; "A place on a missing node counts when the node returns, and is dropped when it is lost"; "Nothing is merged, closed or gathered before opening" (review focus: shard empty, dungeon abandoned, group spread over two shards); "Opening looks at the groups once": 1,000 returned places → one `ServeQueue`; "A move of the old hub ends without effect"; "Who waited in the login queue asks again".
- [ ] **Step 2: Run** `t.sh realm_server_tests "[friends],[guild],[groups],[channels],[placement_service],[shard_service]"`. Expected: FAIL.
- [ ] **Step 3: Implement.** `Player` reports the instance it is in, or on the way to. A visitor is whoever stands in an instance it is not bound to.
- [ ] **Step 4: Run** the suite. Expected: PASS.
- [ ] **Step 5: Commit** `feat: friends, groups, guilds, channels and places survive a new hub`.

### Task 7: Bindings, entrances, shutdown, time and switches

**Files:** Create `dungeon_records.*`; modify `dungeon_places.*`, `dungeon_entrances.*`, `group_placement.*`, `placement_service.*`, `operations_service.*`, `shutdown_manager.*`, `time_of_day_manager.*`, `database.h`, `mysql_database.*`, `mock_databases.h`; test `test_dungeon_places.cpp`, `test_operations_service.cpp`, `test_shutdown_manager.cpp`, `test_time_of_day_manager.cpp`.

**Interfaces – Produces:**
```cpp
enum class BindingOwner : uint8 { Character, Group };
class DungeonRecords { void Load(); bool IsLoaded() const; void StoreBinding(BindingOwner, uint64 owner, MapId, const InstanceId&);
	void RemoveBinding(BindingOwner, uint64 owner, MapId); void StoreEntrance(uint64 character, const DungeonEntrance&); void RemoveEntrance(uint64 character); };
bool ShutdownManager::Resume(GameTime remaining);   // announces only marks that are still ahead
void TimeOfDayManager::Restore(GameTime offset);
```
The shutdown is stored as system time, because the clock of the server starts at zero with each process.

- [ ] **Step 1: Write failing tests:** "A binding survives": save, load, the instance returns → the character gets its instance, the group too; "A binding to an instance nobody reports is dropped" when the services open, and with a missing node only when it is lost; "An entrance survives a restart of the realm": login in a dungeon that is gone → outside at the entrance; "Deleting a character or group removes its rows"; "A shutdown goes on": 600 s announced, 100 s away → 500 s left and the next mark is announced; "A deadline that passed meanwhile ends the realm at once"; "Cancelled is cancelled after a return"; "Time and switches return, and nodes that join get them"; "A realm that starts afresh has none of it".
- [ ] **Step 2: Run** `t.sh realm_server_tests "[dungeon_places],[operations_service],[shutdown],[time_of_day]"`. Expected: FAIL.
- [ ] **Step 3: Implement**; store only what changed.
- [ ] **Step 4: Run** the suite. Expected: PASS.
- [ ] **Step 5: Commit** `feat: dungeon bindings and the state of the realm are stored`.

### Task 8: Stopping only the hub, the real thing, documentation

**Files:** Modify `program.cpp`, `hub.*`, `link_server.*` (`Stop(bool isGoodbye)`), `e2e_common.psm1`, `kill_node.lua`, `hub_away.lua` (header comment), `docs/realm-services.md`, `docs/world-shards.md`, `docs/realm-load.md`, `docs/protocol_versions.md`; create `e2e/scenarios/hub_returns.lua`; test `test_link_login.cpp`.

**Interfaces – Produces:** the harness writes `restart_hub.ps1` next to `pids.json`: it starts the realm server with the same config and updates the entry `realm`, so that the stack is stopped as usual. Lua: `RestartHub()`.

- [ ] **Step 1: Write the failing test** "A hub that stops for a restart says no goodbye": members lose the connection, not the link; `POST /shutdown` still says goodbye to all.
- [ ] **Step 2: Implement**: in role `hub` a signal stops the hub alone. Role `all` is unchanged.
- [ ] **Step 3: Write `hub_returns.lua`** (stack `workers`, two players of one group on different workers, under 30 seconds because a process has to start). Its header says why no unit test covers it: only real processes show that a new process is accepted. It kills the hub, gives money while it is away, restarts it, and asserts: nobody disconnected, no loading screen, a whisper arrives, the party still has both, a teleport to another map works, a relog keeps the money.
- [ ] **Step 4: Run** `e2e.sh 3 hub_returns hub_away worker_lost`. Expected: 3 of 3.
- [ ] **Step 5: By hand, with a companion in a dungeon:** restart the hub with SIGTERM; kill hub *and* one worker, restart both, and check in the database that the last progress of its players is there; kill hub and one node. Write the results into the ledger.
- [ ] **Step 6: Documentation:** in `realm-services.md` the section "When the hub returns" (order, times, what is forgotten, how to update a hub, what a new service has to do for it), and correct "When the hub is away".
- [ ] **Step 7: Whole checks:** mutation check of the new rules; independent review and one fix pass; all suites; Linux build and suites; `-Parallel -AllOnWorkers`; shutdown check; load against `79e887a92` (one process, hub with workers, hub killed and restarted with 10,000 clients: how long until the services are open, how many clients lost); fast gate on the final commit.
- [ ] **Step 8: Commit** `docs: a hub can be restarted while people play`.

## Expected costs

One more small write per character sent to a node and per logout, one per dungeon entry. The return of a hub with 10,000 players is about 50,000 small messages once. The measurement in task 8 shows both; if opening takes longer than ten seconds at 10,000 players, the reports are made larger before the merge.
