# Merging shards and retiring world nodes

Date: 2026-12-22. Project 4 of [World shards: one realm, many world nodes](2026-12-21-world-shards-design.md).
Status: approved by the user on 2026-12-22.

Decisions made by the user are marked **(user)**, decisions made while writing are marked **(call)**.

## Why

Shards open when it gets crowded and only close when nobody is left in them. In the evening three full shards remain as three
half-empty ones, so players meet fewer people than there are. And a world node can only be stopped by throwing out everybody
on it. This project lets the realm empty a shard or a node in an orderly way, and limits what a crash costs.

## Goals

- Half-empty shards of a map are merged without anybody logging out.
- The operator can take a node out of service while the realm runs, also with one shard per map as in production today.
- Everybody inside knows about it about 10 minutes ahead and can choose the moment. **(user)**
- A crashed node costs a character at most about a minute of progress.

## Non-goals

- Moving players of a crashed node to another node by themselves. They return to character selection as today. **(user)**
- Starting and stopping nodes on demand. The pool stays fixed. **(user)**
- Rolling updates across different versions. A nightly release still restarts everything.
- Moving a running dungeon to another node.

## Anti-goals

- Shards that open and close in turns.
- A countdown for something that then does not happen.
- Lost or duplicated items, money or characters, whatever is going on at zero.

## Today

- A shard is `Creating`, `Open` or `Draining`. Draining admits only group members of those inside and closes when it is
  empty. An empty extra shard closes after 10 minutes. The last shard of a map never closes.
- Project 3 moves a character without a loading screen, but only if it is free (`CanChangeShardSeamlessly`). Nodes without a
  public address, or `SEAMLESS_SHARDS` switched off, use the loading screen.
- A dungeon instance closes when nobody has been inside for 15 minutes, or when its group resets it.
- The inventory is saved every 5 minutes and when leaving. Level, experience, money and position are saved only on events
  such as a finished quest or a trade, and when leaving. A crash can cost hours of them.
- A character that logs in inside a dungeon whose instance is gone, after a crash or a long break, stands at its last saved
  position in a fresh instance, in the middle of respawned enemies.

## Approaches

**What happens to those still inside at zero:**

- *A: seamless, by force. Chosen.* **(user)** The node ends fights, casts and trades and hands the character over the way
  project 3 does. The loading screen remains where that way is not possible.
- *B: loading screen for all.* Less work, but it tears everybody out, although the seamless way exists.

**What happens when a node crashes:**

- *A: the realm puts the players on another node.* No new login, but more special cases for something rare.
- *B: the node streams every change to the realm.* Hardly any loss, but far more traffic and a large rebuild.
- *C: character selection as today, plus a save every minute. Chosen.* **(user)**

## Part 1: merging shards

### When

The realm checks each map once per second. It starts a merge if all of this has been true for 10 minutes without a break
**(call)**:

- the map has at least two open shards, none is being created or closed, and nobody waits in its login queue;
- everybody in the open shard with the fewest players fits into the other open shards, and each of those then has at most
  80 % of the soft limit and stays below the capacity of its node. The distance to the soft limit is what keeps a new shard
  from opening right afterwards;
- no realm shutdown is scheduled.

The shard with the fewest players closes, on a tie the one on the fuller node. One shard per map closes at a time, except
when a node retires. Empty shards still close without a countdown.

The operator can start it by hand: `POST /shards/close` for one shard. It skips the 10 minutes and allows the targets to fill
up to the soft limit, but still refuses if not everybody fits. `POST /shards/drain` stays as it is, a quiet closing without
a deadline.

### Places

When the closing is decided, and before anybody hears of it, the realm chooses a target for everyone inside and reserves the
place. **(user)**

- A group gets one target together, chosen by where it fits. If it does not fit anywhere in one piece, the closing does not
  start.
- A member of a group whose leader is already in another shard of the map goes there, if there is room.
- All others are placed by the existing assignment rules for friends, guild and language.
- Reserved places count as taken for everybody else. They survive a logout and end when the shard is gone.
- Whoever logs in during the countdown and was last in the closing shard goes to their reserved place directly.
- If groups change during the countdown, the realm chooses again for those concerned: the group gets the target of its leader.
  Without room there it stays apart, and the ordinary group rule brings it together after zero. **(call)**
- If a target disappears during the countdown, because its node was lost, the realm chooses again and may exceed the limits.
  If the closing shard is then the last one of its map, the closing ends, it is open again, and the players are told. This is
  the only case in which a countdown is taken back.

### Groups during the countdown

Today the realm pulls group members into the leader's shard. During a closing that would undo the player's own choice, so
**(call)**:

- The group rule moves nobody out of a closing shard. They go when they choose to, or at zero.
- Nobody is moved into a closing shard any more. Whoever joins a group in there goes to the group's reserved target at once
  and meets the others when they come, after 10 minutes at the latest.
- Whoever enters the map as a member of a group that is still inside may enter with a reservation, as long as more than two
  minutes are left. After that they go to the target.

### What the player sees

A small notice below the minimap: this world will be merged with another one, the time that is left, and the button
**Switch now**. **(user)** It can be collapsed to the remaining time. **(call)** The word "shard" does not appear.
The chat repeats it at 10, 5 and 1 minutes. It stays through reloading the interface and logging in again.

- **Switch now** moves the player as soon as they are free. If they are not, for example in combat, the button shows
  "You switch as soon as you are free" and the switch follows by itself. It is no escape from a fight.
- In a group, the others in the closing shard are asked with the name of the one who switched: "Come along" or "Later".
  Whoever does not answer stays until zero. Nobody is moved by someone else's choice.
- If a switch fails, the player stays, the notice returns and the attempt can be repeated.
- After the switch the notice is gone. There is no other message.

If a node retires, the text is the same. Players need not know the difference. **(call)**

### At zero

The realm orders the remaining characters out, at most 10 per second and target **(call)**, so that a node does not have to
build a whole crowd in one tick. From zero on nobody in the closing shard can start a trade or a loot roll.
For each character the node:

1. ends combat on both sides, casts, channels, trade, open loot, conversations with NPCs and cutscenes. A trade is cancelled,
   nothing changes hands. Open loot rolls are decided at once, those who have not answered pass;
2. drops what cannot come along: temporary summons, creatures it escorts (the escort fails as it does when the player walks
   away), enemies, objects on the ground;
3. hands the character over without a loading screen. Health, power, effects, cooldowns and the pet come along. Whoever is
   dead arrives dead at the same place and can release or be resurrected there.

Two things must not be cut in the middle **(call)**:

- *A fall, gliding, a charge or knock back.* The node waits up to 30 seconds for the landing and then uses the loading screen.
  Gliding ends with it and the character falls on in the new shard. The first landing after a forced move costs no health,
  so nobody dies of a merge.
- *A mail or a tamed pet the realm has not confirmed.* The realm has already taken the item out of the mail, and its answer
  only reaches the old node, so moving now would lose it. The node waits without a limit. The answer normally takes
  milliseconds; if it is missing for 30 seconds, the node logs an error.

The loading screen is also used if the seamless way fails twice, or is not available.

Whoever cannot be moved at all, for example because the client is gone, is saved and logged out. After 2 minutes the node
closes the shard in any case, except for characters with an unconfirmed mail or pet.

No move out of a closing shard counts for the limit of three shard changes in 30 minutes, neither at zero nor by
"Switch now". The limit is there against farming, not against people who cooperate. **(call)**

## Part 2: retiring a node

`POST /nodes/retire` with the name of the node. The realm answers with what it will do, or refuses with the reason:

1. **Check.** Every map the node hosts, dungeons included, must be hosted by another connected node. Otherwise nobody could
   enter it any more. There must be room for everybody
   below the soft limits, new shards included. With one shard per map the limits are off, so one other node that hosts the
   map is enough. If anything is missing, nothing happens, and the answer names it ("no other node hosts map 1",
   "40 places are missing").
2. **Replacement.** The realm opens the needed shards on other nodes and waits until they run. The closing ones do not count
   for `maxPerMap`. If that fails, the retiring ends and nobody has noticed.
3. **Countdown** in all shards of the node, as in part 1. From step 1 on, the node gets no new shard and no new dungeon.
4. **Dungeons** may be finished. **(user)** Members of a group can go back in as long as the instance exists. It
   closes after 15 minutes without players, as today, and the group then starts a fresh one on another node. The notice is
   not shown in dungeons. There is no deadline: a group that stays inside holds the node. `GET /nodes` shows who it is, and
   the operator can stop the container anyway, which saves everybody and sends them to character selection. **(call)**
5. **End.** When the node is empty, the realm orders it to shut down. Its container does not start again (exit code 0).
   When the operator starts it later, it is an ordinary member of the pool.

`POST /nodes/retire/cancel` returns the node to the pool, but countdowns that are running are finished. `GET /nodes` lists
nodes with state, players, shards and the dungeons still running. A realm restart forgets the retiring.

Retiring lasts until the next nightly release, which starts every container of the stack again. To remove a node for good, take
it out of `compose.yml` and out of `WAIT_SERVICES` of the deployer; `docs/world-shards.md` will say so. **(call)**

## Part 3: what a crash costs

- **The whole character is saved every 60 seconds**, together with inventory and pets. The node spreads the characters over
  the minute. It leaves out those for whom nothing changed; time played alone is no change.
- Inventory and character data are always sent together, inventory first, so that a crash cannot separate the money from the
  item it paid for. The realm already writes them in order per character.
- Character selection shows its own message after a loss: "The connection to the world was lost. You can log in again right
  away." Skipping the queue for 5 minutes exists.
- **Dungeon.** Whoever logs in inside a dungeon whose instance no longer exists is put where they entered it from. It does not
  matter whether the node crashed or the instance closed. The realm remembers that place in memory when the character enters.
  If it does not know it, everything is as today. **(call)**
- Before this is merged, `bot_swarm` measures what the saves cost the realm and the database with 200 characters.
  The limits are 10 % of a core more on the realm and a wait in the database queue below 100 ms for 95 % of the saves.
  Above that, only the parts that changed are saved; if that does not suffice, the interval becomes 2 minutes. **(call)**

## Settings

Table `shards` in `realm_server.cfg`: `autoMerge` (`SHARDS_AUTO_MERGE`, on; without effect with one shard per map),
`mergeAfterSeconds` (600), `closeCountdownSeconds` (600), both short in tests. World node: `characterSaveSeconds` (60).

## Structure

- `ShardClosing` (realm) decides when a shard closes, plans the targets and runs the countdown. Like the assignment, the
  planning is a pure function: directory, groups and limits in, targets or the reason for refusing out.
- `ShardService` stays the only one that moves characters. A closing is a third origin of a move, next to the group and the
  game master. Characters are addressed by id only.
- Realm to node: `MoveToShard` and `HandOverCharacter` get a forced variant. Realm to client: the notice, its end and the
  question to the group. Client to realm: switch now, and the answer. Both protocol versions are bumped.
- The client gets the remaining seconds, not a time of day, and counts down itself.

## Tests

- Unit: when a merge starts and when it must not (each condition), targets for groups and single players, reservations,
  lost targets, the group rules during the countdown, the check for retiring a node, spreading of the saves.
- E2E on two nodes with a short countdown: merge with "Switch now"; at zero in combat, in a trade, while casting, dead,
  falling, gliding high up, with a pet, with an unconfirmed mail, with a proxied node; a group that is asked; login during the countdown; a target node lost during the
  countdown; retire a node with one shard per map; retire with a dungeon running; kill a node and log in again with
  progress kept. The trade and mail scenarios compare items and money before and after.
- All of it again with 300 ms on each connection.
- In the real client: the notice in all four languages, and a merge in Haven with bots.

## Order

Part 1, part 3, part 2. Each can be merged on its own. Part 3 comes early because it helps players right away. **(call)**

## Left to the builder

Names of packets and classes, the look of the notice within the existing interface style, how the node finds out that
nothing changed since the last save.
