# World shards

Every persistent map runs in one or more parallel instances, called shards. The realm server decides which
shard a player gets; the world nodes run them. Players are not told about shards: groups are brought together
automatically, and friends, guild members and players of the same language are preferred company.

Design and what comes next: [the design document](superpowers/specs/2026-12-21-world-shards-design.md).

## How a player gets a place

`ShardService` (`src/realm_server/services/placement/shard_service.h`) knows neither sessions nor connections. It belongs to the placement
service, which sessions reach by messages only ([realm-services.md](realm-services.md#placement)). The rules themselves are pure functions in `services/placement/shard_assignment.h`, the book of who is where is
`ShardDirectory`.

A realm is one process, or a hub and several workers ([realm-services.md](realm-services.md#running-a-realm-as-hub-and-workers)). The hub decides about places
and shards; the worker a player is connected to passes the character on to the node:

```
              login server
                   |  how full the workers are, who may come in
                  hub  (placement and all other services)
                 / | \
          worker 1 | worker 2      each has a link to the hub, to the other workers
             |  \  |  /  |         and to every world node
             |   node 1  |
 players ----+   node 2  +---- players      (and directly to their node)
```

- Whoever is in the game already always gets a place and never waits, not even when the world is full. The same
  goes for game masters and for five minutes after a lost connection.
- Whoever changes to another map gets the place there first and only then leaves the old map. Without a place the player stays and is told so
  ([realm-services.md](realm-services.md#changing-the-map)). The place is held for a minute. Until then the player is neither moved to the group nor out of a closing shard.
- Whoever logs in goes to the shard of the group, else to the last shard, else to the best company. If every
  shard is full and no further one may open, the player waits in the login queue. The client shows the position
  and enters by itself once a place is held for it (for one minute).
- Joining a group moves a member to the shard of the group as soon as that does not disturb it, so not in combat.
  Between nodes that players connect to directly, this happens without a loading screen (see below).
- An empty shard closes after `emptyTimeoutSeconds`; the last open one of a map stays.

## How a client reaches its world node

A node with a public address accepts clients itself. The realm keeps the login, characters, chat, groups, guilds
and mail; movement, combat, items and everything else of the world go over the second connection.

1. The realm hands the character to the node together with a one-time ticket (`PlayerCharacterJoin`). The node
   prepares it, answers `PlayerCharacterPrepared` and waits a minute for the client.
2. The realm sends the client `EnterNode` with address, port and ticket id. The key of the ticket is derived from the
   session key on both sides and never leaves the realm unencrypted towards the client.
3. Client and node prove to each other that they have the key and encrypt the packet headers from then on. Only then does the character
   enter the world.

A node without a public address works as before: `EnterNode` says so, and the realm forwards the packets. Both kinds
can be mixed in one pool. Which opcode goes where, and which GM level it takes, is one table
(`src/shared/game_protocol/client_opcodes.cpp`), used by client, realm and node. A new client opcode needs a row there.

If the connection to the node breaks while the character is in the world, the player returns to character selection.
There is **no order between the two connections**: code must not expect a packet of the realm before or after one of
the node. The client holds back realm packets until its own character has appeared.

## Changing shards without a loading screen

If both shards belong to the same map and both nodes accept clients themselves, a character changes shards while it walks
on. Design: [the design document](superpowers/specs/2026-12-22-seamless-shard-change-design.md).

1. The realm asks the old node to move the character (`MoveToShard`). The node waits until it may go: not in combat,
   casting, trading, looting, jumping, falling or gliding, and so on (`CanChangeShardSeamlessly`, `shard_move_rules.h`).
2. The realm reserves the character at the target node, and the client opens a second connection there. Every step up to
   here may fail without the player noticing. The next attempt follows after 30 seconds, after three failures after
   5 minutes.
3. The old node sends `SwitchNode` as its last packet, removes the character and hands its final state to the realm, which
   gives it to the target node. Until it arrives there, **the realm owns the character**. Whatever has to reach it in that
   moment is kept and delivered afterwards (`ShardChange`, `src/realm_server/sessions/shard_change.h`).
4. The target node sends the character first, then its surroundings, nearest first, then `ShardArrived`. The client reports where it
   has walked to in the meantime, and the node checks that against the time that has passed (two seconds at most).

The client keeps terrain, camera, windows and its own character. Units and objects that stand still in both shards at the
same place are exchanged unnoticed, everything else fades (`ShardCrossfade`, `src/shared/game_client/shard_crossfade.h`).
If the character does not arrive within two seconds, the loading screen appears until it does.

Measured on 2026-12-22, from the last packet of the old node to the character on the new one: 5 to 9 ms in the real client on
an idle machine, 70 ms (median of 56 changes, 105 ms at most, no frame over 25 ms) in Haven with 22 other players and all
servers on the same busy machine. Both nodes send without waiting for the client, so the distance to them hardly adds to the
gap. A node that logs to a slow, busy disk does: single changes took up to 3.4 seconds there.

Things to know when writing code:

- **The same guid means different things on two nodes.** Only players and persistent pets keep theirs; creatures, objects and
  items do not. Client code must not keep a guid across `ShardArrived`.
- The interface gets `PLAYER_CHANGED_SHARD` instead of `PLAYER_ENTER_WORLD`.
- State that must survive the change but is not saved to the database belongs in `CharacterTransit`
  (`src/shared/game/character_transit.h`).

The subsystem `SEAMLESS_SHARDS` switches it off while everything runs (`subsystem SEAMLESS_SHARDS off` or
`POST /subsystem`). Then every change shows the loading screen again, as it does for nodes without a public address.

## Closing a shard with players inside

Design: [the design document](superpowers/specs/2026-12-22-merging-shards-design.md). A shard closes on an order, by an automatic
merge, or because its node retires. The same happens every time:

1. **Places first.** The realm finds a place in another shard for everybody inside, groups together (`PlanClosing`,
   `services/placement/shard_closing.h`), and holds it. If somebody does not fit below the soft limits, nothing happens.
2. **Countdown**, ten minutes by default. The players see a notice with the time and a button to switch at once. When a member of a
   group switches, the others are asked. The shard attracts nobody any more.
3. **At zero** everybody left is sent out, ten per second and target, whatever they are doing: in combat, dead, falling. Trades and casts end, and
   nothing new can be begun (`CharacterMoves`). It works like any change of the shard; only after two failures, or without a
   direct connection, it takes a loading screen. Nobody is logged out unless even that fails for two minutes.

If a target is lost during the countdown, the realm chooses another one and may exceed the limits. If there is none, the shard
stays open and the notice goes away.

**Automatic merge** (`autoMerge`, only with more than one shard per map): when the players of the emptiest shard have fitted into
the others for ten minutes without filling them above 80 % of the soft limit, it closes. Not while somebody waits in the login queue or a
shutdown of the realm is scheduled.

## Retiring a node

`POST /nodes/retire` takes a node out of the pool without anybody losing the connection:

1. The realm checks that other nodes host all its maps and have room. If not, it says what is missing and nothing happens.
2. It opens the shards that are needed on other nodes, with one shard per map as well, and waits until they run. If one
   does not open, the retiring ends and nobody has noticed.
3. All shards of the node close with a countdown, as above.
4. **Dungeons may be finished**, and their groups can go back in. New ones open on other nodes. An empty dungeon closes after
   15 minutes. There is no deadline; `GET /nodes` names who is still inside.
5. The empty node is ordered to shut down. It ends with exit code 0, so its container does not start again.

`POST /nodes/retire/cancel` puts the node back into the pool; running countdowns are finished. A restart of the realm or
of its hub forgets the retiring; order it again.

**It lasts until the next nightly deployment**, which starts every container of the stack. To remove a node for good, take it out of
`compose.yml` and out of `WAIT_SERVICES` of the deployer.

## When a node crashes

Its players return to character selection and can log in again; the realm puts them on another node. The realm waits 5 seconds
for the connection to return before it counts a node as gone, unless the node said goodbye. In the same way a node waits for the realm: an
interruption of less than 5 seconds costs nothing. A connection that stays open but silent, because a machine or the network is gone, is given up after 30 seconds.

- The node saves every character that has changed about once a minute (`characterSaveSeconds`), spread over the minute, and inventory
  and character always together. A crash costs at most that time.
  Measured on 2026-12-22 (Debug build, 16 busy characters saved every 5 seconds, which is the rate of about 200 characters saved every
  minute): 0.9 % of a core on the realm, 0.6 % on the node, 95 % of the database jobs waited less than 25 ms.
- Whoever was in a dungeon comes out in front of its entrance, because the instance is gone. The realm stores the entrances
  (`dungeon_entrance`) for a hub that [starts again](realm-services.md#when-the-hub-returns). After a restart of a realm in one process the character stands where it was saved, as before.

## When the hub of a realm is replaced

Nodes keep their world, and players notice nothing ([realm-services.md](realm-services.md#when-the-hub-returns)). Shards and dungeons go on with their numbers. A shard that was
closing opens again, and the rules decide anew. If the realm runs in one process, its players are gone with it, and the nodes discard their world.

## What direct connections save

Measured on 2026-12-22 with 18 headless clients walking about within sight of each other (Debug build,
40 seconds, both routes at the same time on one machine), in percent of one core:

| Route | Realm server | World node |
|---|---|---|
| through the realm | 1.81 | 3.21 |
| direct | 0.04 | 4.64 |

The realm no longer grows with what happens in the world; encrypting and sending to each client moved to the node.

### Collecting packets

Every write to a socket is a call into the operating system, and most packets are small (movement: 50 bytes). So the
node collects what it has for its clients for `sendIntervalMs` and then sends each client everything in one write.
One timer serves all clients; it only runs while something waits.

Measured on 2026-12-24 with 200 bots in a dense crowd (Release build, Windows, loopback, the variants at the same
time on one machine, 30-second windows), in percent of one core:

| World node | Round 1 | Round 2 |
|---|---|---|
| each burst at once (before) | 32.3 | 28.2 / 18.6 |
| `sendIntervalMs` 0 | 26.1 | |
| `sendIntervalMs` 10 | 19.6 | 18.1 / 14.7 |
| `sendIntervalMs` 20 | | 17.3 / 12.8 |

The price is delay: with 10 ms half of the answers took 28 ms instead of 15 ms on Windows, where a timer may be up to
16 ms late. A recorded run of the same crowd puts 10 ms at 6 ms more on average if the timer is exact. Neither the
gain nor the delay has been measured on Linux.

Every node has two connections to port 6280, one for its instances and one for its characters
([realm services](realm-services.md#links-between-processes)). They carry the ticket keys and are not encrypted. **They belong in a private
network**: never open port 6280 to the internet. Nodes in another data centre need a VPN to the realm.

## Settings

Realm server, table `shards` in `realm_server.cfg`:

| Key | Docker variable | Docker default | Meaning |
|---|---|---|---|
| `maxPerMap` | `SHARDS_MAX_PER_MAP` | 1 | Most shards of a map. 1 turns sharding, the limits and the login queue off |
| `softLimit` | `SHARDS_SOFT_LIMIT` | 150 | Players in a shard from which on newcomers go elsewhere |
| `hardLimit` | `SHARDS_HARD_LIMIT` | 200 | Players in a shard from which on nobody logs in there |
| `emptyTimeoutSeconds` | | 600 (server default) | How long an empty shard stays open |
| `autoMerge` | `SHARDS_AUTO_MERGE` | 1 | Whether half-empty shards merge on their own |
| `mergeAfterSeconds` | | 600 (server default) | How long the players have to fit into fewer shards before that |
| `closeCountdownSeconds` | | 600 (server default) | How long players are warned before their shard closes |
| `moveRetrySeconds` | | 30 (server default) | How long a change of shard that failed is not tried again |

World node: `playerManager.maxCount` (`WORLD_MAX_PLAYERS`, 400) is the capacity the node reports to the realm,
`worldConfig.hostedMaps` (`HOSTED_MAP_IDS`) are the maps it can run. `playerManager.characterSaveSeconds`
(`CHARACTER_SAVE_SECONDS`, 60) is the time between two saves of a character, 0 turns the regular save off.

World node, table `playerServer` in `world_server.cfg`:

| Key | Docker variable | Default | Meaning |
|---|---|---|---|
| `publicAddress` | `NODE_PUBLIC_ADDRESS` | empty | Address (ip or dns name) players connect to. Empty: through the realm |
| `port` | `NODE_PLAYER_PORT` | 8140 | Port the node listens on |
| `publicPort` | `NODE_PUBLIC_PORT` | 0 | Port players connect to, if it differs from `port` |
| `sendIntervalMs` | `NODE_SEND_INTERVAL_MS` | 10 | How long packets to a player are collected before they go out in one write. More saves CPU and adds as much delay; 0 collects only what the node sends in one go |

**With one shard per map both limits are off: the shard takes everybody and there is no login queue.**

## Adding a node to the pool

1. Register it at the realm server: `POST /create-world` with `id` and `password` (see
   [realm_server_api.md](realm_server_api.md)).
2. Copy the `world_node_01` service in `compose.yml` under a new name with its own `hostname`, log volume,
   `REALM_WORLD_NAME` and `REALM_WORLD_PASSWORD_HASH` (SHA1 of `NAME:PASSWORD` in capitals), and set
   `HOSTED_MAP_IDS` and `WORLD_MAX_PLAYERS`.
3. Start it. It reports its maps and capacity when it connects, and the realm uses it from then on.
4. Add the service to `WAIT_SERVICES` of the deployer, so that the nightly deployment waits for it as well
   (see [deployment.md](deployment.md)).

### Letting players connect to a node directly

1. Open the player port (TCP 8140) in the firewall and in the `ports` of the service. Nodes on the same host need
   different ports.
2. Set `NODE_PUBLIC_ADDRESS` and restart the node. If the port is taken, the node ends with an error.
3. Check `GET /shards` (`direct` is true) and log in from outside the network. If clients cannot reach the address,
   nobody gets into that node: they return to character selection with "World server is down".

To go back, empty `NODE_PUBLIC_ADDRESS` and restart the node.

## Watching and steering

- The admin panel (`mmo-admin`) shows all of this on the page *Shards and nodes* of a realm and can drain, close and retire. It reads
  `GET /cluster`.
- `GET /shards` lists shards, players and queues; `POST /shards/drain` stops a shard from attracting players, and
  it closes once it is empty. `POST /shards/close` closes it with its players, `GET /nodes` and `POST /nodes/retire` are for
  whole nodes. All are described in [realm_server_api.md](realm_server_api.md).
- Game masters use the client commands `shards`, `shardgoto <id>`, `shardclose <id> [seconds]` and `sharddrain <id>` (the first
  characters of the id are enough), and for nodes `nodes`, `noderetire <name> [seconds]` and `noderetirecancel <name>`.
- The realm log names the shard and the rule for every placement.

## Before `SHARDS_MAX_PER_MAP` is raised in production

Production runs two nodes with a public address and up to two shards per map. Before there are more:

- `bot_swarm` has to measure how many players a shard and a node carry. The limits above are estimates.
- Every node needs a public address, else group invitations cost a loading screen.

## Tests

The rules are covered by `realm_server_tests`. The scenarios `shards_group_joins` and `shards_login_queue` run against
two real nodes (`-- e2e-stack: shards`, see [e2e/README.md](../e2e/README.md)). The connection to the node is covered by
`game_protocol_tests` (`[player_connector]`), `world_server_tests` and the scenarios `node_*` and `proxied_*`.
The change without a loading screen is covered by the scenarios `seamless_*`, by `[shard_change]` in `realm_server_tests` and by
`[shard_match]` and `[shard_crossfade]` in `game_client_tests`. Closing is covered by `[shard_closing]`, `[shard_closing_service]` and `[node_retiring]` in `realm_server_tests` and by the scenarios
`merge_*`, `retire_*` and `crash_*`. `e2e_run.ps1 -RealmDelay` and `-NodeDelay` stretch the moments in between.
