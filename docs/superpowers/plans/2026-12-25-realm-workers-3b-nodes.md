# Realm Workers 3b: World Nodes with Several Workers Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A world node keeps one link to the hub and one to every worker, so characters of several workers can play in the same shard.

**Architecture:** Today's `World` is divided. `NodeServer` (hub) logs nodes in, numbers them, controls their shards and introduces nodes and workers to each other. `World` (worker) keeps what concerns single characters. The node routes everything about
a character to the worker that sent it. All these links use the numbered and confirmed `LinkSession` of plan 3a, which moves to a library both servers use.

**Tech Stack:** C++20, asio, Catch2 v2, SRP6a login, MySQL 8.

**Spec:** `docs/superpowers/specs/2026-12-23-realm-workers-design.md`, sections Roles and When something fails; second part of step 3. Before it: [plan 3a](2026-12-25-realm-workers-3a-links.md). Rules for messages: `docs/realm-services.md`.

## Scope

After this plan nodes can serve several workers, shown by tests. Production still runs one realm process with the same configuration and port 6280. Plan 3c adds the setting `role`, divides `program.cpp`, and brings the E2E stack with a hub, two workers and two nodes.

Not here, but in step 4: saving the characters of a lost worker through another one, session numbers in the database, playing on while the hub is away.

## Global Constraints

- One realm process stays one process with one port for nodes (6280). No new setting, no change to `compose.yml`.
- `auth::ProtocolVersion` rises to 19: run `python tools/protocol_version_check.py --update` and add the row to `docs/protocol_versions.md`. The game protocol stays.
- Everything one process sends to another arrives in the order it was sent. Between hub, workers and nodes there is no common order.
- What a node or a worker sends survives an interruption: numbered, confirmed, repeated. At most 64 MiB wait.
- Numbers of nodes and of links are never used again while the hub runs.
- With 10,000 simulated clients the main thread of the realm stays at or below 42 %, and the 99th percentile of saves below 250 ms.
- No game data in `realm_link`. No exceptions, Allman braces, tabs, `m_camelCase`, Doxygen on public members, copyright line.

## Decisions

- **Also one process uses both links.** The node opens a link to the hub and one to the worker, both to port 6280; the first packet tells which one it is. The alternative, one shared link in the one-process realm, would leave the distributed realm on code that
  no E2E test and no player runs. An empty worker address in the list means "where you reached the hub", so nothing has to be configured.
- **How long a link is held.** The design says 30 seconds. Taken literally, players of a *crashed* node would wait that long, while today they get out at once. So: if the other side closed the connection, 5 seconds; if it fell silent, 30 seconds. A process that ends or
  crashes closes its connections, a broken network does not. A server that stops on purpose says so (`Goodbye`) and is not waited for at all.
- **Pairs have a link number.** The hub gives each pair of node and worker a number and a secret. If one side gives the link up, it tells the hub, which gives the pair a new number and a new secret. A side that sees a new number treats the characters of the old link as lost.
- **What a lost link costs.** Worker link: only the characters of this worker leave the node, back to their last save (at most a minute). Hub link: the node removes everybody, saving through workers it still reaches, destroys its instances and logs in as a new node. Both as today when the realm link breaks.
- **`World` exists from the announcement on**, not from the connection on. The hub announces a node before it places anybody there; a join that comes before the connection waits in the link.

## Review Focus

- A node crashes with players inside: they are back in character selection within about 5 seconds and can log in on another node.
- The realm process is restarted while nodes run: nodes notice that it is a new one, drop their world and serve it, without a restart of their own.
- Two members of one group on different workers in one shard: loot rules, group loot and trades work, and a late update of one worker does not leave the group with old rules.
- A worker sends an order for a character that another worker owns: nothing happens but a log line.
- The realm stops while characters are being saved: every save the node sent is written before both are gone.

## Files

| File | Responsibility |
|---|---|
| `src/shared/realm_link/` (new library) | what both servers need for links, free of game data |
| – `message_channel.*`, `link_session.*` | moved from `src/realm_server/messaging`; the session carries any content |
| – `link_login.*` | both sides of the login with name and password, out of `HubServer` and `HubConnector` |
| – `link_port.*` | accepts connections and hands them on by their first packet |
| – `link_proof.*` | both sides of the proof of a secret, out of `PeerLinks` |
| – `realm_links.*` | the node's side: link to the hub, links to the workers |
| `src/realm_server/nodes/node_server.*` | the hub's side of nodes. Replaces `world_shard_link.*` and `realm_node_link.*` |
| `src/realm_server/nodes/node_messages.h` | `NodeKnown`, `NodeGone`, `NodeLinkLost` |
| `src/realm_server/sessions/node_links.*` | the worker's side: links of the nodes, one `World` per node |
| `src/realm_server/sessions/world.*` | only characters: loses login, instances, shard orders, time of day, switches, shutdown |
| `src/world_server/character_workers.*` | which worker a character belongs to |
| `src/world_server/realm_connector.*` | no connection any more: handles orders and sends reports through `RealmLinks` |
| `src/realm_load/load_node.*` | uses `RealmLinks` |
| `src/tests/realm_link_tests/` (new suite) | channel, session, login, port, proof, `RealmLinks` |

---

### Task 1: The links as a library

**Files:** Create `src/shared/realm_link/{CMakeLists.txt,message_channel.*,link_session.*}`, `src/tests/realm_link_tests/`; modify `src/shared/CMakeLists.txt`, `src/tests/CMakeLists.txt`, `src/realm_server/CMakeLists.txt`, `hub_server.*`, `hub_connector.*`, `auth_protocol.h`; move `test_message_channel.cpp`.

**Interfaces – Produces:**
```cpp
struct LinkHoldTimes { GameTime silent = 30 * constants::OneSecond; GameTime closed = 5 * constants::OneSecond; };
enum class LinkEnd : uint8 { Silent, Closed };

class LinkSession {
public:
	using Received = std::function<PacketParseResult(auth::IncomingPacket& content)>;
	LinkSession(std::function<GameTime()> now, LinkHoldTimes hold, Received received);
	void Send(std::vector<char> content, bool flush = true);
	/// Same generator as AbstractConnection::sendSinglePacket. Content: uint8 op code, body.
	template<class F> void SendPacket(F generator, bool flush = true);
	void Flush();
	void Detach(LinkEnd end);
	[[nodiscard]] bool IsConfirmed() const;   // nothing waits for the other side
	void SayGoodbye();                        // realm_link_packet::Goodbye = 0x08
	[[nodiscard]] bool HasLeft() const;       // the other side said goodbye
	// Attach, Update, IsLost, HandlePacket, GetLastReceived as in 3a
};
```
`MessageChannel::OnDisconnected(GameTime now, GameTime hold)`. The bus route writes a `RemoteMessage` into the content and reads it in `Received`; hub and workers keep 30 seconds in both cases.

- [ ] **Step 1: Failing tests** in `realm_link_tests` (tag `[link_session]`), with the clock and pumps of `linked_bus_fixture.h`:
  - `A link whose other side closed it is held for five seconds`: `Detach(LinkEnd::Closed)`; at 4,999 ms `IsLost()` is false, at 5,000 ms true.
  - `A silent link is held for thirty seconds`: the same with 29,999 and 30,000 ms.
  - `A packet keeps op code and body over a link`: `SendPacket` with op code 7 and a `uint64`; the receiver reads op code 7 and the same number.
  - `Whoever says goodbye is lost at once`: after `SayGoodbye` the other side has `HasLeft()` and `IsLost()` without time passing, and has received everything sent before.
  - `Everything is confirmed only when the other side has it`: `IsConfirmed()` is false after `Send`, true after the confirmation.
- [ ] **Step 2:** `cmake --build build --config Debug -j -t realm_link_tests` → fails to compile, `LinkHoldTimes` unknown.
- [ ] **Step 3:** Move and generalize the two classes; adapt `HubServer` and `HubConnector`. An answer to `Confirm` goes out at the next `Update`, as before.
- [ ] **Step 4:** `bin/Debug/realm_link_tests.exe` and `bin/Debug/realm_server_tests.exe` → all pass.
- [ ] **Step 5:** Commit `refactor: links between processes are a library`.

### Task 2: One login for workers and nodes

**Files:** Create `src/shared/realm_link/link_login.*`; modify `hub_server.*`, `hub_connector.*`; test `src/tests/realm_link_tests/test_link_login.cpp`, `test_realm_links.cpp`.

**Interfaces – Produces:**
```cpp
enum class LinkKind : uint8 { Worker, Node };
struct LinkCredentials { uint64 id = 0; String name; String s; String v; };
using CredentialsLookup = std::function<void(LinkKind kind, const String& name, std::function<void(std::optional<LinkCredentials>)>)>;

/// Server side of one connection, until the name is proven.
class LinkLoginServer {
	LinkLoginServer(std::shared_ptr<LinkConnection> connection, LinkKind kind, CredentialsLookup lookup, std::function<void(const LinkCredentials&, const BigNumber& sessionKey)> proven);
	[[nodiscard]] PacketParseResult HandlePacket(auth::IncomingPacket& packet);
};
/// Client side of one connection.
class LinkLoginClient {
	LinkLoginClient(std::shared_ptr<LinkConnection> connection, LinkKind kind, String name, const SHA1Hash& passwordHash, std::function<void()> proven);
	void Start();
	[[nodiscard]] PacketParseResult HandlePacket(auth::IncomingPacket& packet);
};
```
`realm_link_packet::LogonChallenge` begins with `uint8 kind`, then both protocol versions and the name. `Resume` stays with `HubServer` and `NodeServer`.

- [ ] **Step 1: Failing tests** (`[link_login]`): right password reaches `proven` on both sides; wrong password, unknown name and another auth or game protocol version do not, and the connection is closed; a worker name with `LinkKind::Node` is refused; the connection
  of a world server from before this version (first packet: op code 0, `uint8 0, uint8 4, uint8 0, uint16 1, uint32 18, uint32 59`, name `NODE`) is refused without reading past its end.
- [ ] **Step 2: Failing tests** in `test_realm_links.cpp`: `A hub without numbers left refuses new workers`: a hub with `m_nextWorker` at 65,535 (constructor parameter `firstWorker`, default 1) refuses the login and keeps the workers it has. `Without random numbers there is no link`:
  with a generator that fails (constructor parameter, default `game::GenerateNonce`), the hub announces no peer.
- [ ] **Step 3:** Run both suites → the new cases fail.
- [ ] **Step 4:** Extract the login; replace the `ASSERT` in `HubServer::Welcome` and every `VERIFY(Generate…)` in `messaging/` with a refusal and an `ELOG`. If the hub cannot create its own token, its constructor logs that and `IsUsable()` is false, on which the program ends.
- [ ] **Step 5:** Both suites pass. Commit `refactor: one login for everybody who links to the hub`.

### Task 3: One port for logins, workers and nodes

**Files:** Create `src/shared/realm_link/link_port.*`, `link_proof.*`; modify `peer_links.*`; test `test_link_port.cpp`, `test_two_workers.cpp`.

**Interfaces – Produces:**
```cpp
class LinkPort {   // throws BindFailedException
	LinkPort(asio::io_service& io, std::function<GameTime()> now, uint16 port, const asio::ip::address& bindAddress);
	using Taker = std::function<void(const std::shared_ptr<auth::Connection>& connection, auth::IncomingPacket& first)>;
	void OnLogin(LinkKind kind, Taker taker);    // first packet LogonChallenge
	void OnPeer(LinkKind kind, Taker taker);     // first packet PeerHello
	uint16 GetPort() const; void Update(); void Stop();
};
/// Proves to both sides that they know the secret. PeerHello: uint8 kind, uint64 number, uint64 link, nonce.
class LinkProof {
	LinkProof(bool isCaller, game::NodeKey secret);
	[[nodiscard]] bool IsUsable() const;         // false without random numbers
	[[nodiscard]] game::NodeKey GetOwnProof() const;
	[[nodiscard]] bool Check(const game::NodeKey& proof) const;
};
```
`PeerLinks` takes a `LinkPort&` instead of port and address.

- [ ] **Step 1: Failing tests** (`[link_port]`): a login goes to the taker of its kind, a hello to its own; a first packet of another type, a kind without a taker and a connection that says nothing for 15 seconds are closed; the taker gets the first packet unread; bytes that arrive in one piece with the
  first packet are not lost. (`[link_proof]`): two sides with the same secret accept each other; with different secrets, or with the own proof sent back, they do not.
- [ ] **Step 2:** Run → compile error. **Step 3:** Implement, put `PeerLinks` on top. **Step 4:** `realm_link_tests`, `realm_server_tests "[two_workers],[realm_links]"` pass.
- [ ] **Step 5:** Commit `refactor: one port takes logins, workers and nodes`.

### Task 4: The hub's side of a node, and the node's side of the hub

**Files:** Create `src/realm_server/nodes/{node_server.*,node_messages.h}`, `src/shared/realm_link/realm_links.*`; modify `message_ids.h`, `database.h`, `mysql_database.*`, `auth_protocol.h`; test `test_node_server.cpp` in `realm_server_tests`, `test_realm_links_of_node.cpp` in `realm_link_tests`.

**Interfaces – Produces:**
```cpp
struct NodeKnown { NodeId node; uint64 link; String name; String address; uint16 port; game::NodeKey secret; };  // Placement -> worker
struct NodeGone { NodeId node; };                                                                                 // Placement -> worker
struct NodeLinkLost { NodeId node; uint64 link; };                                                                // worker -> Placement

class NodeServer final : public IShardNodeLink, public IRealmNodes {
	NodeServer(MessageBus& bus, LinkPort& port, CredentialsLookup lookup, std::function<GameTime()> now, size_t maxNodes);
	struct Description { NodeId id; String name; bool isDirect; };
	signal<void(NodeId)> loggedIn;
	signal<void(NodeId, const std::vector<MapId>& maps, uint32 capacity)> hostingChanged;
	signal<void(NodeId, uint32 instances)> instanceCountChanged;
	signal<void(const InstanceId&)> shardOpened, shardClosed, shardFailed;
	signal<void(NodeId)> lost;
	void AddWorker(WorkerId worker, const String& address, uint16 port);  // empty address: where the node reached the hub
	void RemoveWorker(WorkerId worker);
	std::optional<Description> Find(NodeId node) const;  std::optional<NodeId> FindByName(const String& name) const;
	size_t GetCount() const; void StopNode(NodeId node); void Update(); void Stop();
};

class RealmLinks {   // on the node
	RealmLinks(asio::io_service& io, std::function<GameTime()> now);
	signal<void()> loggedIn;  signal<void()> realmLost;
	signal<void(WorkerId)> workerLinked, workerLost;
	void SetHandlers(std::function<PacketParseResult(auth::IncomingPacket&)> hub, std::function<PacketParseResult(WorkerId, auth::IncomingPacket&)> worker);
	void Login(const String& address, uint16 port, const String& name, const SHA1Hash& passwordHash);
	template<class F> void SendToHub(F generator);
	template<class F> void SendTo(WorkerId worker, F generator, bool flush = true);
	template<class F> void SendToWorkers(F generator);
	void Flush(WorkerId worker); void Update(); void Stop();
	void Leave(GameTime limit, std::function<void()> done);
};
```
New op codes: `realm_world_packet::Workers` (uint16 count, each: uint16 worker, uint64 link, address, uint16 port, secret) and `world_realm_packet::WorkerLinkLost` (uint16 worker, uint64 link). The login op codes of both enums go. Order after a login: `NodeKnown` to all workers, then `loggedIn` (time of day and switches), then `Workers`.

- [ ] **Step 1: Failing tests** for `NodeServer`, against a real `RealmLinks` over loopback:
  - `A node gets a number, and every worker hears of it before anybody is placed there`: `NodeKnown` arrives at workers 1 and 2 before `hostingChanged` fires.
  - `A worker that comes later hears of all nodes, and the nodes of it`.
  - `Each pair has its own link number and secret`.
  - `A node that returns within five seconds goes on`: connection closed, a shard ordered meanwhile, reconnect after 2 s: `shardOpened` fires, `lost` does not, the number stays.
  - `A node that stays away is lost once`: 5 s after a close, 30 s after silence; workers get `NodeGone`.
  - `A restarted node replaces its predecessor at once`, with a new number.
  - `A node of a hub that was restarted drops its world`: `realmLost` fires, then `loggedIn` with the new hub.
  - `A lost link of a pair gets a new number and secret`: both report it, only one new number is given.
  - `More nodes than maxNodes are refused`; `Shard orders arrive`: create, reset, forced reset, end, resume, stop, time of day, switch.
- [ ] **Step 2:** Run → compile error.
- [ ] **Step 3:** Implement. Credentials come from a new narrow `INodeDatabase` with `GetWorldAuthData` and `WorldLogin`, moved out of `IDatabase`. A node tries again every second within the hold time, otherwise every 5 seconds as today.
- [ ] **Step 4:** Both suites pass. **Step 5:** Commit `feat: the hub knows the world nodes and introduces them to the workers`.

### Task 5: The worker's side of a node

**Files:** Create `src/realm_server/sessions/node_links.*`; modify `world.*`, `world_manager.*`; test `test_node_links.cpp`.

**Interfaces:**
- Consumes: `NodeKnown`, `NodeGone`, `NodeLinkLost`, `LinkPort::OnPeer(LinkKind::Node, …)`, `LinkProof`, `LinkSession`.
- Produces:
```cpp
class NodeLinks {
	NodeLinks(MessageBus& bus, LinkPort& port, std::function<GameTime()> now, std::function<std::shared_ptr<World>(const NodeKnown&, LinkSession&)> createWorld);
	size_t GetCount() const; void Update(); void Stop();
};
World::World(WorldManager&, PlayerManager&, AsyncDatabase&, PetModule&, const NodeKnown& node, LinkSession& link);
PacketParseResult World::HandlePacket(auth::IncomingPacket& packet);
```
`World` keeps `destroyed` and every function about characters. `WorldManager` keeps claims, order journal and lookup, and no longer gives out numbers.

- [ ] **Step 1: Failing tests** with a stand-in for `World` that records packets:
  - `What is sent before the node has connected arrives afterwards`, in order.
  - `A node that proves the wrong secret or an old link number gets nothing`.
  - `An interruption loses no save`: 100 packets, the connection cut after 50, all 100 arrive once and in order.
  - `A link that is given up destroys the world object and tells the hub`: `destroyed` once, `NodeLinkLost` with the link number.
  - `A new link number replaces the world object`: old destroyed, new one found under the same node number.
  - `NodeGone destroys the world object even if the link works`.
- [ ] **Step 2:** Run → compile error. **Step 3:** Implement. Task 6 switches the program; until then the old constructor of `World` stays next to the new one.
- [ ] **Step 4:** Pass. **Step 5:** Commit `feat: workers have their own link to every world node`.

### Task 6: The node serves several workers, the realm uses the new links

**Files:** Create `src/world_server/character_workers.*`; modify `realm_connector.*`, `player_mail_handlers.cpp`, `reserved_characters.h`, `src/world_server/program.cpp`, `src/realm_server/program.cpp`, `web_client.cpp`, `web_service.*`, `cluster_report.*`, `src/realm_load/load_node.*`, both protocol files;
delete `world_shard_link.*`, `realm_node_link.*` and the old login in `World`; test `src/tests/world_server_tests/test_character_workers.cpp`, `test_group_sessions.cpp`.

**Interfaces – Produces:**
```cpp
class CharacterWorkers {
	void Set(uint64 character, WorkerId worker);
	std::optional<WorkerId> Find(uint64 character) const;
	bool Owns(WorkerId worker, uint64 character) const;
	void Remove(uint64 character);
	std::vector<uint64> GetOf(WorkerId worker) const;
};
```

Who gets what:

| Hub | Worker of the character | All workers |
|---|---|---|
| maps and capacity, instance created or destroyed, shard failed, lost worker link | join answers, left, all saves, quests, pets, mail, group update, teleport, shard move, reservation, transit, proxied packets, location, result of a bug report | availability of features: full list when a worker links, then changes |

- [ ] **Step 1: Failing tests** for `CharacterWorkers`: a new owner replaces the old one, `GetOf` lists only the own ones, `Owns` is false for strangers and unknown characters. In `test_group_sessions.cpp`: two workers that get rosters 1 and 2 at different times both end by sending the loot rules of roster 2 for their members.
- [ ] **Step 2:** Run → compile error.
- [ ] **Step 3:** Rebuild `RealmConnector` on `RealmLinks`. The functions `Player` calls keep their names; `SendMailRestoreItem` gets the character as its first parameter. A join sets the owner; a reservation remembers the worker that asked, and its answers go there. Orders
  about a character are dropped with a `WLOG` if `Owns` is false, except join, reserve and cancel.
- [ ] **Step 4:** `workerLost`: remove the characters of `GetOf(worker)` and its reservations, instances stay. `realmLost`: `DiscardWorld` as today. `workerLinked`: send the availability of features.
- [ ] **Step 5:** `program.cpp` of the realm: one `LinkPort` on `worldPort`, `NodeServer`, `NodeLinks`, `nodeServer.AddWorker(LocalWorker, "", 0)`; all updated every 250 ms. The services connect to the signals of `NodeServer`. REST and `ClusterReport` ask `NodeServer::Find` and `FindByName`.
- [ ] **Step 6:** Put `LoadNode` on `RealmLinks`. Raise the protocol version.
- [ ] **Step 7:** Build everything; run `realm_link_tests`, `realm_server_tests`, `world_server_tests`, `auth_protocol_tests` and the boundary test → pass. Run the scenarios `basics_smoke`, `proxied_login`, `proxied_movement`, `node_quick_relogin`, `shards_group_joins`, `seamless_group_moves`, `crash_keeps_progress` → 7 of 7.
- [ ] **Step 8:** Commit `feat: world nodes serve several workers`.

### Task 7: Leaving without losing a save

**Files:** Modify `src/world_server/program.cpp`, `src/realm_server/program.cpp`, `realm_links.*`, `node_server.*`, `node_links.*`; test `test_node_links.cpp`, `test_node_server.cpp`.

- [ ] **Step 1: Failing tests:** `A node leaves after everything is confirmed`: 50 packets on the worker link, `Leave(5 s)`; `done` comes after the last confirmation, and hub and worker count the node as gone without waiting. `A node that gets no confirmation leaves after the limit`. `A realm that stops says goodbye`: `realmLost` fires at once.
- [ ] **Step 2:** Run → fail.
- [ ] **Step 3:** Node: `stopWorld` removes the players, then `Leave(5 s)`, then closes the rest. Realm: `stopOnceWorldsAreGone` waits until `NodeServer::GetCount()` and `NodeLinks::GetCount()` are both 0, at most 15 seconds as today; `stopRealm` says goodbye.
- [ ] **Step 4:** Tests pass; `python tools/shutdown_check.py` → ALL PASS; scenarios `retire_node_dungeon`, `retire_node_single_shard` pass.
- [ ] **Step 5:** Commit `feat: a world node leaves only when its saves have arrived`.

### Task 8: Documentation

- [ ] `docs/realm-services.md`: section "Links between processes" with the new classes, who talks to whom, hold times, link numbers. `docs/world-shards.md`: "When a node crashes" (about 5 seconds), a short interruption no longer empties a node, port 6280 carries two connections per node.
- [ ] Design: section "Roles" and "When something fails" get the 5 seconds, marked "changed with plan 3b". `docs/protocol_versions.md`: row 19. `CLAUDE.md`: path of the link classes, if it names them.
- [ ] Commit `docs: world nodes and several workers`.

### Task 9: Proof

- [ ] **Suites:** all C++ suites, boundary test, protocol check.
- [ ] **Mutation check** of the new rules: hold times, order of the announcement, ownership check, link numbers, goodbye.
- [ ] **Interruption with real servers** (one-off script outside `tools/`): a TCP relay between node and realm, a bot that gains an item and keeps walking. Cut both connections for 3 seconds: the bot stays in the world, the item is there after a relog. Cut them for 40 seconds: the node empties and serves again. Restart the realm: the node serves the new one.
- [ ] **E2E:** all scenarios about nodes, shards, seamless changes, crashes and proxied players, plus `basics_smoke`, `bug_report`, `duplicate_login`, `gm_observer_persistence`.
- [ ] **Load**, new against old, each twice in turns on a quiet machine: 10,000 clients on 64 shards (criteria above); processor time of realm and node with 18 bots whose packets go through the realm, because numbering costs most there. More than 10 % on top of the old value is reported before the merge.
- [ ] **Independent review** of the whole branch, one fix pass, then the fast gate on the final commit.
