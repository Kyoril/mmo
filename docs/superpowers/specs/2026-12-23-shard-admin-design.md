# Shards and world nodes in the admin panel

Date: 2026-12-23. Builds on [World shards](../../world-shards.md).
Status: approved by the user on 2026-12-23.

Decisions made by the user are marked **(user)**, decisions made while writing are marked **(call)**.

## Why

The realm spreads players over shards and world nodes, but the operator can hardly see what it does. `GET /shards` and `GET /nodes`
exist, the admin panel shows neither, and nothing tells which dungeons are open. The operator wants an overview that is easy to
read, and a way to step in.

## Goals

- For each realm, the admin panel shows:
  - the world nodes, with players of capacity, **(user)**
  - the shards of each persistent map, with players of the limit and shards of the most allowed, **(user)**
  - the dungeon instances of each node, with their map and the players inside, **(user)**
  - the login queues.
- Shards can be drained and closed there, nodes retired and taken back.
- An open admin page puts next to no load on the realm, a closed one none at all. **(user)**
- Game masters get the console commands that are missing.

## Non-goals

- CPU, memory and tick time of the nodes. Player numbers are enough for now. **(user)**
- History and charts over time. They would need samples even when nobody looks. **(call)**
- A limit of shards per node. The realm has none: it limits shards per map and players per node. The panel shows the number of shards of a
  node without a maximum. **(call)**
- Changing the limits from the panel, sending single players to other shards, starting nodes.

## Anti-goals

- Load on the realm that grows with the number of open admin pages.
- Numbers in the panel that differ from those the realm decides by.

## Today

- `ShardDirectory::List` goes through all players once per shard, `ListNodes` twice per node. `GET /nodes` also looks up every player in a dungeon by
  searching the session list. That happens on the only io thread of the realm, at every request.
- The realm knows how many instances a node runs, but not which map a dungeon instance belongs to or who is in it. It does know
  both at the moment it sends a player there (`Player::EnterMap`).
- Limits are not reported anywhere. With `maxPerMap` 1, as by default, the player limits of a shard do not apply.
- The admin backend passes `/api/realms/:id/proxy/*` on to the realm, for every signed-in admin.
- Console commands: `shards`, `shardgoto`, `shardclose`. None for nodes, none for draining.

## Approaches

- *A: one overview made by the realm. Chosen.* **(user)** A new endpoint returns everything at once, counted in a single pass and kept for a few
  seconds. Needs a new realm build.
- *B: the admin backend combines the existing endpoints.* Quicker to build, but the limits and the dungeon instances are missing, and every
  request stays as expensive as today.
- *C: the realm or the backend collects all the time.* Would allow charts, but costs something when nobody looks.

## Part 1: realm server

**Dungeon instances.** `ShardDirectory` remembers for each player in a dungeon the instance and its map, and for each dungeon instance its map
and node. `PlaceInDungeon` receives the instance id for that; `Player::EnterMap` therefore generates a new id before the call instead of after it.
An entry goes when the node reports the instance gone, when the node is lost, or when the last player leaves before the node has reported the
instance, as after a failed join. Nothing changes on the wire, so there is no new auth protocol version. Instances that a node counts but the
realm cannot name are shown as a number (`unknownInstances`).

**Overview.** `ShardDirectory::Describe` returns nodes, shards and dungeon instances in one pass over places and one over reservations. `List` and
`ListNodes` use it too, so all endpoints and the rules see the same numbers and become cheaper as well.

**Cache.** The realm keeps the finished JSON text for 5 seconds. Within that time a request costs one comparison and a copy. Nothing is
calculated without a request. Every order that changes shards or nodes over REST drops the text, so its result shows at once.

**`GET /cluster`**

```json
{
  "limits": { "maxShardsPerMap": 4, "softLimit": 150, "hardLimit": 200, "autoMerge": true, "closeCountdown": 600 },
  "nodes": [
    { "id": 1, "name": "WORLD01", "state": "active", "direct": true, "players": 210, "capacity": 400, "maps": [0, 1], "unknownInstances": 0,
      "instances": [ { "id": "5d0c…", "map": 1, "players": 5 } ] }
  ],
  "shards": [
    { "id": "0b9b…", "map": 0, "node": 1, "state": "open", "players": 140, "closesIn": 492, "languages": { "deDE": 90 } }
  ],
  "queues": [ { "map": 0, "length": 12 } ],
  "maps": [ { "id": 0, "name": "…", "dungeon": false } ]
}
```

- `limits.softLimit` and `limits.hardLimit` are `null` while they do not apply. `closesIn` is there only while a shard closes.
- `state` of a node is `active`, `retiring` or `offline`. Offline are nodes that are registered in the database but not connected. **(call)** The
  names are read once at startup and after `POST /create-world`, never for a request.
- `players` includes held places, as in `GET /shards`.
- Player names are not included. `GET /nodes` still names who is in a dungeon.

`GET /shards`, `GET /nodes` and all `POST` paths stay as they are. The path stays valid when several realm workers come
(project 5, in design): the REST API remains at the hub.

## Part 2: admin panel (`mmo-admin`)

**Backend.** `GET /api/realms/:id/cluster` asks the realm and keeps the answer for 5 seconds per realm. Requests that arrive
while one is on its way share it. After an order the kept answer is dropped. Orders for shards and nodes need a super admin, checked in the
backend and not only hidden in the page. **(call)** The realm shutdown card shows its buttons only to super admins too.

**Page.** `/realms/:id/cluster`, linked from the realm page:

```
Nodes 2 of 3 connected     Players 310 / 800     Queue 0            updated 3 s ago

WORLD01   active    [#####-----] 210 / 400   2 shards   1 dungeon   [Retire]
    Hollow Choir (map 1)   5d0c1f22   5 players
WORLD02   active    [##--------] 100 / 400   1 shard    0 dungeons  [Retire]
WORLD03   offline

Map 0     3 of at most 4 shards
  0b9b1f3a  WORLD01  open           140 / 150   [Drain] [Close]
  7c21e0d4  WORLD01  closes 8:12     70 / 150
  a94f77b2  WORLD02  open           100 / 150   [Drain] [Close]
```

- It asks every 10 seconds, only while the browser tab is visible. Countdowns run on in the page in between.
- Closing and retiring ask for the countdown first and say how many players it affects. If the realm refuses, the page shows its reason.
- Without a limit it says "no limit" instead of a maximum.
- If the realm does not know `/cluster` yet, the page says that the realm server is too old.
- Colours: a bar turns yellow at 80 % and red at 100 %.

## Part 3: console commands

Shipped after parts 1 and 2, because they need a new game protocol version and a client update. **(call)**

| Command | Effect |
|---|---|
| `nodes` | Lists nodes with players, capacity, shards and dungeon instances by map |
| `noderetire <name> [seconds]` | As `POST /nodes/retire` |
| `noderetirecancel <name>` | As `POST /nodes/retire/cancel` |
| `sharddrain <id>` | As `POST /shards/drain`, the start of the id is enough |

They need the same GM level as `shards` (senior game master) and use the same functions as the REST API.

## Testing

- `realm_server_tests`: a player with a place and a reservation counts once per shard and node; dungeon instances appear and go with join,
  failed join, destroyed instance and lost node; limits are `null` with one shard per map; the cache recalculates after its time and after an order.
- `game_protocol_tests`: the payloads of part 3.
- No new E2E scenario. An existing shard scenario gets one more check on `GET /cluster` if its harness can ask the REST API.
- The admin panel has no tests. It is compiled with strict types and checked in the browser against a local realm with two nodes.

## Order of work

1. `mmo-admin`: merge `feature/realm-shutdown` into `master`, which works without conflicts. The new work goes on a branch from there.
2. Part 1, then part 2. The panel can go live once the realm with `/cluster` runs.
3. Part 3.

`feature/realm-workers` changes the realm at the same time. This work leaves the connection between realm and node alone, so conflicts are likely only in
`player.cpp` and `shard_service.cpp`, and small.

## Documentation

`docs/realm_server_api.md` (the endpoint), `docs/world-shards.md` (watching and steering), `docs/protocol_versions.md` (part 3), and `CLAUDE.md` of `mmo-admin`.
