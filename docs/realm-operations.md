# Running a realm of several processes

For whoever operates a realm that should carry more players than one process can. How it works inside is in [realm-services.md](realm-services.md), shards and
world nodes are in [world-shards.md](world-shards.md), all measurements in [realm-load.md](realm-load.md), the REST API in [realm_server_api.md](realm_server_api.md).

## One process or several?

**One process is right for up to 5,000 players**, and it is what production runs. There is nothing to set up, and the nightly deployment knows it.

| | One process (`all`) | Hub and workers |
|---|---|---|
| Players | up to 10,000 measured, with little reserve from 5,000 on | 5,000 per worker |
| The process crashes | everybody is disconnected, up to a minute of play is lost | a worker: only its players, nothing is lost. The hub: nobody |
| Update of the realm without the players noticing | no | the hub: yes, as long as the protocol stays the same. A worker: after its players have left |
| To set up | nothing | a login, a public port and a container per worker |

So there are two reasons for several processes: more than about 5,000 players at the same time, or that a crash should not disconnect everybody.

- The **hub** knows who is online and decides about guilds, groups, channels, shards and the login queue. There is exactly one. It has no players.
- A **worker** holds the connections of players and loads and saves their characters. There can be any number.
- **World nodes** run the maps. They connect to the hub as they do to a realm in one process, and find the workers on their own.

## How much is needed

Main thread is the share of one core: hub and workers do their work on one thread each, so more cores do not make a single one faster. Numbers marked with
\* are calculated from the measurements in [realm-load.md](realm-load.md), all others are measured on a desktop processor from 2022.

| Players | Realm processes | Hub, main thread | Worker, main thread | Memory of the realm, all processes | Saves per second |
|---|---|---|---|---|---|
| 1,000 | one | | 4 % | 60 MB | 17 |
| 5,000 | one | | 16 % | 240 MB | 83 |
| 10,000 | one, or a hub and 2 workers | 1 % | 40 to 45 % in one process, 17 to 20 % each with two workers | 450 MB, or 510 MB | 167 |
| 50,000 | a hub and 10 workers | 12 % | 17 to 20 % \* | 290 MB for the hub | 830 \* |
| 100,000 | a hub and 20 workers | 23 % | 17 to 20 % \* | 570 MB for the hub | 1,700 \* |

- **World nodes:** players divided by `WORLD_MAX_PLAYERS`, and one more, so that a node can fail or be retired. How many players a node carries is not
  measured; 400 is an estimate. `bot_swarm` can measure it.
- **Cores:** one per process. The hub should have the fastest one.
- **Connections to the database:** every process of the realm opens `MYSQL_POOL_SIZE` of them, 4 by default. A hub and 20 workers have 84, and MySQL allows 151
  unless `max_connections` says otherwise. World nodes have none.
- **The database** is a limit before the hub is. With the defaults of MySQL and four connections per process it does about 500 saves per second. For 100,000 players it needs about 64
  connections in all workers together and must not write its binary log to the disk with every commit: turn the log off (`--skip-log-bin`) if you neither replicate nor restore to a certain
  minute from it. It needs a fast disk. See [what 100,000 players need](realm-load.md#what-100000-players-need).
- **The login server:** one is enough. It did 500 logins per second, 100,000 players need about 170.

## From one process to a hub and workers

The realm is offline while it changes over. Its data stays as it is.

1. Create a login for every worker while the realm still runs. Every worker needs its own.

   ```bash
   curl -u mmo-dev:PASSWORD -d "id=WORKER001" -d "password=SECRET" http://127.0.0.1:8092/create-worker
   ```

2. Calculate the hash for the configuration: SHA1 of name and password in capital letters.

   ```bash
   printf '%s' 'WORKER001:SECRET' | tr a-z A-Z | sha1sum
   ```

3. Take the example [`deploy/compose.workers.yml`](../deploy/compose.workers.yml), which adds two workers to `compose.yml` and makes the realm server the hub. Put in the same
   placeholders as in `compose.yml`, and set `WORKER_CLIENT_ADDRESS`, `WORKER_01_PASSWORD_HASH` and `WORKER_02_PASSWORD_HASH`. It needs Docker Compose 2.24.4. For Portainer,
   which takes only one file, print the complete one:

   ```bash
   docker compose -f compose.yml -f deploy/compose.workers.yml config
   ```

4. Open the port of every worker in the firewall. Workers on the same host need different ones.
5. Shut down the realm (`POST /shutdown`) and start the new stack. The order does not matter.
6. `GET /workers` has to show every worker as `active`, `GET /nodes` every node. Only then players see the realm. Log in from outside the network.
7. Add the workers to `WAIT_SERVICES` of the deployer, see [deployment.md](deployment.md). `REALMS` stays, it means the hub.

**Back to one process:** shut down the realm and start the stack without the second file. Nothing has to be changed in the database.

## Ports

| Port | Of | For | Public |
|---|---|---|---|
| 8130 | worker, or the realm in one process | players | **yes** |
| 8140 | world node with `NODE_PUBLIC_ADDRESS` | players | **yes** |
| 3724 | login server | players | **yes** |
| 6280 | hub | workers and nodes | **never** |
| 6280 | worker | nodes and other workers | **never** |
| 8092 | hub | REST API | **never** |
| 6279 | login server | hub | only if realms run elsewhere, and only for their addresses |
| 3306 | database | login server, hub and workers | **never** |

Whoever reaches 6280 can try to log in as a node, and its packets are neither encrypted nor meant for strangers. If workers and nodes are on several machines, connect
these by a private network. `WORKER_INTERNAL_ADDRESS` tells nodes and workers where to reach a worker if that is not the address that the hub sees.

## Daily work

**Add a worker:** steps 1, 2 and 4 from above, a service for it in the second file like the two that are there, then start only that one:

```bash
docker compose -f compose.yml -f deploy/compose.workers.yml up -d --no-deps realm_worker_03
```

`--no-deps` matters whenever something is started while the realm runs: without it the data service runs again and empties the folder that the running servers read from.
Nothing else has to restart. New players go to the worker with the most room; nobody is moved.

**Take a worker out:**

```bash
curl -u mmo-dev:PASSWORD -d "worker=2" http://127.0.0.1:8092/worker/drain    # the id from GET /workers
curl -u mmo-dev:PASSWORD http://127.0.0.1:8092/workers                       # until players is 0
docker compose -f compose.yml -f deploy/compose.workers.yml stop realm_worker_02
```

Players stay until they log out, which can take hours. Stopping it earlier is safe: whoever is left is saved and gets back to the login screen. `POST /worker/keep` takes the order back.

**Update everything:** `POST /shutdown` with a delay, then start the new version. The nightly deployment does it this way. It is the only way if the auth protocol has changed
([protocol_versions.md](protocol_versions.md)), because the processes refuse others with another version.

**Restart only the hub**, for a new version with the same protocol or after a change of its configuration:

```bash
docker compose -f compose.yml -f deploy/compose.workers.yml up -d --no-deps realm_server_01
```

Players go on playing. For a few seconds they cannot log in, whisper or change groups. `--no-deps` matters here as well. There must never be two hubs; Compose stops the old one first. A hub that comes back has forgotten that a worker is
being drained or a node retired. Order it again.

## What to watch

| What | Where | Act when | What helps |
|---|---|---|---|
| Players per worker | `GET /workers`: `players`, `maxPlayers` | all workers above 80 % | another worker |
| State of the workers | `GET /workers`: `state` | `away` for longer than a minute | the log of the worker, the network to the hub |
| Players per node, hosted maps | `GET /nodes` | the nodes of a map above 80 % | another node, see [world-shards.md](world-shards.md#adding-a-node-to-the-pool) |
| Login queues | `GET /shards` | somebody waits for minutes | another node, or more shards per map |
| Main thread of a worker | processor time of the busiest thread (`top -H`) | 50 % for minutes | another worker. Players are only spread anew as they log in |
| Main thread of the hub | the same | 50 % for minutes | nothing at once: there is only one. A faster core, and see [what comes after](realm-load.md#the-assumptions-of-the-design) |
| How long saves wait | log of the nodes and the database (`SHOW PROCESSLIST`) | saves take longer than a second | first `MYSQL_POOL_SIZE`, then [the binary log of MySQL](realm-load.md#what-100000-players-need) and a faster disk |

Beyond half a core there is little reserve: a map that opens or a guild that logs in at once shows immediately as delay.

## When something fails

| What fails | What players notice | What happens by itself | What to do |
|---|---|---|---|
| A worker | its players are back at the login screen and can log in again. Nothing is lost | the nodes keep what was not saved, another worker writes it. The container starts again after a crash | nothing. If it stays away, start another one with `--no-deps`, see [daily work](#daily-work) |
| The last worker | nobody can log in, the realm is not in the list | nodes keep what is not saved | start a worker with `--no-deps` |
| The hub, briefly | whispers, channels, groups and guilds do not work, logins wait. Everything else goes on | a new hub takes everybody over, in about a second with 10,000 players and up to ten with 100,000 | nothing. If it does not start again on its own, start it |
| The hub, for longer | the same, and nobody changes to another map | the players stay in the world and are saved | start it. Do not restart workers or nodes meanwhile: their players could not get back in |
| A world node | its players are back at the character selection and lose up to a minute | the others take over its maps, if they host them | nothing, if every map has two nodes |
| A worker and a node together | as for both. The inventory may be a minute old | | nothing |
| The database | logins fail. Whoever logs out loses what happened since the last save | whoever stays in the world is saved with the next regular save, once a minute | bring it back, and shut nothing down before: until then only the nodes know the current state |
| The login server | nobody can log in. Whoever plays goes on | the hub connects again on its own | start it |
| The network between two machines | as if the smaller part had failed, after up to 45 seconds | the hub gives up what it cannot reach | if a worker was cut off, its players log in again elsewhere. It cannot overwrite their saves |
