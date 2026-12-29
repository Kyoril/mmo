# Realm load test

Answers one question: how many players does one realm server carry, and what does it spend its time on?

`run.ps1` starts a login server and a realm server of its own and plays everything around them with one program, `realm_load`:
the world nodes and the clients. No world is simulated, so the realm is the only thing under load. The realm is the real
program with a real database.

```powershell
$env:MMO_E2E_MYSQL_PASSWORD = "<mysql password>"
cmake --build build --config Release -t login_server realm_server realm_load
powershell -File tools/realm_load/run.ps1 -Clients 1000
```

`realm_load` is built together with the bots (`MMO_BUILD_BOTS`).

| Parameter | Default | Meaning |
|---|---|---|
| `-Clients` | 1000 | Players in the world at the same time |
| `-Nodes` | 4 | Played world nodes |
| `-Seconds` | 60 | Length of the measurement, after everybody is in the world |
| `-Workers` | 0 | Makes the realm a hub and this many workers. Neighbouring clients, who form groups, are on different workers |
| `-PlayedWorkers` | 0 | Makes the realm a hub alone; `realm_load` plays this many workers and all nodes, see below |
| `-Maps` | 2 | With `-PlayedWorkers`: how many maps the players are on. With 2 everybody begins on the first one, otherwise the groups spread |
| `-GuildPercent`, `-GuildSize`, `-Friends` | 50, 100, 10 | With `-PlayedWorkers`: the share of players in a guild, its members, and the friends of everybody (at most 10) |
| `-KillWorkerAfter` | 0 | With `-Workers`: kills the last worker that many seconds into the measurement. Its clients stay outside, so the run does not count (exit code 2). `hubBusiestThreadPercentAfterKill` is the hub in the 15 seconds after it, and the logs of the hub and the other worker name every character whose kept state is written |
| `-KillHubAfter` | 0 | With `-Workers` or `-PlayedWorkers`: kills the hub that many seconds into the measurement. The numbers of the workers are those from then on. Whoever logs out does not get back, so the run does not count (exit code 2) |
| `-RestartHub` | off | With `-KillHubAfter`: starts another hub at once, whose log `realm-restarted.out.log` says when the services are open. Everybody can play on. Whispers that were on their way are lost, so the run usually does not count |
| `-LoginsPerSecond` | 50 | How fast the clients come in |
| `-PasswordLogins` | 0 | Measures only the login server, see below |
| `-PoolSize` | 4 | Connections to the database, for login and realm server |
| `-MysqlPort` | the installed server | Uses the MySQL server that `mysql_instance.ps1` has started on this port |
| `-ShardsPerMap` | 64, or `-Clients` / 100 if that is more | Shards a map may have. A shard takes 200 players at most and attracts them up to 150 |
| `-BufferedLog` | off | Buffers the servers' log files. They write line by line in production, and that has a price |
| `-RealmExe` | the built one | Another realm server, to compare two builds |
| `-KeepStack` | off | Leaves the servers running, for a profiler |
| `-ToolArguments` | | Text passed on to `realm_load`, for example `"--whisper-seconds 10"`; its options are in `src/realm_load/load_options.h` |

## A hub alone

A client that is played by one program costs that program more than it costs the hub, so a run with clients and workers ends at about
10,000 players on one machine. For the hub itself only the messages of the workers matter:

```powershell
powershell -File tools/realm_load/run.ps1 -Clients 50000 -PlayedWorkers 20 -Nodes 20 -LoginsPerSecond 170
```

The played workers log in at the hub over its real protocol and ask the services what a real worker asks for its players, in the same
order (`src/realm_load/hub_worker.cpp`). What workers send each other or to nodes is left out: saves, group chat, whispers after the
recipient is found, positions. `--relog-seconds` and `--map-change-seconds` in `-ToolArguments` decide how much the hub has to do.
Groups, guilds and friends come from `social.sql`.

`requestMs` in the report is how long the hub took to answer each kind of request, `loginRequestMs` the same while everybody came in.
Such a run counts only if every request was answered, 99 % of the actions began within 50 ms, and the tool used less than 80 % of a
core.

`-ToolArguments "--lose-worker-after 10"` lets the last played worker disappear ten seconds into the measurement, with all its
players. They do not count as lost; what counts is how long the others wait meanwhile.

## The login server alone

```powershell
powershell -File tools/realm_load/run.ps1 -PasswordLogins 170 -Clients 2000
```

Creates `-Clients` accounts and logs in with their passwords, that many times per second, whether the login server keeps up or not.
Everybody leaves as soon as the list of realms has arrived. `loginMs` is the time from the moment a login was due until then.

## Another MySQL server

What the database manages depends on its settings, and those of the installed server stay as they are. `mysql_instance.ps1` starts a
second one from the same installation, with data of its own in `artifacts/realm-load/mysql`, reachable from this machine only:

```powershell
powershell -File tools/realm_load/mysql_instance.ps1 -FlushLogAtCommit 2 -BufferPoolMB 8192
powershell -File tools/realm_load/run.ps1 -Clients 10000 -MysqlPort 23306 -PoolSize 16
powershell -File tools/realm_load/mysql_instance.ps1 -Stop
```

Starting it again changes the settings and keeps the data. `-Stop -Remove` deletes the data as well. `-Arguments "--skip-log-bin"` passes on any other option of MySQL.

The disk decides more than the settings do. To compare with the installed server, put the data on the same disk with `-Folder <path>`, an empty folder or a new one, and
give the same path to `-Stop`.

`-PoolSize` is for each process of the realm. With `-Workers 2` there are three, and the installed server allows 151 connections in all.

## Results

In `artifacts/realm-load/`: `<name>.json` with the counts and the delays the clients saw, `<name>-usage.json` with the processor
time of the realm, `<name>.log` with the output of the tool. `realmBusiestThreadPercent` is the number that matters: the realm does
its work on one thread, so it is full at 100, however many cores the machine has. With `-Workers` the `realm` values are those of the hub,
and every worker has its own.

The exit code is 0 if the run counts, 2 if it does not (the tool could not keep its own schedule, or players were missing), and 1
if something failed.

The results so far are in [docs/realm-load.md](../../docs/realm-load.md).

## Rules for a number worth writing down

- Release build, nothing else running on the machine. Tool, realm and database share it.
- Look at `toolCpuPercentOfOneCore` too. A tool close to 100 measures itself.
- Compare runs of the same day on the same machine only.

The databases `mmo_login_load` and `mmo_realm_load` are deleted and made anew by every run. Accounts, passwords and session keys in
here are made up and only work there.
