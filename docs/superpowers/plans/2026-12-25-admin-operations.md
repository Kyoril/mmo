# Admin operations implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Accounts, realms, world nodes and characters can be administered from the admin panel, safely while players are online.

**Architecture:** The login server owns accounts and realms and keeps a list of deleted accounts that every realm works through. In the realm, a new
service (Administration) works through that list, and a worker-side class changes characters after claiming them. The REST API reaches both by messages.
The panel backend adds account names and password hashes.

**Tech Stack:** C++17/20, asio, MySQL 8, Catch2; Express/TypeScript, React/AdminLTE.

**Spec:** [2026-12-25-admin-operations-design.md](../specs/2026-12-25-admin-operations-design.md)

## Global constraints

- Migrations only add, file name `YYYYMMDD_N_name.sql`, at most 32 characters without `.sql`; the history row goes into the full schema too.
- `auth::ProtocolVersion` 0x12 becomes 0x13, then `python tools/protocol_version_check.py --update` and `docs/protocol_versions.md`.
- Services know no sessions, nodes or REST; sessions know services by `*_messages.h` only (`tools/tests/test_realm_service_boundaries.py`).
- Login server: two io threads, so `shared_ptr` and `Post`. Realm: one io thread, no blocking database calls in new routes that wait for a character.
- Claims: `EndUse` after every granted claim; what belongs to a character is written under its id as the database key.
- UI texts in all locales; German players are addressed with Ihr/Euch.
- Allman braces, tabs, `m_camelCase`, Doxygen on public members, copyright header.

## Review focus

- A player who is loading into the world when their character is renamed: refused as busy or renamed afterwards, never saved over. (Task 4)
- Two admins changing one character at once: the second sees the state after the first, not a stale one. (Task 4)
- Restoring a character whose old name another character took: asks for a name, changes nothing. (Task 4)
- The login connection breaks in the middle of a batch: no entry is lost or finished twice with harm. (Task 5)
- Names with umlauts in search, rename and hash. (Tasks 3, 4, 8)

---

### Task 1: Login server, realms and accounts

**Files:** `src/login_server/{database.h,mysql_database.*,login_http_handlers.*,web_client.cpp,realm_manager.*,realm.*}`,
`data/login/updates/20261225_1_account_deletion.sql`, `data/login/login_db_schema_full.sql`, `src/tests/login_server_tests/{mock_database.h,test_http_handlers.cpp}`

**Produces:**

```cpp
struct AccountDeletion { uint64 id = 0; uint64 token = 0; uint64 accountId = 0; };
struct AccountDeletionBatch { bool isKnown = false; std::vector<AccountDeletion> entries; };
// IDatabase
virtual std::optional<uint64> DeleteAccount(const std::string& name) = 0;           // account id, nothing if unknown; throws on failure
virtual AccountDeletionBatch GetAccountDeletions(uint64 lastId, uint64 lastToken, uint32 limit) = 0; // lastId 0 is always known
virtual bool DeleteRealm(uint32 realmId) = 0;                                       // false if unknown
virtual bool SetRealmPassword(uint32 realmId, const std::string& s, const std::string& v) = 0;
virtual std::optional<std::string> GetRealmNameById(uint32 realmId) = 0;
// AccountListParams
std::vector<uint64> ids;   // only these accounts, when not empty
// RealmManager
void DisconnectRealm(uint32 realmId);
void NotifyAccountDeletionsAvailable();
```

- [ ] Tests `HandleDeleteAccount`: 200 and the mock got the name in capitals; 404 `ACCOUNT_DOES_NOT_EXIST`; 400 `MISSING_PARAMETER`; a connected player of the account is kicked with `AccountDeleted`.
- [ ] Tests `HandleDeleteRealm`, `HandleRealmPassword`: 200; 404 `REALM_DOES_NOT_EXIST`; 400 without or with a non-numeric `realm`; the password handler stores a verifier that matches `SHA1(NAME:PASSWORD)` for the realm's name.
- [ ] Test `/accounts?ids=1,2`: the ids reach `AccountListParams`; `ids=1,x` answers 400.
- [ ] Implement handlers and queries. `DeleteAccount` is one transaction that starts with `SELECT id FROM account_deletion_lock WHERE id = 1 FOR UPDATE`, so that ids
  are committed in order whichever connection runs it. The migration creates `account_deletion(id, account_id, token, deleted_at)` and `account_deletion_lock` with its one row.
- [ ] `login_server_tests.exe` green, commit.

### Task 2: Protocol between login server and realm

**Files:** `src/shared/auth_protocol/auth_protocol.h`, `src/login_server/realm.*`, `src/realm_server/login_connector.*`, `src/shared/protocol_fingerprint.json`, `docs/protocol_versions.md`,
`src/tests/login_server_tests/test_account_deletions.cpp`

**Produces:**

```cpp
login_realm_packet::AccountDeletionsAvailable = 0x05;  // empty
login_realm_packet::AccountDeletions = 0x06;           // uint8 isKnown, uint16 count, count * (uint64 id, uint64 token, uint64 account)
realm_login_packet::AccountDeletionsRequest = 0x04;    // uint64 lastId, uint64 lastToken
session_kick_reason::AccountDeleted = 3; session_kick_reason::CharacterChanged = 4;
constexpr uint32 AccountDeletionBatchSize = 100;
// LoginConnector
signal<void()> deletionsAvailable;                      // also after every successful login
signal<void(const AccountDeletionBatch&)> deletionsReceived;
bool RequestAccountDeletions(uint64 lastId, uint64 lastToken);   // false if not logged in
```

- [ ] Test: a logged-in realm that asks with (0, 0) gets the entries of the mock in order; with an unknown token it gets `isKnown = 0` and no entries; a realm that is not logged in is disconnected when it asks.
- [ ] Implement, bump, update fingerprint and document. `python tools/protocol_version_check.py` green, commit.

### Task 3: World nodes in the realm's REST API

**Files:** `src/realm_server/{database.h,mysql_database.*,web_client.cpp,cluster_report.*}`, `sessions/world_manager.*`, `rest_forms.*`, tests `test_cluster_report.cpp`, `test_rest_forms.cpp`

**Produces:**

```cpp
struct WorldListEntry { uint64 id; String name; String lastLogin; String lastIp; String lastBuild; };
virtual std::optional<std::vector<WorldListEntry>> ListWorlds() = 0;   // replaces ListWorldNames
virtual bool DeleteWorld(uint64 id) = 0;
virtual bool SetWorldPassword(uint64 id, const String& s, const String& v) = 0;
void ClusterReport::RemoveRegisteredNode(const String& name);
std::shared_ptr<World> WorldManager::GetWorldByWorldId(uint64 worldId);
std::optional<uint64> ReadId(const RestForm& form, const String& key);  // digits only, not 0
```

- [ ] Tests: a removed node is gone from the report and comes back when registered again; `ReadId` takes `"12"` and refuses `""`, `"0"`, `"12x"`, `"-1"`.
- [ ] `GET /worlds` asks placement (`ListNodes`) for the players; `POST /delete-world` answers 409 `NODE_HAS_PLAYERS` unless `force=1`, 404 `WORLD_NOT_FOUND`; `POST /world-password`. `CreateWorld` checks the name first.
- [ ] Commit.

### Task 4: Changing characters

**Files:** create `src/realm_server/services/administration/administration_messages.h`, `src/realm_server/sessions/character_administration.{h,cpp}`,
`src/tests/realm_server_tests/test_character_administration.cpp`; modify `messaging/{endpoint.h,message_ids.h}`, `database.h`, `mysql_database.*`, `services/directory/*`, `services/{friends,guilds,groups}/*`,
`modules/{realm_module.h,pet_module.*}`, `sessions/player.cpp`, `program.cpp`, `web_client.cpp`

**Produces:**

```cpp
enum class CharacterAction : uint8 { Delete, Restore, Rename, Purge };
enum class CharacterChangeResult : uint8 { Done, NotFound, InvalidName, NameInUse, Busy, NotDeleted, AlreadyDeleted, Failed };
struct ChangeCharacter { CharacterAction action; uint64 character; String name; uint8 isForced; /* purge an active one */ using Answer = CharacterChanged; };
struct CharacterChanged { CharacterChangeResult result; };
constexpr GameTime CharacterChangeLimit = 25 * constants::OneSecond;
struct RenameCharacter { uint64 character; String name; };      // worker to directory
struct CharacterRenamed { uint64 character; String name; };     // event of the directory

struct AdminCharacter { uint64 id; std::optional<uint64> account; std::optional<uint64> deletedAccount; String name; String deletedName; };
struct ICharacterAdminDatabase
{
	virtual std::optional<AdminCharacter> FindCharacter(uint64 id) = 0;
	virtual bool SoftDeleteCharacter(uint64 id) = 0;
	virtual CharacterChangeResult RestoreCharacter(uint64 id, const String& name) = 0;
	virtual CharacterChangeResult RenameCharacter(uint64 id, const String& name) = 0;
	virtual void PurgeCharacter(uint64 id) = 0;
	virtual CharacterPage ListCharacters(const CharacterQuery& query) = 0;
};
```

Order of a change: look the character up, check the request, if online send `KickAccount{account, CharacterChanged}`, claim, **look it up again**, change, tell the directory, `EndUse`.

- [ ] Tests (fake database, `MessageBusFixture`, `PendingWrites`): rename offline; rename online kicks with `CharacterChanged` and writes only after the claim; claim not granted within 15 s gives `Busy` and writes nothing;
  every path ends the claim; second change sees the first one's result; invalid name; `NameInUse` on restore changes nothing; purge of an active character gives `NotDeleted` unless forced; forced purge publishes `CharacterDeleted` first.
- [ ] Tests in friend, guild and group suites: `CharacterRenamed` changes the name in list or roster, sends it to who is online, and `RemoveFriend` / `RemoveFromGuild` find the new name.
- [ ] `PlayerManager` subscribes to `CharacterRenamed` on the worker and sends `NameQueryResult` to every player in the world. `OnCharacterDeleting` loses its `Player&`; the worker calls it on `CharacterDeleted`.
- [ ] Routes: `GET /characters`, `POST /delete-character`, `/restore-character`, `/rename-character`, `/purge-character`. Refusals as in the spec.
- [ ] Commit.

### Task 5: Working through the deletion list

**Files:** create `src/realm_server/services/administration/account_deletion_service.{h,cpp}`, `src/tests/realm_server_tests/test_account_deletion_service.cpp`,
`data/realm/updates/20261225_1_account_deletion.sql`; modify `services/directory/account_registry.*`, `directory_messages.h`, `database.h`, `mysql_database.*`, `program.cpp`, `web_client.cpp`

**Produces:**

```cpp
struct CloseAccount { uint64 account; using Answer = AccountClosed; };   // directory: refuse the account from now on, kick it, answer when its sessions are gone
struct AccountDeletionProgress { uint64 id = 0; uint64 token = 0; };
struct IAccountDeletionDatabase
{
	virtual std::optional<AccountDeletionProgress> LoadProgress() = 0;
	virtual void StoreProgress(const AccountDeletionProgress& progress) = 0;
	virtual std::vector<uint64> ListCharactersOfAccount(uint64 account) = 0;   // deleted ones too
	virtual void DeleteAccountData(uint64 account) = 0;
};
class AccountDeletionService { AccountDeletionService(MessageBus&, AsyncAccountDeletionDatabase&, std::function<bool(uint64, uint64)> request, Later later);
	void OnAvailable(); void OnReceived(const AccountDeletionBatch&); };
// messages: AskAccountDeletions -> AccountDeletionState { state: Working, Done, Blocked }, RestartAccountDeletions -> same
```

- [ ] Tests: two entries are done in order, progress stored after each; a busy character is retried after a minute and progress stays; an unknown last entry blocks and deletes nothing, also after a further `OnAvailable`;
  restart begins at (0, 0); a second batch is requested until one is empty; `OnAvailable` while working does not start a second run; a session that opens after `CloseAccount` is refused.
- [ ] Routes `GET /account-deletions`, `POST /account-deletions/restart`. Commit.

### Task 6: Client, bots, E2E, documents

**Files:** `src/mmo_client/game_states/world_state.cpp`, `data/client/Interface/GlueUI/*.lua`, `data/client/Locales/*/Localization.txt`, `src/e2e_client/scenario_engine.cpp`, `e2e/scenarios/admin_operations.lua`,
`docs/{login_server_api,realm_server_api,realm-services,deployment}.md`, `bruno/mmo-dev/`

- [ ] The name cache is cleared on world entry; both new kick reasons have texts in every locale.
- [ ] One scenario: rename seen by the other player, account deletion kicks, characters gone from the database.
- [ ] Documents and Bruno requests. Then the affected suites, `/gate`-tier check once at the end, whole-branch review.

### Task 7: Panel backend (`mmo-admin`, branch `feature/admin-operations`)

**Files:** create `backend/src/{passwordHash,realmClient}.ts`, `backend/src/routes/realm-admin.ts`; modify `routes/{accounts,realms}.ts`, `index.ts`

**Produces** (all but GET with `requireSuperAdmin`; passwords only in bodies):

```
DELETE /api/accounts/:name
DELETE /api/realms/:id                  also deletes the stored API config
PUT    /api/realms/:id/password         -> { passwordHash }
GET|POST /api/realms/:id/worlds         POST -> { passwordHash }
DELETE /api/realms/:id/worlds/:world?force=1
PUT    /api/realms/:id/worlds/:world/password -> { passwordHash }
GET    /api/realms/:id/characters?state&name&account&page   rows with accountName or null
DELETE /api/realms/:id/characters/:c    POST .../restore { name? }   PUT .../name { name }   DELETE .../permanently
GET    /api/realms/:id/account-deletions   POST .../restart
```

- [ ] `passwordHash(name, password)`: SHA1 of `NAME:PASSWORD`, only a-z capitalised, UTF-8. Checked against a config that a server accepts.
- [ ] Restore asks the login server whether the account exists. Limit of 30 s for character calls. 404 of an old server becomes 501 as on the cluster route. A 401 of a server never reaches the browser as 401.

### Task 8: Panel pages

**Files:** `frontend/src/pages/{Accounts,Realms,RealmDetail}.tsx`, new `RealmWorlds.tsx`, `RealmCharacters.tsx`, new `components/{ConfirmByName,PasswordHashResult}.tsx`, `api/realms.ts`, `api/accounts.ts`, `types.ts`, `App.tsx`, `CommandPalette.tsx`

- [ ] Pages and dialogs as in section 5 of the spec. Actions are hidden for admins who are not super admins.
- [ ] `npm run build` in both folders. Every action by hand in the browser against a local stack, including a realm that was offline during a deletion. Commit.
