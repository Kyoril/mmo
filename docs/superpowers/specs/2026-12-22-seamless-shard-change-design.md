# Changing shards without a loading screen

Status: draft, not approved yet.

Project 3 of [world shards](2026-12-21-world-shards-design.md), built on the
[direct node connection](2026-12-22-direct-node-connection-design.md). **(user)** marks what the user decided; the rest are
proposals by the author.

## Why

Whoever joins a group is brought to the group's shard automatically **(user)**. Today that costs a loading screen in the
middle of the game, for a change the player did not ask for and should not notice, because shards stay hidden **(user)**.
As long as that is so, production can only run one shard per map.

## Goals

- Terrain, camera, own character and open windows stay, and the player can keep walking.
- A change that cannot be prepared costs the player nothing: they stay where they are.
- At no moment does a character exist in two worlds, or in none without a server responsible for it.

## Non-goals

- Other maps, dungeons, or another place on the same map. They keep the loading screen.
- Changing shards in combat. Closing a shard with players inside is project 4, which will reuse this change.
- Showing two shards at once, or hiding that creatures stand elsewhere in the other shard.

## Anti-goals

- Duplicated or lost items, money, quests, buffs or cooldowns.
- A stutter in a crowded town that is worse than the loading screen was.
- A new way to move faster than allowed, or to act in a shard before arriving there.

## Today

- The old node removes the character, and only then does the realm look for a place. The client has shown the loading screen and
  removed every object, the own character included. If the new node refuses, the player ends in character selection.
- Buffs, cooldowns, inventory, quests and the persistent pet already come along. Temporary summons do not.
- The node decides when a character may go: alive, not in combat, trading, looting, in a cutscene, sending mail or
  talking to an NPC. Casting, jumping, falling and gliding are not considered.
- The place in the target shard is already held while the character waits to go.
- On every arrival the realm sends the message of the day and the shutdown notice again, tells friends and guild that the
  player came online, and joins the chat channels again.
- Every node numbers its creatures and objects from 1, so the same id means different things on two nodes.
  Items get new ids on every arrival. Only the ids of players and persistent pets are the same everywhere.

## Approaches

1. **Keep today's steps and only hide the loading screen.** Least work, but the world stands still for several round trips, and
   a failed change still throws the player out.
2. **Prepare first, then switch. Chosen (user).** The client connects to the new node while it plays on in the old shard.
   The interruption shrinks to the handover between the servers. Costs a second connection for a moment and more protocol.
3. **Show both shards and crossfade.** The character would be in two worlds, which invites duplicated items and
   contradicting fights.

## The change, step by step

**Preparing.** The player notices nothing, and every step may fail without consequence.

1. The realm asks the old node to send the character to a shard, as today. As soon as the character may go, the node
   reports that to the realm.
2. The realm **reserves** the character at the target node: character id, shard, GM level and a ticket as in project 2. The
   target node does not own the character and has no data of it.
3. The realm sends the client `PrepareNode` with address and ticket. The client opens a second connection and proves itself
   there, while it plays on over the first. Except for keepalives, both sides ignore everything on the waiting connection.
4. The target node reports to the realm that the client is there. The realm tells the old node to hand over.

**Switching.**

5. The old node checks again whether the character may go. If so, it sends the client `SwitchNode`, which is the last packet the
   client processes from it. It then removes the character and sends its final state to the realm.
6. The realm gives the character to the target node, which now owns it and puts it into the world on the waiting connection.
7. The client receives its own character, exchanges the surroundings, and reports its current position and movement.

The final state goes from node to realm to node in memory. The change must not wait for the database, but what the old node sent
is still saved as today.

The realm uses this way if source and target are shards of the same map, the position does not change, and both nodes are
direct. That covers group moves and the GM command `shardgoto`; for the latter the conditions below do not count. In all other
cases, today's change with the loading screen remains. It works the same if both shards are on one node.

### When the character may go

Today's conditions, and in addition: not casting or channeling, not jumping, falling or gliding, and no NPC is following the
player on an escort. Until then the change waits. Walking, swimming, sitting and auto-run are no obstacle.

### Reservation

- It lasts 30 seconds. If the character cannot go in that time, for example because a fight began, it is dropped together with
  the waiting connection, and the change starts over at step 1 once the character may go. The place in the shard stays held.
- After a failed attempt the next one starts after 30 seconds at the earliest. After three failures in a row the realm waits
  5 minutes. It never falls back to the loading screen by itself, because the player is fine where they are.
- Logout, kick, lost connection, another map change, leaving the group or the end of either shard cancel it. A character has at
  most one reservation; a new one replaces it.
- A shard with a reservation counts as occupied and is not closed.
- A reservation never decides who owns a character. The rules of project 1 for that stay unchanged.

## What the client does

**Between `SwitchNode` and the arrival** the world stays as it is. The own character obeys the player as usual; other
units finish the movement they are in. What the realm sends is held back, as when entering a node. Everything else the
player does in this moment and that needs the node is dropped, and requests that were not answered count as failed, so that no
button or item stays locked.

**On arrival**

- The own character is not created anew. The existing one takes over all values, but keeps its position,
  movement and animation. Its model is only rebuilt if its appearance changed. Buffs that came along do not play their effects again.
- Items are replaced; open bags and the character window stay open and show the new ones.
- The target is cleared, unless it is the player. Windows of NPCs, mailboxes and other objects close.
- All other units and objects are replaced. **Whatever stands in both shards at the same place (same entry, less than half a metre
  apart, both standing still) is exchanged without a fade**, so townspeople, doors and chests do not flicker. Everything else fades
  out or in over half a second. Something fading out can no longer be clicked, targeted or collided with.
- Creating the new units is spread over several frames, nearest first.
- The interface gets its own event for this instead of `PLAYER_ENTER_WORLD`, so nothing plays that belongs to an arrival. Windows
  that need fresh data react to it.
- Music, weather, time of day, pings on the map and the combat log go on.

There is no message to the player. Existing notices, such as the one that the group's world is full, stay.

**Position.** The character walks on while no server is watching. The new node accepts the first reported position if it is no
farther from the handed-over one than the character could have moved in the time since then, with the usual tolerance. Otherwise it
sets the character back to the handed-over position.

## What the realm must not repeat

For a seamless change the realm sends no message of the day and no shutdown notice, does not tell friends or guild
anything, and leaves the chat channels alone. The character counts as in the game all the time. What depends on the node
is sent again: subsystem status, GM flags, and the group for the party frames.

## When something fails

| What fails | What happens |
|---|---|
| Target node refuses the reservation, or the client cannot reach it | Nothing for the player. Next attempt as described above. |
| Waiting connection breaks before the switch | The same. |
| Old connection breaks before the switch | As in project 2: character selection. The reservation is cancelled. |
| Old node dies before the switch | As in project 2: character selection. |
| Target node refuses or dies after the switch, before the arrival | The realm assigns a place again as for a map change, with the loading screen. Only if there is none does the player return to character selection. |
| Waiting connection breaks after the switch, before the arrival | The node returns the character unchanged, then as in the line above. |
| No arrival within 2 seconds after `SwitchNode` | The client shows the loading screen until the character arrives or another line applies. |
| Realm connection breaks | As in project 2, for both connections. The node that owns the character saves and removes it. |

The realm decides by who owns the character: before the final state has arrived it is the old node, afterwards the realm until the
target node has taken over.

## Protection

- The ticket rules and limits of project 2 apply to the waiting connection. It may send nothing but keepalives before the
  character arrives; anything else closes it.
- Only the realm can start a change. `PrepareNode` and `SwitchNode` are packets to the client, and no client packet triggers them.
- The existing brake against repeated changes (3 in 30 minutes) stays. It counts completed changes, not attempts.

## Switching it off

The seamless change is a subsystem that game masters and the realm's REST interface can switch off while everything runs, like
others today. Then every change shows the loading screen again. Both protocol versions are bumped. There is no database
change.

Deploying this changes nothing visible: production stays at one shard per map. Raising that needs direct nodes and the
measurement with `bot_swarm` that [world-shards.md](../../world-shards.md) already demands.

## Success

Measured in E2E and with the real client, two nodes, 50 ms artificial delay on each connection:

- From `SwitchNode` to the own character's arrival: under 250 ms in the median, never above a second.
- In a town with 30 other players the change adds no frame longer than 50 ms on the developer's machine.

## Tests

- Unit: the conditions for going, the steps of the change on the realm with every line of the failure table, reservation (expired,
  replaced, cancelled, wrong ticket, packets before arrival), the position check, the client's waiting connection over a real local
  socket, taking over the own character, and which units are exchanged without a fade.
- E2E with two nodes: joining a group while walking; items, money, quests, buffs, cooldowns and pet are the same before and
  after; a fight that begins during preparation delays the change; target unreachable; target lost before and after the
  switch; logout, disconnect and leaving the group in every phase; two members changing at the same moment; both shards on one node;
  a proxied node, which must show the loading screen.
- The suite of project 2 with an artificial delay on either connection includes the new scenarios.
- In the real client: a recording of a change in Haven while walking, by day and with other players around.

## Left to the builder

Names, packet layouts, how the fade is drawn, and how many units are created per frame.
