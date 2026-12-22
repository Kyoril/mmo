# World shards

Every persistent map runs in one or more parallel instances, called shards. The realm server decides which
shard a player gets; the world nodes run them. Players are not told about shards: groups are brought together
automatically, and friends, guild members and players of the same language are preferred company.

Design and what comes next: [the design document](superpowers/specs/2026-12-21-world-shards-design.md).

## How a player gets a place

`ShardService` (`src/realm_server/shard_service.h`) runs on the realm's io thread and knows neither sessions nor
connections. The rules themselves are pure functions in `shard_assignment.h`, the book of who is where is
`ShardDirectory`.

- Whoever is in the game already always gets a place and never waits, not even when the world is full. The same
  goes for game masters and for five minutes after a lost connection.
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
   moment is kept and delivered afterwards (`ShardChange`, `src/realm_server/shard_change.h`).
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

## What direct connections save

Measured on 2026-12-22 with 18 headless clients walking about within sight of each other (Debug build,
40 seconds, both routes at the same time on one machine), in percent of one core:

| Route | Realm server | World node |
|---|---|---|
| through the realm | 1.81 | 3.21 |
| direct | 0.04 | 4.64 |

The realm no longer grows with what happens in the world; encrypting and sending to each client moved to the node.

The connection between realm and node carries the ticket keys and is not encrypted. **It belongs in a private
network**: never open port 6280 to the internet. Nodes in another data centre need a VPN to the realm.

## Settings

Realm server, table `shards` in `realm_server.cfg`:

| Key | Docker variable | Docker default | Meaning |
|---|---|---|---|
| `maxPerMap` | `SHARDS_MAX_PER_MAP` | 1 | Most shards of a map. 1 turns sharding, the limits and the login queue off |
| `softLimit` | `SHARDS_SOFT_LIMIT` | 150 | Players in a shard from which on newcomers go elsewhere |
| `hardLimit` | `SHARDS_HARD_LIMIT` | 200 | Players in a shard from which on nobody logs in there |
| `emptyTimeoutSeconds` | | 600 (server default) | How long an empty shard stays open |

World node: `playerManager.maxCount` (`WORLD_MAX_PLAYERS`, 400) is the capacity the node reports to the realm,
`worldConfig.hostedMaps` (`HOSTED_MAP_IDS`) are the maps it can run.

World node, table `playerServer` in `world_server.cfg`:

| Key | Docker variable | Default | Meaning |
|---|---|---|---|
| `publicAddress` | `NODE_PUBLIC_ADDRESS` | empty | Address (ip or dns name) players connect to. Empty: through the realm |
| `port` | `NODE_PLAYER_PORT` | 8140 | Port the node listens on |
| `publicPort` | `NODE_PUBLIC_PORT` | 0 | Port players connect to, if it differs from `port` |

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

If a node is lost, its players lose the connection and log in again to the remaining nodes without waiting.

## Watching and steering

- `GET /shards` lists shards, players and queues; `POST /shards/drain` stops a shard from attracting players, and
  it closes once it is empty. Both are described in [realm_server_api.md](realm_server_api.md).
- Game masters use the client commands `shards` and `shardgoto <id>` (the first characters of the id are enough).
- The realm log names the shard and the rule for every placement.

## Before `SHARDS_MAX_PER_MAP` is raised in production

- `bot_swarm` has to measure how many players a shard and a node carry. The limits above are estimates.
- Every node needs a public address, else group invitations cost a loading screen.
- Closing a shard with players inside (countdown and forced move) is project 4. Until then a shard with players
  stays open while it drains.

## Tests

The rules are covered by `realm_server_tests`. The scenarios `shards_group_joins` and `shards_login_queue` run against
two real nodes (`-- e2e-stack: shards`, see [e2e/README.md](../e2e/README.md)). The connection to the node is covered by
`game_protocol_tests` (`[player_connector]`), `world_server_tests` and the scenarios `node_*` and `proxied_*`.
The change without a loading screen is covered by the scenarios `seamless_*`, by `[shard_change]` in `realm_server_tests` and by
`[shard_match]` and `[shard_crossfade]` in `game_client_tests`. `e2e_run.ps1 -RealmDelay` and `-NodeDelay` stretch the moments in between.
