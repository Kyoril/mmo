# Services of the realm

The realm is being divided into *workers*, which hold client connections, and *services*, which own what several players share. One day
they run in processes of their own ([design](superpowers/specs/2026-12-23-realm-workers-design.md)). Today they are parts of one process
that talk through messages, so that nothing has to be rewritten then.

| Service | Owns | Folder |
|---|---|---|
| Directory | who is online and in the world, with name, level, race and class, and on which worker | `src/realm_server/services/directory` |
| Channels | chat channels: members, rooms, distribution | `src/realm_server/services/channels` |
| Friends | the friend lists of who is online, and who hears when somebody comes or goes | `src/realm_server/services/friends` |
| Guilds | guilds: members, ranks, invitations, guild chat, events | `src/realm_server/services/guilds` |

Placement is not a service yet, but `SocialRelations` (`src/realm_server/services/placement`) already hears from the events above who is a
friend or guild mate of whom, for the choice of a shard.

Groups and shards still work the old way, with direct access to `Player`.

## Rules

- A service holds no pointer to a session, a world node or another service. It includes nothing of them, except the `*_messages.h` of
  other services. `tools/tests/test_realm_service_boundaries.py` checks this.
- A service has its own database interface and its own tables.
- Workers name other players by character id. What a service needs to know about players, it learns from the events of the Directory.
- What several players of one worker are to see goes to the worker once, with the list of its characters that are meant (`recipients`). The
  worker writes the packets.
- What changes all the time stays on the workers. The positions of guild mates are asked from every worker that has members online
  (`GuildSessions`, `GatherGuildPositions`). One that does not answer is left out after five seconds.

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

## Two sessions of one character

While a login replaces an older one, a character can have two sessions for a moment. The Directory counts the one that entered last.
`CharacterOffline` names the session that ended; a receiver has to compare it with the one it knows and ignore it if they differ.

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

## Rooms of a channel

A channel with more than `channelRoomSize` members (section `chat` of the realm's configuration, 2000 by default, 0 for no limit) is divided into
rooms that cannot read each other. Whoever enters gets the room with most members of their group, then of their language, then the fullest
one. A character keeps its room until it leaves the channel or logs out. Players are not told about rooms.

Known limits:

- The texts of 1.5 seconds are delivered together, channel by channel. Within a channel they keep their order; between channels they may not.
- When a full channel shrinks, newcomers go to the fuller rooms. Whoever is left in a small room talks to few people until the next login.
- The Directory's `CharacterOffline` and a worker's `EnterChannels` take different ways. Within one process the first always arrives first.
  Before the services move into processes of their own, every login needs its own number instead of one per connection.
