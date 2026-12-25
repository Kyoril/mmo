# Realm Workers 4a: A Lost Worker Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** When a worker crashes, its players lose their connection and nothing else: whatever their nodes know is saved, and they can log in again on another worker within seconds.

**Architecture:** The Directory gives every use of a character a rising session number, which the database checks in each write, so a process that was given up can write nothing any more. Nodes keep every save until the database has it.
When a worker or its link is lost, the nodes report to the hub what they still keep, and the Directory lets them write it through other workers, in order, before anybody else gets the character.

**Tech Stack:** C++20, asio, Catch2 v2, MySQL 8, PowerShell and Lua for the test stack.

**Spec:** `docs/superpowers/specs/2026-12-23-realm-workers-design.md`, sections One writer per character, When something fails (a worker, a link), Operation (`/worker/drain`). Before it: [3c](2026-12-25-realm-workers-3c-roles.md). Rules for messages: `docs/realm-services.md`.

## Scope

Step 4 of the design is divided, each part is merged on its own:

| Part | Content |
|---|---|
| **4a (this plan)** | session numbers, confirmed saves, a lost worker, a lost link between worker and node, draining a worker |
| 4b | the hub is away: players go on playing, workers and nodes reconnect, what needs the hub is refused with a message, a map change reserves its place first |
| 4c | the hub returns: `session_node`, stored bindings, entrances, shutdown, time of day and switches, reports of workers and nodes, the 30 second and two minute limits |

Until 4b a lost hub ends everything as in 3c. A distributed realm is still not for players before 4c. `session_node` is only read by a returning hub, so the column comes with 4c.

## Global Constraints

- One process (role `all`) needs no new setting and behaves as before, except where Decisions says so.
- The game protocol does not change. `auth::ProtocolVersion` rises to 22 (the next free number at that time): `python tools/protocol_version_check.py --update`, row in `docs/protocol_versions.md`.
- The migration is additive with a default, the previous build works on the new schema. `realm_db_schema_full.sql` gets the column and the history INSERT.
- The main thread of the one-process realm stays at or below 42 % with 10,000 simulated clients, the 99th percentile of saves below 250 ms, logins below 350 ms.
- Not subject to the session number: mail, guild and group membership, the character's last group, GM flags, channels, the order of the character list.
- Tests and stacks listen on 127.0.0.1 only. No exceptions in new code beyond the existing `mysql::Exception` pattern, Allman braces, tabs, `m_camelCase`, Doxygen on public members, copyright line.

## Decisions

- **Every grant raises the number**, also a short one for an edit of an offline character. The Directory answers `ClaimCharacter` only after the database has the new number. A database error refuses the claim.
- **The check locks the row.** `SELECT session_number ... FOR UPDATE` is the first statement of each transaction. Without the lock a write could pass the check, the next owner could load, and the write would land afterwards.
- **One transaction per character save.** Row, spells, emotes, classes, auras, skills and cooldowns are four transactions today. They become one: one check, one confirmation, one commit instead of four, and never half a save. Change of behaviour: if one part cannot be written, none is.
- **A write with an old number** changes nothing, logs an error, and its session is disconnected, because somebody else has the character.
- **A save the database refuses** for another reason is reported to the node as failed and not kept, as today. Inventories are marked as changed and tried again, as today.
- **The node chooses who writes** what it kept, any worker it is linked to. The design lets the hub choose. The node knows its links, and if the chosen worker fails it can take the next one without asking. The hub decides *when* and with which number.
- **Several nodes can keep something of one character** if it changed nodes shortly before the crash. Every join gets a rising number, the `stay`, and what is kept is written in that order: the older node may hold a quest the newer one never saved.
- **A lost link is treated like a lost worker by the node.** The worker is alive then, so it says when it gives the character back which node may still keep something, and the Directory waits for that node's report.
- **How fast:** a worker whose connection is closed is given up by the hub after 5 seconds instead of 30, like nodes and like the nodes do with workers. A silent one (machine gone) stays at 30 seconds. A worker itself still waits 30 seconds for its hub. A worker whose connection is broken is not offered to new players in the meantime.
- **Draining** can be taken back (`POST /worker/keep`), as `/node/keep` does for nodes. The only worker inside the hub's own process cannot be drained (409). Players who are on it stay; the operator stops the process when it is empty, or earlier.

## Review Focus

- The player of the crashed worker logs in again *before* the hub has given it up: the login waits or fails cleanly, and never loads the old state.
- A worker is given up by mistake (long pause) and goes on writing: nothing of it lands, and its players are disconnected.
- The node that keeps a character dies before it could write it: the character does not stay locked.
- The worker that writes a kept state dies as well: another one writes it.
- A character is deleted or renamed by an administrator while its state is still kept: the order is right, and nothing is written into a deleted character.

## Files

| File | Responsibility |
|---|---|
| `data/realm/updates/20261226_1_character_session_number.sql` (new) | `characters.session_number BIGINT UNSIGNED NOT NULL DEFAULT 0` |
| `src/realm_server/character_save.h` (new) | what one save of a character contains, and `SaveResult` |
| `src/realm_server/sessions/character_writer.h/.cpp` (new) | turns the save packets of a node into writes and confirmations; used for sessions and for kept saves |
| `src/realm_server/services/directory/kept_characters.h/.cpp` (new) | which node still keeps something of which character, and whose turn it is. Pure logic, no bus |
| `src/realm_server/services/directory/character_registry.*`, `account_registry.*`, `directory_service.*` | numbers, lost workers |
| `src/world_server/unwritten_saves.h/.cpp` (new) | the saves of this node that no database has yet |
| `src/realm_server/services/gate/gate_service.*`, `web_client.cpp` | draining and state |
| `src/realm_load/load_node.*` | confirmations and reports in the load tool |

---

### Task 1: Session numbers

**Files:** Create the migration, `character_save.h`; modify `realm_db_schema_full.sql`, `database.h` (also has `IPetDatabase`), `mysql_database.*`, `character_registry.*`, `directory_messages.h`, `directory_service.*`, `hub.cpp`, `sessions/character_claims.*`, `sessions/world.cpp`, `sessions/player.*`, `modules/pet_module.*`, `modules/observer_module.cpp`, `sessions/character_administration.cpp`; test `test_directory_claims.cpp`, `test_character_claims.cpp`, `pet_module_test.cpp`.

**Interfaces – Produces:**
```cpp
enum class SaveResult : uint8 { Written, Outdated, Failed };          // Outdated: the number is older than the one in the database
struct CharacterSave { /* the parameters of today's UpdateCharacter */ std::vector<PersistentAuraData> auras; std::vector<TradeSkillData> tradeSkills; std::vector<std::pair<uint32, GameTime>> cooldownEnds; };

// IDatabase; each replaces the function of today without a number. session is always the second parameter.
virtual SaveResult SaveCharacter(uint64 character, uint64 session, const CharacterSave& save) = 0;     // instead of UpdateCharacter, ...Auras, ...TradeSkills, ...Cooldowns
virtual SaveResult SaveInventoryItems(uint64 character, uint64 session, const std::vector<ItemData>& items) = 0;
virtual SaveResult DeleteInventoryItems(uint64 character, uint64 session, const std::vector<uint16>& slots) = 0;
virtual SaveResult SetQuestData(uint64 character, uint64 session, uint32 quest, const QuestStatusData& data) = 0;
virtual SaveResult SetCharacterActionButtons(uint64 character, uint64 session, uint32 classId, const ActionButtons& buttons) = 0;
// IPetDatabase: SaveCharacterPets, CreateCharacterPet, DeleteCharacterPets likewise; CreateCharacterPet still answers 0 for "not created".

// Narrow database of the Directory
struct IDirectoryDatabase { virtual uint64 RaiseSessionNumber(uint64 character) = 0; };                 // the new number, 0 if there is no such row

struct CharacterClaimed { bool isGranted; uint64 session; };
class CharacterClaims { struct Granted { uint64 claim; uint64 session; }; using Completed = std::function<void(std::optional<Granted>)>;
	[[nodiscard]] std::optional<uint64> GetSession(uint64 character) const; };
```
`CharacterRegistry` gets `using Raise = std::function<void(uint64 character, std::function<void(std::optional<uint64> session)>)>` in its constructor; `Answer` becomes `std::function<void(std::optional<uint64> session)>`. `LearnSpell` of `IDatabase` has no caller: remove it.

- [ ] **Step 1: Failing tests** in `test_directory_claims.cpp`: `A claim is granted with a number that rises` (1, release, 2), `Nobody is granted a character before its number is stored` (held database: no answer until `Complete`), `A claim that is released while its number is raised is not granted, and the next one gets a higher number`,
  `A database error or a missing row refuses the claim and lets the next one try`; in `test_character_claims.cpp`: `The number of a claim is known as long as the character is held`; in `pet_module_test.cpp`: `Pets are saved with the number of the session`.
- [ ] **Step 2:** Build `realm_server_tests`, see them fail.
- [ ] **Step 3: Implement.** The registry marks a claimant as `isRaising` between its turn and the answer; `Release` in that state removes it only when the answer is there. In `mysql_database.cpp` one helper opens every write of playing:
  `bool LockSession(uint64 character, uint64 session)` runs the locking select and logs `ELOG` when the stored number is not `session`. `RaiseSessionNumber` is one `UPDATE ... SET session_number = LAST_INSERT_ID(session_number + 1)`. `SaveInventoryItems` and the pets keep their retry on lock conflicts, with the check inside the retried transaction.
- [ ] **Step 4: Outdated ends the session.** Test in `test_two_workers.cpp`: `A session whose write is outdated is disconnected`. `World` and `Player` call `Player::OnOutdated()`: log, disconnect without a reason.
- [ ] **Step 5:** All realm tests green. Start a server against the E2E database of the previous build: the migration runs once, a second start does nothing. Scenario `crash_keeps_progress` and one login scenario green.
- [ ] **Step 6: Check the SQL against the real database** (no unit test reaches it): script in the workspace. A player is in the world, `session_number` is raised by hand, then money and an item are given and the player logs out. Expected: `characters`, `character_items`, `character_quests`, `character_actions` unchanged, one error per refused write in the log.
- [ ] **Step 7: Commit** `feat: writes of playing carry a session number`

### Task 2: Nodes keep a save until it is written

**Files:** Create `src/world_server/unwritten_saves.*`, `sessions/character_writer.*`; modify `auth_protocol.h`, `realm_connector.*`, `player.cpp`, `world_server_inventory_repository.cpp`, `sessions/world.*`, `modules/pet_module.*`, `realm_load/load_node.*`, `docs/protocol_versions.md`; test `world_server_tests/test_unwritten_saves.cpp`, `realm_server_tests/test_character_writer.cpp`.

**Interfaces – Produces:**
```cpp
// The five save packets (CharacterData, QuestData, SaveInventoryItems, DeleteInventoryItems, PetData) start with uint64 save, a rising number of the node.
// SaveInventoryItems and DeleteInventoryItems lose operationId. New realm->world SaveDone: uint64 character, uint64 save, uint8 SaveResult.
// It replaces InventoryOperationResult. PlayerCharacterJoin: uint32 stay behind the character data.

class UnwrittenSaves final {                                                          // world_server
	enum class Kind : uint8 { Character, Quest, Inventory, InventoryRemoval, Pets };
	uint64 Add(uint64 character, uint32 stay, Kind kind, uint32 quest, std::vector<char> packet);     // returns the number; replaces what this one makes useless
	std::optional<Kind> Done(uint64 character, uint64 save);
	std::vector<std::vector<char>> Get(uint64 character, uint32 stay) const;           // oldest first
	...
};
class CharacterWriter final {                                                          // realm_server
	using Done = std::function<void(SaveResult)>;
	/// @returns false if the packet makes no sense.
	bool Write(uint64 session, auth::IncomingPacket& packet, Done done);
};
```

- [ ] **Step 1: Failing tests** `test_unwritten_saves.cpp`: a save is kept until it is done; a newer character save replaces the older one; a full inventory replaces earlier inventories and removals, a removal replaces nothing; quests replace only the same quest; confirming a replaced save changes nothing; two stays of one character are kept apart; order of `Get`.
- [ ] **Step 2: Failing tests** `test_character_writer.cpp`: every kind reaches its database function with the number; `Done` comes once and after the write; a database error gives `Failed`; a truncated packet gives `false` and writes nothing.
- [ ] **Step 3: Implement.** All five go through one `RealmConnector::SendSave(...)`, which records and sends. `World` hands them to the `CharacterWriter`, tells the player's session as today, and answers `SaveDone`. A save for a character that is not held here is answered `Outdated` and logged. `Failed` for `Inventory` marks the inventory as changed, as `OnInventoryOperationResult` does today.
- [ ] **Step 4:** `CharacterClaims::SetNode` counts the stay and returns it for the join. Test: `Every node a character is sent to gets a higher stay`.
- [ ] **Step 5:** Suites `world_server_tests`, `realm_server_tests`, `realm_load_tests`, `auth_protocol_tests` green. `realm_load` with 1,000 clients for one minute: no save stays open at the end (new line in its report).
- [ ] **Step 6: Commit** `feat: world nodes keep what is not written yet`

### Task 3: The services forget a lost worker

**Files:** Modify `messaging/message_ids.h`, `services/directory/*`, `services/groups/group_service.*`, `services/friends/friend_service.*`, `services/placement/placement_service.*`, `messaging/bus_link.h`, `messaging/hub_server.*`, `hub.cpp`; test `test_directory_service.cpp`, `test_directory_claims.cpp`, `test_group_service.cpp`, `test_friend_service.cpp`, `test_placement_service.cpp`.

**Interfaces – Produces:** event `WorkerGone{ WorkerId worker }`, published by the Directory after `HubServer::workerLost`, following the `CharacterOffline` of its sessions. `AccountRegistry::RemoveWorker(WorkerId)`, `DirectoryService::RemoveWorker(WorkerId)`. `BusLink::HubHoldTimes{ 30 s silent, 5 s closed }`, `BusLink::WorkerHoldTimes{ 30 s, 30 s }` instead of `HoldTimes`.

- [ ] **Step 1: Failing tests:** accounts of a lost worker are free, a login that waited for one is let in, a deletion that waited goes on; its characters go offline in every service and in the order the sessions ended; a character that was only loading leaves the group and friend service too; the placement treats its characters like lost connections and drops its queue entries;
  another worker's sessions with the same numbers stay.
- [ ] **Step 2: Implement** each service with one handler over its own sessions. The claims are not freed here: until Task 4 they stay, as today.
- [ ] **Step 3: Failing test** in `test_message_routes.cpp`: `A closed worker is lost after 5 seconds, a worker waits 30 seconds for its hub`; implement.
- [ ] **Step 4:** All realm tests green. **Commit** `feat: the services forget a lost worker`

### Task 4: What was kept is written first

**Files:** Create `services/directory/kept_characters.*`; modify `character_registry.*`, `directory_messages.h`, `directory_service.*`, `nodes/node_server.*`, `sessions/node_links.*`, `sessions/character_claims.*`, `sessions/world.*`, `shared/realm_link/realm_links.*`, `world_server/realm_connector.*`, `realm_load/load_node.*`; test `test_kept_characters.cpp` (new), `test_directory_claims.cpp`, `test_node_server.cpp`, `test_node_links.cpp`, `test_realm_links.cpp`, `test_unwritten_saves.cpp`.

**Interfaces – Produces:**
```cpp
struct NodeStay { NodeId node; uint32 stay; };
class KeptCharacters final {
	void OnReport(NodeId node, WorkerId worker, uint64 link, const std::vector<std::pair<uint64, uint32>>& characters);   // character, stay
	void OnNodeLost(NodeId node);
	bool IsSettled(WorkerId worker, NodeId node, uint64 link) const;                    // the node has reported this link or a later one, or is gone
	std::optional<NodeStay> GetNext(uint64 character) const;                            // the lowest stay
	void OnWritten(uint64 character, NodeId node, uint32 stay);
	std::vector<NodeStay> Forget(uint64 character);                                     // the character was given back in order
};
// world->hub WorkerLinkLost: uint16 worker, uint64 link, uint32 count, per entry uint64 character, uint32 stay.
//   Sent whenever a node drops a worker, also because the hub said so. The signal RealmLinks::workerLost gets the link as second parameter, RealmLinks no longer sends the packet itself.
// hub->world WriteKept: uint64 character, uint32 stay, uint64 session.   hub->world ForgetKept: uint64 character, uint32 stay.
// world->worker KeptSaves: uint64 character, uint32 stay, uint64 session, uint32 count, per entry the bytes of a save packet.   worker->world KeptSavesDone: uint64 character, uint32 stay.
// world->hub KeptWritten: uint64 character, uint32 stay.
struct ReleaseCharacter { uint64 character; uint64 claim; NodeId keeper; uint64 link; };   // keeper 0: everything the nodes had is written
void CharacterRegistry::RemoveWorker(WorkerId worker);
```

The way of a character whose owner is lost, or who gave it back with a keeper:

1. The claims of the lost worker that still waited are dropped. The one that had the character becomes `Orphaned`; whoever waits stays behind it.
2. It waits until every node that had a link to the lost worker (or the keeper) `IsSettled`.
3. If `GetNext` names a node, the number is raised and that node gets `WriteKept`. It sends `KeptSaves` to a worker it is linked to. The worker writes them in order through the `CharacterWriter` with that number and answers `KeptSavesDone`, whatever the results were; the node sends `KeptWritten`. Then the next one.
4. If nobody is left, the next claim is granted, which raises the number again.

- [ ] **Step 1: Failing tests** `test_kept_characters.cpp`: settled by link number, not by worker; a lost node settles everything and its entries go; the lowest stay comes first; an older report than the known one changes nothing.
- [ ] **Step 2: Failing tests** in `test_directory_claims.cpp` with two workers and two nodes on the fake bus: `A login waits until the node has written what it kept`; `A character nobody kept is free as soon as all nodes have reported`; `Two nodes write in the order of their stays`; `A node that dies while it keeps a character lets it go`;
  `A character given back with a keeper waits for that node, also if the report came first`; `A character given back in order makes the nodes forget it`; `A database error while raising is tried again after a second, a character without a row is let go and forgotten by the nodes`.
- [ ] **Step 3: Failing tests** for the node (in `test_unwritten_saves.cpp`, rules in a small class next to it if `RealmConnector` cannot be reached): the final save of a character that leaves because its worker is lost is kept; the report names every kept character once per stay; if the chosen worker is lost, the next one gets the same saves with the same number; without any worker it waits for the next link.
- [ ] **Step 4: Implement.** `RealmConnector::RemoveWorker` removes the characters first and reports afterwards. `CharacterClaims::RemoveNode(node, link)` for a lost link remembers the keeper for the release; `NodeLinks` passes the link. A node that is stopped (SIGTERM) leaves as today: its workers have confirmed that they received everything, and it reports nothing.
- [ ] **Step 5: Kept pets.** The pet module works out removed pets from what it loaded, which nobody has here. `CharacterWriter` therefore passes the pets that are in the list, and `SaveCharacterPets` gets `bool isComplete`: with it, stored pets missing from the list are deleted. Test with the mock: only kept saves set it.
- [ ] **Step 6:** Suites `realm_server_tests`, `world_server_tests`, `realm_link_tests`, `realm_load_tests` green. **Commit** `feat: what a lost worker did not write is written by another one`

### Task 5: Action bar, choice of the worker, draining

**Files:** Modify `sessions/player.*`, `services/gate/gate_service.*`, `gate_messages.h`, `shared/realm_link/link_server.*`, `messaging/hub_server.*`, `web_client.cpp`, `docs/realm_server_api.md`, `bruno/mmo-dev/`; test `test_gate_service.cpp`, `test_two_workers.cpp`, `test_realm_links.cpp`.

**Interfaces – Produces:** `static constexpr GameTime ActionButtonsDelay = 5 * constants::OneSecond` in `Player`; `bool LinkServer::IsConnected(uint64 number) const`; messages `DrainWorker{ uint16 worker }`, `KeepWorker{ uint16 worker }` with the same result type as `RetireNode`; `POST /worker/drain` and `POST /worker/keep` with field `worker`; `/workers` gets `"state"`: `active`, `draining` or `away`.

- [ ] **Step 1: Failing test:** `The action bar is written 5 seconds after its first change`, once for several changes, and at once when the character leaves. Implement with the player's existing regular update.
- [ ] **Step 2: Failing tests** for the gate: a draining worker and one that is away are not in the list for the login server; `keep` brings it back; an unknown worker gives 404, the hub's own process 409; a worker that restarted is active again; players and limit of a draining worker still count in `GetPlayerCount`. Implement.
- [ ] **Step 3:** REST documentation and Bruno requests. Suites green. **Commit** `feat: drain a worker`

### Task 6: A real worker is killed

**Files:** Modify `e2e/shared/kill_node.lua` (`KillWorkerAtPort(port)`), `e2e/README.md`; create `e2e/scenarios/worker_lost.lua` (`-- e2e-stack: workers`, `-- e2e-kills-server: 1`).

- [ ] **Step 1: Scenario.** Two players in a group, on different workers. The first gets money and an item, accepts a quest and moves; right after that its worker is killed. Expected: it is disconnected; the other one sees it offline in the group and goes on playing; it logs in again on the other worker within 15 seconds, with money, item, quest and place; both are in the group; the realm list names only the living worker.
  Why no unit test: real processes, real database, a real broken connection. Limits are generous, nothing waits for a fixed time.
- [ ] **Step 2:** Run it five times in a row, then `workers_social`, `workers_takeover`, `crash_keeps_progress`, `crash_in_group_dungeon`, `retire_node_dungeon`.
- [ ] **Step 3: By hand, scripts in the workspace:** (a) worker suspended for 40 seconds and resumed: its players are out, its late writes are refused, the database has the state of the node; (b) worker and node killed together: the character can log in after the node is given up; (c) both workers killed one after the other while a state is kept: a restarted worker writes it.
- [ ] **Step 4: Commit** `test: a worker is killed while its player is in the world`

### Task 7: Measure, documentation, review

- [ ] **Step 1: Load**, alternating with a build of the branch's base, two runs each, quiet machine: one process with 10,000 clients, and hub with two workers. Then one run in which a worker with 5,000 players is killed: time until the last kept character is written, and the hub's main thread meanwhile. Expected: limits of Global Constraints; all written within 60 seconds. Saves with 4 connections every 6 seconds once more, for the share of the single transaction.
- [ ] **Step 2: Documentation:** `docs/realm-services.md` (what happens when a worker is lost, session number, stay, draining), `docs/realm-load.md`, `docs/world-shards.md` where it describes a lost worker, `docs/testing-servers.md` if the crash scripts are worth keeping, corrections in the design marked **(changed with plan 4a)**: the node chooses the worker, 5 seconds at the hub, `session_node` with 4c.
- [ ] **Step 3: Audit** every write in `mysql_database.cpp` against the list in the design; every service member that contains a `WorkerId` against Task 3.
- [ ] **Step 4: Mutation check** of the new rules (number check, order of stays, settled by link, replacement of saves, forgetting a worker). Every survivor gets a test or a reason.
- [ ] **Step 5:** Whole E2E suite with `-AllOnWorkers`, `shutdown_check.py`, Linux build with tests, protocol check.
- [ ] **Step 6:** Independent review of the branch with the Review Focus, one fix pass, then the fast gate once on the final commit. Merge only when the user approves.
