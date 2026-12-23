# Realm Workers 2b: Friends and Guilds Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Friend lists and guilds belong to services that are reached by messages only, so that friends and guild mates can later be on different workers.

**Architecture:** `FriendService` and `GuildService` replace `FriendMgr` and `GuildMgr`. They learn from the Directory who is online, with which level, and tell workers what to show, one message per worker
with the list of recipients. `FriendModule` and `GuildModule` stay as the sessions' side: they read client packets, send orders and write client packets. Positions of guild mates go from worker to worker.

**Tech Stack:** C++20, asio, Catch2 v2, MySQL 8, Lua E2E scenarios.

**Spec:** `docs/superpowers/specs/2026-12-23-realm-workers-design.md`, step 2 of its order; continues `2026-12-23-realm-workers-2a-messages-channels.md`. Rules for services: `docs/realm-services.md`.

## Global Constraints

- Players notice nothing except the two corrections below. Nothing changes on the wire: auth protocol 17, game protocol 57. No database migration.
- A service has its own state, its own database interface and its own tables, and holds no pointer to another service or a session. `tools/tests/test_realm_service_boundaries.py` stays green.
- Every message can be written and read. Every caller of a request handles "no answer" (5 seconds).
- New queries do not join character tables with those of guilds or friends. Existing joins that only fetch a name may stay.
- No exceptions, Allman braces, tabs, `m_camelCase`, Doxygen on public members, copyright line.
- Requests are refused at the worker while FRIENDS or GUILD is off, as today. Services do not know the switches before 2d; deleted characters are cleaned up in any case.

Corrections, both to be named in the summary for the user:

- `LoadGuilds` reads at most 100 members per guild, lowest ranks first. In a larger guild the leader is missing after a restart. The limit goes.
- The preference for the shard of friends works on lists of earlier logins today, so never at the first login after a restart. Now the login waits for the friend list (at most 5 seconds).

## Review Focus

- Two sessions of one character for a moment: the older one ending neither announces "offline" nor drops the friend list, the guild invitation or the online mark of the newer one. (Tasks 1, 2, 5)
- A client disconnects while its friend list loads: no list stays behind, and the login of the next session is not disturbed. (Tasks 2, 3)
- Two guild actions right after each other: two promotions of the same member, leaving and being removed, two guilds with one name, accepting an invitation to a guild that was just disbanded. (Tasks 4, 5)
- The database refuses a change to a guild: an error in the log, no crash; today this is an `ASSERT`. (Task 5)
- The leader's character is deleted, or a deleted character is on friend lists of players who are online. (Tasks 2, 5)
- Somebody disconnects while the positions of guild mates are being gathered, or one worker does not answer: the others are shown. (Task 6)

## Files

- Create `src/realm_server/messaging/message_lists.h`: `WriteList`/`ReadList` (moved from `channel_messages.h`) and the same for `std::vector<uint64>`.
- Create `src/realm_server/services/friends/`: `friend_messages.h`, `friend_service.h/.cpp`.
- Create `src/realm_server/services/guilds/`: `guild_messages.h`, `guild.h/.cpp` (pure rules), `guild_service.h/.cpp`.
- Create `src/realm_server/services/placement/social_relations.h/.cpp`: what placement knows of friends and guilds.
- Create `src/realm_server/sessions/guild_sessions.h/.cpp`: which characters of this worker are in which guild, and which workers have its other members.
- Change `services/directory/*`, `sessions/session_presence.*`, `player_manager.*`, `player.*`, `program.cpp`, `modules/friend_module.*`, `modules/guild_module.*`, `database.h`, `mysql_database.*`.
- Delete `friend_mgr.*`, `guild_mgr.*`, `test_friend_mgr.cpp`.
- Tests in `src/tests/realm_server_tests/`: `test_directory_service.cpp` (extended), `test_friend_service.cpp`, `test_guild.cpp`, `test_guild_service.cpp`, `test_guild_sessions.cpp`, `test_social_relations.cpp`.

Message numbers: directory continues after `DeliverWhisper`; friends start at 300, guilds at 400. `ServiceId` gets what is missing of `Friends`, `Guilds`, `Placement`.

---

### Task 1: The Directory knows level, class and who is in the world

**Interfaces (produces):**

```cpp
struct CharacterProfile { String name; uint8 level; uint32 raceId; uint32 classId; };       // part of CharacterEntered and CharacterOnline, replaces their name
struct CharacterReachedWorld { uint64 character; uint64 session; };                         // worker to directory
struct CharacterInWorld { uint64 character; WorkerId worker; uint64 session; };             // event
struct CharacterLeveled { uint64 character; uint64 session; uint8 level; };                 // worker to directory
struct CharacterLevelChanged { uint64 character; uint8 level; };                            // event
struct DeleteCharacter { uint64 character; };                                               // worker to directory
struct CharacterDeleted { uint64 character; };                                              // event
void SessionPresence::SetCharacter(uint64 session, uint64 character, const CharacterProfile& profile);
void SessionPresence::ReachWorld(uint64 session);
void SessionPresence::SetLevel(uint64 session, uint8 level);
```

`PlayerManager` gets `OnReachedWorld(Player&)`, `OnLevelChanged(Player&)`, `OnCharacterDeleting(uint64)`; `Player` calls them in `OnWorldJoined` before the modules, in `NotifyCharacterUpdate` where it calls
`OnLevelChanged`, and in `OnDeleteChar`.

- [ ] **Step 1: Failing tests** `[directory]`, with the event log of `DirectoryFixture`:
  - "Reaching the world is announced once": two `ReachWorld` for one session give one `CharacterInWorld`.
  - "A session that is not the newest does not reach the world": sessions 1 and 2, `CharacterReachedWorld` of 1 gives no event.
  - "A new level is announced and kept": after `CharacterLeveled` to 7 and a newer session leaving, the repeated `CharacterOnline` of the older session has level 7.
  - "The level of an unknown session is ignored", "A deleted character is announced".
  - "Presence reports nothing without a character": `ReachWorld` and `SetLevel` of a session without one send nothing.
- [ ] **Step 2:** `bash t.sh "[directory]"` fails to compile. **Step 3:** implement. **Step 4:** full `realm_server_tests` pass, `realm_server` builds.
- [ ] **Step 5: Commit** `feat: the directory knows levels and who is in the world`.

### Task 2: Friend service

**Interfaces (produces):**

```cpp
struct FriendEntry { uint64 character; String name; uint32 level; uint32 raceId; uint32 classId; uint8 isOnline; };
struct FriendListOpened { std::vector<uint64> friends; };
struct OpenFriendList { using Answer = FriendListOpened; uint64 character; uint64 session; };   // request; loads the list
struct CloseFriendList { uint64 character; uint64 session; };                                   // the login did not go on
struct AddFriend { uint64 character; String name; };
struct RemoveFriend { uint64 character; String name; };
struct AskFriendList { uint64 character; };
struct FriendList { uint64 character; std::vector<FriendEntry> friends; };                      // to the worker, for the client
struct FriendResult { uint64 character; uint8 result; String name; };                           // game::friend_command_result
struct FriendStatus { uint64 character; uint8 isOnline; std::vector<uint64> recipients; };
struct FriendsKnown { uint64 character; std::vector<uint64> friends; };                         // event for placement; empty = forgotten

class FriendService final : public NonCopyable { public: explicit FriendService(MessageBus& bus, AsyncFriendDatabase& database); };
```

`IFriendDatabase` gets `std::optional<uint64> FindCharacterByName(String name)` (same query as `GetCharacterIdByName`) and `void RemoveFromFriendLists(uint64 characterId)` (one `DELETE ... WHERE friend_id`);
`GetCharactersWithFriend` and `AreFriends` go if nothing else uses them.

Decisions: a list is kept from `OpenFriendList` until `CharacterOffline` or `CloseFriendList` of the same session. A reverse index "who has X on an open list" replaces the database query at every login and logout.
Level and online mark come from the Directory's events, everything else from the database. Names are looked up in the database, online or not. Requests of a character run in the order of its database key.
`CharacterInWorld` announces "online" and sends the character its list; `CharacterOffline` announces "offline" only if the session was the newest and had reached the world. A list that could not be loaded is
loaded again at `AskFriendList`; until then adding is refused without a result, as a failed write is today.

- [ ] **Step 1: Failing tests** `[friends]`, `FriendFixture` with a database in memory and the Directory's events published by hand:
  - "Opening answers with the friends and tells placement"; "A failed load answers with nobody and is repeated when the list is asked for".
  - "The list has live level and online mark"; "A friend's new level sends the list again", only to workers of players who have that friend.
  - "Online and offline reach who has the character as a friend, one message per worker", and nobody whom the character itself has.
  - "The older session ending changes nothing"; "A closed list is forgotten"; "A list that arrives after closing is dropped"; "A character that never reached the world is not announced".
  - "Adding": Success with the new list; `PlayerNotFound`, `CannotAddSelf`, `AlreadyFriends`; with 50 friends `FriendListFull`; two quick adds of one name give one Success and one `AlreadyFriends`; two quick
    adds with 49 friends give one Success and one `FriendListFull`.
  - "Removing": Success, list without the friend; `NotFriends`.
  - "A deleted character disappears from open lists and from the database".
- [ ] **Step 2:** red. **Step 3:** implement. **Step 4:** green, plus a mutation check of the conditions (session comparisons, limit, reverse index).
- [ ] **Step 5: Commit** `feat: a service owns the friend lists`.

### Task 3: Sessions and placement use the friend service

**Interfaces (produces):**

```cpp
class SocialRelations final : public NonCopyable
{
public:
	explicit SocialRelations(MessageBus& bus);                       // subscribes to FriendsKnown and GuildChanged as ServiceId::Placement
	[[nodiscard]] SocialRelation Get(uint64 character, uint64 other) const;   // Friend before GuildMate
};
```

`GuildChanged { uint64 character; uint64 guild; }` is declared in `guild_messages.h` in this task; nobody sends it before Task 5, so `program.cpp` keeps asking `GuildMgr` for guild mates until Task 6.

- [ ] **Step 1: Failing tests** `[social]`: friend, guild mate, both (Friend), neither, two characters without a guild (None), forgotten after an empty list and after guild 0, one-sided friendship counts for its owner only.
- [ ] **Step 2: `FriendModule`** loses `FriendMgr` and the database. `OnCharacterLoading` sends `OpenFriendList` and continues the login with the answer or without one; if the player is gone or has no character
  after `loaded()`, it sends `CloseFriendList`. Client packets become orders; `FriendList`, `FriendResult` and `FriendStatus` become today's packets, except while FRIENDS is off.
- [ ] **Step 3: `program.cpp`**: `FriendService`, `SocialRelations`; `ShardService` asks `SocialRelations`. Delete `friend_mgr.*` and its test.
- [ ] **Step 4:** full `realm_server_tests`; E2E `friends_subsystem`, `duplicate_login` and `shards_group_joins` in Release. All pass.
- [ ] **Step 5: Commit** `feat: sessions and placement use the friend service`.

### Task 4: Rules of a guild

`Guild` without players, database and messages.

**Interfaces (produces):**

```cpp
struct GuildMemberInfo { uint64 character; uint32 rank; String name; uint32 level; uint32 raceId; uint32 classId; };
class Guild final
{
public:
	explicit Guild(const GuildData& data);
	[[nodiscard]] const GuildMemberInfo* FindMember(uint64 character) const;
	[[nodiscard]] const GuildMemberInfo* FindMember(const String& name) const;     // upper and lower case do not count, as in the database today
	[[nodiscard]] bool HasPermission(uint64 character, uint32 permission) const;
	[[nodiscard]] uint32 GetLowestRank() const;
	[[nodiscard]] game::guild_command_result::Type CanRemove(uint64 actor, uint64 target) const;
	[[nodiscard]] game::guild_command_result::Type CanChangeRank(uint64 actor, uint64 target, bool promote) const;
	void Add(GuildMemberInfo member); void Remove(uint64 character); void SetRank(uint64 character, uint32 rank); void SetLevel(uint64 character, uint32 level);
};
[[nodiscard]] std::vector<GuildRank> GetDefaultGuildRanks();   // the five ranks of GuildMgr::CreateGuild
```

- [ ] **Step 1: Failing tests** `[guild]`: the rules of `GuildModule::RemoveMember` and `ChangeMemberRank` as they are: nobody removes themselves, somebody of the same or a higher rank, or without the permission;
  the leader raises rank 4 to 1 step by step but never to 0; an officer raises 4 to 2 and not to 1; the lowest rank cannot be lowered; the permission `Promote` covers both directions; an unknown target gives
  `PlayerNotFound`; a rank outside the list has no permissions.
- [ ] **Step 2:** red. **Step 3:** implement. **Step 4:** green. **Step 5: Commit** `feat: the rules of a guild stand on their own`.

### Task 5: Guild service

**Interfaces (produces):** orders name the character that acts; the guild is always the one it is a member of.

```cpp
// worker to service
struct InviteToGuild { uint64 character; String name; };      struct AcceptGuildInvitation { uint64 character; };   struct DeclineGuildInvitation { uint64 character; };
struct RemoveFromGuild { uint64 character; String name; };    struct ChangeGuildRank { uint64 character; String name; uint8 promote; };
struct LeaveGuild { uint64 character; };                      struct DisbandGuild { uint64 character; };
struct SetGuildMotd { uint64 character; String motd; };       struct SayInGuild { uint64 character; uint8 isOfficerChat; String text; };
struct CreateGuild { uint64 character; String name; };        struct AskGuildRoster { uint64 character; };
struct FindGuild { using Answer = GuildFound; uint64 guild; };   struct GuildFound { uint8 exists; String name; };
// service to worker
struct GuildMembership { uint64 character; uint64 session; uint64 guild; };        // at every login and at every change, 0 = none
struct GuildWorkers { uint64 guild; std::vector<uint64> workers; };                // to every worker with online members, when the set changes
struct GuildResult { uint64 character; uint8 command; uint8 result; String name; };
struct GuildInvitation { uint64 character; String inviter; String guildName; };    struct GuildInvitationDeclined { uint64 character; String name; };
struct GuildEventOccurred { uint8 event; std::vector<String> arguments; std::vector<uint64> recipients; };
struct GuildText { uint64 sender; uint8 isOfficerChat; String text; std::vector<uint64> recipients; };
struct RemovedFromGuild { uint64 character; String remover; };
struct GuildRoster { uint64 character; String motd; std::vector<GuildRankEntry> ranks; std::vector<GuildRosterEntry> members; };   // fields of today's packet

class GuildService final : public NonCopyable
{
public:
	explicit GuildService(MessageBus& bus, AsyncGuildDatabase& database);
	void Load();                                   // as GuildMgr::LoadGuilds, stops the start if it fails
	[[nodiscard]] bool IsLoaded() const;
};
```

Decisions: changes take effect in memory at once and are then written, keyed by guild; a failed write is an error in the log. Only founding waits for the database, with name and founder reserved meanwhile.
Names of members are looked up in the guild, no longer in the database. An invited player is looked up with `FindCharacter` at the Directory. An invitation ends with the session of the invited, with the guild,
and with the deletion of the character. "LoggedIn" is announced at `CharacterInWorld`, "LoggedOut" like "offline" of friends. `GuildChanged` is published at login, at every change, and with 0 at logout.

- [ ] **Step 1: Failing tests** `[guild]`, `GuildFixture` with a database in memory, three characters on two workers and the Directory's events published by hand:
  - Logging in: membership to the worker, also 0; "LoggedIn" to the others only after reaching the world; roster with live level and online mark; `GuildWorkers` on the first and last member of a worker.
  - Inviting: `NotInGuild`, `NotAllowed`, `PlayerNotFound`, `InvitePending`, `AlreadyInGuild`, `AlreadyInOtherGuild`, `Ok` with the invitation to the other worker; accepting joins with the lowest rank and announces
    it to everybody; accepting twice, after a disbanding and after founding a guild does nothing; declining tells the inviter; the invitation ends with the session but not with an older one; no answer of the
    Directory gives `PlayerNotFound`.
  - Removing, promoting, lowering: the results of Task 4 as `GuildResult`; membership 0 and `RemovedFromGuild` for the target; two promotions right after each other raise by two ranks and store the second one.
  - Leaving: `Ok` and membership 0; the leader leaving disbands. Disbanding: only the leader; "Disbanded" and membership 0 for everybody online; the name is free again.
  - Text: one message per worker, only to members with the permission to read; nothing without the permission to write. Message of the day: stored, announced, in the roster.
  - Founding: default ranks and founder stored; a second guild with the same name and a second founding by the same character are ignored while the first one is being stored; a failure frees both.
  - Deleting a character: member removed and "Left" announced; the leader disbands. A failed write changes nothing for the players and does not end the process.
- [ ] **Step 2:** red. **Step 3:** implement; remove `LIMIT 100` in `MySQLDatabase::LoadGuilds`. **Step 4:** green, plus a mutation check of the conditions.
- [ ] **Step 5: Commit** `feat: a service owns the guilds`.

### Task 6: Sessions use the guild service

**Interfaces (produces):**

```cpp
struct GuildPosition { uint64 character; String name; float x; float z; };
struct GuildPositions { std::vector<GuildPosition> positions; };
struct FindGuildPositions { using Answer = GuildPositions; uint64 guild; uint32 map; InstanceId instance; };   // worker to worker

class GuildSessions final
{
public:
	void SetGuild(uint64 character, uint64 session, uint64 guild);
	void Remove(uint64 character, uint64 session);
	void SetWorkers(uint64 guild, std::vector<WorkerId> workers);
	[[nodiscard]] uint64 GetGuild(uint64 character) const;
	[[nodiscard]] const std::set<uint64>& GetMembers(uint64 guild) const;
	[[nodiscard]] const std::vector<WorkerId>& GetWorkers(uint64 guild) const;      // forgotten with the last member here
};

/// Asks every worker for the positions of its members and completes once, with what arrived.
void GatherGuildPositions(MessageBus& bus, Endpoint worker, const std::vector<WorkerId>& workers, FindGuildPositions request, std::function<void(std::vector<GuildPosition>)> completed);
```

- [ ] **Step 1: Failing tests** `[guild]`: membership per session (an older session ending keeps the newer), change of guild, workers forgotten with the last member; gathering from two workers, with one that does
  not answer within 5 seconds, and from no worker (completed with an empty list).
- [ ] **Step 2: `GuildModule`** loses `GuildMgr` and the database: client packets become orders, messages become today's packets. `GuildMembership` calls `Player::GuildChange` if the guild differs from the one of the
  character data. Position requests are limited to one per second and character as today and leave out the asking character. `Player::OnGuildQuery` moves into the module, works while GUILD is off as today, and sends
  nothing if the service does not answer.
- [ ] **Step 3: `program.cpp`**: `GuildService` with the wait for `IsLoaded`; `SocialRelations` alone answers for placement. `Player` loses `GuildMgr`. Delete `guild_mgr.*`.
- [ ] **Step 4:** full `realm_server_tests`, `python tools/shutdown_check.py`, E2E in Release: `guild_subsystem`, `friends_subsystem`, `duplicate_login`, `node_quick_relogin`, `shards_group_joins`. All pass.
- [ ] **Step 5: Commit** `feat: sessions use the guild service`.

### Task 7: Measure, document, review

- [ ] **Step 1:** `realm_load` in Release with 10,000 clients, once. Expected: valid, main thread not above 43.5 % by more than ten points. The tool has no friends and guilds; the run shows that logins did not get
  slower and that nothing else suffers.
- [ ] **Step 2:** `docs/realm-services.md`: the two services, the profile and events of the Directory, "one message per worker with recipients", worker-to-worker requests. `docs/realm-load.md`: one row. **Commit**
  `docs: friends and guilds as services`.
- [ ] **Step 3:** Review of the whole branch by a fresh reviewer, one round of fixes, then the fast gate once on the final commit.

## Not in this plan

- Two sessions of one character in `PlayerManager` (it returns the older one) and a number per login instead of per connection: plan 2d, noted in `docs/realm-services.md`.
- Groups, and the relation "in the same group" for placement: plan 2c.
