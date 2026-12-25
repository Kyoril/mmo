# Services of the realm

The realm is being divided into *workers*, which hold client connections, and *services*, which own what several players share. One day
they run in processes of their own ([design](superpowers/specs/2026-12-23-realm-workers-design.md)). Today they are parts of one process
that talk through messages, so that nothing has to be rewritten then.

| Service | Owns | Folder |
|---|---|---|
| Directory | who is online and in the world, with name, level, race and class, and on which worker; which session an account has, and who may use a character | `src/realm_server/services/directory` |
| Channels | chat channels: members, rooms, distribution | `src/realm_server/services/channels` |
| Friends | the friend lists of who is online, and who hears when somebody comes or goes | `src/realm_server/services/friends` |
| Guilds | guilds: members, ranks, invitations, guild chat, events | `src/realm_server/services/guilds` |
| Groups | groups: members, leader, loot rules, invitations | `src/realm_server/services/groups` |
| Placement | which world node, shard and dungeon instance every character is in, the login queue, the dungeons that groups and characters have open, shards that close | `src/realm_server/services/placement` |
| Operations | what concerns the whole realm: message of the day, time of day, shutdowns, switched features | `src/realm_server/services/operations` |

What a worker needs for its sessions is in `src/realm_server/sessions` and in the modules (`src/realm_server/modules`). The REST API
belongs to neither side: it asks the services by messages, as `Endpoint::Rest()`.

## Rules

- A service holds no pointer to a session, a world node or another service. It includes nothing of them, except the `*_messages.h` of
  other services. `tools/tests/test_realm_service_boundaries.py` checks this.
- Sessions and modules know services by their `*_messages.h` only, and nothing of the REST API. The same test checks this.
- A service has its own database interface and its own tables.
- Workers name other players by character id. What a service needs to know about players, it learns from the events of the Directory.
- What several players of one worker are to see goes to the worker once, with the list of its characters that are meant (`recipients`). The
  worker writes the packets.
- What changes all the time stays on the workers. The positions of guild mates are asked from every worker that has members online
  (`GuildSessions`, `GatherGuildPositions`). One that does not answer is left out after five seconds. Group chat, pings and the health of
  members go from worker to worker (`GroupSessions`), without the service.

## What the message bus promises

`MessageBus` (`src/realm_server/messaging/message_bus.h`) carries orders (`Send`), requests with an answer (`Request`) and events (`Publish`).

- Nothing is delivered during the call that sends it. Do not expect an effect on the next line.
- Everything arrives in the order it was sent, whoever the receiver is. That holds for the realm in one process; between processes it will
  hold per sender and receiver, so do not build on more.
- A request is completed exactly once: with the answer, or with nothing after five seconds. Handle both.
- After the callback of a request, the session that asked may be gone or play another character. Check it.
- After `Stop`, which the shutdown calls, nothing is delivered any more.

Unit tests use `message_bus_fixture.h`. There every message is written to a packet and read back, so a field that is missing in `Write` or
`Read` is found.

## Adding a message

1. Give it a number in `MessageId`, in the block of its service.
2. Write the struct in the service's `*_messages.h`: `Id`, `Write`, `Read`, and `Answer` if it is a request.
3. Register the receiver with `Handle`, `Answer` or `Subscribe`: a service in its constructor, a worker in the realm module that belongs to it.

These messages are not part of the auth or game protocol while the realm is one process, so they need no new protocol version.

## Accounts and characters

An account has one session, and a character one user, on whichever worker they are. The Directory decides both.

- **Account:** after the login server verified a client, its worker sends `OpenSession`. The Directory has every older session of the account
  kicked and answers when they are gone. If one does not go within ten seconds, the new connection ends instead. Of several that wait, the last one
  gets the account. Every `OpenSession` is followed by a `CloseSession` when the connection ends. A kick by the login server is `KickAccount`.
- **Character:** whoever wants to load, delete or move a character claims it first (`CharacterClaims::Claim`). It is granted when nobody else has it, in
  the order of asking. After 15 seconds without it, a login fails, a deletion does nothing and a summons is refused.
- A worker gives a character back when neither a session nor a world node needs it. The node counts because it saves the character while
  removing it: whoever loaded it before would see old data. A node that is lost has no characters any more.
- Call `EndUse` for every claim that was granted, also if the session that asked is gone by then.

## Two sessions of one character

The number of a session (`Player::GetSessionId`) is the number of its claim, so every login has its own and it is 0 at the character selection.
Two sessions never have one character at the same time, but news of an older one can arrive late between processes.
`CharacterOffline` names the session that ended; a receiver has to compare it with the one it knows and ignore it if they differ.

## Following, going to and summoning players

The commands of game masters that involve another player are in `ObserverModule`. It finds the other one through the Directory and asks its worker,
which asks the world node. Who follows whom is known on both workers (`FollowLinks`): the one of the target reports every arrival, the one of the
follower takes it along. Entering a map uses the place that was reported last and does not wait for an answer.

## Friends

A friend list is loaded when a character logs in and forgotten when it logs out. The login waits for it, because friends count when the
character gets its shard. A name that is added is looked up in the database, so friends can be added while they are offline. Changes show
at once and are taken back if the database refuses them.

## Guilds

All guilds are in memory from the start; the realm does not start without them. A request names only the character that asks. The service
knows its guild and rank and decides, so what a client or a worker believes does not matter.

Changes count at once and are written behind, in the order they were made. If a write fails, the realm logs an error and the change is lost with the
next restart. If that leaves a character in two guilds, the next start keeps it in the one it leads, else in the first one, and logs an
error. Only founding a guild waits for the database.

A login reads the guild of the character from the database, which may be a moment behind. The service sends the right one with every
login (`GuildMembership`), and the worker corrects it.

## Groups

All groups are in memory from the start; the realm does not start without them. A login asks for the group of its character (`OpenGroup`)
before it gets a shard, because a group belongs together. From then on the worker gets the whole group (`GroupRoster`) after every change,
until the session ends. A member who is missing in the next roster was removed; the end of a group is a message of its own.

- Only a character that is in the world can be invited, and it counts as online for its group. An invitation ends with the session that
  shows it.
- The first invitation founds the group. If nobody accepts one, the group ends again without a message.
- If the leader is away for a minute and somebody else is there, the member with the lowest id who is online leads the group. While nobody
  is there, the minute does not run.
- Changes are written behind, in the order they were made within a group. In one order for all groups, many new groups at once would hold up
  the saves of characters. If the database holds a character in two groups, the next start keeps it in the one it
  leads, else in the first one, and removes it from the other. A group with fewer than two members left is deleted.
- The world node of a character learns its group with the character, when a member joins or leaves, and again after every arrival.

## Placement

`PlacementService` decides where characters play, by the rules in [world-shards.md](world-shards.md). It gives orders about shards to the
world nodes (`IShardNodeLink`) and orders about characters to their workers, which have the link to the node of each character.

- **Entering a map** is one request, `PlaceCharacter`, for a login as for a map change. The answer names the node and the instance, says that the
  character waits in the login queue, or that no node hosts the map. If there is no answer after 30 seconds, a login fails and a map change ends
  in the character selection.
- **Afterwards** the worker sends `CharacterArrived` when the node has the character in the world, `PlacementFailed` when the node refused it, and
  `LeavePlacement` once at the end of the stay.
- **Sessions:** every `PlaceCharacter` has a new number (`Player::GetPlacementSession`), which all messages about the stay carry. It is not the
  number of the claim: a character in the login queue is not claimed. Placement ignores messages with another number than the last one, or from
  another worker, and the worker does the same in the other direction. So a login that takes over needs no goodbye of the old one.
- **Login queue:** `QueueMoved` tells the position, 0 when a place is held. The client then enters again and gets it. `LeaveQueue` gives it up.
- **Groups and friends:** placement hears of both itself (`GroupPlacement`, `SocialRelations`). Sessions do not send them along.
- **Dungeons:** `DungeonPlaces` knows which instance a group or a character has open, where a character came from, and who only visits. An open
  dungeon stays known after a logout or a lost connection, as long as the instance runs. A reset counts who is on the way into a dungeon as inside.

### Going to another shard

1. Placement sends `MoveCharacter` with the target, its node, how urgent it is, and a number that is new for every attempt.
2. The worker decides between seamless and loading screen, because it knows both nodes and the switch of the subsystem, and asks the node of the
   character.
3. Seamless: as soon as the old node gave the character away, the worker gives it to the new one and sends `TakeReservedPlace`. It does not wait
   for an answer, because the character is on no node meanwhile. If the shard is gone, its node refuses, and the character enters the map again.
   With a loading screen, it is a map change like any other.
4. If it does not work, `MoveEnded` says whether there was no time or an error. Placement tries again at once, later, or not at all.

`CancelMove` takes the order back. Both it and `MoveEnded` name the attempt, so late news of an older one do no harm.

`PlacementModule` is the side of the worker: it hands orders to the sessions and has the commands of game masters, the reset of dungeons and
"switch now". It adds the names of the nodes, which placement does not know.

## Operations

`OperationsService` keeps the state of the whole realm. It gives orders to the world nodes (`IRealmNodes`) and tells the workers by events.

- **State on the worker:** `RealmState` is a copy. A worker asks for it once (`AskRealmState`) and follows the events from then on. What a player is shown
  at the login comes from the copy, without a request.
- **Features:** a switch of a feature that the realm owns reaches the workers, the switch of any other the world nodes. The service remembers all switches
  until the realm restarts, and a world node that connects later gets them, together with the time of day.
- **Message of the day:** it counts once it is in the database. If it cannot be stored, the old one stays.
- **Shutdown:** the countdown is announced by an event (`ShutdownAnnounced`), which also keeps placement from merging shards. Once it is due, the login
  server is left, every worker logs its players out and answers (`StopSessions`), and then the world nodes are ordered to stop. The process ends when they are
  gone. SIGTERM does the same without a countdown.

## The REST API

Every request but `/uptime` and `/create-world` is a deferred one (`WebClient::RegisterDeferredRoute`): the handler asks a service and answers through a
`PendingAnswer` when the service does. The caller may be gone by then, so handlers hold no `WebClient`. Without an answer after five seconds, the
status is 503. `ClusterReport` asks placement at most once in five seconds, however many ask for `/cluster`.

## Rooms of a channel

A channel with more than `channelRoomSize` members (section `chat` of the realm's configuration, 2000 by default, 0 for no limit) is divided into
rooms that cannot read each other. Whoever enters gets the room with most members of their group, then of their language, then the fullest
one. A character keeps its room until it leaves the channel or logs out. Players are not told about rooms.

Known limits:

- The texts of 1.5 seconds are delivered together, channel by channel. Within a channel they keep their order; between channels they may not.
- When a full channel shrinks, newcomers go to the fuller rooms. Whoever is left in a small room talks to few people until the next login.
- The Directory's `CharacterOffline` and a worker's `EnterChannels` take different ways. Within one process the first always arrives first.
  Between processes it may not. Every login has its own number, so a newer one is not harmed, but a member whose end arrived before its
  `EnterChannels` would stay. That has to be solved before the services move into processes of their own.
