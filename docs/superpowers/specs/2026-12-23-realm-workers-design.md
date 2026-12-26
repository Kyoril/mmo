# Several realm servers behind one realm

Project 5 of [World shards on a pool of world nodes](2026-12-21-world-shards-design.md). Projects 1 to 4 are live in `develop`
(see [world-shards.md](../../world-shards.md)).

Decisions marked **(user)** were made by the user, **(call)** by the author of this document.

## Why

The realm process is the last part of the server that cannot be multiplied. It holds every client connection, and every feature that
involves two players uses the other player's object directly. **(user)** The architecture must be able to serve about 100,000 players at
the same time on one realm, given enough hardware. Nobody expects that number soon; the point is that growth must not need another rebuild.

What 100,000 players mean, by calculation:

| | |
|---|---|
| Shards, at 150 players each | about 670, on as many nodes as needed (projects 1 to 4) |
| Logins, if everybody returns within ten minutes | about 170 per second |
| Character saves, one per minute and character | about 1,700 per second |
| Client connections, at 5,000 per worker | 20 workers |

## Goals

- A realm runs on any number of *workers*. Adding one needs no change to the others.
- Players notice nothing: one realm in the list, and whispers, groups, guilds, friends and channels work across workers.
- A lost worker costs only its own players their connection. Whatever a node knows about a character is saved nevertheless.
- A restart of the shared part throws nobody out of the world.
- A small installation still runs one realm process, configured as today.
- **(user)** Groups, guilds, chat and shard placement become separate services with processes of their own in the long run. This project
  draws the boundaries between them; project 6 moves them apart.

## Non-goals

- Services in processes of their own (project 6).
- Splitting the database (project 7). This project only avoids making it harder.
- A hot standby of the hub, or starting and stopping workers on demand.
- Moving a connected player from one worker to another.
- More threads in a realm process.
- Several realms sharing players.

## Anti-goals

- Two sessions of a character writing at the same time, or old data overwriting new.
- A service that reaches into another service or a session "just this once". Every such place has to be found again in project 6.
- Different behaviour of the one-process realm and the distributed one.
- The words worker, hub or service in a text for players.

## Today

- `PlayerManager` keeps all sessions in one list and searches it from the start for every lookup. About 60 places look up another player
  by character id or name and then call methods of its `Player`.
- `PlayerGroup` objects live in a static map, sessions hold a pointer to their group. Guilds and all friendships are loaded at startup.
  `ShardService`, `CharacterOwnership`, `DungeonBindings`, `DungeonEntrances` and channel membership exist in memory only.
- A node has one link to the realm. It carries both the control of shards and everything about single characters. A node that loses it
  destroys its instances and drops all players.
- The order of database writes per character comes from the queues of `DatabasePool`, so it holds within one process only.
- The realm registers at the login server, which lists its address, verifies its clients and tells it to drop an account. Both travel over
  one link, in order, so a kick for an old session never hits its replacement.

## Approaches

**A. Workers and one coordinator.** Workers hold the connections, one process decides everything shared. Least work, but the shared part
grows into one block again.

**B. A process per service.** Groups, guilds, chat and placement each run on their own. Each grows for itself, at the price of more
processes and more ways to fail between them.

**C. No centre.** Every group and guild belongs to some worker. Nothing central is left, but failures, moves and placement need agreement
between the workers.

**(user)** B is the goal; if it is too much for now it is to be built later as a project of its own. **(call)** It is too much for one
project, because the separation of sessions from shared state alone touches all the places above. So this project builds the services of B
with their boundaries and runs them together in one process, the *hub*. That process looks like A from outside.

## Roles

The binary stays `realm_server`. A setting chooses its role:

- `worker`: client connections, characters, inventory, mail, chat towards the client, saving. Any number.
- `hub`: the services below, the link to the login server, the REST API. Exactly one.
- `all` (default): both in one process, without any link between them. Today's configuration keeps working unchanged.

```
login server ---- hub ------------- world nodes
                   |  \               |   shard control: hub
                   |   \              |   characters: worker of the player
                 worker -- worker ----+
                   |
                 clients ------------ world nodes (direct connection, as today)
```

- Every worker connects to the hub. The hub tells it the addresses of the others, and workers connect to each other.
- Every node connects to the hub. The hub tells it the workers, and the node connects to each of them.
- The links of the hub and of the nodes survive a short interruption: messages are numbered and confirmed, and what was not confirmed is sent
  again after reconnecting. This holds for 30 seconds and as long as both processes live; after that the other side counts as lost.
  Links between workers do without it.
- Workers authenticate at the hub the way nodes authenticate at the realm today: name and password hash, registered over REST
  (`/create-worker`). A worker or node that comes from the hub's list is accepted by its peers with a secret the hub hands out per link.
  These ports must not be reachable from the internet.

## Services

| Service | Owns |
|---|---|
| Directory | who is online: account, character, name, worker, node, shard; one session per account; character ownership |
| Placement | `ShardService`, nodes, dungeon bindings and entrances, login queue |
| Groups | groups, members, invitations, loot rules |
| Guilds | guilds, ranks, invitations |
| Friends | friend lists and invitations |
| Channels | which worker has members in which channel, distribution of messages |
| Operations | message of the day, time of day, announced shutdown, subsystem switches |

Rules that make project 6 possible:

- A service has its own state, its own database interface and its own tables. No service holds a pointer to another service or a session.
- Services are reached by messages only: *requests* with an answer, *orders* without, and *events* such as "character came online".
  Services learn about players from the Directory's events and keep the few fields they need.
- Every message can be written to and read from a packet. In role `all` messages are delivered without that, but always through the message
  loop, never as a direct call, so that both roles see the same order. Unit tests run the services with the packet round trip switched on.
- A request has a time limit, five seconds by default. Every caller handles "no answer".

Workers address other players by character id. A service that wants to tell players something sends one message per worker with the list of
recipients; the worker passes it on to its sessions. What a session must know for its own work, such as its group, its members and their
workers, is pushed to it on change.

### Traffic that does not go through the hub

Position, health and similar updates of group members are frequent. At 100,000 players they would be the hub's largest load by far. The
worker knows from the group roster where the members are and sends these updates, group chat and pings straight to their workers.

### Channels

The hub sends a channel message once to every worker with members in the channel. A channel with 100,000 readers would still be unreadable
and costly. **(call)** So a channel is divided into rooms of at most 2,000 characters (`channelRoomSize`, 0 turns it off). A character
joins the room with most free places among those that have its group members, then its language, then any. Up to 2,000 members there is one
room, as today.

## Logging in

1. The hub reports its workers and their players to the login server. For every realm list the login server names the worker with the fewest
   players in proportion to its limit. The packet to the client does not change.
2. The worker has the session verified through the hub, which uses its link to the login server. A kick of the login server takes the same way.
   Both stay in order: login server to hub to worker.
3. The Directory registers the session. If the account has another one, on whichever worker, that one is kicked and has to be gone first.
4. When a character enters the world, the Directory grants its ownership once no node and no worker has unfinished writes for it. Then
   Placement chooses the shard and the worker sends the character to the node.

## One writer per character

Ownership moves from `WorldManager` to the Directory. In addition the database protects itself, because a process that lost its connection
may still be writing:

- `characters` gets the columns `session_number` and `session_node`. The Directory increases the number whenever it grants ownership for a new
  login *and whenever another worker takes over a character*, and gives it to the worker and the node. `session_node` names the node that
  has the character; it is cleared on release, so ownership survives a restart of the hub. **(changed with plan 4a: every claim raises the number, also a
  short one. `session_node` comes with step 4c, nothing reads it before.)**
- Every write that comes from playing checks the number inside its transaction: character row, inventory, quests, spells, auras, cooldowns,
  skills, talents, action bar, pets. A write with an older number changes nothing and is logged as an error.
- A worker confirms a character's save to the node once the database has it. A node keeps the last state of a character that left until then,
  also when the character went to another node. Only then is the character released.
- Changes to the action bar are written after a few seconds, no longer only when the character leaves.
- Edits of a character nobody plays (deletion, GM teleport of an offline character) take a short ownership like a login.

Changes between nodes keep the number: they run through one worker, in order, as today.

Not subject to the number, because they do not belong to the character's session: mail **(changed with plan 4b: it has a number of its own, so that it can be
written again after a crash and arrives once)**, guild and group membership, the character's last
group, GM flags, channels and the order of the character list.

## When something fails

**A worker is lost.** Its clients return to the login screen and are given another worker. The nodes keep its characters until they are saved:
the characters leave the world at once, the hub raises the session number, and the node sends the final save to another worker, which it chooses itself.
**(changed with plan 4a, before: the hub chooses. The node knows its links and can take the next worker at once if that one fails too.)** The hub gives a worker up 5
seconds after its connection was closed, 30 if it was silent. **(changed with plan 4a, before: 30 in both cases.)**
Only when that is written can the character log in again. Groups treat the members like any lost connection. If the hub is away as well, the
node keeps the states until it returns. **(changed with plan 4b: a mail is kept as well.)** One gap stays as it is today when the realm crashes: money or an item taken from a mail in
the very moment the worker dies can be lost.

**The hub is lost.** Workers and nodes keep running and try to reconnect every second. Players go on playing; characters are saved.
What needs the hub is refused with a message that it is currently unavailable: whispers, channels, guild chat, changes to groups, guilds and
friends. A login waits up to 30 seconds and then fails like today when no node is available. **(changed with plan 4b: group chat works, it goes from worker to
worker. What is refused is refused at once, also during a short interruption.)** The realm is missing from the realm list
meanwhile, as today when it is not running.

For a map change the place is reserved first, and only then does the character leave its map; today it is the other way round. Without a place
(hub away, no room, no node) the player gets a message and stays where it is. This applies to dungeon entrances, releasing the spirit
and GM teleports as well. **(changed with plan 4b: in a dungeon nothing is reserved, because dungeons have no limit. The spirit is
revived when it departs, not before.)** If the reserved place is lost during the loading screen, the player lands in character selection, as today.

**The hub returns.** Its services store what nobody else can report: groups, guilds and friends as today, and new in the database dungeon
bindings, dungeon entrances, an announced shutdown, a changed time of day and the subsystem switches. A binding to an instance that no
node reports is dropped. Workers report their sessions, nodes their shards and characters. Until all registered workers and all nodes have
reported, but at most 30 seconds, nobody is placed. A character whose `session_node` has not reported yet cannot log in until it does, at
most two minutes; then the node counts as lost. A session that was replaced meanwhile is kicked. Forgotten are open invitations, the order of
the login queue, running countdowns of closing shards (the shards open again and are closed anew by the rules) and the retiring of a node,
the last one as today.

**A link between two workers or from a node to a worker is lost** while both are alive: it is rebuilt. Between workers the messages of that time are missing: group
updates, group chat, pings, and the orders of game masters to follow or summon somebody. A whisper is reported as not delivered. **(changed
with plan 3a, before: everything but group updates is sent again.)**
A node that cannot reach a worker for 5 seconds treats it as lost for its characters, and tells the hub, which gives the link a new number.
The worker drops these players. **(changed with plan 3b, before: 30 seconds. Players on a crashed node would wait that long.)**

**The machine of the hub is lost.** The operator starts it elsewhere; there is no data to rescue. **(call)** This replaces the standby of
the overall design: the hub can rebuild everything it knows, so a second one that is always in step is not worth its cost now.

## Operation

- The REST API stays at the hub, with the same paths. `/nodes` and `/shards` are unchanged, `/workers` lists workers with players and state.
- If no worker has room, the realm stays in the list and the connection is refused, as today when `maxCount` is reached.
- `POST /worker/drain` gives a worker no new clients. It can be stopped when it is empty; whoever is left is saved and disconnected.
- A scheduled shutdown counts down at the hub. At zero the workers log out their players, then the nodes stop, then the workers, then the hub.
- An update still restarts everything together. Client, workers, hub and nodes have to run the same protocol version, which is checked on
  every link.

## Load

A new tool `realm_load` plays clients and nodes against a realm, and workers against a hub: logins, saves, group updates, whispers, channels, map changes, in the
proportions of real play. It runs without game data and without a real world. It is the first thing to be built, because it shows what
one process carries today.

Measured is the processor time of each process in a release build on the development machine, with players connected directly to the nodes,
because traffic through the realm would cover everything else. Targets:

- a worker carries 5,000 players at no more than half a core,
- the hub carries 100,000 simulated sessions on 20 simulated workers with 170 logins per second at no more than half a core, and
  99 % of its answers arrive within 50 ms.

The hub's target decides about the project: if it misses it, the heaviest service goes first in project 6. If a worker carries fewer players,
more workers are needed; that is written down and is no reason to go on, as long as it is at least 2,000. The tool also records how many logins the login server and how many saves
the database manage. These numbers decide about project 7; they are not a condition for this one.

## Structure

- `src/realm_server/` is divided into `services/` (one folder per service), `sessions/` (`Player`, modules, node links of the worker) and
  `messaging/` (messages, delivery in the process, delivery over links).
- `Player` loses its group, guild and shard logic to the services. The realm modules stay on the worker and talk to their service.
- `PlayerManager` finds sessions by character id, name and account through indexes and knows only the sessions of its worker.
- Friend lists are loaded when a character comes online, no longer all at startup.
- New links get their own opcodes in `auth_protocol.h`; `auth::ProtocolVersion` is raised. The game protocol needs new texts at most.
- New queries do not join character tables with those of guilds, groups, friends or mail, so that project 7 can separate them. Existing joins
  that only fetch a name may stay.

## Tests

- Unit tests per service, with the packet round trip: groups, guilds, friends, channels and rooms, directory, placement.
- Unit tests for the failure rules: replaced session, late write with an old number, lost worker, returning hub with and without all reports,
  request without an answer.
- The existing E2E suite runs unchanged in role `all`.
- One E2E stack with a hub, two workers and two nodes, with few scenarios: two players on different workers whisper, group up, share a
  shard and a guild message; a worker is killed and its player returns with its progress; the hub is killed while a player keeps playing.

## Order

Each step can be merged on its own and leaves production as it is.

1. `realm_load`, a first measurement, indexes in `PlayerManager`.
2. Services and messages inside the one process. The largest step, one service at a time.
3. Hub and worker as processes: links, registration, choice of the worker by the login server.
4. Failures: session number, lost worker, returning hub, draining.
5. Measurement against the targets, documentation for operators.

## Left to the builder

Names and layout of messages, the order of the services in step 2, number and format of log lines, intervals of reconnects and reports as
long as the times above hold, how `realm_load` reports, wording of player texts (all four locales, German with Ihr/Euch).
