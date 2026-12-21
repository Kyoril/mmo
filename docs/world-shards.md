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
  Until project 3 of the design is done, this shows the loading screen.
- An empty shard closes after `emptyTimeoutSeconds`; the last open one of a map stays.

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

If a node is lost, its players lose the connection and log in again to the remaining nodes without waiting.

## Watching and steering

- `GET /shards` lists shards, players and queues; `POST /shards/drain` stops a shard from attracting players, and
  it closes once it is empty. Both are described in [realm_server_api.md](realm_server_api.md).
- Game masters use the client commands `shards` and `shardgoto <id>` (the first characters of the id are enough).
- The realm log names the shard and the rule for every placement.

## Before `SHARDS_MAX_PER_MAP` is raised in production

- `bot_swarm` has to measure how many players a shard and a node carry. The limits above are estimates.
- Project 3 (changing shards without a loading screen) has to be live, else every group invitation may cost a
  loading screen.
- Closing a shard with players inside (countdown and forced move) is project 4. Until then a shard with players
  stays open while it drains.

## Tests

The rules are covered by `realm_server_tests`. The scenarios `shards_group_joins` and `shards_login_queue` run against
two real nodes (`-- e2e-stack: shards`, see [e2e/README.md](../e2e/README.md)).
