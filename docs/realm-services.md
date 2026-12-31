# Services of the realm

The realm is being divided into *workers*, which hold client connections, and *services*, which own what several players share. They talk
through messages. Usually all of it is one process. A realm can also run as a *hub*, which has all services, and several workers in processes of
their own ([design](superpowers/specs/2026-12-23-realm-workers-design.md)); see [Running a realm as hub and workers](#running-a-realm-as-hub-and-workers).

| Service | Owns | Folder |
|---|---|---|
| Directory | who is online and in the world, with name, level, race and class, and on which worker; which session an account has, and who may use a character | `src/realm_server/services/directory` |
| Channels | chat channels: members, rooms, distribution | `src/realm_server/services/channels` |
| Friends | the friend lists of who is online, and who hears when somebody comes or goes | `src/realm_server/services/friends` |
| Guilds | guilds: members, ranks, invitations, guild chat, events | `src/realm_server/services/guilds` |
| Groups | groups: members, leader, loot rules, invitations | `src/realm_server/services/groups` |
| Placement | which world node, shard and dungeon instance every character is in, the login queue, the dungeons that groups and characters have open, shards that close | `src/realm_server/services/placement` |
| Operations | what concerns the whole realm: message of the day, time of day, shutdowns, switched features | `src/realm_server/services/operations` |
| Gate | who may come in, by asking the login server, and how full the workers are | `src/realm_server/services/gate` |
| Administration | which deleted accounts of the login server are still to be removed here | `src/realm_server/services/administration` |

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
- Everything one process sends to another arrives in the order it was sent, whoever the endpoints are. Between different processes there is no
  common order: what one worker tells another may come before or after the news of the hub on the same matter. A receiver of such a
  message checks whether it still fits, see `GroupSessions::IsOnline` and `FollowLinks::IsFollowing`. `test_two_workers.cpp` has cases for this.
- A request is completed exactly once: with the answer, or with nothing after five seconds or when the other process is lost. Handle both.
- An event goes to another process once, if somebody there subscribed to it. Only services publish.
- `MessageBus::GetWorker` is the endpoint of this process's own worker. A hub has none.
- After the callback of a request, the session that asked may be gone or play another character. Check it.
- After `Stop`, which the shutdown calls, nothing is delivered any more.

Unit tests use `message_bus_fixture.h`. There every message is written to a packet and read back, so a field that is missing in `Write` or
`Read` is found.

## Links between processes

Two kinds of processes log in at the hub: world nodes, always, and workers, once the realm runs distributed. Both use the same classes
of `src/shared/realm_link`:

| Class | What it does |
|---|---|
| `LinkPort` | the one port of a process. It passes every connection on to who expects it |
| `LinkServer`, `LinkClient` | login with name and password (SRP6a), numbers for processes and links, resuming after an interruption |
| `LinkSession`, `MessageChannel` | number, confirm and repeat the messages of a link |
| `LinkPair` | one link between two processes that the hub has introduced to each other, with a number and secret for just this link |
| `RealmLinks` | all links of a world node: one to the hub, one to every worker |

**World nodes** (`src/realm_server/nodes`, `src/realm_server/sessions/node_links.h`):

- The hub (`NodeServer`) knows maps, capacity and instances of a node, and orders shards. Everything about a character runs over the link
  between the node and the worker of the character. So a node has two connections to the realm while hub and worker are one process.
- `NodeServer` tells every worker which nodes there are (`NodeKnown`, `NodeGone`), and every node which workers. `NodeLinks` holds the links on
  the side of the worker and creates a `World` for each.
- The node notes which worker sent a character (`CharacterWorkers`) and refuses orders of any other worker.
- A connection that breaks may be away for 5 seconds. Nothing is lost then, and players do not notice. After that the link is
  given up: the node saves and removes the characters of that worker. What it saved last is written by another worker, see
  [below](#when-a-worker-is-lost). If it is the link to the hub, the node goes on, see [When the hub is away](#when-the-hub-is-away).
- Who gives a link up tells the hub its number (`NodeLinkLost`, `WorkerLinkLost`). The hub gives the link a new number, and both start afresh.
- A node that stops leaves as soon as the realm has confirmed the last saves, after 5 seconds at the latest.

**Workers** of a distributed realm:

| Class (`src/realm_server/messaging`) | What it does |
|---|---|
| `HubServer` | lets workers log in on the hub, with a name and password created by `POST /create-worker`. Gives every worker process a number that is never used again |
| `HubConnector` | the side of the worker: logs in, and builds the connection again whenever it breaks |
| `PeerLinks` | connects the workers with each other, with addresses and secrets that the hub gives them |

- **Hub and worker:** nothing is lost or delivered twice while a connection breaks and returns. The hub gives a worker up 5 seconds after its connection
  was closed, as when the process crashed, and 30 seconds after one that was silent. The worker waits 30 seconds for its hub in both cases. With more than
  64 MiB waiting, each side gives the other up at once (`workerLost`, `hubLost`). The worker goes on without its hub and tries to reach it every second.
  If a hub answers that does not know it any more (`hubReplaced`), the worker has to start again.
- **A worker that starts again** under its name gets a new number at once, and the old one is given up. An old process that is still running and
  returns is refused.
- **Between workers** nothing is held back. While a link is interrupted, messages are dropped and requests end without an answer. What a player has to
  hear about is a request, like a whisper.
- **What a lost worker sent last** and what still waits in the message loop is dropped. So nothing of it arrives after `workerLost`.
- **Signs of life:** a connection that is silent for 15 seconds is closed and built again.
- **Update:** `HubServer`, `HubConnector` and `PeerLinks` have to be called several times a second.
- The links are not encrypted, like those to the world nodes. Their ports belong into an internal network.

## Running a realm as hub and workers

Players go on playing [without the hub](#when-the-hub-is-away), and [a new one takes them over](#when-the-hub-returns). A [worker that is lost](#when-a-worker-is-lost)
only costs its own players their connection. When this is worth it, how much hardware it takes, and what to do when something fails is in [realm-operations.md](realm-operations.md).

The section `cluster` of the realm's configuration decides what a process is:

| `role` | What runs in it (`src/realm_server`) |
|---|---|
| `all` (default) | both, without any connection in between |
| `hub` | `hub.h`: all services, the connection to the login server, the REST API, and the port for world nodes and workers |
| `worker` | `worker.h`: the port for players, their sessions, and links to the hub, the other workers and every world node |

A hub needs `role` only. A worker needs these as well, and the same database, game data and `realmConfig` as the hub:

| Setting | Environment (Docker) | Meaning |
|---|---|---|
| `role` | `REALM_ROLE` | |
| `hubAddress`, `hubPort` | `HUB_ADDRESS`, `HUB_PORT` | the port of the hub for world nodes (`worldManager`, 6280) |
| `name`, `passwordHash` | `WORKER_NAME`, `WORKER_PASSWORD_HASH` | the login from `POST /create-worker`; the hash is SHA1 of `NAME:PASSWORD` in capital letters |
| `clientAddress`, `clientPort` | `WORKER_CLIENT_ADDRESS`, `WORKER_CLIENT_PORT` | what players are given; the port is the one of `playerManager` if it is missing |
| `internalAddress` | `WORKER_INTERNAL_ADDRESS` | where nodes and other workers reach this one, by default the address the hub sees |

`poolSize` in the table `mysqlDatabase` (`MYSQL_POOL_SIZE`, 4) is the number of connections to the database that each process opens.

To add a worker, create its login with `POST /create-worker` at the hub, start it, and look for it in `GET /workers`. It needs no restart of anything else.

- **Ports:** only the port for players is public. `worldManager` of hub and workers and the REST API belong into an internal network.
- **Choice of the worker:** the hub tells the login server once a second how full the workers are. The login server puts the worker with the most room in
  proportion to its `maxCount` into the realm list (`src/login_server/realm_workers.h`). Until a worker is there, players do not see the realm.
- **Start:** the order does not matter. A worker waits for the hub. Only the hub updates the database, so start the hub first after an update.
- **Stop:** a shutdown of the realm (`POST /shutdown`, or the command of a game master) has every worker save and log out its players first, and ends all processes.
  SIGTERM to the hub stops only the hub, and the realm waits for [the next one](#when-the-hub-returns). SIGTERM to a worker stops only that worker. The exit code is 0 in
  all these cases. In one process (`role = all`) SIGTERM ends the realm, as before.
- **Taking a worker out:** `POST /worker/drain` has the login server send nobody there any more, `POST /worker/keep` takes it back. The players it has stay.
  Stop the process once `GET /workers` shows no players, or earlier: whoever is left is saved and logged out. A process that starts anew takes players again.
  A worker whose connection to the hub is interrupted (`away`) gets no players either until it is back.
- **Verification:** a client proves itself to its worker, which asks the Gate (`VerifySession`), which asks the login server. Without an answer after 15 seconds
  the client is disconnected. Verifications are numbered: an account that is kicked cannot come in with an older one, however the messages overtake each other.
- **Database:** hub and workers have connections of their own, so nothing is in order between them. What both touch is protected by a claim, by `CloseAccount`, or
  corrected by a message. Only services write guilds, groups, friends and channels; only workers write characters, items, mail, pets and tutorials, except for
  what the end of an account removes.

`e2e_run.ps1 -AllOnWorkers` runs the scenarios on such a realm, `tools/realm_load/run.ps1 -Workers 2` measures one.

## When a worker is lost

Its players return to the login screen and log in again on another worker. Nothing they did is lost, because the world nodes have it:

1. Every save of a node has a number, and the node keeps it (`SaveKeeper`) until the worker has confirmed that it is in the database (`SaveDone`).
2. The node notices that the link to the worker is lost. It takes the characters of that worker out of the world, and their final save is kept as well. Then it
   reports to the hub for which characters it keeps something (`WorkerLinkLost`).
3. The hub gives the worker up (`DirectoryService::RemoveWorker`): sessions and characters are offline for groups, friends and guilds, places are free (`WorkerGone`). The
   characters stay taken until every node that had a link to the worker has reported or is lost itself.
4. For every character with something left the hub raises the session number and tells the node to have it written (`WriteKept`). The node chooses a worker, sends it everything at
   once (`KeptSaves`), and takes the next worker if that one is lost too. Without any worker it waits for one.
5. When it is written, the character is free, and a login that waited for it goes on.

- **Session number:** `characters.session_number` rises with every claim. Every save that comes from playing checks it in its transaction (`CheckSession` in
  `mysql_database.cpp`) and writes nothing if somebody else has the character by now. So a worker that was given up by mistake and wakes up cannot
  overwrite anything. It logs an error and disconnects the player. `characters.session_played` is the number of the last claim: the number itself also rises when
  something left is written. If somebody has played since, what a node still keeps is forgotten (`RaiseSessionNumber`).
- **Stay:** a character that changed nodes may have left something on several. Every join has a rising number within the session, and session and number together
  (`CharacterStay`) are the order in which it is written.
- **A link that is lost between a node and a living worker** is the same for the node. The worker names that node when it gives the character back
  (`ReleaseCharacter`), and the hub waits for the report of the node.
- **Mail** is one of the saves. Nothing replaces it, because every mail has something of its own to deliver, and `MailDraftResult` confirms it. A draft has a random
  number, which is stored in the transaction of the mail (`mail_drafts`), so a draft that is written a second time changes nothing. If nobody has the name of the
  recipient, a kept mail goes back to its sender. The hub forgets numbers that are older than a day when it starts.
- **What is lost:** money or an item taken from a mail in the moment of the crash, and what a node had not saved yet if it dies together with the worker (up to one regular save, as with
  every node that crashes). If the database fails while the kept state is written, that is tried again for 30 seconds, then it is lost with an error in the
  log. If a node and a worker are lost shortly after each other, the inventory can fall back to what an older node still kept.
- **A machine that vanishes** may leave a transaction open. The database ends it after 90 seconds; until then only that one character cannot log in.

`e2e/scenarios/worker_lost.lua` kills a worker for real.

## When the hub is away

Workers, nodes and the links between them stay. Players go on playing and are saved.

- **What works:** everything on the own map, group chat, trade, mail, loot, quests, logging out.
- **What is refused:** whispers, channels, guild chat, changes to groups, guilds and friends, resetting instances, changing shards, and commands of game masters that need a
  service. The player reads that it is not possible at the moment (`world_notice::ServicesUnavailable`), once in two seconds at most. This begins as
  soon as the connection is broken, not only when the hub is given up. A handler that needs a service is registered with
  `Player::RegisterServiceHandler`, which refuses for it.
- **A login** waits up to 30 seconds for the hub (`HubWait`) and fails then. New players do not see the realm meanwhile.
- **Another map** needs a place, which only the hub can give, see [Changing the map](#changing-the-map). So the player stays where it is.
- **A short break:** if the connection to the same hub is back within 5 seconds after it was closed, or 30 after it became silent, everything the workers told it meanwhile
  arrives, and nobody has to do anything. After that the hub gives the workers up, as if it had started again.
- **Both away:** what a node keeps for a lost worker is written when the hub is back, also if that is a new one. SIGTERM to a worker or node works without the hub and
  saves everything.

`e2e/scenarios/hub_away.lua` kills the hub for real.

## When the hub returns

A new hub process takes over the workers and nodes that are running. Players notice that whispers and the like work again, and nothing else: no loading screen, no
lost connection.

1. The hub stores which workers and nodes are logged in, with their numbers (`HubRecords`, tables `hub_state` and `hub_member`). A new one reads that, and waits for them (`Gathering`).
2. Workers and nodes try to reach the hub all the time. They greet the new one with their number, keep it, and keep their links to each other.
3. Each of them reports what it has. A worker: its sessions, claimed characters, who is in the world, places, channels and groups (`Player::OnHubReturned`, `RealmModule::OnHubReturned`,
   `HubReturned` at the end). A node: links, instances, characters, and the saves nobody has confirmed (`NodeReport`).
4. When all have reported, or after 30 seconds, the services open (`ServicesOpen`). Until then requests are refused as while the hub is away, and nobody can log in.
5. A worker that is still missing then counts as [lost](#when-a-worker-is-lost). For a node the hub waits up to 2 minutes in all: a character that was last there
   cannot log in before that, because the node may have something that is not saved. Everybody else can. What nodes keep of a character of a lost worker is not written before that either, so that it is written in the right order.
   Clients that log in before the login server has let the new hub in wait for that, up to 15 seconds.

With all processes there, this takes less than a second, plus the start of the process.

**From the database** comes what nobody can report: guilds, groups and friends, which group or character has which dungeon open and where it came from (`dungeon_binding`,
`dungeon_entrance`), an announced shutdown, a changed time of day and switched features.

**Forgotten:** open invitations to groups and guilds, the order of the login queue, running countdowns of closing shards (the rules close them again), that a node is
being retired, and that a worker is being drained. Repeat the last two after a restart.

**To update or restart the hub:** stop it with SIGTERM and start the new one at once. Three things to know:

- **Never run two hubs.** Nothing keeps an old one that still runs from its work. Make sure that it has ended before the new one starts.
- Hub, workers and nodes need the same version of the auth protocol. If that has changed, shut down the whole realm instead.
- While a shutdown of the realm is under way SIGTERM changes nothing, it goes on to its end. An announced one is not under way yet: it goes on with the next hub, and
  if its time has passed meanwhile, that one carries it out at once.

**A new service** has to answer one question: where does its state come from after a restart of the hub? If it is in the database, load it before the services open. If a worker knows it, let the worker report it
in `RealmModule::OnHubReturned`. Otherwise it belongs to the list of what is forgotten above. Two more rules:

- Events about returning characters have `isReturning` set. Update your own state, but tell no player that a friend came online.
- Messages of workers arrive before the services are open, also requests. Whoever cannot answer yet has to wait or refuse.

`e2e/scenarios/hub_returns.lua` kills the hub and starts another one.

## Changing the map

A character only leaves its map when there is a place on the other one. This holds for dungeon entrances, teleports, releasing the spirit and accepting a revival elsewhere.

1. The node asks (`TeleportRequest`, with a number; `MapDeparture`). The character goes on playing. Another question replaces this one, and dying or a teleport on
   the same map ends it.
2. The worker (`MapChange`) has the Placement hold a place (`HoldPlace`). On a persistent map that is a place in a shard, which may have to be
   opened first; it is held for a minute. For a dungeon, which has no limit, it only has to be sure that a node can host it.
3. The answer (`TeleportAnswer`) goes to the node with the same number, so one that comes too late moves nobody. If it is yes, the character is revived
   if that belongs to it, saved, and leaves. If it is no, the player gets a `WorldNotice`. If Placement itself had ordered the change to another shard, it is told
   that this has failed instead, and orders it again.
4. After the loading screen `PlaceCharacter` follows as for a login and takes the held place. If the hub was lost in between, the player lands in character selection.

## Adding a message

1. Give it a number in `MessageId`, in the block of its service.
2. Write the struct in the service's `*_messages.h`: `Id`, `Write`, `Read`, and `Answer` if it is a request.
3. Register the receiver with `Handle`, `Answer` or `Subscribe`: a service in its constructor, a worker in the realm module that belongs to it.

The content of these messages is not covered by `tools/protocol_version_check.py`. Hub and workers compare their protocol versions at the login, so once
a realm runs distributed, a changed message needs a new `mmo::auth::ProtocolVersion`, unless all its processes are always updated together.

## Accounts and characters

An account has one session, and a character one user, on whichever worker they are. The Directory decides both.

- **Account:** after the login server verified a client, its worker sends `OpenSession`. The Directory has every older session of the account
  kicked and answers when they are gone. If one does not go within ten seconds, the new connection ends instead. Of several that wait, the last one
  gets the account. Every `OpenSession` is followed by a `CloseSession` when the connection ends. A kick by the login server is `KickAccount`.
- **Character:** whoever wants to load, delete or move a character claims it first (`CharacterClaims::Claim`). It is granted when nobody else has it, in
  the order of asking. After 15 seconds without it, a login fails, a deletion does nothing and a summons is refused.
- **Realm bags:** all characters of an account share them, so a character enters the world only by `RealmBagHandover`, which also claims the
  one that had them last (`account_bags.holder`): claim it, which waits until it is written, make the new one the holder, give it back,
  claim the new one and check that it still is the holder. It never has both, so two logins cannot block each other. The holder changes only in
  the hands of who has it claimed. The database compares the session number for that, like for a save, so a worker that was given up changes
  nothing when it wakes up. If another login was faster, it starts again, three times at most. The holder stays set after a logout and
  through a change of node or shard. A save of a character that is not the holder is refused. A login that fails here is answered with
  `CharacterBeingSaved`.
- A worker gives a character back when neither a session nor a world node needs it. The node counts because it saves the character while
  removing it: whoever loaded it before would see old data. A node that is lost has no characters any more. What a node keeps for a lost
  link counts too, see [When a worker is lost](#when-a-worker-is-lost).
- It is given back when its data is *written*, not when it is queued: another worker has database connections of its own and could read before. The same
  goes for `CloseSession` and the data of the account. `AfterWrites` waits for everything queued under a key, so what belongs to a character has to be
  saved under its id, and before `EndUse`.
- Call `EndUse` for every claim that was granted, also if the session that asked is gone by then.

### Changing a character

Deleting (by the player or an admin), restoring, renaming and purging is one message, `ChangeCharacter`, which a worker answers (`CharacterAdministration`),
because the claims are there. It checks the order, kicks the account if the character is in use, claims the character, checks again and writes. Only then it
tells the Directory, which publishes `CharacterDeleted` or `CharacterRenamed`; whoever keeps names has to follow the latter. The exception is a purge of a
character that is not deleted yet: the services hear of it first, because the database removes its guild along with it.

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
- **Features:** a switch of a feature that the realm owns reaches the workers, the switch of any other the world nodes. The service stores all switches
  for [the next hub](#when-the-hub-returns), and a world node that connects later gets them, together with the time of day. A realm in one process starts without them.
- **Message of the day:** it counts once it is in the database. If it cannot be stored, the old one stays.
- **Shutdown:** the countdown is announced by an event (`ShutdownAnnounced`), which also keeps placement from merging shards. Once it is due, the login
  server is left, every worker logs its players out and answers (`StopSessions`), and then the world nodes are ordered to stop. The process ends when they are
  gone. SIGTERM does the same without a countdown.

## Deleted accounts

The login server keeps a list of all accounts it ever deleted. `AccountDeletionService` works through it in order, one account at a time: the Directory closes the
account (`CloseAccount`), every character is purged, the account's own rows are removed and the position in the list is stored with them
(`account_deletion_progress`). What fails is tried again after a minute, and the later ones wait.

It asks for more after every login at the login server and whenever that has news, so a realm that was offline misses nothing. A position is an id and a
random token. If the login server does not know it, its database is another one than before; then nothing is deleted until an admin decides.

## The REST API

Every request but `/uptime`, `/create-world`, `/create-worker` and `/world-password` is a deferred one (`WebClient::RegisterDeferredRoute`): the handler asks a service and answers through a
`PendingAnswer` when the service does. The caller may be gone by then, so handlers hold no `WebClient`. Without an answer after five seconds (25 for
`ChangeCharacter`), the status is 503. `ClusterReport` asks placement at most once in five seconds, however many ask for `/cluster`.

## Rooms of a channel

A channel with more than `channelRoomSize` members (section `chat` of the realm's configuration, 2000 by default, 0 for no limit) is divided into
rooms that cannot read each other. Whoever enters gets the room with most members of their group, then of their language, then the fullest
one. A character keeps its room until it leaves the channel or logs out. Players are not told about rooms.

Known limits:

- The texts of 1.5 seconds are delivered together, channel by channel. Within a channel they keep their order; between channels they may not.
- When a full channel shrinks, newcomers go to the fuller rooms. Whoever is left in a small room talks to few people until the next login.
- The Directory's `CharacterOffline` and a worker's `EnterChannels` take different ways. While Directory and Channels are in one process, the order
  of the worker holds for both. If services ever move into processes of their own, a member whose end arrived before its `EnterChannels` would stay.
