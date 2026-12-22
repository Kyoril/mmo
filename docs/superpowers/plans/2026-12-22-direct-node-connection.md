# Direct Node Connection Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Clients exchange world packets directly with the world node, switchable per node, with the realm route as the default.

**Architecture:** The realm hands a character with a one-time ticket to the node; the node keeps it *prepared* until the client has
proven on its own connection that it holds the ticket key. Client and test bot share one class, `game::PlayerConnector`, which owns
the second connection and picks the route per opcode. Without a public address a node works through the realm as before.

**Tech Stack:** C++17, asio, OpenSSL (HMAC, RAND), Catch2 v2, Lua E2E scenarios.

**Spec:** `docs/superpowers/specs/2026-12-22-direct-node-connection-design.md`

## Global Constraints

- Realm and world stay single-threaded. New realm code addresses other players by character id, never by a stored `Player*`.
- No exceptions. Allman braces, tabs, copyright header, Doxygen on public members. UI strings in all four locales (German: Ihr/Euch).
- Ticket 10 s, one use. Client gives up 10 s after a node connection is gone without a reaction.
- Before the proof: 1 KB, 10 s, 256 connections, 16 per address. After: 64 KB per packet, 200/s with bursts of 600, 8 MB backlog.
- Keepalive 30 s on both connections; node closes after 90 s of silence.
- Ticket key `HMAC-SHA256(session key, "mmo node ticket" | ticket id | character id)`; constant-time compare; OpenSSL randomness.
- Config `playerServer.port` 8140, `playerServer.publicAddress` empty, `playerServer.publicPort` = port. Empty address: no port is opened.
- Auth protocol 14 -> 15, game protocol 49 -> 50, once, in the task that first changes the wire.
- Never push. Do not touch `mmo-bugloop*`, `mmo-nightly` or other worktrees.

## Review Focus

1. The client cannot reach the node's port: character selection with a message, never an endless loading screen (Task 7, `node_unreachable.lua`).
2. Alt-F4 or a crash in the window between `EnterNode` and the proof, then an immediate login: works within 15 s (Task 7, `node_quick_relogin.lua`).
3. A client without GM rights sends `Cheat...` straight to the node: nothing happens (Tasks 1 and 5).
4. A held-back `GroupList` or chat line is neither lost nor processed twice when entering is interrupted by a second `EnterNode` (Task 4).
5. A player on a slow line receives a large spawn burst: not mistaken for a stalled client (Task 3, backlog test just below 8 MB).

---

### Task 1: Opcode table

**Files:** Create `src/shared/game_protocol/client_opcodes.{h,cpp}`; Test `src/tests/game_protocol_tests/test_client_opcodes.cpp`

**Interfaces — Produces:**
```cpp
namespace mmo::game
{
	enum class PacketTarget : uint8 { Realm, Node, Both };
	struct ClientOpcodeInfo { const char* name; PacketTarget target; uint8 minGmLevel; };
	/// nullptr for an unknown opcode.
	const ClientOpcodeInfo* GetClientOpcodeInfo(uint16 opCode);
	bool IsNodeOpcode(uint16 opCode);   // Node or Both
	/// True if a client with this GM level may send the opcode to a node.
	bool IsAllowedFromClient(uint16 opCode, uint8 gmLevel);
}
```

- [ ] Test: every value below `Count_` has an entry whose name matches the enumerator in `game_protocol.h` (the test parses the header, path through a compile definition).
- [ ] Test: every name starting with `Cheat` or `Gm` has `minGmLevel >= 1`; `CheatCheckLineOfSight` is 1; the level-1 and level-2 lists equal those in `Player::OnProxyPacket`.
- [ ] Test: `CheatGodmode`, `CheatInvisible`, `CheatGhost`, `ChatMessage`, `EnterWorld` are `Realm`; `AreaTriggerLeft`, `MoveHeartBeat`, `CastSpell` are `Node`; the node set equals the realm's 134 proxied opcodes plus `AreaTriggerLeft`, minus the opcodes the realm stores itself.
- [ ] Run, expect a compile failure; implement; run `game_protocol_tests`, expect PASS; commit.

### Task 2: Ticket and proof

**Files:** Create `src/shared/game_protocol/node_ticket.{h,cpp}`; Test `src/tests/game_protocol_tests/test_node_ticket.cpp`

**Interfaces — Produces:**
```cpp
namespace mmo::game
{
	using NodeKey = std::array<uint8, 32>;
	using NodeNonce = std::array<uint8, 32>;
	NodeKey DeriveTicketKey(const BigNumber& sessionKey, uint64 ticketId, uint64 characterId);
	NodeKey ComputeClientProof(const NodeKey& ticketKey, const NodeNonce& nodeNonce, const NodeNonce& clientNonce);
	NodeKey ComputeNodeProof(const NodeKey& ticketKey, const NodeNonce& nodeNonce, const NodeNonce& clientNonce);
	NodeKey DeriveCipherKey(const NodeKey& ticketKey, const NodeNonce& nodeNonce, const NodeNonce& clientNonce);
	bool ConstantTimeEquals(const NodeKey& a, const NodeKey& b);
	/// False if OpenSSL has no randomness; the caller must then refuse the connection.
	bool GenerateNonce(NodeNonce& out);
	bool GenerateTicketId(uint64& out);   // never 0
}
```

- [ ] Test: fixed vectors computed independently with Python `hmac` (session key serialized as `BigNumber::asByteArray`, ids little endian); all four derived values differ; changing any one input changes the result; two nonces differ.
- [ ] RED, implement, GREEN, commit.

### Task 3: Connection limits and hard close

**Files:** Modify `src/shared/game_protocol/game_connection.h`; Test `src/tests/game_protocol_tests/test_game_connection.cpp`

**Interfaces — Produces** (on `EncryptedConnection`): `void Abort()` (closes at once, listener hears `connectionLost` once);
`void SetMaxPacketSize(uint32)` (larger announced size is malformed, decided from the header alone); `size_t GetPendingSendSize() const`
(sending + queued).

- [ ] Test: `Abort()` during an unfinished write to a peer that does not read ends in exactly one `connectionLost` within 1 s, `close()` does not.
- [ ] Test: with a limit of 1024 a header announcing 1025 bytes is malformed without the body having arrived; 1024 passes.
- [ ] Test: `GetPendingSendSize()` grows with a peer that does not read and returns to 0 once it does.
- [ ] RED, implement, GREEN, commit.

### Task 4: `PlayerConnector`, the client side of both connections

**Files:** Create `src/shared/game_protocol/enter_node.{h,cpp}`, `src/shared/game_protocol/player_connector.{h,cpp}`; Modify `game_protocol.h`
(client: `NodeConnectionLost`, `KeepAlive`, `NodeProof`; server: `EnterNode`, `NodeChallenge`, `NodeProof`, `NodeFarewell`; all appended;
version 50); Test `src/tests/game_protocol_tests/test_player_connector.cpp`

**Interfaces — Produces:**
```cpp
struct EnterNodeData { bool direct; String address; uint16 port; uint64 ticketId; uint64 characterId; };  // << and >>
class PlayerConnector : public Connector
{
public:
	/// Hides the base version: node opcodes go to the node on a direct route, are dropped while entering, all else to the realm.
	template<class F> void sendSinglePacket(F generator);
	bool IsDirect() const;
	/// Test aid: delays what arrives on one of the two connections.
	void SetArtificialDelay(uint32 realmMs, uint32 nodeMs);
protected:
	PacketParseResult ReceiveFromRealm(IncomingPacket&);     // holds back or forwards to HandlePlayerPacket
	virtual PacketParseResult HandlePlayerPacket(IncomingPacket&) = 0;
	virtual bool HasOwnCharacter() const = 0;                // ends the holding back
	void StartSession(const BigNumber& sessionKey);
	void ResetNodeLink();
};
```
Wire: `NodeChallenge` = node nonce. Client `NodeProof` = ticket id, client nonce, proof. Server `NodeProof` = proof; from there on both sides are encrypted.

- [ ] Tests with a real local socket playing the node: handshake success; wrong node proof closes and sends `NodeConnectionLost`; refused port sends `NodeConnectionLost`.
- [ ] Tests for order: realm packets after a direct `EnterNode` are held and replayed once, in order, after the own character appears; `EnterWorldFailed`, `KickReason` and `EnterNode` pass; a second `EnterNode` keeps the held packets; proxied `EnterNode` holds nothing.
- [ ] Tests for leaving: `NewWorld`, `LogoutResponse`, `EnterWorldFailed`, `KickReason` each end the node link and later node packets are discarded; `NodeFarewell` followed by the close sends no `NodeConnectionLost`; no reaction for 10 s closes the realm connection.
- [ ] Test: keepalive on both connections (interval injectable).
- [ ] RED, implement, GREEN, `protocol_version_check.py --update`, commit.

### Task 5: The node's player server

**Files:** Create `src/world_server/player_server.{h,cpp}` (acceptor, limits), `src/world_server/client_session.{h,cpp}` (one connection),
`src/world_server/prepared_characters.{h,cpp}` (tickets, buffered orders), `src/world_server/packet_budget.h`; Create
`src/tests/world_server_tests/`; Modify `src/world_server/configuration.{h,cpp}`, `docker/world_server/*`

**Interfaces — Produces:**
```cpp
struct NodeTicket { uint64 id; game::NodeKey key; };
class PreparedCharacters   // clock is passed in
{
	void Add(uint64 characterGuid, const NodeTicket&, const InstanceId&, std::function<void()> spawn, GameTime now);
	bool Defer(uint64 characterGuid, std::function<void()> order);       // false if not prepared
	std::optional<uint64> FindByTicket(uint64 ticketId, GameTime now) const;
	bool Redeem(uint64 characterGuid);      // runs spawn, then the deferred orders in sequence
	bool Remove(uint64 characterGuid);
	std::vector<uint64> TakeExpired(GameTime now);
	bool HasInstance(const InstanceId&) const;
};
class IPlayerServerHost { /* FindTicketKey, OnProven, OnPacket, OnLost(guid, LeaveCause), GetGmLevel */ };
class PlayerServer { Start(port), Stop(), Send(guid, opcode, body, flush), Farewell(guid) };
```

- [ ] Tests `PreparedCharacters`: right, unknown, expired and twice-used ticket; deferred orders run after the spawn in sequence; removal leaves nothing behind.
- [ ] Tests `PacketBudget`: 600 at once pass, the 601st does not; 200/s for 10 s pass.
- [ ] Tests over local sockets: proof accepted and packets flow encrypted; wrong proof closes but the ticket still works afterwards; 17th connection of an address refused; silent connection closed after the limit; more than 1 KB before the proof closes; realm opcode, `CheatKill` at GM level 0 and `CheatGodmode` never reach the host; 10,000 random inputs and cut-off packets end connections only.
- [ ] Tests configuration: the three keys, their defaults and a file without the section.
- [ ] RED, implement, GREEN, commit.

### Task 6: Realm and node hand the character over

**Files:** Modify `auth_protocol.h` (version 15; realm->node `SetGmFlags`; node->realm `PlayerCharacterPrepared`; reason `ConnectionLost`),
`src/realm_server/world.{h,cpp}`, `src/realm_server/player.{h,cpp}`, `src/realm_server/join_callback_registry.*`,
`src/world_server/realm_connector.{h,cpp}`, `src/world_server/player.{h,cpp}`, `src/world_server/program.cpp`, `world_instance.*` (occupied while prepared)

- [ ] `PropagateMapList` also carries address and port; `PlayerCharacterJoin` also carries GM level and an optional ticket. The node splits `OnPlayerCharacterJoin` into *check and prepare* and `SpawnCharacter`.
- [ ] Realm: pure class `EntryPhase` (`None, Joining, Prepared, InWorld, Leaving`) decides what a logout, a lost connection, a summon or a node report does in each phase; its table is tested first, including every row of the spec's table of broken connections.
- [ ] Realm on `Prepared`: store the dungeon binding, `LoginVerifyWorld` at login, `EnterNode`. Proxied: `EnterNode` right before the join request, so it precedes every forwarded node packet.
- [ ] `ConnectionLost` leads to character selection without queue (new `player_login_response::ConnectionLost`); `Disconnect` ends the login as before.
- [ ] Node: `SendProxyPacket` goes to the `ClientSession` if there is one, else to the realm. GM levels are checked in `HandleProxyPacket` for both routes. Pets, group, loot, guild and GM flags use `PreparedCharacters::Defer`.
- [ ] Ownership is taken at the join and released by the node's report only, as in project 1.
- [ ] `realm_server_tests` and `world_server_tests` green, `protocol_version_check.py --update`, commit.

### Task 7: Bot, client and end-to-end tests

**Files:** Modify `src/shared/bot_core/bot_realm_connector.*`, `src/mmo_client/net/realm_connector.*`, `src/mmo_client/game_states/world_state.cpp`,
`src/mmo_client/game_states/login_state.cpp`, four `Localization.txt`, `src/e2e_client/scenario_engine.cpp`, `tools/e2e/e2e_up.ps1`, `e2e_run.ps1`; Create scenarios

- [ ] Both connectors derive from `PlayerConnector`. The bot's unflushed `CastSpell` goes through `sendSinglePacket` as well.
- [ ] Client: `OnNewWorld` works without `TransferPending` (shared `LeaveCurrentWorld(mapId)`); new failure text for a lost connection.
- [ ] Stack: nodes run direct; header `-- e2e-stack: proxied` for the realm route; in the `shards` stack node 1 is direct and node 2 proxied. `-RealmDelay` / `-NodeDelay` pass the artificial delay to the bots.
- [ ] Scenarios: `node_gm_command_refused`, `node_connection_cut`, `node_cut_during_transfer`, `node_unreachable`, `node_quick_relogin`, `node_logout_while_entering`, `node_group_enters_dungeon`, `node_idle_player_stays`, `node_change_of_route`, and proxied copies for login, map change, combat, trade and GM commands.
- [ ] Whole suite green direct, with `-RealmDelay 300` and with `-NodeDelay 300`; commit.

### Task 8: Operation and proof

- [ ] `/shards` and the GM list show `direct`; `compose.yml` passes the three variables, port commented; `world-shards.md`, `protocol_versions.md`, `bruno` updated.
- [ ] `shutdown_check.py` covers the open player port; `bot_swarm` CPU of realm and node before and after, numbers into the docs.
- [ ] Full gate green; independent review of the branch; one fix pass; then ask for the merge.
