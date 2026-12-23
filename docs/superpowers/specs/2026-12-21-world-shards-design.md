# World shards: one realm, many world nodes

Status: approved by the user on 2026-12-21, with two conditions that are worked in: players in the game
never queue, and a merge reserves its places beforehand.

Decisions marked **(user)** were made by the user. Everything marked **(call)** is a proposal by the
author of this document that the user has not explicitly decided.

This document has two parts: the overall architecture with its five projects, and the detailed
design of project 1. Projects 2 to 5 get their own design document before they are built; what is
written about them here is the frame they have to fit into.

# Part A: overall architecture

## Why

Classic realm lists make players choose a server, separate friends who chose differently, and kill
realms over time: a shrinking realm feels empty, so more players leave. **(user)** wants:

- players never have to think about choosing a server;
- as many players as possible can play together without arranging it beforehand;
- a shrinking population never leaves anyone behind in an empty world.

So there is one realm, or a few per region or game type, and behind it a net of world nodes that can
grow. Persistent maps run as several parallel copies, called **shards**.

## Goals

- Capacity grows by adding world nodes, not realms.
- The game picks the shard: group, then the last shard, then friends and guild, then language, then fill level.
- Few well-filled shards instead of many thin ones.
- Players in one group on one map are in one shard.
- Shards stay hidden as well as possible: they must not feel like different servers. **(user)** Players
  see no shard names, numbers or lists; texts speak of "this world". Logging out and in leads back to the
  same surroundings.
- Leaving a dying shard is announced and the player chooses the moment.

## Non-goals

- Cutting one map across several nodes with seamless borders. A shard runs whole on one node.
- Merging the characters of existing realms.
- Multi-threading the realm or a world node. The realm scales by running several processes (project 5).
- A shard list or a free choice of shard for players.

## Anti-goals

- Language as a wall: six German players at 4 am must not sit in an empty German shard.
- Players torn out of what they are doing without a warning well ahead of time.
- A player who is already in the game ever facing a queue, for example when leaving a dungeon. **(user)**
- Two nodes that both believe they own the same character (item duplication, lost progress).

## Today

- The realm already manages several nodes, knows which instance runs where, and routes dungeon
  instances across nodes. Group and personal dungeon bindings live on the realm.
- Nodes have no database of their own. Character data goes through the realm, and most of it,
  including inventory, auras, cooldowns and pets, survives a transfer between maps. Purchased bank bag slots,
  unlocked emotes, mood and poses do not: `Player::NotifyCharacterUpdate` leaves them out, so the next
  node starts from the values loaded at login and saves those. This must be fixed before project 1.
- For persistent (`GLOBAL`) maps `WorldManager::GetIdealWorldNode` returns the first node that hosts
  the map, and the node returns its first instance of it. A second node or shard gets no players.
- All game traffic passes the realm, which has a single network thread and must keep it: about 30
  places use raw `Player*` across sessions. One realm for everybody makes this the ceiling.
- When a node is lost, its players fall back to character selection.

## Approaches

1. **Client connects directly to the node. Chosen (user).** The realm leaves the game traffic, no
   extra hop. Costs: every node is publicly reachable and must protect itself, and the client handles
   two connections without a common packet order.
2. **Separate gateway servers between client and nodes.** The client keeps one connection and nodes
   stay hidden, but it adds a fourth server type and a hop for each packet. Not excluded for later: the
   address the client receives may be a gateway's.
3. **Multi-threaded realm proxy.** Rejected: needs the realm's cross-session access rewritten, and
   the ceiling only moves.

## Target picture

```
Client ---- Realm   login, characters, groups, friends, guild, chat, mail, shard assignment, saving
   \------- Node    movement, combat, quests, inventory, everything inside a shard
```

- The realm is the only authority on which shards exist, who is in which, and who goes where.
- Exactly one node owns a character at any time. The next node gets it only after the previous one
  has released it and its final state has reached the realm.
- Friends, guild, whispers, mail and chat channels work across all shards. Say, yell and emotes stay
  local to the shard.

## Projects, in this order

1. **Shards and assignment** (Part B). Still through the realm proxy; a shard change shows the
   loading screen.
2. **Direct connection.** The realm announces a character to the node and gives the client the node's
   address and a short-lived, single-use ticket. The node authenticates and encrypts the connection.
   Everything the realm checks today while forwarding moves to the node, in particular the GM levels
   of the cheat commands; otherwise any client could send them. The node accepts only the opcodes
   meant for it and applies its own rate limits.
3. **Seamless shard change.** Without loading screen: the terrain stays, only players, creatures and
   objects are exchanged. The client prepares the new connection before it drops the old one.
   **(user):** joining a group brings the player to the group's shard immediately and automatically,
   as soon as they are not in combat.
4. **Operation.** Shards are merged (below), a node can be taken out of service in an orderly way, and
   players of a lost node land on another node instead of in character selection.

5. **Several realm servers behind one realm. (user)** After project 2 the realm process is still the one part that cannot be
   multiplied. Frame **(call)**:
   - *Realm workers* hold the client connections and do characters, chat, mail and saving. There can be any number.
     The login server names a worker to each client; the realm list still shows one realm.
   - One *coordinator* per realm knows who is on which worker and decides shards, places, queue and character ownership.
     It takes part only in logins, map changes and group changes. It needs a standby that takes over if it fails.
   - Workers exchange messages for whispers, groups, guilds and channels instead of using each other's `Player*`.
   - Limits that remain: the database, which can later be split by character; very large chat channels, which need a cap.
   - It comes after project 4, or earlier if the measurement after project 2 shows that the realm gets tight.
   - Until then, new realm code addresses other players by character id and never through a stored `Player*`.

Later, not planned yet **(user)**: nodes that are started and stopped on demand, similar to a Kubernetes
pool. Until then the operator provides a fixed pool of nodes. Nothing in these projects may assume that
the pool never changes: the realm always works with the nodes connected at that moment.

Until project 3 is live, production runs with one shard per map, so players never see the
intermediate state with the loading screen. **(call)**

### Merging shards (project 4)

Detailed design: [merging shards and retiring nodes](2026-12-22-merging-shards-design.md).

**(user):** a player in a shard that is about to be dissolved is told so in the UI, with a countdown of
about 10 minutes, and can switch right away. They decide the moment, for example after finishing a
quest step.

- The notice says that this world will be merged with another one, shows the countdown and offers
  **Switch now**. It can be collapsed; the countdown stays visible. **(call)**
- At zero the server closes the shard. Whoever is still inside is moved at once, whatever they are
  doing: combat, trade and conversations are cut off. **(user)** The character is saved and moved like in
  any other shard change; an open trade is cancelled, so no item is lost or duplicated.
- The countdown appears only when the shard, or the node it runs on, really is going to close. **(user)**
- Only shards of persistent maps are affected. Dungeon instances belong to one group and end by their own
  rules. **(user)** A node that is to be closed therefore gets no new dungeon instances and shuts down only
  once the running ones have ended. **(call)**
- "Switch now" works only out of combat, so it is no escape from a fight. **(call)**
- "Switch now" moves only the player who pressed it, except in a group: the group members in that
  shard are asked and otherwise follow at zero. All of them go to the same target. **(call)**
- A started countdown is not taken back, even if the population recovers. **(call)**
- **Places are reserved before the countdown starts. (user)** With the decision to close a shard or node,
  the realm picks a target for every player inside and reserves the place there, so the merge breaks no
  limit. Groups get one target together. Details **(call)**:
  - Reserved places count as taken for logins, the queue and all other assignments.
  - A reservation is used by "Switch now" or at zero. It outlives a logout and ends with the countdown.
  - Whoever still enters the closing shard as a group member gets a reservation at that moment.
  - A merge starts only if everyone fits below the soft limits of the targets, and only after this has been
    true for a while, so shards do not open and close in turns.
  - Closing a node may first open new shards on other nodes. If the places still do not suffice, the
    closing does not start and the operator is told why.
  - An unplanned node failure cannot reserve anything. Its players count as already in the game: they do not
    queue and may exceed the limits.

Quest progress belongs to the character and survives. World state does not: escorts, creatures in
combat, objects on the ground.

# Part B: project 1, shards and assignment

## Result

One realm with two world nodes runs several shards of the same persistent map and spreads players
over them by the rules below. With the default configuration nothing changes for players.

## Shard directory (realm)

A new component on the realm keeps every shard of persistent maps: shard id (the existing
`InstanceId`), map, node, state and players.

- States: `Creating`, `Open`, `Draining`, gone.
- A player counts from the moment of assignment, not from the finished join. Otherwise a rush at login
  overfills a shard. A failed join or a logout gives the place back.
- The assignment itself is a pure function (request and snapshot in, decision out) without network
  or database, so its rules are covered by unit tests.
- When the link between realm and node drops, the realm forgets the node's shards and its players return
  to character selection as today. The node in turn discards all its characters and instances, dungeons
  included, without saving, and reconnects empty. Today it keeps them, so an old copy could later save
  over a character that is already playing elsewhere. **(call)**
- `Draining` is set in this project only by a GM command or REST call: nobody new comes in, and the shard
  closes when it is empty. Notice, countdown and forced move come with project 4. **(call)**

## Node pool and placement

The operator provides a fixed pool of nodes, as today. **(user)** Each node reports when it connects:

- which maps it may host (`hostedMaps`, exists);
- how many players it can carry over all its instances (`playerCapacity`, default 400; the node already reads an unused `playerManager.maxCount` that can serve; a **(call)**
  placeholder until measured like the shard limits).

The realm decides where a new shard starts, on the same node again or on another. **(user)** Among
authenticated nodes that host the map and have free capacity for at least half a `softLimit`:

1. the node with the lowest load, which is players divided by `playerCapacity`, dungeons included;
2. at similar load (within 10 percentage points), a node without a shard of this map, so the loss of one
   node does not take every copy of a map with it;
3. then the node with the fewest instances.

**(call)** A node simulates all its instances on one thread. A second shard of a map on the same node
thins out the crowd and needs little extra memory, because static map data is shared, but it adds no
computing power. That is why load comes first.

New dungeon instances use the same choice, without the capacity condition: a group in the game is never
refused a dungeon because of load.

## Limits

| Setting | Meaning | Default |
|---|---|---|
| `maxShardsPerMap` | upper bound of shards per persistent map | 1 |
| `softLimit` | above this only group members and returning players are assigned | 150 |
| `hardLimit` | nobody is assigned above this | 200 |
| `emptyShardTimeout` | an extra shard without players closes after this | 10 min |

These live in the realm configuration and apply to every persistent map. The two limits are
**(call)** placeholders without measurement behind them. Before `maxShardsPerMap` is raised in
production, `bot_swarm` measures how many players one shard carries while the world tick stays within
its 30 ms, and the limits are set from that.

With `maxShardsPerMap = 1` the limits do not apply: the single shard takes everyone, as today.

## Assignment

Runs whenever a character enters a persistent map: login, return from a dungeon, map change.

1. **Group.** If members of the group are in shards of this map, take the leader's shard, or the one
   with the most members if the leader is elsewhere. Allowed up to the hard limit.
2. **Return.** Whoever was last in a shard of this map goes back to it as long as it exists and is
   open, no matter how long they were logged out or in a dungeon. **(user)** Allowed up to the hard
   limit. **(call)** The realm remembers the last shard per character and map in memory; the entries go
   with the shard.
3. **Score.** Among open shards below the soft limit, the one with the most online friends and guild
   members wins (a friend counts twice as much as a guild member **(call)**). On a tie, the higher share
   of players with the same client language wins; on another tie, the fuller shard.
4. **New shard.** If every open shard is at the soft limit and `maxShardsPerMap` allows it, open one
   on the node chosen by the placement rules above.
5. **Overflow.** If no new shard is possible, take the least full shard below the hard limit. If there is
   none, a login enters the queue (below). A character already in the game is never refused and never
   queued: it goes to the least full shard even above the hard limit. **(call)**

If a shard disappears during a transfer, the realm assigns again. Only if no node hosts the map does the
player return to character selection with a message. The client must handle this; today it ignores
`TransferAborted` and would stay on the loading screen.

Language is thus a preference. A shard opens because of missing room, never because of a missing
language. Once several shards are open, the same language finds itself. **(call)**

`Draining` shards take only members of a group that is already inside.

If the group's shard is at the hard limit, the player is assigned by rules 2 to 5 and told that the
group's world is full. **(call)**

A shard whose node has reached `playerCapacity` counts as being at its hard limit.

## Login queue

When the pool is exhausted, players who log in are told that the world is full and wait in a queue until
a place becomes free. **(user)** The details are **(call)**:

- The queue is part of entering the world with a character. There is one queue per map, first come, first
  served, and it is kept by the realm in memory.
- The client shows a dialog with the position and a button to cancel, which leads back to character
  selection. It updates when the position changes, at most every few seconds. No waiting time is estimated.
- When a place is free, the place is reserved and the character enters by itself.
- Characters already in the game and moving to the map take free places first.
- Whoever lost the connection while playing skips the queue for 5 minutes. Game masters always skip it.
- Closing the client or losing the connection while waiting gives up the position.
- If no connected node hosts the map at all, nobody is queued: the existing "no world server" error stays.

The queue exists only at login. Every assignment of a character already in the game (map change, dungeon
entry or exit, group move, merge) ends with a place, without waiting. **(user)** The code separates both
cases by type, so an in-game assignment cannot return "queued".

With `maxShardsPerMap = 1` the limits are off, so there is no queue.

## Joining a group

When someone joins a group whose members are on the same persistent map in another shard, the realm
moves them to the group's shard as rule 1 describes. The new member moves, not the group. This is the
user's decision A; until project 3 it shows the loading screen.

- The move waits until the player is alive, out of combat, and not trading, looting or talking to an
  NPC. Only the node can judge this, so the realm requests the move and the node starts it.
- If the player leaves the group before that, the request is dropped.
- Position and facing are kept.
- Leaving a group moves nobody.
- A group that is split anyway, because its shard was full or members entered separately, is brought
  together later: the realm checks again when a member enters the map, the leader changes or room
  becomes free. **(call)**
- "Talking to an NPC" means an interaction with an NPC in range within the last 30 seconds. The node has no
  exact state for open conversation windows, and this needs none. **(call)**
- Repeated changes are slowed down, so they are no tool for collecting rare spawns and chests several
  times: after 3 changes of shard on the same map within 30 minutes the group rule pauses for that
  player until the 30 minutes have passed, and the player is told. Changes by relogging or through a
  dungeon count too; moves forced by the server do not. **(call)**

## Protocol between realm and node

- The realm names the shard with every join to a persistent map, and it orders the creation of a new
  one. The declared but unused intent of `World::RequestMapInstanceCreation` is the natural place.
- A node never picks or creates a shard of a persistent map on its own. If the named shard does not
  exist, the join fails and the realm assigns again, once.
- Joins that wait for a shard in `Creating` are answered once the node reports it, or are assigned
  again if this fails.
- Closing an empty extra shard is ordered by the realm. The node refuses while players are inside.
- The last shard of a map never closes.
- Both protocol versions are bumped: the realm/node packets change, and so do party member data and the
  GM commands on the client side.

Dungeon instances keep their current rules. They only gain a better choice of node: a new dungeon
instance starts on the node chosen by the placement rules.

## Existing features to keep correct

- **GM teleport and ghosting** follow the target into its shard through the existing instance override.
  The override goes before all assignment rules and ignores the limits.
- **Party frames, map and minimap** show members in other shards of the same map as out of reach
  instead of as standing nearby. The party data sent to clients carries no such information yet.
- **GM summon** must bring the target into the GM's shard. Today it sends no instance, so on the same map
  the target only moves inside its own shard.
- **Time of day** is already realm-wide.
- **Realm shutdown** already reaches all nodes.

## Realm choice

The realm list stays the list of available realms. **(user)** At first it usually holds one realm. Later
realms differ by game type, special features, game version or region, for example an internal development
realm, a public test realm or one realm per region. They are never copies of the same realm for capacity.

The client behaves as it does today: **(user)** it stores the id of the last connected realm in its
config and connects to it again without showing the list. Players can switch the realm through the list
at any time.

New: with no stored realm, or if it is no longer listed, and exactly one realm is offered, the client
connects to that one directly. Opening the list by hand always shows it, even with a single entry. **(call)**

## Operation

- The REST API of the realm lists shards with map, node, state, player count and languages.
- GMs see their shard and node, and can go to a given shard. Both commands exist only with GM level.
- Assignments are logged with the rule that decided.

## Tests

- Unit tests for the assignment: every rule, their order, ties, limits, reservations, draining, and the
  6-players-at-night case.
- Unit tests for the placement (load, tie, capacity, node without the map) and for the queue (order,
  cancel, reservation, skipping, several maps).
- Unit tests for the directory: node loss, failed creation, empty timeout, last shard.
- E2E: the stack can start a second world node. Scenarios with companions: two players in different
  shards do not see each other; after joining a group they do; inventory, auras, cooldowns, pet, bank
  bag slots, emotes, mood and poses are unchanged after the move; a move requested in combat happens afterwards;
  with tiny limits a third player waits in the queue and enters when a place becomes free,
  while a player leaving a dungeon into the full world gets in at once.
- The existing scenarios stay green with one node and the default configuration.

## Rollout

Ships with `maxShardsPerMap = 1`. No database migration is needed: shards exist only in memory, and
after a realm restart everyone is assigned anew.

## Left to the builder

Names and files, the packet layout, the form of the scoring code, the wording of messages, and how
the E2E harness configures its second node.
