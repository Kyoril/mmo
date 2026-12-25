# Admin operations: accounts, realms, world nodes and characters

Status: draft, waiting for the user's approval.

Decisions marked **(user)** were made by the user. **(call)** marks a proposal by the author that the user has not explicitly decided.

## Why

Today these jobs need SQL on the live databases, which is risky while a world node still has a character loaded. The user operates the
servers through the admin panel (`mmo-admin`) and wants to do them there.

## Goals

**(user)**

1. Delete accounts permanently. Whoever is logged in is kicked from the realm and from its world node.
2. Delete realms, register them again and change their passwords.
3. See the registered world nodes of a realm, change their passwords and delete them.
4. Browse the characters of a realm; delete, restore and rename them. A rename takes effect in the game. A deletion is the same soft
   deletion as when the player does it. Deleted characters can also be deleted permanently.
5. The characters of a deleted account are deleted permanently too, on every realm, also on one that is offline at that moment.

## Non-goals

- Editing characters beyond the name (level, items, position), or moving them between accounts.
- Undoing an account deletion or a permanent character deletion. Only a database backup helps then.
- Dropping or cleaning the database of a deleted realm.
- Restoring guild, group and friend list entries of a restored character.
- Starting or configuring server processes from the panel. After a password change somebody edits the server's config.
- An audit log in the panel. The servers log every one of these actions.

## Anti-goals

- A world node saves a character after it was deleted or renamed.
- An account deletion silently skips a realm.
- A name change that other players see only after a relog.

## Approaches

- **A, a deletion list on the login server. Chosen (user).** Every realm works through the list and remembers how far it got. Reaches
  offline realms. Costs a change of the auth protocol, so the servers and the client ship together.
- **B, the panel calls every realm.** No protocol change, but a realm that is offline or not configured in the panel keeps orphans.
- **Writing to the realm databases directly** was ruled out: a node that has the character loaded would save over it.

## Who does what

| Object | Owner | Panel reaches it through |
|---|---|---|
| Accounts, realms | login server | login server REST API |
| World nodes, characters | the realm | realm REST API (needs the realm's API config in the panel) |

All new actions that change something take a super admin **(user)**. Registering a realm stays open to every admin, as today **(call)**.

## 1. Deleting an account

### Login server

`POST /delete-account` with `id` (account name). Answers 200, or 404 `ACCOUNT_DOES_NOT_EXIST`.

One transaction: add the account id to the new table `account_deletion`, delete the rows in `account_login`, delete the account (the other
account tables cascade). Then tell the realms and kick, as the ban handler does: `RealmManager::NotifyAccountKicked`,
`PlayerManager::KickPlayerByAccountId`, both with the new reason `AccountDeleted`.

```
account_deletion: id (auto increment, primary key), account_id, token (random, 64 bits), deleted_at
```

- The table holds no name or other personal data. Entries are never removed.
- Deletions run one after another. Otherwise entry 6 could be committed before entry 5, and a realm that has read 6 would never see 5.
- The account name is free again afterwards. A new account gets a new id, so it inherits nothing.

### Between login server and realm

New packets of the auth protocol; `auth::ProtocolVersion` goes up:

| Direction | Packet | Content |
|---|---|---|
| login to realm | `AccountDeletionsAvailable` | nothing: "ask me" |
| realm to login | `AccountDeletionsRequest` | id and token of the last entry the realm has finished, 0 if none |
| login to realm | `AccountDeletions` | whether the list still contains that last entry; if so, up to 100 entries (id, token, account id) in order |

The realm asks after every successful login at the login server, after `AccountDeletionsAvailable`, and after finishing a batch until it
gets an empty one. There is one way in, so live and late deletions behave the same.

### Realm

The realm works through the entries in order, one account at a time:

1. Refuse new sessions of the account from now on. A login that was confirmed just before the deletion can still arrive.
2. Kick its sessions (`KickAccount` to the Directory) and wait until they are gone.
3. For every character of the account, soft-deleted ones included: claim it (`CharacterClaims::Claim`), which waits until its node has saved
   and removed it, then delete it permanently (section 4).
4. Delete the account's own rows (`account_tutorial`, `account_tutorial_lessons`).
5. Store the id and token of the entry as finished in the new table `account_deletion_progress` (one row).

If a step fails, for example because a hanging node does not give the character back within 15 seconds, the realm logs it and tries the
same entry again after a minute. Every step can be repeated. Later entries wait; their players are kicked anyway by `KickAccount`.

### After restoring a login database

If the login server does not know the realm's last entry (id and token), its database was restored from a backup or replaced. Going on
could skip deletions, or delete characters of unrelated accounts that have the same ids. The realm then deletes nothing and logs an error
until somebody decides **(call)**:

- `GET /account-deletions` of the realm tells the state (`ok`, `working`, `blocked`). The realm page of the panel shows a warning when it is blocked.
- `POST /account-deletions/restart` (super admin) starts from the beginning of the list. That is right if the login database is an older
  state of the same one. The dialog says that it must not be used with a login database of other accounts.
- Accounts created after the backup are gone, but their characters are not, and their ids would be given out again. `docs/deployment.md` gets
  the recovery step: raise the `AUTO_INCREMENT` of `account` above every account id in the realm databases before the login server starts.

## 2. Realms

New routes of the login server:

| Route | Parameters | Effect |
|---|---|---|
| `POST /delete-realm` | `realm` (id) | Deletes the realm and its feature requirements and player count samples, drops its connection |
| `POST /realm-password` | `realm` (id), `password` | Stores a new salt and verifier |

- Registering exists (`/create-realm`) and the panel has a dialog for it. A realm registered again gets a new id; its characters are in its
  own database and are all there as soon as it logs in with the new password. It also catches up on account deletions.
- Deleting a running realm does not stop it. Who plays goes on playing, nobody can log in any more, and the realm server keeps trying to
  connect and is refused. The dialog says so, shows the number of players and points to the existing realm shutdown.
- A new password counts from the next login of the realm. The current connection stays, so a running realm does not go offline before its
  config is changed **(call)**.

## 3. World nodes

New routes of the realm:

| Route | Parameters | Effect |
|---|---|---|
| `GET /worlds` | | Registered nodes: id, name, last login, last address, build, whether connected, players |
| `POST /delete-world` | `id`, optional `force=1` | Deletes the node and drops its connection |
| `POST /world-password` | `id`, `password` | Stores a new salt and verifier, valid from the next login of the node |

- Dropping a node with players costs them their progress since the last save. `/delete-world` therefore answers 409 `NODE_HAS_PLAYERS`
  unless `force=1`. The panel then offers to retire the node first (exists already) or to delete it anyway **(call)**.
- `ClusterReport` gets a way to forget a registered node, so it does not stay in the list as offline.
- `world.name` has no unique key, so both actions work by id. `/create-world` checks the name itself before inserting. A unique key could
  fail on existing data and stop the deployment.

## 4. Characters

New routes of the realm:

| Route | Parameters | Effect |
|---|---|---|
| `GET /characters` | `state` (`active`, `deleted`), `name` (prefix), `account` (id), `page` | 50 per page: id, name, account id, level, race, class, map, online, deleted at |
| `POST /delete-character` | `id` | Soft deletion |
| `POST /restore-character` | `id`, optional `name` | Undoes the soft deletion |
| `POST /rename-character` | `id`, `name` | Renames an active character |
| `POST /purge-character` | `id` | Permanent deletion, only of a soft-deleted character, otherwise 409 `NOT_DELETED` |

Refusals: 404 `CHARACTER_NOT_FOUND`, 400 `INVALID_NAME`, 409 `NAME_IN_USE`, 409 `CHARACTER_BUSY` (not free within 15 seconds; nothing was changed).

### Changing a character safely

All four actions, and the account deletion, go the same way: kick the account if the character is online, claim the character, change it, give the claim
back (`EndUse`, always). The claim is requested right with the kick, so a player who reconnects quickly waits behind it. This logic belongs
to one class on the worker side; the REST API reaches it by messages, as [realm-services.md](../../realm-services.md) demands. The request
needs a limit above the 15 seconds of the claim (25 seconds), and so does the panel's HTTP client for these calls.

Kicked players see why: new reasons `AccountDeleted` and `CharacterChanged` ("Your character was changed by the game's staff") **(call)**,
with texts in all locales. The e2e client and the bots know them too.

### Soft deletion

The same steps as in `Player::DeleteCharacter`, moved to where both use them: modules forget the character, the Directory
publishes `CharacterDeleted` (friends, groups and guilds react, a guild whose leader is deleted is disbanded), then the database. The dialog
warns if the character leads a guild.

### Restoring

`account_id`, `name` and the deletion columns go back. The old name can be taken meanwhile, also by a character of the same account. Then
the answer is `NAME_IN_USE` and the panel asks for a new name. If the account is at the character selection, the character appears when the list is loaded
again. A character whose account no longer exists cannot be restored: the panel backend asks the login server first. Accounts that were once
deleted by hand in SQL are not in the list; their characters stay, are shown as "deleted account" and can be deleted in the panel.

### Renaming

- Same rules as at creation: `IsValidCharacterName`, and `IsCharacterNameInUse` for the account of the character.
- The Directory publishes a new event `CharacterRenamed`. Friends, guilds and groups hold names in memory and update them; members see
  the new name in their open lists.
- Every client in the world gets an unsolicited `NameQueryResult`. The client overwrites its cached name with it, so chat, nameplates and
  target frames use the new name without a relog. The packet exists, so the game protocol does not change.
- A client at the character selection has no handler for the packet and would keep the old name until it is restarted. The client therefore
  clears its name cache when it enters the world.
- Mail keeps the sender name it was sent with.

### Permanent deletion

One transaction in the realm database. Most tables cascade from `characters`; explicitly deleted are `character_pet_spells`,
`character_pets`, `mail` addressed to the character, and `guild_members`. A character that is still active is first taken out
of guild, group and friend lists through the services as in a soft deletion. Otherwise the foreign keys of `guilds.leader` and
`group.leader` would delete rows the services still have in memory. Mail it sent and bug reports it wrote stay **(call)**.

## 5. Panel

| Page | New |
|---|---|
| Accounts | "Delete" per account. The dialog asks to type the account name and says that all characters on all realms go with it |
| Realms, realm page | "Change password", "Delete" (type the realm name). Deleting also removes the stored API config of the realm |
| Realm, new page "World nodes" | List, register, change password, delete |
| Realm, new page "Characters" | Search by character or account name, switch between active and deleted, actions per row. Permanent deletion asks to type the name |

- After registering or changing a password, the panel shows the finished hash for the server config with a copy button:
  `SHA1(NAME:PASSWORD)`, both in capitals. The backend calculates it, because browsers offer hashing only on HTTPS pages. Only ASCII letters
  are capitalised, as in the servers. The present hint in the register dialog ("SHA1-hash this password") is wrong and goes away.
- The realm knows only account ids. The panel backend adds the names from the login server; `GET /accounts` gets a filter by ids for that. An
  unknown id is shown as "deleted account".
- The new realm calls get routes of their own in the backend instead of the generic proxy, which has a 5 second limit.
- Passwords are not logged or stored by the panel.
- A server that is too old for a route answers 404; the panel then says that it has to be updated, as the shard page does.
- The new pages and actions are in the search palette.

## Constraints

- Migrations only add: `account_deletion` (login), `account_deletion_progress` (realm), also in the full schemas. Names of at most 32 characters.
- The login server has two io threads: disconnecting a realm goes through `Realm::PostDestroy`, lookups hand out `shared_ptr`.
- Protocol change: bump the auth version, run `tools/protocol_version_check.py --update`, add it to `docs/protocol_versions.md`.
- `docs/login_server_api.md`, `docs/realm_server_api.md`, `docs/realm-services.md` and the Bruno collections are updated.
- Account ids must never be used again. MySQL 8 keeps its counter over a restart, MySQL 5.7 does not; the servers run on MySQL 8.

## Testing

- **Unit tests, login server:** deletion order and packets, realm removal and password change while the realm is connected.
- **Unit tests, realm:** working through the list (repeat after failure, restart in between, several batches, unknown last entry, restart of the list), claims (online, busy, quick reconnect),
  rename in friends, guilds and groups, refusals of every route, forgetting a node.
- **E2E, one scenario:** two players online; one is renamed and the other sees the new name; then its account is deleted, it is kicked, and its
  characters are gone from the database. A unit test cannot show the interplay of three servers and the real SQL.
- **Panel:** type check and build, then every action by hand against a local stack, including a realm that was offline during an account
  deletion.

## Order of work

1. Game repository, branch `feature/admin-operations`: login server, protocol, realm, client texts, tests, documents.
2. `mmo-admin`, own branch: backend, then pages.
3. The nightly ships the servers and the client. The panel images are built and published after that, by the user or on the user's word.

## Left to the builder

Class and message names, the exact split of the worker-side class, page layout within the existing look of the panel, the JSON field names.
