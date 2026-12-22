# Direct connection between client and world node

Status: draft, waiting for the user's approval.

Project 2 of [world shards](2026-12-21-world-shards-design.md). That document fixes the frame **(user)**: the
client talks to the world node directly. Everything else here is a proposal by the author, unless it is marked
**(user)**.

## Why

Every movement and combat packet of every player passes the realm today, which runs on one network thread and must
keep it. One realm for everybody makes that the ceiling, however many nodes stand behind it. After this project the
realm only carries logins, characters, groups, guilds, chat, mail and assignment, and capacity grows with nodes.

## Goals

- Game traffic no longer touches the realm, in either direction.
- A node that is reachable from the internet is at least as well protected as the realm is today.
- Players notice nothing: same loading screens, same messages, same behaviour on logout, kick and lost connections.
- Deploying this changes nothing until the operator gives a node a public address.

## Non-goals

- A map change without a loading screen (project 3). Each map or shard change opens a new node connection.
- Keeping players in the game when a node dies (project 4).
- Encrypting packet contents. See "Limits of the encryption".
- UDP, or a change of the game packets themselves.
- More threads in realm or node.

## Anti-goals

- A client that can reach anything on a node it could not reach through the realm, above all GM commands.
- A character that stays in the world without a client, or is lost between realm and node.
- A nightly update after which nobody can enter the world because a port is closed.

## Today

- The realm forwards 134 opcodes to the node and wraps every node packet for the client. It alone checks the GM level of
  the cheat commands. The node trusts whatever arrives.
- Client opcodes have exactly one destination. In the other direction only `ChatMessage` and `TransferPending` come from
  both servers. The split is therefore clean.
- `CheatGodmode` and `CheatInvisible` are handled by the realm, which stores the flag and then forwards the packet as if
  the client had sent it.
- The node spawns the character as soon as the realm announces it, and its spawn packets reach the client before the
  realm's own packets for the new map. The client relies on that order.
- `AreaTriggerLeft` is sent by the client and handled by the node, but the realm never forwards it.
- Only the 6-byte packet header is encrypted, on client connections. Payloads are readable and unprotected against
  changes. The realm/node link is not encrypted.

## Approaches

1. **Switch per node, the realm proxy stays for now. Recommended.** A node with a public address is used directly, one
   without goes through the realm as today. The proxy is removed in a later release. Costs: two paths exist for a while
   and both need tests. In return the update is harmless on its own, and the operator can go back by clearing one
   setting.
2. **Direct only, the proxy goes at once.** Less code from day one. But the server's port must be open before the first
   nightly with this change, else nobody can enter the world, and a rollback needs a whole release.
3. **Direct with automatic fallback to the proxy per player.** Helps players whose firewall blocks the port. But the
   proxy stays forever, and problems with the direct path stay hidden. The realm's own port is just as unusual, so
   such players could not play today either.

## Entering a node

1. The realm assigns the place as today and sends the character to the node (`PlayerCharacterJoin`), now with the account's
   GM level and, for a node with a public address, a **ticket**: a random id and a key.
2. The node checks shard, class and race, creates the dungeon instance if needed, and answers "prepared" with the instance
   id. The character is **prepared**: the node owns it, but it is not in the world yet. The realm stores the dungeon binding
   of the player or group now, so that a second group member finds the same instance.
3. The realm sends the client `LoginVerifyWorld` (login only) and then the new `EnterNode`. It always names the route:
   either address, port and ticket id, or "through the realm". The client uses that route until the next `EnterNode`, so
   a player can change between direct and proxied nodes.
4. Direct route: the client connects at once, without waiting for its map to load, as today. The node sends a random
   challenge; the client answers with ticket id, its own random value and a proof (below). The node proves itself in return.
5. The node spawns the character and tells the realm (`PlayerCharacterJoined`), and the realm does what it does today.

On the proxied route there is no ticket and no prepared state: the node spawns the character at once, and the realm sends
`EnterNode` before it forwards the first node packet.

The ticket works once and expires after 10 seconds, less than the 15 seconds a new login waits for a character to be released.
If it expires, or the client reports that it cannot connect, the node drops the character unchanged and reports it as left. The
player returns to character selection with the message for an unreachable world. The realm waits for the node's report before
anyone else may load the character, as in project 1.

A map or shard change runs the same steps after the client's `MoveWorldPortAck`, also when the target is on the same node.

### While a character is prepared

- An order to remove it always gets an answer, cancels the ticket and leaves the character data untouched.
- If the realm link breaks or the node shuts down, all prepared characters and tickets are dropped with the rest of the world.
- What the realm sends for the character meanwhile (stored pets, group, loot rules, guild, GM flags) is kept in order and applied
  when it spawns.
- An instance with a prepared character counts as occupied and is not closed.
- A logout in this window, also during a map change, cancels the entry and leads to character selection. Today it costs
  the login. Summons and GM teleports are refused until the character has arrived.

### Ticket and proof

- Client and realm share the session key of the login. The realm derives the ticket key from it:
  `HMAC-SHA256(session key, "mmo node ticket" | ticket id | character id)`. The client derives the same key.
- The key is therefore never sent to the client, so reading along on the realm connection does not give anybody the
  character. The node learns only the ticket key, never the session key.
- Proofs are HMAC-SHA256 over both random values, with a different label for each side, and are compared in constant time. The
  cipher key for the connection is derived the same way with a third label. Random values come from OpenSSL.
- `HashGeneratorHmac` is not used: its key is not set by the caller.

### Limits of the encryption

The node connection uses the same header cipher as the realm connection. That keeps the protection at today's level and
no higher: somebody on the network path can still read or alter packet contents. Real protection means authenticated
encryption for login, realm and node connections alike, and is worth its own project.

The link between realm and node now also carries ticket keys. As long as it is not encrypted, nodes must be connected
to the realm through a private network. The documentation says so.

## Order of packets

Two connections have no common order. Three rules restore what the client relies on:

- **Entering.** From `EnterNode` until its own character has appeared, the client holds back what the realm sends and then
  processes it in order. `EnterWorldFailed`, `KickReason` and a new `EnterNode` are not held back.
- **Leaving.** The node sends `NodeFarewell` before it closes a connection on purpose. The client then waits for the realm's
  next step (`NewWorld`, `LogoutResponse`, `EnterWorldFailed`, `KickReason`). That step may also arrive **before** the node's last
  packets. Each of the four therefore works alone: it ends the old node connection, and whatever still arrives there is
  discarded. In particular `NewWorld` no longer needs a `TransferPending` before it.
- **In between** nothing depends on the order across the two connections. Say, yell and emotes keep their way through the
  realm, which checks them.

On the direct route, while no node connection exists, the client drops packets meant for the node, as the realm does today.

## When a connection breaks

| What breaks | What happens |
|---|---|
| Client and node, noticed by the node | The node saves and removes the character and reports it. The realm sends the client to character selection. Re-entering needs no queue. |
| Client and node, noticed by the client | The client tells the realm (`NodeConnectionLost`), which orders the node to remove the character. Then as above. |
| Client and realm | The realm orders the node to remove the character; the node closes the client's connection. The client shows the login screen, as today. |
| Realm and node | The node discards its world and closes all client connections; players return to character selection, as today. |
| The node throws a player out (invalid movement, limits, malformed packets) | The login ends, as today. |

The node reports "connection lost" and "thrown out" with different reasons. Today there is only one, and it ends the login.

If neither server reacts within 10 seconds after a node connection is gone, the client disconnects from the realm.

The client sends a keepalive on both connections every 30 seconds, because a player who stands still sends nothing for up to
two minutes and the realm connection becomes almost silent. A node closes a connection after 90 seconds without any packet,
which leaves room for slow loading screens.

New compared with today: a broken node connection no longer costs the login, only the way back through character selection.

## One table for all opcodes

A shared table (`game_protocol`) says for each client opcode: realm or node, and the lowest GM level. Realm, node, client and
test bot all use it.

- The **client** picks the connection by it, so its about 130 send functions stay as they are.
- The **node** accepts from clients only opcodes marked for it, and checks the GM level itself, on both paths. The realm's
  own check for forwarded packets is dropped only together with the proxy.
- The **realm** ignores opcodes of the node unless the character is on a proxied node.
- A test fails if an opcode is missing in the table, or if one named `Cheat...` or `Gm...` has no GM level.
  `CheatCheckLineOfSight`, which has no check today, gets level 1.
- Godmode and invisibility go from realm to node as their own realm packet. From a client the node rejects them, because
  the realm has to store them.
- `AreaTriggerLeft` is marked for the node, which fixes the packet that gets lost today on both paths.

## Protecting the node

All values are constants or configuration, to be adjusted after measuring:

- Before the proof: at most 1 KB of data, 10 seconds, 256 open connections in total and 16 per address. A wrong
  proof closes the connection and does not use up the ticket, so nobody can lock a player out by guessing.
- After it: at most 64 KB for one packet, 200 packets per second on average with bursts of 600. Whoever exceeds that is
  disconnected and logged. The numbers must be well above what the client and the test bot reach.
- If more than 8 MB wait to be sent to a client, it is disconnected, so one stalled client cannot use up the node's memory.
- Limits close the socket at once. The normal close waits for the running write, which never ends with a stalled client.
- Malformed packets end the connection, not the node.
- The player's address is not part of the ticket: providers may use different addresses per connection.

## Configuration and rollout

- World node: `playerServer.port` (`NODE_PLAYER_PORT`, default 8140), `playerServer.publicAddress` (`NODE_PUBLIC_ADDRESS`, default
  empty) and `playerServer.publicPort` (`NODE_PUBLIC_PORT`, default the port). The node reports address and port to the realm.
  **An empty address means: through the realm, as today**, and the node opens no port.
- Several nodes on one machine need different ports.
- `GET /shards` and the GM command `shards` show for each node whether it is direct.
- Both protocol versions are bumped. No database change.

Steps for the operator, documented in `world-shards.md`: deploy, then open the port in the firewall and in the
compose stack, then set the address and restart. Going back: clear the address. The proxy is removed once the
direct path has run in production for some time.

## Tests

- Unit: ticket (right, wrong, expired, used twice, foreign character), derived keys against fixed values, opcode table,
  limits, held-back packets, `NewWorld` before `TransferPending`, orders for a prepared character, and each line of the table of broken connections.
- The node connection code is tested over a real local socket, with cut-off, oversized and random input.
- E2E: the normal stack runs direct, so all existing scenarios cover that path. A selected set (login, map change, shard
  change, combat, trade, GM commands) also runs through the realm, and one scenario changes between a direct and a proxied node.
- New E2E: a client without GM level sends GM commands straight to the node; opcodes of the realm sent to the node; the node
  connection is cut in the world, during a map change and before the proof; two quick logins; a logout while entering;
  a group entering a new dungeon at the same moment ends up in one instance; a player idle for three minutes stays connected; inventory and position are
  unchanged afterwards.
- Client and bot can delay either connection artificially, and the E2E suite runs once with each, to find hidden
  dependencies on the order.
- `bot_swarm` measures realm and node CPU before and after. `shutdown_check.py` covers the node's new acceptor.

## Left to the builder

Class names, the exact packet layouts, and how client and bot share the code for the second connection.
