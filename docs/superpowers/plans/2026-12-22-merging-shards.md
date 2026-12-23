# Merging Shards and Retiring Nodes Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** The realm empties a shard or a whole node in an orderly way, and a crash costs a character at most a minute.

**Architecture:** `ShardService` gets closings: a deadline per shard plus a reserved target for everybody inside, kept complete by
one idempotent pass after every change. A closing is a third origin of a `Move`. The node gets a forced variant of the
seamless hand over. The client only shows a countdown and says "switch".

**Tech Stack:** C++20, asio, Catch2 v2, Lua (UI and E2E), PowerShell (stack).

**Spec:** [design](../specs/2026-12-22-merging-shards-design.md)

## Global Constraints

- Characters are addressed by guid, never by a stored `Player*`. No packet order between realm and node connection.
- Defaults: `autoMerge` on, `mergeAfterSeconds` 600, `closeCountdownSeconds` 600, `characterSaveSeconds` 60.
- Fill limit of an automatic merge 80 % of the soft limit, by hand 100 %. At most 10 forced moves per second and target.
- No entry into a closing shard in its last 2 minutes. Forced wait 30 s, close in any case 2 minutes after zero.
- An unconfirmed mail or pet is never cut. A move out of a closing shard is no shard change for the 3-in-30-minutes limit.
- The word "shard" never appears in a text for players. Texts in all four locales, German with Ihr/Euch.
- Every wire change bumps the protocol version (`tools/protocol_version_check.py --update`), recorded in `docs/protocol_versions.md`.
- Allman braces, tabs, Doxygen on public members, tests first.

## Review Focus

- The target node dies while characters are on their way to it, before and after zero: nobody is lost, nobody waits forever.
- A character logs out, disconnects or enters a dungeon in every phase of a closing: no place stays taken, no duplicate.
- A trade, loot roll or mail take is open at zero: items and money add up afterwards.
- Leader change, leaving and joining a group during the countdown: nobody is pulled back into the closing shard.
- A closing with proxied nodes or `SEAMLESS_SHARDS` off: same result, with a loading screen.

## Part 1: merging

### Task 1: Planning a closing

**Files:** create `src/realm_server/shard_closing.{h,cpp}`, `src/tests/realm_server_tests/test_shard_closing.cpp`; modify
`shard_assignment.{h,cpp}` (export `IsBetterShard`), `shard_directory.{h,cpp}`.

**Produces:**
```cpp
struct ClosingParty { std::vector<uint64> members; InstanceId preferred; std::vector<ShardView> views; };
struct ClosingTarget { InstanceId id; NodeId node; uint32 players; };
struct ClosingInput { std::vector<ClosingParty> parties; std::vector<ClosingTarget> targets; std::map<NodeId, uint32> nodeRoom; uint32 limit; };
struct ClosingPlan { std::map<uint64, InstanceId> targets; uint32 missingPlaces; };
ClosingPlan PlanClosing(const ClosingInput& input);          // nodeRoom without an entry: no limit
bool ShardDirectory::Reopen(InstanceId id);                  // Draining -> Open
void ShardDirectory::ConfirmArrival(uint64 guid, GameTime now, bool isCounted = true);
std::vector<uint64> ShardDirectory::GetPlayersIn(InstanceId id) const;   // placed there
std::vector<uint64> ShardDirectory::GetReservedIn(InstanceId id) const;  // only reserved there
```

- [ ] Tests `[shard_closing]`: single goes to the shard with friends; to the one with the higher language share; a party stays
  together and fails as a whole if no target has room for it (`missingPlaces` = its size); preferred target first, else like
  others; big parties are placed before small ones; `nodeRoom` is shared by the targets of one node; nobody is planned above
  `limit`. `[shard_directory]`: an uncounted arrival updates the last shard but not the changes; `Reopen`.
- [ ] Red, implement, green, commit.

### Task 2: Closings in the shard service

**Files:** `shard_service.{h,cpp}`, `src/tests/realm_server_tests/recording_shard_link.h`, `test_shard_closing_service.cpp`.

**Produces:**
```cpp
enum class MoveUrgency : uint8 { WhenFree, Forced, ForcedLoadingScreen };
IShardNodeLink::RequestMove(NodeId, uint64 guid, InstanceId target, NodeId targetNode, MoveUrgency);
IShardNodeLink::EndShard(NodeId, InstanceId);        // zero: no new trades, rolls are decided
IShardNodeLink::ForceCloseShard(NodeId, InstanceId); // logs the rest out
struct ClosingRefusal { enum Reason { UnknownShard, NotOpen, AlreadyClosing, NoRoom }; Reason reason; uint32 missingPlaces; };
std::optional<ClosingRefusal> ShardService::CloseShard(InstanceId id, GameTime countdown);
bool ShardService::SwitchNow(uint64 guid);
std::optional<GameTime> ShardService::GetClosingTime(uint64 guid) const;   // remaining, for a character inside
bool ShardService::IsMoveUrgent(uint64 guid) const;                         // forced at zero
void ShardService::SetMergingPaused(bool);
signal<void(uint64 guid, const ClosingNotice&)> closingNotice;  // {kind: Countdown, SwitchFailed, Reopened, GroupSwitches; remaining; other guid}
```
`ShardLimits` gains `autoMerge`, `mergeAfter`, `closeCountdown`.

- [ ] Tests `[shard_closing_service]`, one per rule of the spec sections "When", "Places", "Groups during the countdown", "At
  zero": starts only after 10 minutes without a break; not with a queue, a shard in creation, a paused realm, or above
  80 %; by hand up to the soft limit; everybody inside has a reservation and a notice; reserved places keep logins out;
  a login goes to its reserved place; a group member may enter with more than 2 minutes left and gets a reservation, after
  that goes to the target; the group rule neither pulls out nor in, a new member goes to the group's target; a leader
  change replans; `SwitchNow` requests a `WhenFree` move and asks each group member once; a failed switch gives the notice
  back and keeps the place; zero sends 10 per second and target with `Forced`, the second failure `ForcedLoadingScreen`;
  2 minutes later `ForceCloseShard` every second; a lost target is replaced beyond the limits; without any target the shard
  reopens; a closed shard frees the places of those offline; arrivals do not count as changes.
- [ ] Red, implement, green (all of `realm_server_tests`), commit.

### Task 3: The node lets go by force

**Files:** `src/shared/auth_protocol/auth_protocol.h`, `src/shared/game_server/shard_move_rules.h`, `src/world_server/player.{h,cpp}`,
`realm_connector.{h,cpp}`, `src/realm_server/world.{h,cpp}`, `world_shard_link.cpp`, world instance (ending flag), loot rolls;
tests in `game_server_tests` (`[shard_move_rules]`).

**Produces:** `shard_move_mode::Forced`, `ForcedLoadingScreen`; `HandOverCharacter` with `uint8 isForced`; realm->node `EndShard`
(InstanceId), `ResetInstance` with `uint8 force`; `bool MustWaitForShard(const ShardMoveState&)` (mail, mail answer, pet) and
`bool ShouldWaitForShard(const ShardMoveState&)` (airborne, moved by server); a safe first landing in the join packet.

- [ ] Rule tests, red, implement. Forced hand over ends cutscene, trade, loot, casts, attack and timed summons, then uses the
  existing `ChangeShard`. Bump auth to 17. Green, commit.

### Task 4: Realm and operator

**Files:** `src/realm_server/player.{h,cpp}`, `program.cpp`, `configuration.{h,cpp}`, `web_client.{h,cpp}`, `docker` configuration,
`src/shared/game_protocol/game_protocol.h`, `client_opcodes.cpp`.

**Produces:** realm->client `ShardClosing` (uint8 kind, uint32 seconds, string name); client->realm `SwitchShardNow` (empty) and
GM `GmShardClose` (InstanceId prefix string, uint32 seconds); `POST /shards/close` (`shard`, optional `countdown`); `/shards` shows
`closing` and `closesIn`. Game protocol 54.

- [ ] A map transfer or login of somebody with a reserved place goes there. Forced failures use the loading screen. Build,
  tests, commit.

### Task 5: Client and interface

**Files:** `world_state.{h,cpp}`, a small `src/mmo_client/systems/world_merge_client.{h,cpp}`, `data/client/Interface/GameUI/WorldMergeFrame.{lua,xml}`,
`GameUI.toc`, `Wayfinder.toc`, four `Localization.txt`, `tools/ui_test/mocks` and `scenarios`.

**Produces (Lua):** `GetWorldMergeTime()` (seconds or nil), `IsWorldSwitchPending()`, `SwitchWorldNow()`, events `WORLD_MERGE_CHANGED`,
`WORLD_MERGE_GROUP_SWITCH(name)`.

- [ ] Notice, collapsed state, pending text, group question, chat at 10, 5 and 1 minutes; pictures from `ui_test` in enUS and
  deDE; check in the real client. Commit.

### Task 6: E2E for merging

**Files:** `src/shared/bot_core`, `src/e2e_client/scenario_engine.cpp`, `tools/e2e/e2e_up.ps1` (`autoMerge` off, stack kind `merging`),
`e2e/scenarios/merge_*.lua`.

- [ ] `merge_switch_now`, `merge_zero_in_combat`, `merge_zero_trade`, `merge_zero_casting`, `merge_zero_dead`, `merge_zero_gliding`,
  `merge_zero_pet`, `merge_zero_mail`, `merge_group_asked`, `merge_login_during_countdown`, `merge_target_lost`, `merge_automatic`,
  `merge_proxied`. Plain and with 300 ms on each connection. Commit.

## Part 3: what a crash costs

### Task 7: Saving every minute

**Files:** `src/world_server/player.{h,cpp}`, `configuration.{h,cpp}`, a pure `save_schedule.h` with tests in `world_server_tests`.

- [ ] First save spread over the interval by guid, then every interval; skipped when the serialized character equals the last
  one apart from the time played; inventory before character. E2E `crash_keeps_progress`: gain money and experience, kill the
  node, log in, compare. Commit.

### Task 8: Dungeon entrance and message

**Files:** realm `player.cpp`, `dungeon_bindings.*`, `game_protocol.h` (`player_login_response::WorldLost`), glue UI, locales.

- [ ] The realm remembers map and position a character entered a dungeon from; a login in a dungeon without a living instance
  goes there. Unit test plus E2E `crash_in_dungeon`. Commit.

### Task 9: Measuring the saves

- [ ] `bot_swarm` with 200 characters, 60 s against no periodic save: realm CPU (limit +10 % of a core) and database queue wait
  (limit 95 % below 100 ms). Numbers into `docs/world-shards.md`. If above, save only changed parts.

## Part 2: retiring

### Task 10: Retiring in the shard service

**Files:** `shard_service.{h,cpp}`, `shard_directory.{h,cpp}` (node flag `isRetiring`), tests `[node_retiring]`.

**Produces:** `std::variant<RetirePlan, RetireRefusal> RetireNode(NodeId, GameTime countdown)`, `bool CancelRetiring(NodeId)`,
`signal<void(NodeId)> nodeEmpty`. Placement, `ChooseNode` and dungeons skip retiring nodes, an existing dungeon does not.

- [ ] Check, replacement shards, countdown once all are open, end without notice if one fails, `nodeEmpty` once no player and no
  instance is left. Commit.

### Task 11: Operator side of retiring

**Files:** `web_client`, `world.{h,cpp}`, `program.cpp`; docs of the API.

- [ ] `POST /nodes/retire`, `POST /nodes/retire/cancel`, `GET /nodes`. An empty retiring node is ordered to shut down.
  E2E `retire_node_single_shard` and `retire_node_dungeon`. Commit.

### Task 12: Documentation, review, gate

- [ ] `docs/world-shards.md`, `docs/realm_server_api.md`, `docs/deployment.md`, `e2e/README.md`, the overall design. One independent review,
  one fix pass, whole suite plain and with delays, `verify.ps1 -Tier fast -All`, client build.
