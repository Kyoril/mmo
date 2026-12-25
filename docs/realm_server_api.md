# Realm Server HTTP API Documentation

## Overview

The Realm Server exposes an HTTP API that allows administrators to manage and monitor the server. This API provides endpoints for retrieving server status, managing Message of the Day (MOTD), creating world nodes, and controlling server operations such as shutdown.

## Authentication

All API endpoints require HTTP Basic Authentication. Use the realm server's configured password for authentication.

```
Authorization: Basic <base64 encoded credentials>
```

If authentication fails, the server will respond with a `401 Unauthorized` status code and prompt for credentials with the realm "MMO Realm".

## General Response Format

All API responses are returned as JSON with the appropriate HTTP status code.

### Success Responses

For successful operations, the server returns a `200 OK` status code with a JSON response body containing relevant data or a success message.

### Error Responses

For error conditions, the server returns an appropriate HTTP status code along with a JSON response body containing:

- `status`: An error code that identifies the type of error
- `message`: A human-readable description of the error

Every endpoint except `/uptime`, `/create-world`, `/create-worker`, `/world-password` can answer `503 Service Unavailable` with the status `UNAVAILABLE`: the part of the realm that knows
the answer did not reply within five seconds (25 for orders that change a character). An order may still have been carried out.

Keep the connection open until the answer arrives. A caller that closes its sending side after the request (`nc -N`) gets none.

## Endpoints

### Server Status

#### GET /uptime

Returns the server uptime in seconds.

**Response:**
```json
{
  "uptime": 3600
}
```

### Message of the Day (MOTD)

#### GET /motd

Retrieves the current Message of the Day (MOTD).

**Response:**
```json
{
  "message": "Welcome to the server!"
}
```

#### POST /motd

Updates the Message of the Day (MOTD) that will be broadcasted to all players.

**Request Parameters:**
- `message` (required): The new Message of the Day text

**Response Status Codes:**
- `200 OK`: MOTD successfully updated
- `400 Bad Request`: Missing required parameter
- `500 Internal Server Error`: The text could not be stored, for example because it is too long. The old one stays

**Success Response Example:**
```json
{
  "status": "SUCCESS", 
  "message": "MOTD updated successfully"
}
```

**Error Response Example:**
```json
{
  "status": "MISSING_PARAMETER", 
  "message": "Missing parameter 'message'"
}
```

### Time of Day

The realm is the authority on the game's time of day. By default it is the realm's UTC system
time of day. A change is kept as an offset to the system clock — the clock keeps running from the
new value — until it is changed again or the realm restarts. Every change is pushed to all world
nodes, which retime their instances and tell every player, whose client blends the sky over to the
new time. The in-game GM console command `settime <HH:MM[:SS]|reset> [transition seconds]`
(GM level 1) does the same.

#### GET /time-of-day

**Response:**
```json
{
  "time": "21:30:12",
  "timeOfDayMs": 77412000,
  "systemTime": "14:02:45",
  "offsetMs": 26847000,
  "overridden": true
}
```

#### POST /time-of-day

Sets the time of day, or returns it to the system time.

**Request Parameters:**
- `time`: The new time of day as `HH:MM` or `HH:MM:SS` (24 hour clock). Required unless `reset` is given.
- `reset` (optional): `1` or `true` returns to the realm's system time; `time` is ignored.
- `transition` (optional): How many seconds clients take to blend over to the new time (default 8, capped at 60).

**Response Status Codes:**
- `200 OK`: Time of day changed; the body is the new state as returned by `GET /time-of-day`, plus `"status": "SUCCESS"`
- `400 Bad Request`: `MISSING_PARAMETER` or `INVALID_PARAMETER`

### World Management

#### POST /create-world

Creates a new world node with authentication credentials.

**Request Parameters:**
- `id` (required): The world node ID/name
- `password` (required): The password for the world node

**Response Status Codes:**
- `200 OK`: World successfully created
- `400 Bad Request`: Missing required parameters
- `409 Conflict`: World name already in use
- `500 Internal Server Error`: Failed to create world

**Error Response Example:**
```json
{
  "status": "WORLD_NAME_ALREADY_IN_USE", 
  "message": "World name already in use"
}
```

#### GET /worlds

Lists the registered world nodes, connected or not.

**Response:**
```json
{
  "worlds": [
    { "id": 1, "name": "WORLD01", "lastLogin": "2026-12-25 04:46:10", "lastIp": "10.0.0.5", "lastBuild": "0.3.0.5217", "connected": true, "players": 12 }
  ]
}
```

#### POST /delete-world

Removes the login of a world node. If it is connected, it is thrown out.

**Request Parameters:**
- `id` (required): The number of the node from `/worlds`
- `force` (optional): `1` also deletes a node with players on it. They lose the connection

**Response Status Codes:**
- `200 OK`: The node is gone
- `400 Bad Request`: Missing or invalid parameter
- `404 Not Found`: `WORLD_NOT_FOUND`
- `409 Conflict`: `NODE_HAS_PLAYERS`, with their number in `players`. Retire the node first (`/nodes/retire`) or use `force`

#### POST /world-password

Gives a world node a new password. A connected node stays; it needs the new password the next time it connects.

**Request Parameters:**
- `id` (required): The number of the node from `/worlds`
- `password` (required): The new password

**Response Status Codes:** `200 OK`, `400 Bad Request`, `404 Not Found` (`WORLD_NOT_FOUND`), `500 Internal Server Error`

#### POST /create-worker

Creates the login of a worker process for a realm that runs distributed over several processes. A realm in one process needs none. How to set up the
process, which ports must stay internal and why this is not for players yet: [realm-services.md](realm-services.md#running-a-realm-as-hub-and-workers).

**Request Parameters:**
- `id` (required): The name of the worker
- `password` (required): The password of the worker

**Response Status Codes:**
- `200 OK`: Worker successfully created
- `400 Bad Request`: Missing required parameters
- `409 Conflict`: Worker name already in use (`WORKER_NAME_ALREADY_IN_USE`)
- `500 Internal Server Error`: Failed to create worker

### Characters

#### GET /characters

Lists characters by name, 50 per page.

**Request Parameters:**
- `state` (optional): `active` (default) or `deleted`
- `name` (optional): What the name begins with. Deleted characters are found by the name they had
- `account` (optional): The id of an account
- `page` (optional): Starts at 1

**Response:**
```json
{
  "characters": [
    { "id": 17, "name": "Anna", "account": 4, "level": 8, "race": "Human", "class": "Mage", "map": "Alestia", "online": true, "deletedAt": null, "leadsGuild": false }
  ],
  "total": 1,
  "pageSize": 50
}
```

#### POST /delete-character, /restore-character, /rename-character, /purge-character

Change one character. If somebody plays it, the account is kicked first and the realm waits until the world node saved the character.

- `/delete-character`: like the player does it. The character leaves its guild and group, and its name is free. It can be restored.
- `/restore-character`: gives a deleted character back to its account, under `name` or the name it had.
- `/rename-character`: gives it the name `name`. Friends, guild, group and everybody in the world see it at once.
- `/purge-character`: removes a deleted character for good.

**Request Parameters:**
- `id` (required): The id of the character
- `name`: The new name, 3 to 12 letters. Required to rename, optional to restore

**Response Status Codes:**
- `200 OK`: Done
- `400 Bad Request`: Missing parameter, or `INVALID_NAME`
- `404 Not Found`: `CHARACTER_NOT_FOUND`
- `409 Conflict`: `NAME_IN_USE`, `NOT_DELETED`, `ALREADY_DELETED`, or `CHARACTER_BUSY`: the character did not become free within 15 seconds. Nothing was changed
- `500 Internal Server Error`: The database failed

### Deleted accounts

#### GET /account-deletions

Says how far the realm is with removing accounts that were deleted at the login server: `{"state": "ok"}`, `"working"` or `"blocked"`. Blocked means that the
login server has another database than before, see [deployment.md](deployment.md#restoring-the-login-database).

#### POST /account-deletions/restart

Starts from the beginning of the login server's list. Only does something while it is blocked. Answers with the state as above.

**Do not use it with a login database of other accounts:** characters whose account ids are in that list are deleted for good.

### Shards

Every persistent map runs in one or more shards. See [world-shards.md](world-shards.md).

#### GET /cluster

Describes world nodes, shards, dungeon instances, limits and login queues in one answer. The realm calculates it at most every
5 seconds, however many ask, and not at all if nobody does. An order from this API shows in the next answer.

```json
{
  "limits": { "maxShardsPerMap": 4, "softLimit": 150, "hardLimit": 200, "autoMerge": true, "closeCountdown": 600 },
  "nodes": [
    { "id": 1, "name": "WORLD01", "state": "active", "direct": true, "players": 210, "capacity": 400, "maps": [0, 1],
      "instances": [ { "id": "5d0c1f22-0b6e-4f0e-8a55-2f6c1f6f9d10", "map": 1, "players": 5 } ], "unknownInstances": 0 },
    { "name": "WORLD02", "state": "offline" }
  ],
  "shards": [
    { "id": "0b9b1f3a-6a7e-4a52-9d3c-6f0e0d4b2a11", "map": 0, "node": 1, "state": "draining", "players": 140, "closesIn": 492, "languages": { "deDE": 140 } }
  ],
  "queues": [ { "map": 0, "length": 12 } ],
  "maps": [ { "id": 0, "name": "Alestia", "dungeon": false }, { "id": 1, "name": "Hollow Choir", "dungeon": true } ]
}
```

- `softLimit` and `hardLimit` are `null` with one shard per map, because they do not apply then.
- `state` of a node is `active`, `retiring` or `offline`. An offline node is registered but not connected and has only a name.
- `instances` are the dungeons on the node, `unknownInstances` those that run there without the realm knowing their map.
- `closesIn` (seconds) is there only while a shard closes with a countdown.

#### GET /shards

Lists the shards of all persistent maps and the login queues. `state` is `creating`, `open` or
`draining`, `players` counts the places taken, those held for players from the queue included.
`direct` tells whether clients connect to the world node themselves or reach it through the realm.

```json
{
  "shards": [
    { "id": "0b9b1f3a-6a7e-4a52-9d3c-6f0e0d4b2a11", "map": 0, "node": 1, "state": "open", "players": 3, "direct": true, "languages": { "deDE": 3 } }
  ],
  "queues": [
    { "map": 0, "length": 12 }
  ]
}
```

#### POST /shards/drain

Stops a shard from attracting players. It closes as soon as it is empty.

**Request Parameters:**
- `id` (required): The id of the shard

**Response Status Codes:**
- `200 OK`: The shard is draining
- `404 Not Found`: `UNKNOWN_SHARD`

#### POST /shards/close

Closes a shard with everybody inside. They get places in other shards, see a countdown and are sent there at its end.
`GET /shards` shows the remaining seconds as `closesIn`.

**Request Parameters:**
- `id` (required): The id of the shard
- `countdown` (optional): Seconds until whoever is left is sent out. Default: `closeCountdownSeconds` of the configuration

**Response Status Codes:**
- `200 OK`: The countdown runs, `closesIn` seconds
- `400 Bad Request`: `INVALID_COUNTDOWN`
- `404 Not Found`: `UNKNOWN_SHARD`
- `409 Conflict`: `NOT_POSSIBLE`, `message` says why, for example `12 places are missing in the other shards`

### Workers

#### GET /workers

Lists the processes that hold the connections of players, see [realm-services.md](realm-services.md). `address` and `port` are
what players are given, `maxPlayers` is the limit of the process (4294967295 for none). `state` is `active`, `draining` or
`away`; an `away` worker has lost its connection to the hub and gets no new players until it is back. A realm that is one process has one
entry with an empty `name` and `address`.

```json
{
  "workers": [
    { "id": 1, "name": "WORKER1", "address": "play.example.net", "port": 8130, "players": 12, "maxPlayers": 5000, "state": "active" }
  ]
}
```

#### POST /worker/drain

The login server sends no new players to a worker. Those it has stay until they log out, so that the process can be replaced
once `players` is 0. A process that starts anew is `active` again.

**Request Parameters:**
- `worker` (required): The `id` from `GET /workers`

**Response Status Codes:**
- `200 OK`: It gets no new players
- `404 Not Found`: `UNKNOWN_WORKER`
- `409 Conflict`: `NOT_POSSIBLE`, the realm is one process

#### POST /worker/keep

Sends players to a drained worker again. Parameters and answers as for `POST /worker/drain`.

### World nodes

What retiring a node does is described in [world-shards.md](world-shards.md).

#### GET /nodes

Lists the connected world nodes. `state` is `active` or `retiring`, `players` includes held places, `dungeonPlayers` names
who is in a dungeon there.

```json
{
  "nodes": [
    { "id": 1, "name": "WORLD01", "state": "retiring", "players": 5, "capacity": 400, "shards": 0, "dungeons": 1, "dungeonPlayers": ["Arin", "Belt"] }
  ]
}
```

#### POST /nodes/retire

Moves everybody off a node and shuts it down once it is empty.

**Request Parameters:**
- `name` (required): The name the node was registered with
- `countdown` (optional): As for `POST /shards/close`

**Response Status Codes:**
- `200 OK`: The node retires. `players` have to move, `newShards` open first
- `400 Bad Request`: `INVALID_COUNTDOWN`
- `404 Not Found`: `UNKNOWN_NODE`
- `409 Conflict`: `NOT_POSSIBLE`, `message` says why, for example `No other node hosts map 1`

#### POST /nodes/retire/cancel

Puts a retiring node (`name`) back into the pool. Countdowns that are running are finished.

**Response Status Codes:**
- `200 OK`: The node stays
- `404 Not Found`: `NOT_RETIRING`, also if the node was ordered to shut down already

### Subsystems

#### POST /subsystem

Switches a feature on or off for the whole realm while everything runs. It stays that way until the realm restarts, also for world nodes that
connect later.

**Request Parameters:**
- `name` (required): The subsystem, for example `BUG_REPORT` or `SEAMLESS_SHARDS` (changing shards without a loading
  screen). The names are in `src/shared/game/subsystem.h`
- `enabled` (required): `1` or `0`

**Response Status Codes:**
- `200 OK`: The subsystem was switched
- `400 Bad Request`: `MISSING_PARAMETER` or an unknown name

### Server Control

#### GET /shutdown

Reports whether a realm shutdown is pending.

**Response:**
```json
{
  "pending": true,
  "shuttingDown": false,
  "remaining": 540
}
```

`remaining` is the number of seconds until the shutdown (0 when none is pending). `shuttingDown` becomes true once the shutdown is due: the realm is then winding down (up to about 15 seconds) and will exit, so nothing is pending any more, but nothing can be scheduled or cancelled either.

#### POST /shutdown

Schedules a graceful realm shutdown. Scheduling again while one is pending replaces the pending shutdown.

**Parameters (form-encoded):**

| Name | Required | Description |
|---|---|---|
| `delay` | No | Whole seconds until the shutdown, from 0 up to 604800 (7 days). Defaults to 0 (shut down now). |

**Responses:**

| Status | Body |
|---|---|
| `200 OK` | `{ "status": "SUCCESS", "delay": 600 }` |
| `400 Bad Request` | `{ "status": "INVALID_PARAMETER", "message": "..." }` when `delay` is not a whole number or exceeds the maximum |
| `409 Conflict` | `{ "status": "SHUTTING_DOWN", "message": "The realm is already shutting down" }` once the shutdown is due |

#### POST /shutdown/cancel

Cancels the pending shutdown.

**Responses:**

| Status | Body |
|---|---|
| `200 OK` | `{ "status": "SUCCESS" }` |
| `409 Conflict` | `{ "status": "NOT_PENDING", "message": "No shutdown is pending" }` |
| `409 Conflict` | `{ "status": "SHUTTING_DOWN", "message": "The realm is already shutting down" }` once the shutdown is due |

A scheduled shutdown announces itself to players in chat, logs them out, stops every connected world node and then the realm; all exit with code 0. The realm leaves the login server's realm list the moment the shutdown becomes due, and it writes every character's data to the database before the process exits.

SIGTERM (`docker stop`) and Ctrl+C run the same sequence without the countdown, so characters are saved there too. A world node that receives SIGTERM on its own also saves its players before it exits. Give the containers enough time to finish: `compose.yml` sets `stop_grace_period: 5m`, because Docker otherwise kills them 10 s after the signal.

**Deployment note:** GM level 3 (operator) now grants realm shutdown rights, so existing accounts with `gm_level >= 3` should be audited before deploying this feature.

## Common Error Codes

- `MISSING_PARAMETER`: A required parameter is missing from the request
- `INVALID_PARAMETER`: A parameter has an invalid value
- `NOT_PENDING`: There is no pending shutdown to cancel
- `SHUTTING_DOWN`: The realm's shutdown is already due; it can no longer be scheduled or cancelled
- `UNAVAILABLE`: The realm did not answer in time
- `WORLD_NAME_ALREADY_IN_USE`: The world name provided already exists
- `INTERNAL_SERVER_ERROR`: An unexpected server error occurred

## System Architecture Context

The Realm Server is part of the MMO's distributed architecture where:

1. **Login Server** handles account authentication
2. **Realm Server** manages character data, realm status, and hands players over to the world servers (or forwards their packets to nodes without a public address)
3. **World Server** connects to the realm server to host actual gameplay and map instances

This API allows administrators to monitor and control the realm server, which serves as a central hub for player characters and world server communication within the MMO infrastructure.

## Implementation Notes

- All API endpoints validate required parameters and respond with appropriate error messages
- The endpoints ask the services of the realm by messages, see [realm-services.md](realm-services.md#the-rest-api)
- World node creation includes secure SRP6 authentication credential generation