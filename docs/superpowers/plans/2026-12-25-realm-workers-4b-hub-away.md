# Realm Workers 4b: The Hub Is Away Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** When the hub crashes, everybody who is in the world goes on playing and is saved; what needs the hub is refused with a message, and nobody loses the character's place by trying to change the map.

**Architecture:** Workers and nodes no longer end when they lose the hub, they try to reach it every second. The message bus knows whether the services can be reached, and everything a player can ask of them checks that first.
A map change becomes a question: the hub holds a place first, and only then does the node let the character go. A mail becomes one of the saves a node keeps, with a number of its own, so that it is neither lost nor sent twice.

**Tech Stack:** C++20, asio, Catch2 v2, MySQL 8, Lua for client texts and scenarios.

**Spec:** `docs/superpowers/specs/2026-12-23-realm-workers-design.md`, section When something fails, "The hub is lost". Before it: [4a](2026-12-25-realm-workers-4a-lost-worker.md). Rules for messages: `docs/realm-services.md`.

## Scope

| Part | Content |
|---|---|
| 4a (merged) | a lost worker, session numbers, kept saves |
| **4b (this plan)** | the hub is away; a map change reserves its place first; a mail survives its worker |
| 4c | the hub returns: it takes over the running sessions, nodes and shards |

**What stays until 4c:** a hub that *returns* as a new process knows nobody. At that moment, not before, the workers save and log out their players and end with exit code 1, and the nodes discard their world, as today.
The same happens after an interruption so long that the hub has given the worker or node up (5 seconds after a closed connection, 30 after a silent one). So a distributed realm is still not for players before 4c.

## Global Constraints

- One process (role `all`) needs no new setting and behaves as before, except for the order of a map change and the mail.
- `auth::ProtocolVersion` rises to 23 (the next free number at that time): `python tools/protocol_version_check.py --update`, row in `docs/protocol_versions.md`. The game protocol keeps its number: `world_notice` gets two values, no packet changes, and a client that does not know them shows nothing.
- The migration is additive, the previous build works on the new schema. `realm_db_schema_full.sql` gets the table and the history INSERT. `history.id` has 32 characters.
- Reconnect interval of workers and nodes: one second. A login waits up to 30 seconds for the hub.
- Texts in all four locales, German with Ihr/Euch. No hardcoded text in Lua.
- Load: not slower than the base commit measured the same day from the same disk; one process with 10,000 clients on a quiet machine at or below 42 % of the main thread.
- Tests and stacks listen on 127.0.0.1 only. Allman braces, tabs, `m_camelCase`, Doxygen on public members, copyright line.

## Decisions

- **Refused at once, not after 30 seconds.** Requests of players are refused as soon as the connection to the hub is broken. What the worker itself reports (levels, logouts, places given back) is kept for the 30 seconds in which the same hub may come back, as today.
- **Refused are:** whispers, channels, guild chat, changes to groups, guilds and friends, the friend list and guild roster, resetting instances, switching shards, and game master commands that go through services. **Still work:** say, yell, group chat between workers that are linked, trade, mail, loot, quests, combat, teleports on the same map.
- **One message** for all of it: "That is not possible at the moment, please try again later." At most once in two seconds per player, so that a held key does not fill the chat.
- **The hub holds the place, the map change takes it.** The first request (`HoldPlace`) only reserves; after the loading screen today's `PlaceCharacter` follows and gets the held place. If the hub dies in between, the place is lost and the player lands in character selection, as the design says. The alternative, to go in without asking again, would need every kind of placement twice.
- **In a dungeon nothing is held**, because dungeons have no limit. The hub only answers whether a node can take the character.
- **While the question is open the character goes on playing.** The answer usually takes milliseconds, or as long as a new shard needs to open; after 30 seconds (`PlacementLimit`) it is refused. A second question for the same map changes nothing, one for another map replaces the first.
- **Releasing the spirit revives on departure.** Today the node revives first and teleports then. A character that waits, or is refused, would stand alive next to its enemies. So health and revival come with the granted departure. The same holds for accepting a revival on another map.
- **A mail belongs to the kept saves.** It gets a random number, and the realm remembers sender and number in the same transaction as the mail. The memory is a table of its own, not a column of `mail`, because the recipient may delete the mail before it is sent again. Entries older than a day are removed when the hub starts.
- **If the recipient of a kept mail does not exist**, nobody is online who could get the items back. They come back as a mail to the sender.
- **Messages without a receiver are dropped quietly.** Today a message whose route is gone is delivered in the own process and logs an error, thousands per second with a lost worker. Now the bus counts them and logs one line per second and receiver.

## Review Focus

- The hub is only slow or its connection breaks for a moment: nobody is thrown out, nothing is refused longer than the break lasts, and nothing is sent twice.
- A player asks for a map change and logs out, dies, is summoned or changes the shard before the answer comes: no place stays held, and the late answer moves nobody.
- A shutdown of a worker or node (SIGTERM) while the hub is away: it saves and ends in the usual time instead of waiting for the hub.
- A shutdown of the whole realm: the hub says goodbye, and nobody takes that for a crash and stays.
- A mail whose worker dies after writing it but before the answer: it arrives once, and items and money are neither lost nor doubled.

## Files

| File | Responsibility |
|---|---|
| `shared/realm_link/link_client.*`, `realm_links.*` | go on trying after the hub is lost; tell a lost hub from a new one |
| `messaging/hub_connector.*`, `bus_route.h`, `bus_link.*`, `message_bus.*` | whether the services can be reached; quiet drops |
| `sessions/hub_wait.*` (new) | logins that wait for the hub |
| `services/placement/placement_messages.h`, `placement_service.*`, `shard_service.*` | `HoldPlace`, `DropHeldPlace` |
| `sessions/map_change.*` (new, realm), `world_server/map_departure.*` (new, node) | the rules of a map change on both sides, without `Player` |
| `data/realm/updates/20261227_1_mail_drafts.sql` (new) | `mail_drafts (sender BIGINT UNSIGNED, draft BIGINT UNSIGNED, created_at BIGINT UNSIGNED, PRIMARY KEY (sender, draft))` |
| `data/client` (submodule) | `ChatFrame.lua`, `Localization.txt` in four locales |

---

### Task 1: Workers and nodes stay when the hub is lost

**Files:** Modify `link_client.*`, `realm_links.*`, `hub_connector.*`, `program.cpp`, `world_server/realm_connector.*`, `realm_load/load_node.*`; test `test_realm_links_of_node.cpp`, `test_realm_links.cpp`.

**Interfaces – Produces:**
```cpp
// LinkClient: lost() is fired once when the hub is given up. The client goes on with a new token every ReconnectInterval, and ready(number) is fired again when a hub lets it in.
class HubConnector { signal<void()> hubLost; signal<void()> hubReplaced; bool IsConnected() const; };   // hubReplaced: another hub, or one that has forgotten this worker. The connector has stopped then.
class RealmLinks  { signal<void()> hubLost; signal<void()> realmReplaced; };                             // instead of realmLost; realmReplaced comes before loggedIn
```

- [ ] **Step 1: Failing tests:** `A lost hub is tried again every second`; `A hub that returns lets the node in with a new number`; `The links to the workers stay while the hub is lost`, with content in both directions; `A new hub replaces the realm`: `realmReplaced` once, then the farewell to the workers, then `loggedIn`; a worker gets `hubLost` once and stays, and `hubReplaced` only when a hub answers;
  an interruption shorter than the hold time fires nothing and loses nothing; `Stop()` while the hub is lost ends at once, with no open io.
- [ ] **Step 2: Implement.** `program.cpp`: `hubLost` logs a warning, `hubReplaced` does what `hubLost` does today (exit code 1, `StopWhenSaved`). `RealmConnector`: `DiscardWorld` moves to `realmReplaced`.
- [ ] **Step 3:** Change the two existing tests that expect the old behaviour (`What a node saves when the hub is gone…`, `Another hub is not the one the worker knows`) to the new moment, not to a weaker statement.
- [ ] **Step 4:** Suites green. **Commit** `feat: workers and nodes stay when the hub is lost`

### Task 2: What needs the hub is refused

**Files:** Modify `bus_route.h`, `bus_link.*`, `message_bus.*`, `game_protocol.h`, `player.*`, `realm_module.h`, the channel, friend, group, guild, observer, operations and placement modules, `whisper.*`, `data/client`; test `test_message_routes.cpp`, `test_two_workers.cpp`.

**Interfaces – Produces:**
```cpp
virtual bool IBusRoute::IsConnected() const = 0;
bool MessageBus::AreServicesReachable() const;              // always true where the services are in this process
bool Player::RefuseWithoutServices();                       // true if they are away; tells the player, at most every 2 seconds
virtual bool RealmModule::NeedsServices() const { return false; }   // its packet handlers and chat types are refused as a whole
namespace world_notice { ServicesUnavailable = 2, NoPlace = 3 }
```

- [ ] **Step 1: Failing tests:** services in the own process are always reachable; with a route they are reachable only while it is connected; a request without a route completes without an answer through the message loop, not during the call; a message to a missing service or worker is not delivered in the own process; 1,000 of them give one log line per second and receiver with their number.
- [ ] **Step 2: Implement** the bus. The route decides by the receiver: a service is local only if this process has the hub, a worker only if it is the own one.
- [ ] **Step 3: Failing test**, then implementation, of the interval of the message as a small class without `Player`. Then `NeedsServices` for channel, friend, group and guild module; single checks for whisper, `ResetInstances`, `SwitchNow` and the game master commands. Accepting an invitation counts as a change of the group.
- [ ] **Step 4: Client:** keys `WORLD_NOTICE_SERVICES_UNAVAILABLE` and `WORLD_NOTICE_NO_PLACE` in four locales, on a branch `feature/realm-hub-away` of `data/client`. deDE: "Das ist im Moment nicht möglich. Bitte versucht es später noch einmal." and "Dort ist im Moment kein Platz für Euch. Bitte versucht es später noch einmal."
- [ ] **Step 5: Audit** with a table in the workspace: every `Send` and `Request` to a service under `sessions/` and `modules/`, and what a player sees when it goes nowhere. No line without an answer.
- [ ] **Step 6:** Suites green. **Commit** `feat: refuse what needs the services while the hub is away`

### Task 3: A login waits for the hub

**Files:** Create `sessions/hub_wait.*`; modify `player.*`, `worker.*`, `character_claims.*`; test `test_hub_wait.cpp`, `test_character_claims.cpp`.

**Interfaces – Produces:**
```cpp
class HubWait final {
	static constexpr GameTime Limit = 30 * constants::OneSecond;
	void WhenReachable(std::function<void(bool isReachable)> done);   // at once if they are, else with Update, false after the limit
	void Update();                                                     // once a second
};
```

- [ ] **Step 1: Failing tests:** at once while the services are there; in the order of asking when they return; `false` after 30 seconds and not before; a callback may ask again; nothing is called after the owner is gone.
- [ ] **Step 2: Implement**, and use it before `VerifySession` and before the claim in `OnEnterWorld`. Without a hub the player gets `NoWorldServer` and stays in character selection; whoever was not verified is disconnected. A client that is gone meanwhile is left alone.
- [ ] **Step 3: Failing test:** a claim that is refused because the hub went away in the middle leaves nothing held at the worker.
- [ ] **Step 4:** Suites green. **Commit** `feat: a login waits for the hub`

### Task 4: The hub holds a place

**Files:** Modify `message_ids.h`, `message_lists.h`, `placement_messages.h`, `placement_service.*`, `shard_service.*`; test `test_placement_service.cpp`, `test_shard_service.cpp`, `test_placement_moves.cpp`.

**Interfaces – Produces:**
```cpp
struct HoldPlace { using Answer = PlaceHeld; uint64 character; uint64 session; MapId map; uint8 locale; uint8 isGameMaster; InstanceId wanted; };   // sent with PlacementLimit
struct PlaceHeld { uint8 isHeld; };
struct DropHeldPlace { uint64 character; uint64 session; };
// ShardService
void HoldInGame(const PlacementRequest& request, std::function<void(bool)> callback);     // the rules of PlaceInGame, but the character keeps its place where it is
void DropHeld(uint64 character);
static constexpr GameTime HeldPlaceTime = 60 * constants::OneSecond;                       // from the answer on; a loading screen may take long
```

- [ ] **Step 1: Failing tests** for the shard service: the character counts in both shards while the place is held; the next `PlaceInGame` for that map gets exactly this shard, also when it is full by then; a shard that has to be created first answers when it is open; no node: `false`, and the character keeps its place; held places end after 60 seconds, with `DropHeld`, `OnLeft`, `OnWorkerLost` and when the shard is gone, and then serve the queue;
  a place that is held already on this map, for a move or a closing shard, is enough and stays as it is; one on another map is replaced, and an open move ends.
- [ ] **Step 2: Implement** on `ShardDirectory::Reserve` and the way `Assign` takes held places.
- [ ] **Step 3: Failing tests** for the service: a dungeon answers whether a node hosts it and binds nobody; a wanted instance that is gone falls back to the rules; an older session holds nothing; packets round trip.
- [ ] **Step 4:** Suites green. **Commit** `feat: placement holds a place for a map change`

### Task 5: First the place, then the journey

**Files:** Create `sessions/map_change.*`, `world_server/map_departure.*`; modify `auth_protocol.h`, `sessions/world.*`, `sessions/player.*`, `world_server/player.*`, `world_server/realm_connector.*`, `realm_load/load_node.*`, `realm_load/load_client.*`, `docs/protocol_versions.md`; test `test_map_change.cpp`, `world_server_tests/test_map_departure.cpp`.

**Interfaces – Produces:**
```cpp
// TeleportRequest (node to worker) gets uint32 number behind the character and only asks now.
// New realm->world TeleportAnswer: uint64 character, uint32 number, uint8 isGranted.
class MapDeparture final {                                              // node
	struct Target { uint32 map; Vector3 position; Radian facing; bool landsSafely; std::function<void()> onDeparture; };
	std::optional<uint32> Ask(Target target);                           // the number to ask with, nothing if this map is asked for already
	std::optional<Target> OnAnswer(uint32 number, bool isGranted);      // where to go now
	void Cancel();
};
class MapChange final { /* worker: number, target, whether held; decides between answer, message and DropHeldPlace */ };
```

- [ ] **Step 1: Failing tests** of `MapDeparture`: a second question for the same map is not sent, one for another map gets a new number and the old answer does nothing; granted gives the target once; refused gives nothing and the next question is possible; `Cancel` makes a late answer harmless.
- [ ] **Step 2: Failing tests** of `MapChange`: services away, no place and no answer in time each refuse with their message (`ServicesUnavailable`, `NoPlace`, `NoPlace`); granted answers the node; logout, lost node and a newer question drop the held place; the instance override is part of the question and is forgotten with a refusal.
- [ ] **Step 3: Implement.** `BeginMapTransfer` asks; saving, `TransferPending` and leaving follow with the answer. `InitializeTransfer` happens when the place is granted. The wait of a shard move with a loading screen goes the same way, so a character stays in a closing shard if the hub is away.
- [ ] **Step 4: Failing test**, then move the revival in `OnReviveRequest` and `OnReviveResponse` into `onDeparture` if the target is another map. On the same map everything stays at once.
- [ ] **Step 5:** `realm_load` changes maps in the new order. Suites green, then in Release on own processes *and* on workers: `node_group_enters_dungeon`, `relog_in_dungeon`, `retire_node_dungeon`, `retire_node_single_shard`, `crash_in_group_dungeon`, `teleport_movement_sync`, `seamless_shardgoto`, `shards_group_joins`. **Commit** `feat: reserve the place before a map change`

### Task 6: A mail is neither lost nor sent twice

**Files:** Create the migration; modify `realm_db_schema_full.sql`, `mail.h`, `database.h`, `mysql_database.*`, `character_writer.*`, `kept_saves_writer.*`, `sessions/world.*`, `world_server/player_mail_handlers.cpp`, `world_server/realm_connector.*`, `hub.cpp`; test `test_character_writer.cpp`, `test_unwritten_saves.cpp`.

**Interfaces – Produces:** `MailDraft::id` (`uint64`, random). `IDatabase::CreateMail(const MailDraft&)` answers a draft it knows with `Ok` and writes nothing. `IDatabase::ReturnMail(const MailDraft&)`: a mail with the content of the draft to its sender, under the same number. `IDatabase::DeleteOldMailDrafts(uint64 before)`. `MailDraft` starts like the other saves with `uint64 save` and is confirmed with `SaveDone`; `MailDraftResult` stays for the player.

- [ ] **Step 1: Failing tests:** a mail stays kept until it is confirmed, behind the character's save it belongs to, and no newer save replaces it; two mails are both kept; the kept saves writer writes it in its place in the order, tells the recipient once, returns it if there is no recipient, and tries it again with the rest if the database fails.
- [ ] **Step 2: Implement.** The refusal without a connection to the worker (4a) stays: it spares the player the wait.
- [ ] **Step 3: Against a real database**, script in the workspace: the same draft twice gives one mail; twice with the mail deleted in between gives none again; no recipient gives one returned mail with items and money; a transaction that fails halfway leaves neither mail nor number.
- [ ] **Step 4:** Suites green. **Commit** `feat: a mail survives the worker that sends it`

### Task 7: A real hub is killed

**Files:** Modify `e2e/shared/kill_node.lua` (`KillHub()`), `e2e/README.md`; create `e2e/scenarios/hub_away.lua` (`-- e2e-stack: workers`, `-- e2e-kills-server: 1`).

- [ ] **Step 1: Scenario.** Two players in a group on different workers. The hub is killed. Expected: both stay connected; they walk, see each other and read group chat; money and an item arrive in the database with the regular save; a whisper is answered with `ServicesUnavailable`; a teleport to another map is answered with it too and the character still stands where it stood; one on the same map works.
  Why no unit test: only real processes show that nobody ends with the hub.
- [ ] **Step 2:** Five times in a row, then `worker_lost`, `workers_takeover`, `workers_social`.
- [ ] **Step 3: By hand, scripts in the workspace:** (a) dead in a dungeon while the hub is away: releasing the spirit leaves the character dead where it is; (b) SIGTERM to worker and node while the hub is away: both end in the usual time, everything is saved; (c) the hub is started again: everybody is saved and out, workers and nodes come back, a login works; (d) the hub is suspended for 3 seconds: nobody notices more than a refused whisper;
  (e) a worker is killed right after a mail was sent, 20 times: every mail exists exactly once.
- [ ] **Step 4: Commit** `test: the hub is killed while its players are in the world`

### Task 8: Measure, documentation, review

- [ ] **Step 1: Load**, alternating with a build of the branch's base on the same disk, quiet machine, two runs each: one process with 10,000 clients, and hub with two workers. Then one run in which the hub is killed (`-KillHubAfter`): the workers' main threads, saves and group chat afterwards, and the size of the logs.
- [ ] **Step 2: Documentation:** `docs/realm-services.md` (what works without the hub, how a map change goes, waiting logins), `docs/world-shards.md`, `docs/realm-load.md`; corrections in the design marked **(changed with plan 4b)**.
- [ ] **Step 3: Mutation check** of the new rules (lost or replaced hub, reachable, held places, numbers of questions, known drafts). Every survivor gets a test or a reason.
- [ ] **Step 4:** Whole E2E suite with `-AllOnWorkers`, `shutdown_check.py`, Linux build with tests, protocol check.
- [ ] **Step 5:** Independent review of the branch with the Review Focus, one fix pass, then the fast gate once on the final commit. Merge only when the user approves; `data/client` lands first.
