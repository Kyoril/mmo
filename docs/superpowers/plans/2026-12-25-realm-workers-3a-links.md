# Realm Workers 3a: Messages between Processes Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The message bus reaches other processes: a hub and any number of workers, connected by links that survive a short interruption, behave like the one process of today.

**Architecture:** `MessageBus` keeps its interface. What is sent to an endpoint outside the process goes through a route as a packet. `MessageChannel` numbers, confirms and repeats messages, without knowing sockets. `HubServer` and `HubConnector` carry a channel
over a TCP connection, `PeerLinks` connects workers with each other.

**Tech Stack:** C++20, asio, Catch2 v2, SRP6a login as between realm and node, MySQL 8.

**Spec:** `docs/superpowers/specs/2026-12-23-realm-workers-design.md`, sections Roles and Services; first part of step 3 of its order. Rules for messages: `docs/realm-services.md`.

## Step 3 in three plans

| Plan | Content | Afterwards |
|---|---|---|
| **3a (this one)** | the bus over links, login of workers at the hub, links between workers, writes that are finished before a character or an account is given away | a hub and workers talk in tests, production is unchanged |
| 3b | World nodes: the hub hands out the numbers of nodes and tells the workers about them; `World` is divided into shard control (hub) and characters (worker); a node keeps one link to the hub and one to each worker | nodes can serve several workers, production still has one realm process |
| 3c | Setting `role`, `program.cpp` divided by role, sessions verified through the hub, the login server chooses the worker, `/workers`, order of the shutdown, E2E stack with a hub, two workers and two nodes, `realm_load` against it | a realm can be run distributed for tests. For players only after step 4 (failures) |

Points that belong to the later plans, so that they are not lost: only the hub applies database migrations, and a worker waits for them (3c); `maxCount` counts per worker (3c); what a lost worker or
hub means for characters, session numbers and stored switches (step 4).

## Global Constraints

- Nothing changes for players or operators: one process, one configuration, the same ports. A realm without the new roles opens no new port.
- In one process a message is neither written to a packet nor copied more often than today. With 10,000 simulated clients the main thread stays at or below 42 %.
- Order: everything one process sends to another arrives in the order it was sent, whoever the endpoints are. Between different processes there is no common order.
- A link holds unconfirmed messages for 30 seconds and up to 64 MiB. After that the other side counts as lost. Links between workers hold nothing.
- A request is completed exactly once, also if the link breaks, returns or is lost while it is open.
- `auth::ProtocolVersion` rises to 18, because of the new opcodes. Run `python tools/protocol_version_check.py --update` and add the row to `docs/protocol_versions.md`. The game protocol stays.
- The migration is additive. No exceptions, Allman braces, tabs, `m_camelCase`, Doxygen on public members, copyright line.

## Decisions

- **Number of a worker.** The hub gives every worker process a new number when it logs in for the first time. It is never used again, so late messages of a crashed worker cannot be taken for those of its successor. The name in the database is for the login and for operators.
- **Same process or a new one?** Both sides draw a random 64 bit token at the start and send it with the login. A known token continues the channel. A new token from a worker name that is still connected or within its 30 seconds ends the old worker at once.
- **Events** go to a link once if its other side has a subscriber. Each side sends the list of its subscriptions after the login, before anything else. Only services publish, so workers forward no events to each other.
- **Broken links are noticed.** Each side confirms at least every second when something arrived and sends a sign of life after five quiet seconds. After 15 seconds without anything the connection is closed and built again.
- **Links between workers.** The hub tells both sides address, port and a random secret per pair. The worker with the higher number connects. Both prove the secret with the functions of `node_ticket.h`. A message to a worker without a link is dropped with a log line, a
  request to it is completed with nothing.
- **No encryption**, as between realm and node. The ports belong into an internal network, which the documentation says.
- **Writes first.** Today "saved" means queued, because the next reader uses the same queue. Another process has queues of its own. So `ReleaseCharacter` and `CloseSession` are sent when the queue of the character or the account has been worked off. This takes effect in
  production at once.

## Review Focus

- The connection breaks after a message was delivered and before it was confirmed: it is not delivered twice. (Tasks 1, 3)
- A worker is stopped and started again within a few seconds under the same name: the new one is let in at once, answers for the old one do not reach it. (Task 3)
- Messages between workers overtake those of the hub: health of a group member before the group roster, a whisper for a character that has just left, a followed character that arrives before the order to follow. Nothing is shown wrongly, nothing crashes. (Task 5)
- An answer to a request whose worker is gone: dropped without an error, the service goes on. (Task 2)
- The database hangs while a character logs out: its next login waits its 15 seconds and fails with a message, and a later one succeeds. (Task 4)

## Files

- Change `src/realm_server/messaging/endpoint.h`, `message_bus.h/.cpp`. Create there `bus_route.h`, `message_channel.h/.cpp`, `link_session.h/.cpp`, `hub_server.h/.cpp`, `hub_connector.h/.cpp`, `peer_links.h/.cpp`.
- Change `src/shared/auth_protocol/auth_protocol.h` (`realm_link_packet`, version), `docs/protocol_versions.md`, `database.h`, `mysql_database.*`, `web_client.cpp` (`/create-worker`), `sessions/character_claims.*`, `sessions/player_manager.*`,
  `services/operations/operations_service.*`, every file that names `LocalWorker` except `endpoint.h` and `program.cpp`.
- Create `data/realm/updates/20261225_1_worker.sql`, change `data/realm/realm_db_schema_full.sql`.
- Tests in `src/tests/realm_server_tests/`: extend `test_message_bus.cpp`, `test_character_claims.cpp`, `test_operations_service.cpp`; create `test_message_channel.cpp`, `test_realm_links.cpp`, `linked_bus_fixture.h`, `test_two_workers.cpp`.

---

### Task 1: The channel

**Interfaces (produces), in `message_channel.h`:**

```cpp
/// Numbers the messages to another process and keeps them until it confirmed them. Knows no connection.
class MessageChannel final : public NonCopyable
{
public:
	static constexpr GameTime HoldTime = constants::OneSecond * 30;
	static constexpr size_t MaxHeldBytes = 64 * 1024 * 1024;

	/// Takes a message. @returns its number, starting at 1.
	uint64 Add(std::vector<char> payload);
	/// The other side has everything up to this number. @returns false if that was never sent.
	[[nodiscard]] bool Confirm(uint64 number);
	/// A message arrived. @returns whether it is to be delivered: false if it was already. nullopt if one before it is missing.
	[[nodiscard]] std::optional<bool> Receive(uint64 number);
	[[nodiscard]] uint64 GetLastReceived() const;
	/// Calls for everything that is not confirmed, in order. For a new connection.
	void ForEachHeld(const std::function<void(uint64 number, const std::vector<char>& payload)>& callback) const;
	void OnDisconnected(GameTime now);
	void OnConnected();
	/// Disconnected for too long, or too much is held.
	[[nodiscard]] bool IsLost(GameTime now) const;
};
```

- [ ] **Step 1: Failing tests** `[message_channel]`: numbers rise from 1; `Confirm(2)` of three leaves the third; `Confirm` of a number never sent and one below the last confirmed: false for the first, true and without effect for the second; `Receive` 1, 2, 2 gives true,
  true, false; 1 then 3 gives nullopt; two channels joined by the test, connection cut at every position of ten messages in turn (before delivery, after delivery, after confirmation): each is delivered exactly once and in order; not lost after 29,999 ms, lost after 30,000 ms,
  not lost while connected however long; lost as soon as more than 64 MiB are held.
- [ ] **Step 2:** `bash t.sh "[message_channel]"` fails to compile. **Step 3:** implement. **Step 4:** green.
- [ ] **Step 5: Commit** `feat: a channel that keeps messages until they are confirmed`.

### Task 2: The bus sends to other processes

**Interfaces (produces):**

```cpp
enum class MessageKind : uint8 { Order, Request, Answer, NoAnswer, Event };                     // bus_route.h
struct RemoteMessage                                                                            // Write/Read like every message
{
	MessageKind kind; Endpoint sender; Endpoint receiver; MessageId id; uint64 request; std::vector<char> payload;
};
class IBusRoute { public: virtual ~IBusRoute() = default; virtual void Send(const RemoteMessage& message) = 0; };

// Endpoint: void Write(io::Writer&) const; [[nodiscard]] static std::optional<Endpoint> Read(io::Reader&);

explicit MessageBus(Post post, std::function<GameTime()> now, bool writesPackets, WorkerId worker = LocalWorker);
[[nodiscard]] Endpoint GetWorker() const;                                                       // the worker of this process
[[nodiscard]] std::vector<WorkerId> GetWorkers() const;                                         // it, if it is one, and all with a route
void SetHub();                                                                                  // this process has no worker
void AddWorkerRoute(WorkerId worker, IBusRoute& route);
void SetHubRoute(IBusRoute& route);                                                             // everything for services and REST
void RemoveWorkerRoute(WorkerId worker);                                                        // open requests to it end with nothing
void RemoveHubRoute();
void SetRemoteSubscriptions(WorkerId worker, std::set<MessageId> events);
[[nodiscard]] std::set<MessageId> GetSubscriptions() const;
void Receive(const RemoteMessage& message);                                                     // from a link; delivered through the loop
```

`AddHandler` and `OpenRequest` store a function that reads the message or the answer, next to the handler. Whether a receiver is remote is decided when sending; without routes that is one comparison. An answer goes back by the route of the sender at that time. A message that
cannot be read is logged and dropped, for a request `NoAnswer` goes back. `Receive` takes `Order` and `Request` for own endpoints only, never passes them on.

`OperationsService` asks every worker of `GetWorkers()` with `StopSessions` and goes on when all have answered or their time is up.

- [ ] **Step 1: Failing tests** `[message_bus]`, two and three buses joined by routes that the test empties: an order, a request with its answer in both directions; no handler on the other side: completed with nothing, at once; unreadable request: the same; route removed while
  a request is open: completed with nothing exactly once, the late answer is ignored; answer after the route of the asker is gone: nothing happens; an event reaches the local subscriber once and a link once, and not a link without a subscription; order of a mix of
  orders, requests and events to several endpoints of one process is kept; `Stop` with open remote requests calls nobody; `RemoteMessage` with an unknown kind or endpoint is refused; without a route for the receiver an order is logged and a request completed with nothing.
  `[operations_service]`: two workers, both answer, one answers, none answers.
- [ ] **Step 2:** red. **Step 3:** implement; replace `LocalWorker` by `bus.GetWorker()` everywhere but in `endpoint.h` and `program.cpp`. `test_realm_service_boundaries.py` gets a case that finds `LocalWorker` anywhere else. **Step 4:** all realm tests green.
- [ ] **Step 5: Commit** `feat: the message bus reaches other processes`.

### Task 3: Hub and worker connect

**Interfaces (produces):**

```cpp
namespace realm_link_packet { enum Type { LogonChallenge, LogonProof, Resume, Message, Confirm, Peers, PeerHello, PeerProof }; }   // both directions

class HubServer final : public NonCopyable
{
public:
	HubServer(asio::io_service& io, TimerQueue& timers, MessageBus& bus, AsyncDatabase& database, uint16 port, const asio::ip::address& bindAddress);
	signal<void(WorkerId worker, const String& name)> workerJoined;                             // for the first time, not after an interruption
	signal<void(WorkerId worker)> workerLost;                                                   // once, after its route was removed
	void Stop();
};
class HubConnector final                                                                        // on the worker
{
public:
	void Login(const String& address, uint16 port, const String& name, const String& passwordHash, const String& publicPeerAddress, uint16 peerPort);
	signal<void(WorkerId self)> ready;                                                          // the first login succeeded
	signal<void()> hubLost;                                                                     // after 30 seconds, or a hub with a new token answered
	void Stop();
};
```

`Resume` carries the token of the sender, the token it knows of the receiver, the last number it received and its subscriptions; the hub adds the number of the worker. `Message` carries the number and a `RemoteMessage`. `LinkSession` is what both sides share after the login: sending,
confirming, signs of life, repeating. Protocol versions are compared in the login as in `World::OnLogonChallenge`. Reconnecting every second.

Table `worker`: `id` (key, auto increment), `name` (unique), `s`, `v`, as `world` has them. `IDatabase::GetWorkerAuthData(std::string name)` and `CreateWorker(name, s, v)`. `POST /create-worker` with `id` and `password`, answers as `/create-world`.

- [ ] **Step 1: Failing tests** `[realm_links]` with real sockets on the loopback address, port 0 and a database mock; time limits are driven by a clock of the test: login with the right, a wrong and an unknown name; another protocol version is refused with a log line that
  names both; two workers get different numbers; 1,000 orders in each direction while the test cuts the connection several times: each arrives once and in order; hub gone for 29 s: nobody is lost, 30 s: `hubLost` and `workerLost` once each; a silent connection is closed after
  15 s; the same name with a new token: `workerLost` for the old number first, then `workerJoined` with a new one; the same name and token twice at once: the older connection goes; a `Message` before the login closes the connection; `Stop` lets the loop run dry.
- [ ] **Step 2:** red. **Step 3:** implement, with migration, REST path, protocol version and documentation. **Step 4:** green, `protocol_version_check.py` green, migration applied to an existing and to an empty database.
- [ ] **Step 5:** throughput of one link in Release on this machine, written down in the ledger: orders of the size of `GroupMemberStats`, messages per second and processor time of each side. Below 100,000 per second the sending is changed so that one write takes everything
  that was sent during one turn of the loop.
- [ ] **Step 6: Commit** `feat: workers log in at the hub`.

### Task 4: Written before it is given away

**Interfaces (produces):**

```cpp
using AfterWrites = std::function<void(uint64 key, std::function<void()> done)>;                 // done when everything queued so far for the key is written
explicit CharacterClaims(MessageBus& bus, AfterWrites afterWrites);
// PlayerManager takes AfterWrites as well, for CloseSession with the id of the account
```

In `program.cpp` it is an empty request with the key in the `DatabasePool`, which the narrow databases share. Without the pool (stopped) `done` is not called; the bus is stopped then as well.

- [ ] **Step 1: Failing tests** `[character_claims]`: `ReleaseCharacter` leaves only after `done`; a new claim of the same character on the same worker before `done` waits for it and is granted after; the node is lost and the session ends at the same time: one release;
  claims that were refused are released at once, since nothing was written. For the session: `CloseSession` only after `done`, once.
- [ ] **Step 2:** red. **Step 3:** implement. Before that, look at every write of a session at its end (action bar, pets, tutorial, order of the character list) and check that it is queued before `EndUse` or `CloseSession`, with the key that is waited for; the result goes into the
  ledger. **Step 4:** green.
- [ ] **Step 5:** E2E `node_quick_relogin`, `relog_in_dungeon`, `duplicate_login`, `transfer_keeps_character`, `crash_keeps_progress`: green. `shutdown_check.py`: all pass.
- [ ] **Step 6: Commit** `feat: a character is given back when its data is written`.

### Task 5: Workers among each other

**Interfaces (produces):**

```cpp
class PeerLinks final : public NonCopyable                                                      // on every worker
{
public:
	PeerLinks(asio::io_service& io, TimerQueue& timers, MessageBus& bus, uint16 port, const asio::ip::address& bindAddress);
	void SetPeers(const std::vector<KnownPeer>& peers);                                         // replaces the list
	void Stop();
};
struct KnownPeer { WorkerId worker; String address; uint16 port; game::NodeKey secret; };
signal<void(const std::vector<KnownPeer>&)> HubConnector::peersChanged;                         // packet Peers, whenever a worker joins or is lost
```

`linked_bus_fixture.h`: a hub bus with all services and two worker buses with the parts of a worker that need no socket (`GroupSessions`, `GuildSessions`, `ChannelSessions`, `FollowLinks`, `CharacterClaims`, `SendWhisper`). The test decides which way delivers next.

- [ ] **Step 1: Failing tests** `[realm_links]`: three workers are all connected with each other; a wrong secret is refused; a cut link comes back, messages meanwhile are dropped and requests completed with nothing; a peer that vanishes from the list is disconnected.
  `[two_workers]`, on the fixture, each with the ways in both orders: whisper between workers, also to a character that logs out meanwhile; a group over two workers: roster, health, chat, ping, a member leaves; guild chat and positions with one worker that does not answer; one
  channel room over two workers, the text comes once per worker; a character logs in on worker B while worker A still has it: granted after the release of A, and old news of A change nothing on B; following and summoning over workers.
- [ ] **Step 2:** red. **Step 3:** implement. Handlers that show something wrong for one of the orders are corrected here, each with its test. **Step 4:** green.
- [ ] **Step 5: Commit** `feat: workers talk to each other`.

### Task 6: Check, documentation, landing

- [ ] **Step 1:** `docs/realm-services.md` (what the bus promises between processes, links, writes first), `docs/realm_server_api.md` (`/create-worker`), CLAUDE.md "Server Threading" (saved means written), wiki only after 3c.
- [ ] **Step 2:** all realm, auth and network tests, mutation check of `MessageChannel`, `MessageBus`, `LinkSession` and `CharacterClaims`, one independent review, one fix pass.
- [ ] **Step 3:** the E2E scenarios of 2f. Load with 10,000 clients on a quiet machine, develop as base, alternating, three and two runs.
- [ ] **Step 4:** merge the current `develop` into the branch, fast gate once on the final commit, ask the user for the merge.

## Execution

As agreed for the plans of step 2: inline in `H:/mmo-realm-services` on `feature/realm-hub`, with a ledger, one independent review at the end, and a report in German.
