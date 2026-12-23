# Seamless Shard Change Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A character changes between two shards of the same map without a loading screen.

**Architecture:** The client gets a second, waiting connection to the target node while it still plays on the old one. The realm
drives the change with a small state machine and hands the character's final state from node to node in memory. The client keeps
its own character and exchanges only what surrounds it.

**Tech Stack:** C++20, asio, Catch2 v2, Lua (UI and E2E scenarios), D3D11 client.

**Spec:** [2026-12-22-seamless-shard-change-design.md](../specs/2026-12-22-seamless-shard-change-design.md)

## Global Constraints

- Auth protocol 15 -> 16, game protocol 50 -> 51, then `python tools/protocol_version_check.py --update` and `docs/protocol_versions.md`.
- Reservation 30 s; next attempt after 30 s at the earliest; after 3 failures in a row 5 min; brake 3 changes in 30 min, counted on arrival.
- Client: loading screen if nothing arrived 2 s after `SwitchNode`; units match with the same entry, closer than 0.5 m, both standing still; fade 0.5 s.
- No database change. Never wait for the database.
- Realm code addresses other players by character id, never by a stored `Player*`.
- UI strings in all four locales. Allman braces, tabs, Doxygen on public members, copyright header.
- Realm and world servers stay single threaded.

## Review Focus

1. The character walks off a ledge exactly during the gap: it lands on the new node with the damage of the whole fall, and is not kicked. (Task 4)
2. The same guid means different creatures on the two nodes: a creature of the new shard never inherits name, target, aura or position of the old one. (Task 8)
3. The player presses a spell, loots or moves an item in the gap: nothing stays locked, and the action works again after arrival. (Task 7)
4. Group is left, or disbanded, between "may go" and arrival: exactly one server owns the character afterwards, and no waiting connection or held place remains. (Task 5)
5. A second change starts while units of the first are still fading: no crash, no unit left behind. (Task 8)

---

### Task 1: Protocol

**Files:** Modify `src/shared/auth_protocol/auth_protocol.h`, `src/shared/game_protocol/game_protocol.h`, `client_opcodes.cpp`, `src/shared/game/subsystem.h`,
`docs/protocol_versions.md`. Create `src/shared/game_server/character_transit.{h,cpp}`. Test `src/tests/game_server_tests/test_character_transit.cpp`, existing opcode table tests.

**Produces:**
- `auth::realm_world_packet`: `ReserveCharacter` (uint64 guid, InstanceId, uint8 gmLevel, uint64 ticketId, key), `CancelReservation` (guid, ticketId),
  `HandOverCharacter` (guid, ticketId, uint32 validForMs). `MoveToShard` gains uint8 `auth::shard_move_mode` (`LoadingScreen`, `Seamless`, `SeamlessNow`).
- `auth::world_realm_packet`: `ShardMoveReady` (guid, InstanceId target), `ShardMoveRefused` (guid), `ReservationStatus` (guid, ticketId, uint8 `auth::reservation_status`:
  `Reserved`, `Refused`, `ClientWaiting`, `Lost`), `HandOverGivenUp` (guid, ticketId), `CharacterTransit` (guid, uint32 ordersSeen, CharacterTransit).
- `auth::world_left_reason::ShardChange`.
- `PlayerCharacterJoin`: the uint8 hasTicket becomes `auth::join_mode` (`Proxied`, `Ticket`, `Adopt`); `Adopt` is followed by uint64 ticketId and `CharacterTransit`.
- `struct CharacterTransit { MovementInfo movement; uint8 standState; float vigor; }` with stream operators.
- `game::realm_client_packet`: `PrepareNode` (EnterNodeData), `CancelNode` (uint64 ticketId), `SwitchNode` (uint64 ticketId), `ShardArrived` (empty: every object in sight has been sent).
- `game::client_realm_packet::ShardArrival` (MovementInfo), target node, player level.
- `game::subsystem::SeamlessShards`, "SEAMLESS_SHARDS", owner realm.

- [ ] Test: a transit with walking flags, sitting and Vigor 0.37 survives writing and reading; a truncated one fails to read. See it fail.
- [ ] Implement, bump, update the protocol check, record both versions. Run game_server_tests, game_protocol_tests. Commit.

### Task 2: Client's waiting connection

**Files:** `src/shared/game_protocol/player_connector.{h,cpp}`; test `src/tests/game_protocol_tests/test_player_connector.cpp` (real local socket, as there).

**Produces:** `[[nodiscard]] bool IsWaitingNodeConnected() const`; `[[nodiscard]] bool IsSwitchingNode() const`; `protected: virtual void OnNodeSwitched()` (the old node is
gone, own character not taken over yet; `HasOwnCharacter()` must return false from then until it is); stored packets remember the link they came from.

- [ ] Tests, each seen failing first:
  - `PrepareNode` opens a second link; both nodes stay connected; packets with node opcodes still go to the old node.
  - `SwitchNode` promotes: old link closed, `OnNodeSwitched` called once, node opcodes dropped until `HasOwnCharacter()`, realm packets held until then and released in order.
  - First packet of the waiting node before `SwitchNode` promotes; what the old node sends later is discarded; the same with an artificial node delay.
  - Old link lost while one waits: `NodeConnectionLost` with the old ticket is sent, the waiting link stays; `NewWorld`, `KickReason`, `LogoutResponse`, `EnterWorldFailed` close both.
  - Waiting link lost before the switch: nothing is reported, old link unaffected. `CancelNode` closes only the link with that ticket. A second `PrepareNode` replaces the first.
  - `SwitchNode` without a waiting link: the client waits for the realm, does not crash.
  - Keepalives go to both links.
- [ ] Implement, run game_protocol_tests and bot_core_tests, commit.

### Task 3: The node's waiting clients

**Files:** Create `src/world_server/reserved_characters.{h,cpp}`. Modify `player_server.{h,cpp}`. Tests `src/tests/world_server_tests/test_reserved_characters.cpp`, `test_player_server.cpp`.

**Produces:**
- `class ReservedCharacters`: `static constexpr GameTime LifetimeMs = 30000`; `void Add(uint64 guid, const NodeTicket&, InstanceId, std::shared_ptr<void> hold, GameTime now)`
  (replaces); `std::optional<uint64> FindByTicket(uint64 ticketId, GameTime now) const`; `const NodeTicket* GetTicket(uint64 guid) const`; `bool Remove(uint64 guid, uint64 ticketId)`;
  `std::vector<std::pair<uint64,uint64>> TakeExpired(GameTime now)`. The builder may keep the type `instance->Reserve()` returns instead of `shared_ptr<void>`.
- `IPlayerServerHost::TicketInfo::isReservation`; `virtual void OnWaitingClientReady(uint64 guid, uint64 ticketId)`, `virtual void OnWaitingClientLost(uint64 guid, uint64 ticketId)`.
- `PlayerServer::Activate(uint64 guid, uint64 ticketId) -> bool`, `PlayerServer::DropWaiting(uint64 guid, uint64 ticketId)`.

- [ ] Tests: expired, replaced, wrong ticket; a waiting session does not disturb the playing session of the same character (both shards on one node); anything but a
  keepalive before `Activate` closes it and reports it lost; `Activate` makes `Send` reach it; `Activate` of an unknown ticket is false; `Farewell` of the old session leaves the waiting one.
- [ ] Implement, run world_server_tests, commit.

### Task 4: Leaving and arriving on the node

**Files:** `src/shared/game_server/shard_move_rules.h`, create `src/world_server/shard_arrival_check.h`, modify `player.{h,cpp}`, `player_mail_handlers.cpp`, `realm_connector.{h,cpp}`,
`game_player_s.{h,cpp}`. Tests `test_shard_move_rules.cpp`, `test_shard_arrival_check.cpp`, game_player tests for Vigor and sitting buffs.

**Produces:**
- `ShardMoveState` + `casting`, `airborne`, `escorting`, `mailAnswerPending`, `hasTimedSummon`.
- `bool IsArrivalPlausible(const Vector3& handedOver, const Vector3& reported, float speed, GameTime elapsedMs, bool falling)`: horizontal distance at most
  `speed * 1.35 * (elapsedMs + 1000) / 1000 + 0.5`; upwards the same limit; downwards unlimited only when falling.
- `Player::RequestShardMove(target, mode)`, `Player::HandOver(uint64 ticketId, GameTime validFor)`, `Player::SetArrival(const CharacterTransit&)`.
- `GamePlayerS::SetVigorOnSpawn(float)`.

- [ ] Tests for every rule and for the check (walking on, too far, up, off a ledge), seen failing, then implemented.
- [ ] Old node: when the character may go, `ShardMoveReady`; after `HandOverCharacter` look every 100 ms, switch as soon as it may go: save inventory, `SwitchNode`, remove, `CharacterData` (as today),
  `CharacterTransit`, `PlayerCharacterLeft(ShardChange)`. At the end of `validForMs` or on `CancelMoveToShard`: `HandOverGivenUp`. `SeamlessNow` answers `ShardMoveRefused` at once if it may not go.
- [ ] Node counts orders (`SetGmFlags`, `TeleportRequest`, `PlayerGroupChanged`, `PlayerGuildChanged`, `PlayerGroupLootMethodChanged`, `PetCreated`, `LocalChatMessage`, `BugReport`) it handled since `HandOverCharacter`.
- [ ] New node: `Adopt` without a connected reservation answers `PlayerCharacterJoinFailed`; otherwise activate, spawn with movement, stand state and Vigor of the transit, own object first, the rest nearest
  first with at most 4 objects per packet, `ShardArrived` last. Movement packets before `ShardArrival` are ignored. Implausible arrival: set back with the existing teleport in place.
- [ ] Build world_server, run world_server_tests and game_server_tests, commit.

### Task 5: The realm drives the change

**Files:** Create `src/realm_server/shard_change.{h,cpp}`, `character_order_journal.{h,cpp}`. Modify `shard_directory`, `shard_service`, `world_shard_link`, `world_entry`, `world`, `player`,
subsystem registration in `program.cpp`. Tests `test_shard_change.cpp`, `test_character_order_journal.cpp`, `test_shard_service.cpp`, `test_shard_directory.cpp`, `test_world_entry.cpp`.

**Produces:**
- `class ShardChange` (one per session, no I/O): phases `None, Reserving, ClientConnecting, HandingOver, Cancelling, Adopting`; methods `Begin(target, node, ticketId, now)`, `OnReservation(ticketId, status)`,
  `OnHandOverGivenUp(ticketId)`, `OnCharacterReleased()`, `OnArrived()`, `Cancel()`, `Update(now)`; each returns the action to take (`SendPrepareNode`, `OrderHandOver`, `DropReservation`, `Adopt`,
  `UseLoadingScreen`, `Failed`, `StartOver`, `Nothing`).
- `class CharacterOrderJournal`: `Begin(guid)`, `Record(guid, uint16 opCode, Buffer)`, `std::vector<Order> Take(guid, uint32 seen)`, `End(guid)`.
- `ShardService::OnMoveFailed(guid)`, `OnMoveGivenUp(guid)`, `AdoptMove(guid, shard, locale) -> bool`; `MoveRetryTime = 30 s`, `MovePauseTime = 5 min`, `MaxMoveFailures = 3`.
- `WorldEntry::LeftAction::ChangeShard`, `FailureAction::ShowLoadingScreen`.

- [ ] Tests: one per line of the failure table; expired, replaced and cancelled reservation; cancel during `HandingOver` waits for the old node's answer, and a character released meanwhile still goes on; logout
  in every phase; retry after 30 s and the 5 min pause; the brake counts in `OnEntered` only; journal replays exactly what the old node has not seen, in order.
- [ ] Wire `Player`: direct source and target, same map, subsystem on, else today's way. `shardgoto` uses `SeamlessNow` and falls back to the loading screen on `ShardMoveRefused`. After a refused adoption:
  `TransferPending` + `NewWorld` with the handed-over position.
- [ ] Build realm_server, run realm_server_tests, commit.

### Task 6: Test bot and scenarios

**Files:** `src/shared/bot_core/bot_realm_connector.{h,cpp}`, `src/e2e_client/scenario_engine.cpp`, `e2e/README.md`; scenarios `e2e/scenarios/seamless_*.lua`.

**Produces (Lua):** `GetShardChanges()` (seamless changes since the start), `GetLoadingScreens()`, `LastShardChangeMs()`, `CutWaitingNode()`, `SetWaitingNodeUnreachable(bool)`, `OnNextSwitch(action)` with `"logout"`, `"disconnect"`, `"leave_group"`.

- [ ] Bot: on `OnNodeSwitched` forget all objects, keep position and movement; on the own character send `ShardArrival` and walk on.
- [ ] Scenarios, each run against the unchanged behaviour first where that is possible: `seamless_group_join` (walking; items, money, quests, buffs, cooldowns, pet, Vigor, sitting),
  `seamless_waits_for_fight`, `seamless_mail`, `seamless_unreachable`, `seamless_waiting_cut`, `seamless_logout`, `seamless_disconnect`, `seamless_leave_group`, `seamless_two_members`,
  `seamless_same_node`, `seamless_off_shows_loading_screen`, `seamless_shardgoto`, `seamless_ledge`. Loss of a node before and after the switch is covered by unit tests of Task 5 and one manual run.
- [ ] Commit.

### Task 7: The client keeps its character

**Files:** `src/shared/game/field_map.h`, `src/shared/game_client/{game_object_c,game_unit_c,game_player_c}.{h,cpp}`, `src/mmo_client/net/realm_connector.{h,cpp}`,
`src/mmo_client/game_states/world_state.{h,cpp}`, `player_controller.{h,cpp}`, `data/client/Interface/GameUI`. Test `src/tests/game_tests/test_field_map.cpp` (or the suite that has the field map).

**Produces:** `FieldMap::DeserializeCompleteAsChanges(io::Reader&)` (marks exactly the fields that differ); `GameObjectC::TakeOver(io::Reader&)`; `RealmConnector::OnNodeSwitched` -> signal `nodeSwitched`;
Lua event `PLAYER_CHANGED_SHARD`.

- [ ] Tests for `DeserializeCompleteAsChanges`, seen failing.
- [ ] Gap: no jump, no glider; dropped requests count as failed (cast bar, item locks, loot, quest and mail requests); after 2 s the loading screen.
- [ ] Arrival: take over fields, keep position, movement, animation; auras without effects; items replaced; target cleared unless self; NPC, mailbox and loot windows closed; `ShardArrival` sent.
- [ ] Windows that refresh on `PLAYER_ENTER_WORLD` and show data that may have changed also react to `PLAYER_CHANGED_SHARD`. Check with `ui_test`. Commit (submodule first).

### Task 8: The client exchanges the surroundings

**Files:** Create `src/shared/game_client/shard_crossfade.{h,cpp}` (keeps the old units and objects, matches, fades) and `shard_match.h` (pure matching). Modify `object_mgr`, `game_unit_c`,
`game_world_object_c_base`, `player_connector` (pacing), `world_state.cpp`. Test `test_shard_match.cpp`, `test_player_connector.cpp`.

**Produces:** `struct ShardStandIn { uint32 entry; ObjectTypeId type; Vector3 position; bool isMoving; }`; `std::optional<size_t> FindStandIn(const ShardStandIn&, const std::vector<ShardStandIn>&)` (nearest within
0.5 m); `PlayerConnector::SetPacing(bool)` and `ProcessPacedPackets(std::chrono::microseconds budget)` (node packets keep their order).

- [ ] Tests: matching (entry, distance, moving, nearest wins, players never match); paced packets keep their order, and pacing survives a second switch.
- [ ] Old units: not clickable, targetable or collidable; removed when their stand-in shows its model, faded out otherwise after `ShardArrived`. New ones without a stand-in fade in. 4 ms per frame for creation.
- [ ] Commit.

### Task 9: Proof and documents

- [ ] Whole E2E suite on several stacks, without delay and with 300 ms on either connection.
- [ ] Measure switch to arrival with 50 ms on both (30 changes): median under 250 ms, maximum under 1 s.
- [ ] Real client in Haven, by day, with 30 bots: recording of a change while walking; longest frame of the change under 50 ms.
- [ ] `docs/world-shards.md`, `docs/realm_server_api.md` (subsystem), `e2e/README.md`, CLAUDE.md feature line. Commit.
