# What one realm process carries

Measured on 2026-12-23 with [tools/realm_load](../tools/realm_load/README.md), as the first step of
[several realm processes behind one realm](superpowers/specs/2026-12-23-realm-workers-design.md).

**One realm process carries 10,000 simultaneous players at about 40 % of a core of its main thread, 5,000 at 16 %, 12,000 at about 50 %.** Before the first
step no run with 5,000 was valid. A hub with workers carries more: [the hub alone took 100,000 players](#the-hub-with-100000-players)
in a load test. With every character saved once a minute, the database is the next limit: see [Database](#database).

## What was measured

- Machine: Intel Core i9-13900K (32 threads), 64 GB, Windows 11. Realm, login server, MySQL 8.0.33 and the tool share it, servers and
  database on an SSD. Release build. The log is written line by line, as in production.
- 4 played world nodes with 60 s of measurement after everybody is in the world, coming in at 150 logins per second.
- What a player does: a save per minute, a health and position report to the group every 3 s, a whisper every 2 min, a group message
  every minute, a channel message and a change of the map every 10 min, a relogin every 30 min. 60 % are in groups of five. These are
  estimates, not recorded play.
- Not included: movement, combat and everything else that players connected directly to the world nodes do not send through the realm.
  Players that are proxied through the realm cost much more.
- The clients have a session key already. The login server only confirms it, so the password login is measured [on its own](#login-server).

A run is valid if every client stayed in the world and the tool kept its own schedule.

## Results

"Before" is commit 8707080eb. "Indexes" finds players by id, name and account through indexes. "Places" also keeps lists of who has a
place in which shard and on which node. "Channels" also sends whispers and channels through messages
([the realm's services](realm-services.md)), divides channels into rooms of 2,000 and sends all texts of a room to a client at once. The
played clients have neither friends nor a guild, so the last row only shows that logins and everything else did not get more expensive. Main thread is its share of one core: the realm does its work on one thread and is full at 100 %.
The delays are what 99 % of the whispers and saves stay below.

| Players | Version | Valid | Main thread | Whisper | Save | Memory |
|---|---|---|---|---|---|---|
| 250 | before | yes | 1.0 % | 1 ms | 13 ms | 37 MB |
| 250 | indexes | yes | 0.6 % | 1 ms | 11 ms | 27 MB |
| 500 | before | yes | 1.6 % | 1 ms | 10 ms | 28 MB |
| 500 | indexes | yes | 1.5 % | 1 ms | 11 ms | 28 MB |
| 1,000 | before | yes | 4.6 % | 14 ms | 20 ms | 65 MB |
| 1,000 | indexes | yes | 3.7 % | 8 ms | 22 ms | 57 MB |
| 2,000 | before | yes | 14.3 % | 70 ms | 94 ms | 103 MB |
| 2,000 | indexes | yes | 8.2 % | 37 ms | 47 ms | 105 MB |
| 5,000 | before | **no**, 4,055 got in | | | | |
| 5,000 | before, 40 logins/s | **no**, 4,682 got in | | | | |
| 5,000 | indexes, three runs | yes | 23.5 / 37.5 / 22.7 % | 119 / 127 / 124 ms | 155 / 175 / 158 ms | 224 MB |
| 5,000 | indexes, buffered log | yes | 38.4 % | 126 ms | 175 ms | 225 MB |
| 5,000 | places | yes | 21.7 % | 120 ms | 159 ms | 224 MB |
| 7,000 | indexes | yes | 35.2 % | 187 ms | 240 ms | 305 MB |
| 10,000 | before | **no**, 4,462 got in | | | | |
| 10,000 | indexes | **no** | 98.4 % | 63 s | lost | 405 MB |
| 10,000 | places, two runs | yes | 51.6 / 51.9 % | 300 / 313 ms | 391 / 448 ms | 433 MB |
| 5,000 | channels | yes | 18.2 % | 80 ms | 79 ms | 236 MB |
| 10,000 | channels, three runs | yes | 41.7 / 43.5 % (first run not kept) | 168 / 163 / 167 ms | 193 / 204 / 200 ms | 427 MB |
| 10,000 | friends and guilds as services | yes | 43.3 % | 153 ms | 183 ms | 437 MB |
| 10,000 | the same on 2026-12-24, two runs | yes | 45.7 / 44.7 % | 174 / 170 ms | 219 / 227 ms | 447 / 436 MB |
| 10,000 | groups as a service, three runs | yes | 42.4 / 43.0 / 41.3 % | 155 / 157 / 155 ms | 177 / 173 / 173 ms | 444 MB |
| 10,000 | accounts and characters from the Directory, see below | yes | 44.7 % | | 184 ms | 447 MB |
| 10,000 | the same on a quiet machine, two runs | yes | 40.7 / 41.2 % | 156 / 161 ms | 187 / 185 ms | 448 MB |
| 10,000 | placement as a service, three runs | yes | 37.4 / 36.6 / 37.2 % | 157 / 156 / 157 ms | 163 / 167 / 173 ms | 452 MB |
| 10,000 | the same later, two runs | yes | 38.0 / 37.6 % | 168 / 158 ms | 181 / 163 ms | 452 MB |
| 10,000 | operations as a service, three runs | yes | 36.6 / 37.5 / 39.8 % | 161 / 155 / 162 ms | 175 / 175 / 188 ms | 452 MB |
| 5,000 | the same | yes | 15.9 % | 74 ms | 76 ms | 238 MB |
| 12,000 | the same | yes | 68.1 % | 460 ms | 1,016 ms | 536 MB |
| 12,000 | the same, three undisturbed runs on another day | yes | 49.7 / 50.4 / 52.6 % | - | 242 / 225 / 230 ms | - |

The three equal runs with 5,000 players differ by more than half, so a difference of ten points between two single runs means nothing.

Group messages take the way over the message bus now, also to players of the same process, and that does not show. While all groups were
written to the database in one order, one of three runs was not valid: the 6,000 members joining at once held up the saves of
characters for up to 14 seconds. Every group is written on its own since.

"Accounts and characters from the Directory" was measured while other programs compiled and tested on the same machine. Eleven runs, alternating
with the state before in most of them, spread from 44 to 94 %, and some of both states were not valid. The row is the least disturbed run; the least
disturbed one of the state before had 46.1 % and 206 ms, and logins (99 %) took 281 ms after and 314 ms before. So no difference shows, but one below the
noise would not have been seen.

The rows after it alternated on a quiet machine. Logins (99 %) took 324 / 302 ms before and 236 / 263 / 279 ms with placement as a service.
From these rows on, the tool begins to measure 15 seconds after the first invitation to a group, however fast the groups are complete. The
realm writes them to the database after that, and the saves of characters wait: with 1,200 groups founded within three seconds, single
saves took up to two seconds.

Buffering the log brought nothing measurable on an SSD.

With 12,000 players the result depends on what else the machine does. Five more runs, during which other programs compiled, took 68 to 79 %
of the main thread, and three of them were not valid. The first run (68.1 %) had no visible disturbance and stays
unexplained. Whether a map may have 64 or 128 shards (`-ShardsPerMap`) makes no difference: 52.6 % belongs to 128, the other two to 64.

15,000 clients could not be measured: 12,800 got in. That is exactly what the 64 shards of the test take with 200 players each. Windows is
a second limit close to it, it gives out about 13,900 connections to its own address, also to a small script without any realm.

## Several processes

Measured on 2026-12-25 with `-Workers 2`, 10,000 players and the same settings, two runs each, right after two runs of the same build in one process. Hub,
workers, nodes, login server and database shared the machine. The members of a group are on different workers.

| | One process | Hub | Each of two workers |
|---|---|---|---|
| Main thread | 40.4 / 38.8 % | 11.9 / 11.4 % | 15.6 to 16.0 % |
| Memory | 455 / 454 MB | 50 MB | 228 MB |
| Saves (99 %) | 183 / 209 ms | | 83 / 81 ms |
| Whispers (99 %) | 168 / 163 ms | | 73 / 71 ms |
| Logins (99 %) | 316 / 293 ms | | 143 / 116 ms |

Together they need little more processor time than one process, and none of them is near a limit. What the hub does grows with all players of the realm, so
it is the next limit: at 12 % per 10,000 players a hub would be full somewhere around 80,000, if it grew evenly. It does not yet: whenever a player changes the map
or logs out, placement looks through all groups of the realm (`ShardService::GatherGroups`). At 10,000 players one such pass takes about 5 ms, and with 16 changes of the
map per second that is more than half of what the hub does. Both the groups and the changes grow with the players, so this part grows with their square. The last step of the design
removed this, see [the hub with 100,000 players](#the-hub-with-100000-players).

### With session numbers and confirmed saves

Every save checks the session number of its character and is confirmed to the node since step 4a ([when a worker is lost](realm-services.md#when-a-worker-is-lost)).
That costs nothing measurable. On a quiet machine one process with 10,000 players had 40.7 % of the main thread, saves (99 %) of 185 ms and logins of 281 ms;
the hub had 11.5 % and each worker about 18 %, with saves of 86 ms and logins of 131 ms. While other programs were running it was 43.7 and 48.6 %, saves up to
339 ms and logins up to 555 ms. The version before, on the same day, had 46.9 and 43.2 %. Its delays were much longer, but it ran from a hard disk and the new one from an SSD, so they say nothing about the change.

**A worker with 5,000 players is killed** (`-Workers 2 -KillWorkerAfter 20`), one run each:

| | First | Now |
|---|---|---|
| Last kept character written after | 27 s | 14 s |
| Hub, main thread in the 15 seconds after it | 66 % | 9 % |
| Logins (99 %) at the other worker | 13.8 s | 0.5 s |
| Whispers (99 %) at the other worker | 4.5 s | 0.2 s |

At first the hub stood still for 12 seconds: it looked through all groups of the realm again for every single character that was gone. Now all of them leave
before it does that once. The first 5 of the 14 seconds are the time the hub waits for the worker to come back.

### With places held before a change of the map

Since step 4b a character has a place on the next map before it leaves the old one ([changing the map](realm-services.md#changing-the-map)). Measured on
2026-12-26 on a quiet machine, alternating with the version before from the same SSD, 10,000 players, two runs each:

| Main thread | Before | At first | Now |
|---|---|---|---|
| One process | 40.4 / 39.8 % | 45.0 / 44.7 % | 37.9 / 38.9 % |
| Hub | 10.4 / 10.6 % | 17.8 / 18.0 % | 11.3 / 10.9 % |
| Each of two workers | 15.4 to 16.4 % | 17.4 to 17.7 % | 15.7 to 16.7 % |

At first every held place made placement look through all groups once more. Now only one that sets another place free does. Saves (99 %) take 172 / 169 ms in one
process and 81 / 81 ms with workers, before it was 201 / 173 ms and 86 / 86 ms.

**The hub is killed and stays away** (`-Workers 2 -KillHubAfter 20`): the two workers go on with 12 % of their main threads. In the 40 seconds after it no save was
lost, 99 % took 66 ms or less, and the logs of the workers did not grow noticeably. Only the 91 players who logged out and in again in that time did not get back,
which is why such a run does not count.

### With a hub that returns

Since step 4c a new hub takes over the workers, the nodes and everybody who plays ([when the hub returns](realm-services.md#when-the-hub-returns)).

**The hub is killed and started again at once** (`-Workers 2 -KillHubAfter 20 -RestartHub`), 10,000 players, one run on 2026-12-26 on a quiet machine:

| | |
|---|---|
| Services open again after | about 1 s |
| Clients lost, saves lost | none, none |
| Saves (99 %) | 92 ms |
| Logins (99 %) | 1.1 s, they waited for the hub |
| Whispers without an answer | 68 of about 5,000 |

The whispers were on their way when the hub died, nobody sends them again. The load tool expects an answer to each, so it calls such a run not valid.
The simulated nodes do not move anybody between shards. How the real servers get on is what the E2E scenario `hub_returns` checks.

Without a loss, alternating with the version before from the same disk on the same day. Two more runs of the version before were disturbed by other programs and are left out:

| Main thread | Before | Now |
|---|---|---|
| One process | 39.9 % | 40.6 % |
| Hub | 12.1 % | 11.7 / 11.7 / 12.0 % |
| Each of two workers | 15.1 % | 16.6 to 17.3 % |

The measurement of step 4b had 15.7 to 16.7 % for the same version before, so a worker may need up to two points more, or nothing. Saves (99 %) take 84 to 86 ms
with workers, before it was 82 ms.

## The hub with 100,000 players

Measured on 2026-12-29, the last step of the design. One machine cannot run 100,000 clients, 20 workers and 40 world nodes. So the load tool plays the workers and the nodes
themselves (`-PlayedWorkers 20 -Nodes 40`) and sends the hub the messages that real ones would send, over the real links; only the hub, the login server and the
database are real. Players are in groups, guilds and friend lists, and everybody logs in again every ten minutes. The values are from the main thread of the hub.
Those of this version were measured on a quiet machine, and every run was valid. While the version before was measured, other programs took two to five cores; under the same conditions
this version had 4.2 % with 10,000 and 5.7 % with 20,000 players.

| Players | Before this step | Now | Slowest kind of answer (99 %) | Memory |
|---|---|---|---|---|
| 10,000 | 23.1 % | 2.7 % | 6 ms | 82 MB |
| 20,000 | 91.8 %, answers after seconds | 4.3 % | 5 ms | 133 MB |
| 50,000 | not valid | 11.9 % | 14 ms | 286 MB |
| 100,000 on 2 maps | not measured | 23.2 % | 28 ms | 566 MB |
| 100,000 on 20 maps | not measured | 20.5 % | 26 ms | 568 MB |

**One hub carries 100,000 players at about a quarter of a core.** The target was half a core and 50 ms. The load grows evenly with the players now. What was in the
way was placement: it looked at all groups of the realm whenever somebody moved. It knows the groups concerned now, and counts the players of a shard as they come and go.

Where the time goes at 100,000 players, as a share of the busy time: 54 % sending to the links, 14 % placement, 12 % announcements of guilds, 9 % friends. The rest is spread. If a hub ever
gets too small, sending several messages in one packet is the first thing to try.

**What happens when something fails at this size:**

| | |
|---|---|
| A worker with 5,000 players is lost | Nobody else is lost, 3 requests that were on their way get no answer, the longest answer takes about 0.8 s |
| The hub is killed and started again | Its services are open again after 2 to 9.5 s, in three runs. Requests asked in the meantime get no answer |
| A world node with 2,500 players is retired | The request is answered after 0.7 s. At first it held up the hub for 3.2 s |

The played workers do not show what a real worker does. For comparison, 10,000 clients on real processes, alternating with the version before on the same day, one run each:

| Main thread | Before | Now |
|---|---|---|
| Hub | 15.0 % | 1.1 % |
| Each of two workers | 22.4 / 22.9 % | 20.2 / 19.9 % |
| One process | 64.3 % | 45.3 % |

The values of both versions are higher on this day than in the measurements above, which had 16 to 17 % for a worker and 40 % for one process. So the aim for this comparison, 18 % and 42 %, was
missed, although the change itself made both faster. Why the day was slower is not known.

## What the messages cost

Step 2 of the design moved everything that players share behind the message bus: channels, friends, guilds, groups, accounts, characters,
shards and operations. With 10,000 players, before ("places") and after ("operations as a service"):

| | Before | After |
|---|---|---|
| Main thread | 51.6 / 51.9 % | 36.6 / 37.5 / 39.8 % |
| Whispers (99 %) | 300 / 313 ms | 161 / 155 / 162 ms |
| Saves (99 %) | 391 / 448 ms | 175 / 175 / 188 ms |
| Memory | 433 MB | 452 MB |

The messages themselves cost less than the measurement can show. Most of the gain is from the rooms of the channels, some from counting only
the group that changed. All of this is one process; for messages between processes see [above](#several-processes).

## Where the time goes

Samples of the main thread, share of its busy time:

- **10,000 players, indexes:** 99 % in `ShardService::GatherGroups`. Every member who joined a group made the realm count the players of
  all shards again for every member of every group. This is what "places" removed.
- **10,000 players, places** (busy half of the time): about 40 % sending to sockets, one system call per packet. About 25 % is
  the distribution of channel messages (then `ChannelMgr::Flush`), mostly sending as well, and about 25 % `ShardService::GatherGroups`. These overlap.

- **10,000 players, operations as a service:** about 50 % sending to sockets, about 22 % `ShardService::ServeQueue`, nearly all of it
  `GatherGroup`, and about 5 % writing the log. The sampler slowed the realm down so much that this run was not valid, so these are only shares.

What still grows faster than the number of players, as input for the next steps:

- Channel messages went to every member, and everybody is in the default channels: twice the players were four times the packets. Rooms
  end this growth, because nobody reads more than 1,999 others. "Channels" shows it: about ten points less of the main thread with 10,000
  players, and half the delay for the slowest whispers and saves. The main thread was not sampled again.
- `ShardService::GatherGroups` looked at every member of every group whenever anybody left a shard, as soon as one map had more than
  one, until [the last step](#the-hub-with-100000-players). A change of a group looks at that group only since placement is a service. Before, forming 1,200 groups at once kept the main thread
  busy for 12 seconds, and a little more made invitations run into their time limit; now it takes three.
- From 10,000 to 12,000 players the main thread goes from about 38 to 50 %, a little faster than the number of players. There is no edge
  at 10,000. But from about half a core on there is little reserve: what takes processor time from the realm shows at once in the saves.

## Database

The realm writes with four connections. MySQL ran with its defaults: every commit is flushed to the disk, 128 MB of buffer.

| Saves asked for | Connections | Saves done | Valid |
|---|---|---|---|
| 167 per second (10,000 players, once a minute) | 4 | all, 99 % within 450 ms | yes |
| 1,640 per second (10,000 players, every 6 s) | 4 | about 480 per second, the queue grew to 47 s | **no** |
| 1,650 per second (10,000 players, every 6 s) | 16 | about 1,240 per second, the queue grew to 20 s | **no** |

Since step 4a a save is one transaction instead of four. Under the same overload the database did about as many saves as before (27,500 and 31,700 in a whole run,
before 29,200), so that did not help. None of these runs counts formally: under that load about 280 of the 10,000 clients lost their connection. The nodes keep only the newest state now, so the realm falls behind but the saves do not pile up at the nodes.

### What 100,000 players need

100,000 players that are saved once a minute are about 1,700 saves per second. Measured on 2026-12-29 with a hub and two workers, and 10,000 players that are saved every 6 seconds, 1,665
per second, for 60 seconds. The connections are those of both workers together. All runs are on the same NVMe disk, one run each if nothing else is said.

| MySQL | Connections | Saves confirmed per second | Median | 99 % |
|---|---|---|---|---|
| Defaults, the installed server | 8 | 480 | 24 s | 47 s |
| | 32 | 1,350 | 3.1 s | 15 s |
| | 64 | 1,630 | 0.06 s | 5.6 s |
| Defaults, a server of its own | 64 | 1,530 | 3.8 s | 9.2 s |
| 8 GB of buffer | 64 | 1,190 | 11 s | 22 s |
| 8 GB of buffer | 128 | 1,630 | 2.9 s | 6.4 s |
| **8 GB of buffer, no binary log** (`--skip-log-bin`) | 64 | **all, 1,665** | 0.18 s | 0.7 s |
| 8 GB of buffer, both logs written to the disk once a second, two runs | 64 | all, 1,665 | 0.16 s | 0.6 s |
| 128 MB of buffer, the same | 64 | all, 1,665 | 0.24 s | 1.7 s |

None of these runs counts formally. In the upper six the saves came too late. In the last three no save was lost, but the tool itself was 104 to 187 ms behind its schedule, and it
allows 100. So their delays are rather too long than too short.

**The database is enough for 100,000 players, if it does not have to write its binary log to the disk with every commit.** With its default settings, 79 to 84 % of the time of all
statements is the commit, which waits for the disk. More buffer does not help, since these saves fit into 128 MB.

- **Without the binary log** every confirmed save is still safe. What is lost is replication, and restoring a backup up to a certain minute.
- **Once a second** is `innodb_flush_log_at_trx_commit = 2` with `sync_binlog = 0`. If the machine crashes, up to about a second of saves is gone. The first setting alone brings
  nothing, because the binary log is still written every time.
- **The disk decides most.** The same runs on an older SATA SSD did 360 to 600 saves per second, and 940 with both logs once a second.

The tables had 10,000 characters, a server with years of play has many more. The disk of the server has to be measured before anybody relies on these numbers.

A save can write less, which would help more than another database: it is two transactions, one for the character and one for its inventory, and it deletes and
writes all spells and items again even if none has changed.

## Login server

Measured on 2026-12-29: complete logins with a password, 2,000 accounts, 60 seconds each. Everybody leaves as soon as the list of realms has arrived.

| Logins per second | Valid | 99 % | Each of its two threads |
|---|---|---|---|
| 50 | yes | 21 ms | 1 % |
| 170 | yes | 21 ms | 5 % |
| 500 | yes | 37 ms | 16 % |
| 1,000 | **no**, about 700 were done | 4.0 s | 40 % |
| 1,000 with 32 connections to the database | **no**, about 830 were done | 2.7 s | 38 % |

100,000 players who log in every ten minutes are 170 per second, so there is room for three times that. Beyond it the login server waits for the database, which writes two rows
for each login. If all 100,000 come back at once, 500 per second take a bit more than three minutes.

The first runs found an old bug: one account name in 256 could never log in, whatever its password. It is fixed.

## The assumptions of the design

| Assumption | Result |
|---|---|
| A worker carries 5,000 players at no more than half a core | holds, with room: 5,000 take 16 %, 10,000 about 40 % |
| 100,000 players on 20 workers | holds for the work of the clients and for the hub: [23 % of its main thread](#the-hub-with-100000-players). Not run with 100,000 real clients |
| Hub: 170 logins per second | holds, measured with played workers |
| Database: about 1,700 saves per second | holds with 64 connections and [without the binary log](#what-100000-players-need), not with the defaults of MySQL |
| Password logins of the login server | [500 per second](#login-server), three times what is needed |
