# Realm Workers, Step 2a: Messages, Directory, Whispers and Channels

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** The realm has a message bus and its first two services. Whispers and chat channels no longer touch the object of another
player, and a channel message no longer goes to every player of the realm.

**Architecture:** Parts of the realm talk through a `MessageBus`: orders, requests with an answer and a time limit, and events. In role
`all` the bus delivers through the message loop. Each message can be written to a packet and read back, which the tests always do. The
Directory knows who is online on which worker. The Channels service owns membership, rooms and distribution; the worker only keeps which
of its sessions are in which room.

**Tech Stack:** C++20, asio, Catch2 v2, Python (tool test), MySQL.

**Spec:** [design](../specs/2026-12-23-realm-workers-design.md), sections "Services", "Channels", "Structure", "Tests" and "Order" (step 2).

## Step 2 in four plans

Each one is merged on its own and leaves production working.

| Plan | Content |
|---|---|
| **2a (this one)** | bus, Directory (who is online), whispers, channels with rooms |
| 2b | Friends and Guilds |
| 2c | Groups, and the traffic between members that goes from worker to worker |
| 2d | Placement, Operations, one session per account and character ownership in the Directory, GM commands that reach other players, the remaining uses of `PlayerManager` across sessions; measurement |

## Global Constraints

- Nothing on the wire changes, neither game nor auth protocol. No version bump. No database migration.
- Players notice nothing, except that a channel with more than 2,000 members is divided into rooms.
- A service has its own state, database interface and tables. No service holds a pointer to another service or a session.
- Messages are always delivered through the message loop, never as a direct call. All messages of the bus arrive in the order they were sent.
- A request has a time limit, five seconds by default. Every caller handles "no answer".
- `channelRoomSize` is 2000 by default, 0 turns rooms off.
- The words worker, hub or service never appear in a text for players.
- Allman braces, tabs, `m_camelCase`, Doxygen on public members, copyright line, tests first. No exceptions.

## Review Focus

- A character logs out while its channel list is being loaded: it is in no room afterwards. If it is back already, only the new login counts.
- Two sessions of one character exist for a moment: when the older one goes, the newer stays online and stays in its rooms.
- The realm stops with messages and requests still queued: nothing is delivered to destroyed objects and the process exits.
- Somebody writes to a channel that they are not in, or that no longer exists in the game data: nothing is sent.
- The recipient of a whisper leaves between lookup and delivery: the whisper is dropped without an error.
- A message is cut off or has bytes left over: it is dropped and logged, not half read.

## Files

- Create `src/realm_server/messaging/`: `endpoint.h`, `message_bus.h/.cpp`.
- Create `src/realm_server/services/directory/`: `directory_messages.h`, `directory_service.h/.cpp`.
- Create `src/realm_server/services/channels/`: `channel_messages.h`, `channel_rooms.h/.cpp` (pure), `channel_service.h/.cpp`.
- Create `src/realm_server/sessions/channel_sessions.h/.cpp`: the worker's side of the channels.
- Modify `player.h/.cpp`, `player_manager.h/.cpp`, `program.cpp`, `configuration.h/.cpp`.
- Delete `chat_channel_mgr.h/.cpp`.
- Create `src/tests/realm_server_tests/message_bus_fixture.h`, `test_message_bus.cpp`, `test_directory_service.cpp`,
  `test_channel_rooms.cpp`, `test_channel_service.cpp`, `test_channel_sessions.cpp`; `tools/tests/test_realm_service_boundaries.py`.
- Modify `docs/realm-load.md`; create `docs/realm-services.md`.

Existing files are not moved. `Player` and the modules go to `sessions/` in 2d, when what is left of them is known.

---

### Task 1: The message bus

**Interfaces:**
- Produces, in `messaging/endpoint.h`: `enum class ServiceId : uint8 { Directory, Channels }`; `using WorkerId = uint16`;
  `constexpr WorkerId LocalWorker = 1`; `class Endpoint` with `static Endpoint Service(ServiceId)`, `static Endpoint Worker(WorkerId)`,
  `==`, `<=>` and a log operator.
- Produces, in `messaging/message_bus.h`: `enum class MessageId : uint16`, with one block of 100 numbers per service. A message is a struct with
  `static constexpr MessageId Id`, `void Write(io::Writer&) const` and `[[nodiscard]] bool Read(io::Reader&)`; a request also has
  `using Answer = <struct with Write and Read>`.
- `class MessageBus final : public NonCopyable`:
  - `MessageBus(std::function<void(std::function<void()>)> post, std::function<GameTime()> now, bool writesPackets)`
  - `template<class T> void Handle(Endpoint receiver, std::function<void(Endpoint sender, const T&)>)`; a second handler for the same pair asserts
  - `template<class T> void Answer(Endpoint receiver, std::function<void(Endpoint sender, const T&, std::function<void(typename T::Answer)> answer)>)`;
    the answer may come later
  - `template<class T> void Subscribe(Endpoint receiver, std::function<void(const T&)>)`, `template<class T> void Publish(Endpoint sender, T event)`
  - `template<class T> void Send(Endpoint sender, Endpoint receiver, T message)`
  - `template<class T> void Request(Endpoint sender, Endpoint receiver, T request, std::function<void(std::optional<typename T::Answer>)>, GameTime limit = 5 * constants::OneSecond)`
  - `void Update()`: requests past their limit get `std::nullopt`; `void Stop()`: drops everything queued and every open request without
    calling anybody, and ignores what is sent afterwards.

One call of `post` per message. A message without a handler is logged as an error; a request without a handler gets `std::nullopt` at once
through the loop. An answer that arrives after its limit is dropped. With `writesPackets` the bus writes each message to a buffer, reads
it back and passes on the copy; if `Read` fails or bytes are left, it logs an error and drops it. `program.cpp` passes `false`.

- [ ] **Step 1: Failing tests** in `test_message_bus.cpp`, tag `[messages]`, on `message_bus_fixture.h` (a queue run by `Deliver()`, a clock set
  by hand, `writesPackets = true`):
  `"A message is not delivered during the call that sends it"`; `"Messages arrive in the order they were sent, across receivers"`;
  `"A message sent by a handler comes after those already waiting"`; `"A request gets its answer once"`, also when answered later;
  `"A request without an answer ends after its limit"` (4,999 ms: open; 5,000 ms: `nullopt`; a late answer changes nothing);
  `"A request nobody handles ends without an answer"`; `"Every subscriber gets an event"`;
  `"A message that is cut off or too long is dropped"` (test structs whose `Write` writes less or more than `Read` reads);
  `"Nothing is delivered after Stop"` (queued message, open request, later send).
- [ ] **Step 2:** Add the sources to `src/tests/realm_server_tests/CMakeLists.txt`.
  Run: `cmake --build build --config Debug -j 12 -t realm_server_tests -- /p:CL_MPCount=12`. Expected: compile error, no `MessageBus`.
- [ ] **Step 3: Implement.** Handlers are stored by `(receiver, MessageId)` with the type erased.
- [ ] **Step 4:** Run: `bin/Debug/realm_server_tests.exe "[messages]"`. Expected: all pass.
- [ ] **Step 5: Boundary test** `tools/tests/test_realm_service_boundaries.py`: no file below `src/realm_server/messaging` or
  `src/realm_server/services` includes `player.h`, `player_manager.h`, `player_group.h`, `world.h`, `world_manager.h`, anything of `sessions/` or
  `modules/`, and no service includes a header of another service except `*_messages.h`. A second test feeds the checking function a
  forbidden include and expects it to be reported. Run: `python -m unittest tools.tests.test_realm_service_boundaries`. Expected: OK.
- [ ] **Step 6: Commit** `feat: the realm's parts can talk through messages`.

### Task 2: The Directory knows who is online

**Interfaces:**
- Consumes: `MessageBus`.
- Produces, in `directory_messages.h`: order `CharacterEntered { uint64 character; uint64 session; uint64 account; String name; }`, order
  `CharacterLeft { uint64 character; uint64 session; }`, both sent by a worker; events `CharacterOnline { uint64 character; uint64 session; WorkerId worker; String name; }`
  and `CharacterOffline { uint64 character; uint64 session; }`; request `FindCharacter { String name; }` with
  `Answer { bool isOnline; uint64 character; WorkerId worker; }`.
- `DirectoryService(MessageBus&)`.
- `session` is a number that `PlayerManager` gives to each `Player` when it is added; it is unique per worker and never 0.

The rule for two sessions of one character: the newest entered session is the one that is found. `CharacterOffline` is published for each
session that leaves; if an older one is still there, it is found again and `CharacterOnline` is published for it. Names are compared
exactly, as today.

- [ ] **Step 1: Failing tests** in `test_directory_service.cpp`, tag `[directory]`:
  `"A character is found by name with its worker"`; `"Nobody is found under an unknown name"`;
  `"A character that left is not found"`; `"The older session leaving does not take the newer one offline"`;
  `"The newer session leaving brings the older one back"`; `"Leaving twice is harmless"`;
  `"Entering and leaving are published in order"`; `"The same character on another worker is found there"`.
- [ ] **Step 2:** Run the build. Expected: compile error, no `DirectoryService`.
- [ ] **Step 3: Implement** the service. `PlayerManager` gets the bus in its constructor and sends the two orders in `OnCharacterChanged` and
  `PlayerDisconnected`, where the session index changes, and only when the character really changes: calling `OnCharacterChanged` twice with the same character sends one order.
- [ ] **Step 4:** Run `bin/Debug/realm_server_tests.exe`. Expected: all pass, the old suites included.
- [ ] **Step 5: Commit** `feat: the directory knows which characters are online`.

### Task 3: Whispers through the Directory

**Interfaces:**
- Consumes: `FindCharacter`.
- Produces, in `directory_messages.h`: order to a worker `DeliverWhisper { uint64 recipient; uint64 sender; String text; }`.

The sender's session checks the name as today, asks the Directory and sends `DeliverWhisper` to the worker in the answer. Only then the
whisper goes to the database log, keyed by the sender, as today. Not found: the message of today. No answer: `"Whispers are currently unavailable."`
The receiving worker looks for the session and sends the packet of today, byte for byte. The sender's session may be gone or have another character when the
answer comes; then nothing happens.

- [ ] **Step 1: Failing test** in `test_directory_service.cpp`: `"Two whispers to one player arrive in the order they were written"`, with the lookup and the
  delivery played by the test through the bus. The rule lives in a free function
  `void SendWhisper(MessageBus&, Endpoint worker, uint64 sender, const String& targetName, String text, std::function<void(WhisperResult)>)`
  with `enum class WhisperResult { Sent, NotOnline, Unavailable }` in `sessions/whisper.h/.cpp`; `"A whisper to nobody reports NotOnline"` and
  `"A whisper without an answer reports Unavailable"` test the other two results.
- [ ] **Step 2:** Build. Expected: compile error, no `SendWhisper`.
- [ ] **Step 3: Implement** and use it in `Player::OnChatMessage`. `program.cpp` registers `DeliverWhisper` for `LocalWorker`.
- [ ] **Step 4:** Run `bin/Debug/realm_server_tests.exe`. Expected: all pass.
- [ ] **Step 5: Commit** `feat: whispers find their recipient through the directory`.

### Task 4: Rooms

**Interfaces:**
- Produces, in `channel_rooms.h`: `using RoomId = uint32` (0 is the first room);
  `struct RoomMember { uint64 character; uint64 group; uint8 language; }`;
  `class ChannelRooms` for one channel: `explicit ChannelRooms(uint32 roomSize)`, `RoomId Add(const RoomMember&)`, `void Remove(uint64 character)`,
  `std::optional<RoomId> Find(uint64 character) const`, `size_t GetRoomCount() const`.

A character joins, among the rooms that are not full, the one with most of its group (`group` 0: no group), then most of its language,
then the fullest. The last rule fills rooms up, so that they do not all become half empty. A new room is opened only when every
room is full. An empty room is removed, except the first; numbers are used again, the lowest free one first. Adding a character twice
keeps its room.

The spec says "the room with most free places among those that have its group members". A room with one group member and many free places would then beat the one
with the other three. The rule above follows the purpose, meeting the group, and is this plan's deviation.

- [ ] **Step 1: Failing tests** in `test_channel_rooms.cpp`, tag `[channels]`: `"Up to the limit there is one room"` (2,000 members, one room; the next one opens
  the second); `"A size of 0 means one room for everybody"`; `"Group members meet in one room"`;
  `"A full room is not used, not even for the group"`; `"Without a group the language decides"`; `"Otherwise the fullest room with a free place is used"`;
  `"An empty room is closed and its number used again"`; `"Adding twice keeps the room"`.
- [ ] **Step 2:** Build. Expected: compile error.
- [ ] **Step 3: Implement.** Each room counts its members per group and per language, so that adding costs time per room and not per member.
- [ ] **Step 4:** Run `bin/Debug/realm_server_tests.exe "[channels]"`. Expected: all pass.
- [ ] **Step 5: Commit** `feat: a crowded channel is divided into rooms`.

### Task 5: The Channels service

**Interfaces:**
- Consumes: `ChannelRooms`, `CharacterOffline`, `AsyncChatChannelDatabase`, `ComputeEffectiveChannelMemberships`.
- Produces, in `channel_messages.h`. Orders to the service: `EnterChannels { uint64 character; uint64 session; uint64 group; uint8 language; }`,
  `JoinChannel { uint64 character; String name; }`, `LeaveChannel { uint64 character; uint32 channel; }`,
  `SayInChannel { uint64 character; uint32 channel; String text; }`.
  Orders to a worker: `ChannelsEntered { uint64 character; uint64 session; std::vector<ChannelEntry> channels; }` with
  `ChannelEntry { uint32 channel; uint32 room; uint32 flags; String name; }`,
  `ChannelChanged { uint64 character; uint8 kind; ChannelEntry entry; }` (`kind` is `game::channel_notify`),
  `ChannelTexts { uint32 channel; uint32 room; std::vector<ChannelText> texts; }` with `ChannelText { uint64 sender; String text; }`.
- `ChannelService(MessageBus&, AsyncChatChannelDatabase&, std::vector<ChannelDefinition>, uint32 roomSize)`; `ChannelDefinition { uint32 id; String name; uint32 flags; }`;
  `void Flush()`, called by `program.cpp` every 1,500 ms as today.

The service remembers per character its session, worker, group, language and channels. `Flush` collects the texts per room and sends one `ChannelTexts` to
each worker with members in that room. Joining and leaving is stored with `SetCharacterChannelState`, entering is not, as today. Names of channels are compared
without case, as today. `EnterChannels` replaces an earlier session of the character. `CharacterOffline` counts only for the session the service has. If the database fails, the
defaults apply, as today.

- [ ] **Step 1: Failing tests** in `test_channel_service.cpp`, tag `[channels]`, with a mock of `IChatChannelDatabase` whose answers the test releases:
  `"Entering gives the default channels and the stored ones"`; `"A channel the character left stays left"`;
  `"A character that went offline while loading is in no channel"`; `"A new login while the old one is loading gets one list"`;
  `"The older session going offline keeps the newer one in its rooms"`; `"Joining by name ignores case and is stored"`;
  `"Joining twice reports AlreadyMember and stores nothing"`; `"An unknown channel reports DoesNotExist"`; `"Leaving is stored and ends the messages"`;
  `"Leaving a channel that left the game data is stored"`; `"Who is not in the channel cannot write to it"`;
  `"A room gets its texts in order, once per worker"` (two workers, two texts: one `ChannelTexts` with both for each);
  `"A text stays in its room"` (`roomSize` 2, three members).
- [ ] **Step 2:** Build. Expected: compile error.
- [ ] **Step 3: Implement.**
- [ ] **Step 4:** Run `bin/Debug/realm_server_tests.exe "[channels]"`. Expected: all pass.
- [ ] **Step 5: Commit** `feat: chat channels are a service of their own`.

### Task 6: Sessions use the Channels service

**Interfaces:**
- Consumes: the messages of Task 5.
- Produces, in `sessions/channel_sessions.h`: `class ChannelSessions`: `void Enter(uint64 character, uint64 session, const std::vector<ChannelEntry>&)`,
  `void Join(uint64 character, const ChannelEntry&)`, `void Leave(uint64 character, uint32 channel)`, `void Remove(uint64 character)`,
  `const std::unordered_set<uint64>& GetMembers(uint32 channel, uint32 room) const`, `bool IsMember(uint64 character, uint32 channel) const`.
- `Player::SendPackets(...)`: writes several packets into the send buffer and flushes once. `SendPacket` uses it.

`Player` loses `m_chatChannels` and `m_channelMgr`; it sends orders and turns `ChannelsEntered`, `ChannelChanged` and `ChannelTexts` into the
packets of today, byte for byte. A member gets all texts of one `ChannelTexts` with one flush. `ChannelsEntered` for a session that is gone or
has another character is ignored. `m_locale` is the language, `m_characterData->groupId` the group. `ChannelSessions::Remove` is called wherever `LeaveAllChatChannels` is called today and
when the character changes. The chat log keeps its rule: a channel message is stored also when the sender is not a member.

- [ ] **Step 1: Failing tests** in `test_channel_sessions.cpp`, tag `[channels]`: `"Members are listed per room"`; `"Entering again replaces the rooms of the character"`;
  `"A removed character is in no room"`; `"Leaving a channel keeps the others"`.
- [ ] **Step 2:** Build. Expected: compile error.
- [ ] **Step 3: Implement**, remove `chat_channel_mgr.*`, read `channelRoomSize` from the section `chat` of the realm's configuration, and write it with its default in `save`.
  In `stopRealm` the bus stops after `playerManager.DisconnectAll()` and `worldManager.DisconnectAll()`. `MessageBus::Update` runs every second on the timer queue.
- [ ] **Step 4:** Build `realm_server`, `realm_server_tests`. Run `bin/Debug/realm_server_tests.exe` and `python tools/shutdown_check.py`. Expected: all pass, the
  realm exits on its own.
- [ ] **Step 5: End to end.** Whispers are covered by existing scenarios (`shards_group_joins`, `node_group_enters_dungeon`, `shards_login_queue`), so none is added. Channels are
  covered by the load run of Task 7, which counts a client without a channel as a skipped action.
  Run, in Release and in two parallel stacks: `friends_subsystem`, `guild_subsystem`, `duplicate_login`, `relog_in_dungeon`, `node_quick_relogin`, `shards_group_joins`,
  `node_group_enters_dungeon`, `shards_login_queue`. Expected: 8 of 8 pass.
- [ ] **Step 6: Commit** `feat: sessions reach channels through messages`.

### Task 7: Measure and document

- [ ] **Step 1: Measure** in Release, everything on an SSD, nothing else building: 5,000 clients once and 10,000 clients twice, 60 s each. Expected: all three valid, no lost
  whisper, no skipped channel action, main thread at 10,000 clients not above 51.9 % by more than the ten points that single runs differ. If it is higher, find the cause with the
  sampler before going on.
- [ ] **Step 2: Document.** `docs/realm-load.md`: a row per run, version "channels", and what is left of `ChannelMgr::Flush`. `docs/realm-services.md`: what the bus promises, how a message and
  a service are added, `channelRoomSize`. Link it from `CLAUDE.md` where it describes `RealmModule`.
- [ ] **Step 3: Commit** `docs: the realm's services and what the channels cost`.
- [ ] **Step 4:** Review of the whole branch by a fresh reviewer, one round of fixes, then the fast gate once on the final commit.
