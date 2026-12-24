# Realm Workers 2d: Accounts, Ownership and Other Players Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The Directory decides which session an account and a character belong to, and no session touches the `Player` of somebody else any more, except for placement.

**Architecture:** A session asks the Directory for its account after the login server verified it, and for a character before it loads it. The Directory kicks older sessions and answers once they are gone. The worker keeps what it was
given in `CharacterClaims` and gives a character back when neither a session nor a world node has it. GM commands that involve a second player become messages between workers.

**Tech Stack:** C++20, asio, Catch2 v2, MySQL 8, Lua E2E scenarios.

**Spec:** `docs/superpowers/specs/2026-12-23-realm-workers-design.md`, step 2 of its order; continues `2026-12-24-realm-workers-2c-groups.md`. Rules for services: `docs/realm-services.md`.

## What was one plan is three

Plan 2d was to hold everything that is left of step 2. That is too much for one review, so it is divided. Each part can be merged on its own.

- **2d (this one):** accounts, character ownership, GM commands and mail notices across sessions.
- **2e:** placement as a service: `ShardService`, dungeon bindings and entrances, login queue, the leader's instance, resetting dungeons, shard and node commands of game masters.
- **2f:** operations (message of the day, time of day, shutdown, subsystem switches), moving `Player` and the node links to `sessions/`, the measurement that ends step 2.

## Global Constraints

- Players notice nothing except the corrections below. Nothing changes on the wire: auth protocol 17, game protocol 57. No database migration.
- A service has its own state and holds no pointer to another service or a session. `tools/tests/test_realm_service_boundaries.py` stays green.
- Every message can be written and read. Every caller of a request handles "no answer".
- A character that a node has not saved yet is not loaded, deleted or moved by anybody. A login waits up to 15 seconds for it, as today.
- No exceptions, Allman braces, tabs, `m_camelCase`, Doxygen on public members, copyright line.
- With 10,000 simulated clients the main thread stays at or below 48 % (41 to 43 % after 2c), and no save takes longer than a second.

Corrections, all to be named in the summary for the user:

- A character that a world node still saves can be deleted today, and the late save writes rows of a character that is gone. Deleting now waits, up to 15 seconds, and otherwise does nothing.
- Summoning a player who has just logged out changes the position in the database today, and the late save overwrites it. It now waits for the save, up to 15 seconds.
- If an account has two sessions, the older one is gone before the newer one can do anything. Today both are there for the time of one call, and look-ups find the older one.

Not part of this plan: the session number in the database (step 4), workers that disappear (step 4), names in name queries (a player on another worker is found in the database, which is right already).

## Review Focus

- Three logins of one account in quick succession, and one that ends while it waits: the last one plays, nobody waits forever, no kick hits the replacement. (Tasks 1, 4)
- A request for a character runs out of time and the character becomes free a moment later: it is not taken forever, the next login gets it. (Tasks 2, 3)
- A world node is lost, or answers late, while its characters log in again elsewhere: every character is given back exactly once, also when it was between two nodes. (Task 3)
- Login, login queue, back to character selection, another character, the first one again, all on one connection: every character is free afterwards. (Tasks 3, 4)
- Two game masters who follow each other, a followed player who logs out while the follower is on a loading screen, and one who follows somebody and logs into another character. (Task 5)

## Files

- Change `src/realm_server/services/directory/directory_messages.h`; create `account_registry.h/.cpp` and `character_registry.h/.cpp` there; `directory_service.*` wires them.
- Create `src/realm_server/sessions/character_claims.h/.cpp` (replaces `character_ownership.*`), `sessions/follow_links.h/.cpp`, `sessions/session_messages.h` (messages between workers about single players).
- Create `src/realm_server/modules/observer_module.h/.cpp`: following, going to and summoning players. It takes these parts out of `Player`.
- Change `messaging/message_bus.h`, `session_index.h`, `sessions/session_presence.*`, `player_manager.*`, `player.*`, `world.cpp`, `world_manager.*`, `login_connector.cpp`, `program.cpp`.
- Tests in `src/tests/realm_server_tests/`: extend `test_directory_service.cpp`, `test_session_index.cpp`; create `test_character_claims.cpp` (takes the cases of `test_character_ownership.cpp`, which goes), `test_follow_links.cpp`.

Message numbers: the Directory continues after `CharacterDeleted`, messages between workers after `GroupPing`.

---

### Task 1: One session per account

**Interfaces (produces):**

```cpp
struct OpenSession { using Answer = SessionOpened; uint64 account; uint64 connection; };      // request of a worker, after the login server verified the client
struct SessionOpened { uint8 isOpen; };                                                       // not set: the session was replaced while it waited
struct CloseSession { uint64 account; uint64 connection; };                                   // the connection is gone, whether it was answered or not
struct KickAccount { uint64 account; uint8 hasReason; uint8 reason; };                        // from the link to the login server
struct KickSession { uint64 connection; uint8 hasReason; uint8 reason; };                     // to the worker that has the connection

class AccountRegistry final : public NonCopyable
{
public:
	using Kick = std::function<void(WorkerId worker, uint64 connection, std::optional<auth::SessionKickReason> reason)>;
	using Answer = std::function<void(bool isOpen)>;
	explicit AccountRegistry(Kick kick);
	void Open(uint64 account, WorkerId worker, uint64 connection, Answer answer);  // kicks all others of the account; answers once they are closed
	void Close(uint64 account, WorkerId worker, uint64 connection);
	void KickAll(uint64 account, std::optional<auth::SessionKickReason> reason);
};
```

Decisions: a newer session makes every older one of the account go, also those that still wait; a waiting one is answered with `false`. A session is asked to go once. `SessionOpened` that does not come within ten seconds closes the
new connection: the older one hangs, and two sessions of an account are worse than a login that has to be repeated.

- [ ] **Step 1: Failing tests** `[directory_accounts]`: the first session opens at once; a second one makes the first go with `LoggedInElsewhere` and opens only after its `CloseSession`; three in a row: the third opens after both are
  closed, the second is answered `false`; a waiting session that closes lets nobody wait; closing twice or closing a stranger changes nothing; `KickAccount` reaches every session once, with and without a reason, and does not hit a session
  that opens afterwards; connections with the same number on two workers are two sessions.
- [ ] **Step 2:** `bash t.sh "[directory_accounts]"` fails to compile. **Step 3:** implement. **Step 4:** green.
- [ ] **Step 5: Commit** `feat: the directory allows one session per account`.

### Task 2: One user per character

**Interfaces (produces):**

```cpp
enum class ClaimPurpose : uint8 { Play, Edit };
struct ClaimCharacter { using Answer = CharacterClaimed; uint64 character; uint64 claim; ClaimPurpose purpose; };   // claim: number given by the worker, never used twice
struct CharacterClaimed { uint8 isGranted; };
struct ReleaseCharacter { uint64 character; uint64 claim; };                                   // also ends a claim that still waits
struct FindCharacterById { using Answer = CharacterFound; uint64 character; };

class CharacterRegistry final : public NonCopyable
{
public:
	using Answer = std::function<void(bool isGranted)>;
	void Claim(uint64 character, WorkerId worker, uint64 claim, Answer answer);     // granted as soon as nobody has the character; in the order of asking
	void Release(uint64 character, WorkerId worker, uint64 claim);
};
```

Decisions: the Directory knows only that a worker has a character, not which node; that is the worker's business. Whoever asks and gets no answer in time sends `ReleaseCharacter`, so a claim granted too late is not kept. The claim's
number becomes the session number of step 4.

- [ ] **Step 1: Failing tests** `[directory_claims]`: a free character is granted at once; the second one waits for the release and gets it then; two waiting ones get it one after the other; a claim released while waiting is never granted
  and does not hold up the next; a release with an older number changes nothing; equal numbers of two workers are two claims; finding by id knows the worker of the newest session and nothing about who is offline.
- [ ] **Step 2:** red. **Step 3:** implement. **Step 4:** green, plus the mutation check of both registries (comparisons of worker and number, the order of waiting, answers given once).
- [ ] **Step 5: Commit** `feat: the directory hands out characters`.

### Task 3: Claims of a worker

**Interfaces (produces):**

```cpp
class CharacterClaims final : public NonCopyable
{
public:
	static constexpr GameTime WaitLimit = constants::OneSecond * 15;
	CharacterClaims(MessageBus& bus, WorkerId worker);

	/// Asks for a character. @param completed Called once: with the number of the claim, or with nothing after WaitLimit.
	void Claim(uint64 character, ClaimPurpose purpose, std::function<void(std::optional<uint64> claim)> completed);
	void EndUse(uint64 character, uint64 claim);                                    // the session or the edit no longer needs it
	void SetNode(uint64 character, NodeId node);                                    // right before it is sent to a node
	bool RemoveNode(uint64 character, NodeId node);                                 // the node saved and removed it, or refused it; false if it was not the current one
	void RemoveNode(NodeId node);                                                   // the node is lost
	[[nodiscard]] std::optional<NodeId> GetNode(uint64 character) const;
};
```

A character is given back when its use has ended and no node has it, in either order.

- [ ] **Step 1: Failing tests** `[character_claims]`, against a real Directory on the message bus fixture: given back after use and node ended, in both orders, and exactly once; a node that is no longer the current one gives nothing back; a lost
  node gives back the characters whose session is gone and keeps those whose session is there; an ended claim that was never sent to a node; a wait that times out calls back with nothing, and a late grant is given back so that the next claim
  succeeds; a second claim of the same worker waits like any other. The cases of `test_character_ownership.cpp` move here.
- [ ] **Step 2:** red. **Step 3:** implement. **Step 4:** green. **Step 5: Commit** `feat: workers keep track of the characters they were given`.

### Task 4: Sessions log in through the Directory

- [ ] **Step 1: Numbers.** `PlayerManager` gives every connection a number, which the account uses. `Player::GetSessionId()` becomes the number of the claim: a new one for every login, 0 at character selection. `SessionPresence` takes it from
  the caller instead of counting. The limit "every login needs its own number" in `docs/realm-services.md` goes.
- [ ] **Step 2: Account.** `OnAuthSession` sends `OpenSession` after the login server's answer and calls `InitializeSession` when it is open; otherwise the connection closes. `PlayerDisconnected` sends `CloseSession` if it was asked for.
  `LoginConnector::OnKickAccount` sends `KickAccount`. `KickPlayerByAccountId`, `KickOtherSessionsForAccount`, `GetPlayerByAccountName` and the account part of `SessionIndex` go. `PlayerManager` handles `KickSession`.
- [ ] **Step 3: Failing test** `[session_index]`: with two sessions of a character the newest is found, and the older one again when the newer one is gone. Then `First` becomes the last one.
- [ ] **Step 4: Character.** `OnEnterWorld` claims before `LoadCharacter`; `ReleaseTimeout` and its timer go. The use ends in `FinishLogout`, `ReturnToCharacterSelection`, `AbandonCharacter` (failed login, login queue), a load that fails, and
  `Destroy`, also while the claim still waits. `World` uses `SetNode`, `RemoveNode` and `GetNode` where it used `CharacterOwnership`, which is deleted.
- [ ] **Step 5: Edits.** `OnDeleteChar` claims with `Edit`, then tells the modules and the Directory and deletes; without a claim it logs a warning and sends the character list again.
- [ ] **Step 6:** full `realm_server_tests`; Release E2E `duplicate_login`, `node_quick_relogin`, `node_logout_while_entering`, `relog_in_dungeon`, `crash_keeps_progress`, `shards_login_queue`, `transfer_keeps_character`, `seamless_interrupted`.
  `duplicate_login` gets one more assert: after logging back in, the character has what it had before the kick.
- [ ] **Step 7: Commit** `feat: sessions get accounts and characters from the directory`.

### Task 5: Other players are reached by messages

**Interfaces (produces), in `session_messages.h`:**

```cpp
struct NotifyMail { uint64 character; };                                                        // to the Directory, which passes it on to the worker of the character as MailArrived
struct MailArrived { uint64 character; };
struct AskWhereabouts { using Answer = Whereabouts; uint64 character; };                         // worker to worker; the answer comes from the world node of the character
struct Whereabouts { uint8 isKnown; String name; uint32 map; float x, y, z, facing; InstanceId instance; };   // instance nil if the character changed maps meanwhile
struct SummonCharacter { uint64 character; uint32 map; float x, y, z, facing; InstanceId instance; };
struct FollowCharacter { uint64 follower; uint64 target; uint8 isFollowing; };                   // to the worker of the target
struct FollowedPlace { uint64 follower; uint64 target; uint32 map; InstanceId instance; };       // to the worker of the follower: at once, and after every arrival of the target
struct FollowedLeft { uint64 follower; uint64 target; String name; };

class FollowLinks final                                                                          // both ends of the links, for the characters of one worker
{
public:
	struct Followed { uint64 character; WorkerId worker; String name; uint32 map; InstanceId instance; };
	std::optional<Followed> Follow(uint64 follower, Followed target);                            // returns whom it followed before
	std::optional<Followed> Stop(uint64 follower);
	bool SetPlace(uint64 follower, uint64 target, uint32 map, const InstanceId& instance);      // false if it does not follow this one any more
	[[nodiscard]] const Followed* GetFollowed(uint64 follower) const;
	void AddFollower(uint64 target, uint64 follower, WorkerId worker);
	void RemoveFollower(uint64 target, uint64 follower);
	[[nodiscard]] std::map<uint64, WorkerId> GetFollowers(uint64 target) const;
	std::map<uint64, WorkerId> TakeFollowers(uint64 target);                                     // the target logged out
};
```

Decisions: the follower knows the place of its target from the last `FollowedPlace`, so entering a map does not have to wait for an answer. Going to a player finds it by name in the Directory, asks its worker, and teleports; if nobody is online under
the name, the database is asked as today. Summoning somebody who is offline finds the id in the database, claims the character with `Edit`, writes the position and gives it back.

- [ ] **Step 1: Failing tests** `[follow_links]`: a new target replaces the old one and names it; a place of somebody no longer followed is refused; two followers on two workers; two who follow each other; the end of a target takes its followers
  exactly once; the end of a follower leaves the others. `[directory_service]`: `NotifyMail` reaches the worker of the newest session and nobody if the character is offline.
- [ ] **Step 2:** red. **Step 3:** implement; `ObserverModule` with the handlers of `CheatGhost`, `CheatTeleportToPlayer` and `CheatSummon`, `OnEnteredWorld`, `OnWorldChanged` and `OnLeftWorld`. `Player` keeps `TeleportIntoInstance` and
  `FetchCharacterLocationAsync` and loses `m_ghostTargetGuid`, `EndGhostLinksToMe`, `PullGhostsAlong` and `TeleportIntoPlayerInstance`. The texts stay as they are.
- [ ] **Step 4:** the bot gets `GM.GotoPlayer(name)` and `GM.Follow(name)` (`src/shared/bot_core`, `scenario_engine.cpp`, `e2e/README.md`); `seamless_shardgoto` gets two asserts: following brings the game master to the other player, and
  after the other one changed its map as well. `seamless_shardgoto` and `node_change_of_route` (summoning) pass in Release.
- [ ] **Step 5:** `grep -n "GetPlayerBy\|ForEachPlayer" src/realm_server/player.cpp` shows only the name query and what belongs to 2e (reset of dungeons, the leader's instance, the closing notice).
- [ ] **Step 6: Commit** `feat: game master commands and mail notices go through messages`.

### Task 6: Documentation and measurement

- [ ] **Step 1:** `docs/realm-services.md`: the Directory's row, a section "Accounts and characters" (who asks when, what giving back means, what happens without an answer), "Two sessions of one character" rewritten, what is still direct.
- [ ] **Step 2:** `realm_load` with 10,000 clients, three runs, each valid: main thread at or below 48 %, `enterWorldMs` p99 not above 400 ms (309 ms after 2c), row in `docs/realm-load.md`.
- [ ] **Step 3:** `shutdown_check.py`, `test_realm_service_boundaries.py` green. **Step 4: Commit** `docs: the directory hands out accounts and characters`.

Then an independent review of the branch, one pass of fixes, the E2E scenarios named above on the final commit, the fast gate once, and the user decides about the merge.
