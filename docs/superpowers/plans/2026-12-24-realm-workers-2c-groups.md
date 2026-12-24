# Realm Workers 2c: Groups Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Groups belong to a service that is reached by messages only, so that the members of a group can later be on different workers.

**Architecture:** `GroupService` replaces `PlayerGroup`: it owns members, leader, loot rules and invitations, and sends every worker with members the *roster* of the group whenever it changes. `GroupModule` keeps the
rosters of its sessions (`GroupSessions`), writes the client packets and tells the world nodes. Chat, pings and member stats go from worker to worker, addressed by the roster. Placement learns the groups from an event.

**Tech Stack:** C++20, asio, Catch2 v2, MySQL 8, Lua E2E scenarios.

**Spec:** `docs/superpowers/specs/2026-12-23-realm-workers-design.md`, step 2 of its order; continues `2026-12-23-realm-workers-2b-friends-guilds.md`. Rules for services: `docs/realm-services.md`.

## Global Constraints

- Players notice nothing except the corrections below. Nothing changes on the wire: auth protocol 17, game protocol 57. No database migration.
- A service has its own state, its own database interface and its own tables, and holds no pointer to another service or a session. `tools/tests/test_realm_service_boundaries.py` stays green.
- Every message can be written and read. Every caller of a request handles "no answer" (5 seconds).
- `characters.last_group` is still written, so that the previous build can run on the same database. Nobody reads it for membership any more.
- No exceptions, Allman braces, tabs, `m_camelCase`, Doxygen on public members, copyright line.
- With 10,000 simulated clients the main thread stays at or below 48 % (43.3 % after 2b).

Corrections, all to be named in the summary for the user:

- A leader who logs out normally keeps the group forever today; only a lost connection hands it on. Now both do, after one minute.
- The new leader is somebody who is in the world. Today it is the first member, online or not.
- An invitation ends with the session it was shown to, also at a normal logout. Today a logout leaves it open, and the inviter stays in a group of one.
- Accepting an invitation that is void (group disbanded or full meanwhile) gets the answer "not in a group" or "group is full". Today it adds the player to a dead group, or the realm drops the connection.
- Whoever is only invited is not treated as a member: today their pings reach the group and a dungeon they enter is the inviter's.
- If the loot master leaves, the leader takes over. Today nobody can hand out loot.
- Groups of one, left behind by a restart during an invitation, are dissolved at the start.

Not part of this plan: raids and assistants (nothing in the realm can create them; the packets keep their fields), showing disconnected members as offline (the client ignores it today).

## Review Focus

- Two sessions of one character for a moment, and the newer login failing: the older one keeps its group, its roster and its chat; its own invitation ends with it. (Tasks 2, 4)
- A group changes while a member is between two maps or still loading: the node it arrives at knows the right group and loot rules, also "no group". (Tasks 4, 5)
- Several things at once: two invitations to one player, accepting the fifth place twice, disbanding while somebody accepts, the leader leaving and being removed. (Tasks 1, 2)
- The last member of a worker leaves or is removed: that worker still hears about it, and forgets the roster. (Tasks 2, 4)
- The database refuses a write, or holds a character in two groups or a group whose leader is no member: an error in the log, no crash, one consistent group after the start. (Task 2)

## Files

- Create `src/realm_server/services/groups/`: `group_messages.h`, `group.h/.cpp` (pure rules), `group_service.h/.cpp`.
- Create `src/realm_server/services/placement/group_placement.h/.cpp`: what placement knows of groups, and their dungeon bindings.
- Create `src/realm_server/sessions/group_sessions.h/.cpp`: rosters of this worker's sessions; messages between workers.
- Create `src/realm_server/modules/group_module.h/.cpp`.
- Change `messaging/message_bus.h` (ids), `messaging/endpoint.h`, `modules/realm_module.h`, `player.*`, `player_manager.*`, `shard_service.*`, `program.cpp`, `database.h`, `mysql_database.*`.
- Delete `player_group.*`, `test_player_group.cpp` (its shard cases move to `test_group_placement.cpp`, `GetReportedMemberStatus` to `group_sessions.h`).
- Tests in `src/tests/realm_server_tests/`: `test_group.cpp`, `test_group_service.cpp`, `test_group_placement.cpp`, `test_group_sessions.cpp`.

Message numbers: groups start at 500; between workers continues after `GuildPositions`. `ServiceId` gets `Groups`.

---

### Task 1: Rules of a group

`Group` without players, database and messages.

**Interfaces (produces):**

```cpp
struct GroupMemberData { uint64 guid; String name; };                          // exists in database.h
struct GroupLoot { LootMethod method = loot_method::GroupLoot; uint64 master = 0; uint8 threshold = 2; bool operator==(const GroupLoot&) const = default; };

class Group final
{
public:
	static constexpr size_t MaxMembers = 5;
	Group(uint64 id, uint64 leader, String leaderName, GroupLoot loot = {});
	[[nodiscard]] uint64 GetId() const;
	[[nodiscard]] uint64 GetLeader() const;
	[[nodiscard]] const GroupLoot& GetLoot() const;
	[[nodiscard]] const std::map<uint64, String>& GetMembers() const;
	[[nodiscard]] bool IsMember(uint64 character) const;
	[[nodiscard]] bool IsFull() const;
	[[nodiscard]] uint64 FindMember(const String& name) const;                  // 0 if nobody; upper and lower case count
	bool Add(uint64 character, String name);                                   // false if full or a member already
	bool Remove(uint64 character);                                             // hands on leadership (lowest id) and loot mastery (leader)
	bool SetLeader(uint64 character);                                          // false if not a member
	bool SetLoot(GroupLoot loot);                                              // false if invalid; a master who is no member becomes the leader, without master loot it is 0
};
```

- [ ] **Step 1: Failing tests** `[group_rules]`: founder leads and is a member; the sixth member and a second `Add` are refused; removing the leader hands on to the lowest id; removing the loot master makes the leader master, also when
  leader and master are the same; removing a stranger changes nothing; `SetLoot` with method 4 or threshold above `item_quality::Legendary` is refused, master 0 and a stranger become the leader, `GroupLoot` with a master
  stores 0; `FindMember("anna")` does not find `Anna`.
- [ ] **Step 2:** `bash t.sh "[group_rules]"` fails to compile. **Step 3:** implement. **Step 4:** green.
- [ ] **Step 5: Commit** `feat: rules of a group`.

### Task 2: Group service

**Interfaces (produces):**

```cpp
struct GroupMember { uint64 character; String name; uint8 isOnline; WorkerId worker; };         // worker counts only if online
struct GroupRoster { uint64 group; uint64 leader; uint8 lootMethod; uint64 lootMaster; uint8 lootThreshold; std::vector<GroupMember> members; };   // to every worker with members, and to one that just lost its last
struct OpenGroup { using Answer = GroupRoster; uint64 character; uint64 session; };             // request at login; group 0 if none
struct CloseGroup { uint64 character; uint64 session; };                                        // the login did not go on
struct InviteToGroup { uint64 character; String name; };
struct AcceptGroupInvitation { uint64 character; };
struct DeclineGroupInvitation { uint64 character; };
struct RemoveFromGroup { uint64 character; String name; };
struct LeaveGroup { uint64 character; };
struct DisbandGroup { uint64 character; };
struct SetGroupLoot { uint64 character; uint8 method; uint64 master; uint8 threshold; };
struct GroupInvitation { uint64 character; String inviter; };                                   // to the worker of the invited
struct GroupInvitationDeclined { uint64 character; String name; };                              // to the worker of the inviter
struct GroupResult { uint64 character; uint8 operation; uint8 result; String name; };           // game party_operation, party_result
struct GroupDisbanded { uint64 group; uint8 isSilent; };                                        // to every worker with members
struct GroupChanged { uint64 group; uint64 leader; std::vector<uint64> members; };              // event for placement; no members = gone

class GroupService final : public NonCopyable
{
public:
	explicit GroupService(MessageBus& bus, AsyncGroupDatabase& database);
	void Load();                                   // like GuildService: throws in the message loop if it fails
	[[nodiscard]] bool IsLoaded() const;
	void Update(GameTime now);                     // once per second: hands on groups whose leader is gone for a minute
};
```

`IGroupDatabase` gets `std::optional<std::vector<GroupData>> LoadGroups()` (two queries, names by the existing join, no limit of members); `ListGroups` and `LoadGroup` go.

Decisions: all groups are in memory from the start, as guilds are; that removes the loading state and the second way of deleting a character. Writes show at once and go out under `database_key::Global`, because leaving one group and
joining another touch the same character. A character has a list of sessions, opened by `OpenGroup` and ended by `CloseGroup` or `CharacterOffline`; the last one counts. A member is online from `CharacterInWorld` on. A group is
founded by the first invitation, as today, and dissolved silently when it has one member and its last invitation ends. An invitation remembers the session it was shown to. The minute of the leader runs whenever the leader is offline
and somebody else is online; `Update` compares times, so the service needs no timer. A deleted leader takes the group along, any other deleted member leaves it.

Repairs in `Load`: a character in two groups stays in the one it leads, else in the first; a leader who is no member is replaced by the lowest id; fewer than two members dissolve the group. Each is logged.

- [ ] **Step 1: Failing tests** `[groups]`, `GroupServiceFixture` with a database in memory, two workers, events of the Directory published by hand:
  - "Opening answers with the roster", "… with nothing for somebody without a group", "A member is shown online once it is in the world", "A roster goes once to every worker with members".
  - Inviting: `CantFindTarget`, `CantInviteYourself`, `AlreadyInGroup` (member, and invited by somebody else), `YouNotLeader`, `PartyFull`; success gives `Ok` to the inviter, `GroupInvitation` to the invited and a roster of one; a second
    inviter gets `AlreadyInGroup` and founds no group.
  - Accepting: roster with both, database row, `GroupChanged`; with no invitation, or after the group was disbanded: `Invite`/`YouNotInGroup`; two invited for the last place: the second gets `PartyFull`, and its invitation is over.
  - Declining tells the inviter and dissolves a group of one silently; with other members the group stays.
  - "The invitation ends with its session": offline, close, and an older session ending although the newer one is there; an invitation shown to the newer session survives the end of the older one.
  - Removing: `YouNotInGroup`, `YouNotLeader`, `NotInYourParty`; success sends the roster to the worker that lost its last member too; two members left: `GroupDisbanded`, not silent. Leaving: the same, `YouNotInGroup` without a group.
    Disbanding: `YouNotInGroup`, `YouNotLeader`, success.
  - Loot: only the leader; an invalid method changes nothing; a change is stored and sent.
  - Leader: after 59 s offline nothing, after 60 s the lowest id *online* leads and is stored; back within the minute nothing; nobody online nothing, and the minute starts when somebody comes; logout counts like a lost connection.
  - Sessions: the older one ending changes nothing; the newer one closing keeps the older one online.
  - Deleted: leader disbands, member leaves, invited is forgotten, without anybody online.
  - `Load`: each repair; new ids are above the highest loaded; a failed write logs and changes nothing in memory.
- [ ] **Step 2:** red. **Step 3:** implement, `LoadGroups` in `mysql_database.cpp`. **Step 4:** green, plus a mutation check of the conditions (session comparisons, limits, rights, the minute).
- [ ] **Step 5: Commit** `feat: a service owns the groups`.

### Task 3: Placement learns the groups from an event

**Interfaces (produces):**

```cpp
class GroupPlacement final : public NonCopyable
{
public:
	explicit GroupPlacement(MessageBus& bus, ShardService& shards);              // subscribes to GroupChanged as ServiceId::Placement
	void OnArrived(uint64 character);                                            // reports its group to the shards again
	[[nodiscard]] uint64 GetGroup(uint64 character) const;                       // 0 without one
	[[nodiscard]] InstanceId FindBinding(uint64 character, MapId map) const;     // the dungeon of its group; nil without group or binding
	bool Bind(uint64 character, MapId map, const InstanceId& instance);          // false without a group
	[[nodiscard]] std::map<MapId, InstanceId> GetBindings(uint64 character) const;
	void RemoveInstance(const InstanceId& instance);
};
```

`ShardService::OnLeftGroup` goes: `ReconcileGroup` with the members that are left does the same. Its tests use that. `PlayerManager` gets `signal<void(const InstanceId&)> instanceDestroyed`, fired by `OnInstanceDestroyed`.

- [ ] **Step 1: Failing tests** `[group_placement]`: the four shard cases of `test_player_group.cpp`, driven by `GroupChanged`; a binding is shared by the members, not by somebody who left or is only known without a group, gone with the
  group and with its instance; a group whose members were all away gathers again after `OnArrived`.
- [ ] **Step 2:** red. **Step 3:** implement. **Step 4:** green. **Step 5: Commit** `feat: placement learns the groups from events`.

### Task 4: Rosters of a worker

**Interfaces (produces):**

```cpp
struct GroupMemberStats { uint64 character; uint16 health, maxHealth; uint8 powerType; uint16 power, maxPower; uint8 level; uint32 map; InstanceId instance; float x, y, z; std::vector<uint64> recipients; };
struct GroupText { uint64 sender; uint8 type; String text; std::vector<uint64> recipients; };             // ChatType::Group or Raid
struct GroupPing { uint64 sender; uint8 isUnit; uint64 unit; float x, y, z; std::vector<uint64> recipients; };

struct RosterChange { std::vector<uint64> members; std::vector<uint64> removed; bool isNewLeader; bool isNewLoot; std::vector<uint64> joined; };   // characters of this worker

class GroupSessions final
{
public:
	void Begin(uint64 session, uint64 character);
	void Remove(uint64 session);                                                                          // the roster goes with the last local member
	RosterChange SetRoster(const GroupRoster& roster);
	std::vector<uint64> Disband(uint64 group);                                                            // local members
	[[nodiscard]] const GroupRoster* GetRoster(uint64 character) const;                                   // nullptr without a group
	[[nodiscard]] std::map<WorkerId, std::vector<uint64>> GetOnline(uint64 character, const std::vector<uint64>& except = {}) const;
};
```

- [ ] **Step 1: Failing tests** `[group_sessions]`: a roster counts for all local members, also for one whose session begins later; a member missing in the next roster is `removed` once and has no roster; `joined`, `isNewLeader` and
  `isNewLoot` only at a change, the first roster is no new leader; `GetOnline` splits by worker and leaves out who is offline or excepted; the roster survives the end of one of two sessions of a character and is dropped with the last
  local member; a roster without local members is not kept; `GetReportedMemberStatus` as today.
- [ ] **Step 2:** red. **Step 3:** implement. **Step 4:** green. **Step 5: Commit** `feat: workers know the rosters of their groups`.

### Task 5: Sessions use the group service

- [ ] **Step 1: Hooks** in `RealmModule`/`RealmModules`: `OnWorldChanged(Player&, World&)` (arrived on another node) and `OnStatsReported(Player&, const std::vector<uint64>& nearbyMembers)`.
- [ ] **Step 2: `GroupModule(MessageBus&, PlayerManager&, GroupSessions&)`**, no subsystem.
  - `OnCharacterLoading` sends `OpenGroup` and continues the login with the answer or without one; if the player is gone, `CloseGroup`. `OnLoadingAborted` sends `CloseGroup`.
  - The handlers of `GroupInvite`, `GroupUninvite`, `GroupAccept`, `GroupDecline`, `GroupLeave`, `GroupDisband`, `SetLootMethod`, `PartyPing` move here from `Player` and become messages. A ping without a group goes to the sender only.
  - `OnChatMessage` takes `ChatType::Group` and `Raid`. `OnStatsReported` sends `GroupMemberStats`, one message per worker, not to nearby members or itself, nothing if nobody is left.
  - A roster becomes: `GroupSetLeader` at a new leader, `GroupList` to local members who are online, the empty `GroupList` to who was removed; the world node hears group and loot rules of who joined, the loot rules at a change, group 0 for
    who left. `GroupDisbanded` becomes `GroupDestroyed` unless silent, and group 0.
  - `OnEnteredWorld` and `OnWorldChanged` tell the node the group and loot rules as they are now, also group 0 if the character came with another one.
- [ ] **Step 3: `Player`** takes `GroupSessions&` and `GroupPlacement&` instead of the id generator. `groupId` of the character data is set from the roster before every join (`SyncCharacterGroupId`); placement requests take leader and members from it;
  dungeon bindings come from `GroupPlacement`; `OnArrived` after `ShardService::OnEntered`, at login too. `m_group`, `m_inviterGuid`, `HandleCharacterGroupOnDelete` and everything only they used go. `player_group.*` is deleted.
- [ ] **Step 4: `program.cpp`:** `GroupService` loads with the guilds before the realm opens and is updated every second; `GroupPlacement` is connected to `instanceDestroyed`.
- [ ] **Step 5:** full `realm_server_tests`; Release E2E `shards_group_joins`, `seamless_group_join`, `seamless_group_moves`, `seamless_two_members`, `node_group_enters_dungeon`, `crash_in_group_dungeon`, `relog_in_dungeon`,
  `duplicate_login`. All pass. `shards_group_joins` gets one more assert: after joining, a party message of one reaches the other.
- [ ] **Step 6: Commit** `feat: sessions use the group service`.

### Task 6: Documentation and measurement

- [ ] **Step 1:** `docs/realm-services.md`: table, a section "Groups", what is still direct (`ShardService`, the leader's instance in `ResolveDungeonInstanceId`, `OnResetInstances`: plan 2d). `e2e/README.md`: accepting without an invitation no longer
  disconnects.
- [ ] **Step 2:** `realm_load` with 10,000 clients (60 % in groups of five, reports every 3 s): main thread at or below 48 %, `docs/realm-load.md` gets the row. If it is above, the messages to the own worker are profiled before anything else.
- [ ] **Step 3:** `shutdown_check.py`, `test_realm_service_boundaries.py` green. **Step 4: Commit** `docs: groups are a service`.

Then an independent review of the branch, one pass of fixes, the fast gate on the final commit, and the user decides about the merge.
