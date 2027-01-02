# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

Custom MMO game engine and server ecosystem built in C++17. Three independent server tiers (login, realm, world), a native 3D game client (D3D11 on Windows / Metal on macOS), an ImGui-based editor, and a Lua scripting layer. WoW-inspired architecture with no third-party engine dependency.

## Implemented Gameplay Features

The following systems are fully implemented and should not be suggested as future work:

- **Quest system** — including quest tracker UI and objective tracking
- **Talent system** — fully playable in-game
- **Action bar** — with cooldown display
- **Minimap**
- **Chat** — significantly enhanced
- **Loot UI** — including group loot distribution
- **Inventory system** — refactored with command pattern and strong types
- **Spell visualizations & animations**
- **Terrain hole system**
- **Foliage & particle systems**
- **Unit stat system** — creatures use stat formulas instead of hardcoded values
- **Asset browser** — visual thumbnails, text search, drag & drop from browser into viewport
- **World map** — OpenMap-style continuous zoomable map (baked art pyramid crossfading into minimap tiles, zone labels/hover), party and guild members on world map and minimap (edge-clamped when out of range); see [docs/world-map.md](docs/world-map.md)
- **Cutscenes** — camera flights through the world as data (shots, keyframes, sounds, subtitles), intro on a new character's first world entry, `PlayCutscene` trigger action, server point of view that follows the camera; see [docs/cutscenes.md](docs/cutscenes.md)
- **World shards** — persistent maps run in one or more parallel shards on the world nodes; the realm assigns players (group, last shard, company, language), moves group members together and runs the login queue; between nodes with a public address characters change shards without a loading screen; shards with players close after a countdown, half-empty ones merge on their own and nodes can be retired; production runs two world nodes and up to two shards per map (`compose.yml`); see [docs/world-shards.md](docs/world-shards.md)
- **Tutorial** — guided first quest plus one-time hints when something new comes up, progress per account, off switch and reset in the options; hints are Lua data; see [docs/tutorial.md](docs/tutorial.md)
- **Interface sounds** — hover, click, windows, drag and drop, loot, social events; frames name a `SoundSet`, scripts call `PlayUISound`; see [docs/ui-sounds.md](docs/ui-sounds.md)
- **Zones inside buildings, zone sound by day and night** — areas of world models override the terrain's zone (inns with name and tavern music), zones have separate music and ambience for the night with a crossfade; see [docs/zone-audio.md](docs/zone-audio.md)
- **Guests of the inns, hearths and chimney smoke** — creatures sit down at waypoints and get up again (facing and stand state per waypoint, chair pose per spawn), conversations by triggers, fires and smoke as prop kits; see [docs/inns.md](docs/inns.md)
- **Pet system** — temporary swarms and persistent (stored, nameable, class-locked) pets, taming, pet AI, pet frame/bar, GM pet commands; authoring guide in [docs/pets.md](docs/pets.md)
- **Bag slots and realm bags** — characters buy up to four more bag slots; realm bags (German: Realm-Taschen) are bought slots whose bags and items all characters of an account share on a realm, handed from one to the next once it is saved; see [docs/bag-slots.md](docs/bag-slots.md)
- **Performance display** — optional line in the corner with frame rate, latency to realm and world node (ping packets) and traffic, tooltip with all values, off by default; see [docs/performance-display.md](docs/performance-display.md)

## Agentic Workflow

- All agent implementation work happens on a `feature/<topic>` branch (use a worktree
  for parallel sessions). Direct commits to `develop` are reserved for trivial
  data/docs tweaks the user explicitly requests.
- The quality gate has three tiers (`tools/gate/verify.ps1 -Tier fast|full`):
  - **Merge (fast):** `/ship` merges a feature branch into `develop` after a green fast
    gate for HEAD — protocol check, build, unit tests, tool tests, on Windows only. Linux is
    checked by GitHub (after every push to `develop` and in the nightly); a red nightly is
    fixed by a session of its own. `-Linux` adds the WSL check for a change that is likely to
    upset gcc. The gate runs only the steps the branch's changes against the local `develop`
    can affect (`tools/gate/select_steps.py`): a Python tool or E2E change skips the C++ build
    and runs that tool's tests, a change under `src/` skips the tests of tools that do not
    read `src/`, a docs change runs the protocol check alone; `deps/`, `cmake/` or unknown
    files run everything (`-All` forces it). C++ suites and tool tests run in parallel.
  - **Run the gate once per branch**, right before merging, on the final commit. Not after
    every step, not again because `develop` moved, not to be sure: while working, run the
    suite you touch. One gate runs at a time on the machine, the others wait for it.
    It runs the gate itself when needed. `/gate` runs the same check on demand;
    `/gate full` adds E2E and a code review for risky changes.
  - **Nightly (full):** the GitHub "Nightly Release" workflow (below) runs the full gate
    including E2E on `develop`, on Linux, before it builds and publishes anything. There is
    no local nightly anymore.
  - **Release (full):** `/release` (`tools/gate/release_check.ps1`) runs the full gate for
    an exact commit on demand, in the gate worktree `H:/mmo-nightly`, which no session may
    use or edit (it is created when needed).
- After `/ship` merged a green branch, the session pushes `develop` itself:
  `git push --recurse-submodules=check origin develop` (the user's standing permission since 2026-12-30). Nothing
  else is pushed without being asked: no other branch, no data submodule, never with force. What is pushed reaches
  players the next morning. The bug loop has its own auto-ship path (below).
- At session start, surface to the user before starting new work: the newest finished
  nightly if it failed (`gh run list --workflow nightly-release.yml --branch develop -L 5`;
  quote the failing step from `gh run view <id> --log-failed`), or the fact that no run
  finished in the last 48 h (the nightly is not running). Local reports land in
  `tools/gate/reports/` (`release-*.json`, bug loop, weekly content audit).
- `.claude/settings.local.json` (htex MCP config) does not follow git worktrees, so
  parallel worktree sessions run without it.
- **Deploy (nightly):** `.github/workflows/nightly-release.yml` gates develop on Linux and
  publishes a `nightly-*` release; `mmo-deployer` on the root server ships it at 04:45 with a
  15-minute realm countdown and rolls back on failed health checks. Anything merged to
  develop reaches players the next morning — see [docs/deployment.md](docs/deployment.md).
- **Feedback loop** (files and task still say bug loop): the scheduled task "MMO Bug Loop" runs `tools/bugs/bug_loop.py`, which works
  the bug API backlog (see [docs/bug-loop.md](docs/bug-loop.md)). It owns its worktree `mmo-bugloop`
  and `mmo-bugloop-runtime` (siblings of the main checkout unless `MMO_BUGLOOP_WORKTREE` /
  `MMO_BUGLOOP_RUNTIME` say otherwise); no session may use or edit them. It may push `develop` and the
  data submodules' `master` to origin on its auto-ship path only, and `bugfix/<id8>` branches of its own
  CI emergency tickets for verification (deleted afterwards), plus a backup of every parked branch as
  `refs/bugloop/bugfix/<id8>` (origin and the data repos; not a branch, so no CI run; deleted once
  shipped, merged or discarded). Its merges are titled
  `Merge bugfix/<id8> (bug-loop, ...)`. Parked fixes are `bugfix/<id8>` branches: review them,
  then `/ship` (fetch `refs/bugloop/bugfix/<id8>` first if the loop parked it on another machine). Nothing in `tools/bugs/` may be changed by the loop itself; such changes go
  through a normal feature branch.
- At session start, also surface: `artifacts/bug-loop/BREAKER` if it exists (quote it), and from
  the newest `tools/gate/reports/bugloop-*.json` (not `bugloop-dry-*`) the `parked` and `abuse`
  outcomes. `python tools/bugs/bug_loop.py status` (from the main checkout) shows what the loop is
  doing right now, its busy/idle/paused mode, and whether its process still runs.

## Network Protocol Changes

Any change to what goes on the wire — an opcode added, removed, renumbered or reordered, a
packet payload changed, framing or the game cipher touched — requires bumping
`mmo::auth::ProtocolVersion` and/or `mmo::game::ProtocolVersion`, then running:

```bash
python tools/protocol_version_check.py --update
```

Without the bump, incompatible peers are not rejected — they authenticate and then misparse
each other. `tools/protocol_version_check.py` runs as the first step of the gate and fails
on changes it can see; it cannot see a payload change inside a handler, so that case still
needs judgement. Record the bump in [docs/protocol_versions.md](docs/protocol_versions.md).

## Material Compiler Version

Any change to the shader code the material compiler generates (`MaterialCompilerHlsl`, the
material graph nodes' code generation, or a platform backend such as `ShaderCompilerMetal`)
requires bumping `material_compiler_version::Generator` in `src/shared/graphics/shader_build_info.h`,
or that platform's backend version in `GetBackendVersion`. Without the bump, stale shaders are not
detected in editors and development clients, and their caches keep serving the old code. Releases
always cook fresh shaders, see [the content cooking design](docs/superpowers/specs/2026-10-31-content-cooking-design.md).

## Build Commands

### Prerequisites
- CMake 3.12+
- OpenSSL (system)
- MySQL/MariaDB client libraries
- **Linux:** `gcc-13 g++-13 libmysqlclient-dev uuid-dev`
- **Windows:** dependencies installed system-wide (no vcpkg)

### Configure and Build (Linux / servers only)
```bash
git submodule update --init
mkdir build && cd build
cmake ../
make
```

### Configure (Windows — full stack)
```powershell
cmake -S . -B build `
  -DMMO_BUILD_CLIENT=ON `
  -DMMO_BUILD_EDITOR=ON `
  -DMMO_BUILD_TOOLS=ON `
  -DMMO_WITH_DEV_COMMANDS=ON
```

The primary workflow on Windows is **Visual Studio**: open the generated solution from `build/`, then build the whole solution or press F5 to build and run the active target.

For command-line builds:
```powershell
cmake --build build --config Release -j       # build everything
cmake --build build -j -t <targetname>        # build a specific target, e.g. world_server
```
Always pass `-j`: without it MSBuild builds one project after another. With several sessions building at
once, limit it: `-j 12 -- /p:CL_MPCount=12`. More in [docs/build-performance.md](docs/build-performance.md).

### Key CMake Options
| Option | Default | Purpose |
|---|---|---|
| `MMO_BUILD_CLIENT` | ON (Win), OFF (other) | Build the game client |
| `MMO_BUILD_EDITOR` | OFF | Build ImGui editor (requires ASSIMP) |
| `MMO_BUILD_TOOLS` | OFF | Build hpak_tool, nav_builder, update_compiler |
| `MMO_BUILD_TESTS` | ON | Build Catch2 unit tests |
| `MMO_WITH_DEV_COMMANDS` | OFF | Enable GM dev commands in servers |
| `MMO_PRECOMPILED_HEADERS` | ON (MSVC), OFF (other) | Shared precompiled headers for the heavy targets, see [docs/build-performance.md](docs/build-performance.md) |
| `MMO_DISABLE_ITERATOR_DEBUG` | ON | Disable MSVC iterator debugging (faster debug builds) |

Binaries go to `bin/`, libraries to `lib/`.

### Run Tests

Tests live in `src/tests/<library>_tests/`, one executable per library. Build them all with
the `all_tests` target and run them with CTest:

```bash
cmake --build build --config Debug -t all_tests
cd build && ctest -C Debug --output-on-failure
```

Individual suites are still ordinary executables in `bin/` (`bin/Debug/` on Windows), so
`./bin/math_tests "[aabb_tree]"` works for narrowing down a single failure.

### Which Test to Write

Tests guard against regressions in what matters. They are not proof of work, and every slow one is
paid for again by every later session. Pick the cheapest level that can catch the mistake:

1. **Unit test** (`src/tests/<library>_tests/`), the default for rules: spells, auras, procs, combat
   formulas, AI decisions, loot, quest state, session logic. If the code is hard to reach from a unit
   test, move the rule into a class that is not.
2. **Data test** (`tools/tests/test_*.py`) for authored content: quest chains, encounter triggers,
   spawns, rewards. Check the data; do not play it.
3. **E2E scenario** (`e2e/scenarios/`) only for what needs real servers: login, relog and
   persistence, transfers between nodes and shards, the packet exchange of client and server. Before
   adding one, look for an existing scenario that can take one more assert. A new one runs under 20
   seconds and says in its header why a unit test cannot cover it. Longer playthroughs go to
   `e2e/playtests/`, which no gate runs.

- Test the behaviour that would hurt if it broke, once, at one level. No test per getter, no second
  test of a rule another suite already covers, no scenario for a talent, a proc or a single quest.
- No fixed waits. Drive the clock or call the update directly; where real time is unavoidable, wait
  for the condition with a generous limit, never for an exact duration. The suites run in parallel.
- While working, run the suite you touch (`bin/Debug/game_server_tests.exe "[tag]"`), not the gate.

### Adding a Suite

**Adding a suite** costs one folder. Create `src/tests/<library>_tests/`, add a
`CMakeLists.txt` whose only content is `mmo_add_test(<library>_tests <libs...>)`, and add
one `add_subdirectory` line to `src/tests/CMakeLists.txt`. The macro globs the directory
recursively, links Catch2's shared main, and registers the suite with CTest and with
`all_tests` — the gate and CI pick it up with no further edits. A suite that has to wait for real
time takes `SHARDS <n>` and runs as `n` parallel processes. Suites needing a graphics
device go inside the `MMO_BUILD_CLIENT OR MMO_BUILD_EDITOR` guard; everything else must
keep building on the headless Linux server build.

### End-to-End Gameplay Tests (Windows)

For what only a real server stack can show; see "Which Test to Write" first. The E2E harness runs
against a real, isolated server stack with a
headless Lua-scripted client — see [e2e/README.md](e2e/README.md) for the scenario API.

```powershell
$env:MMO_E2E_MYSQL_PASSWORD = "<mysql password>"
cmake --build build -t e2e_client login_server realm_server world_server --config Debug
powershell -File tools/e2e/e2e_run.ps1        # up -> all scenarios -> down; exit 0 = green
```

Scenarios live in `e2e/scenarios/*.lua`; results (JSONL transcripts + `summary.json`)
land in `e2e/runtime/logs/`. The test stack uses its own ports and throwaway databases,
so it coexists with a running dev stack. Requires `MMO_WITH_DEV_COMMANDS=ON`.

## Architecture

### Server Tiers

**Login Server** (`src/login_server/`) — Authentication gateway and realm registry.  
Flow: Client authenticates via SRP6a → receives realm list → selects realm.  
Ports: auth 3724, realm connector 6279, REST 8090.  
DB: `mmo_login`

**Realm Server** (`src/realm_server/`) — Character management and world routing.  
Flow: Authenticated client → character list → enters world → routed to world node.  
Usually one process. It can also run as a hub (`hub.h`: services, login server, REST) and several workers (`worker.h`: client connections), see [docs/realm-services.md](docs/realm-services.md).  
Ports: game 8130, world connector 6280, REST 8092.  
DB: `mmo_realm_01`

**World Server** (`src/world_server/`) — Authoritative game simulation (movement, combat, spells, AI, quests, inventory).  
The world server connects *upstream* to the realm server on startup and must be pre-registered via REST.  
DB: `mmo_world_01`

All three servers follow the same program pattern: `main.cpp` → `Program::run()` → `asio::io_service` event loop with a separate DB thread.

### Server Registration Flow
1. Create realm at login server: `POST http://localhost:8090/create-realm`
2. Create world node at realm server: `POST http://localhost:8092/create-world`
3. Configure SHA1 password hashes in server config files.

REST API collections for all servers are in `bruno/mmo-dev/`.

### Shared Library Layer (`src/shared/`)

The bulk of the engine logic lives here as static libraries consumed by all executables:

| Layer | Key libraries |
|---|---|
| Foundation | `base/` (typedefs, signals, timers, SHA1, BigNumber), `log/`, `math/`, `binary_io/` |
| Networking | `network/` (ASIO templates), `auth_protocol/`, `game_protocol/` (with `GameCrypt`), `http/`, `web_services/` |
| Data | `proto_data/` (50+ .proto files), `mysql_wrapper/`, `client_data/`, `simple_file_format/` |
| Game logic | `game/` (items, spells, auras, maps), `game_server/` (server-side objects, AI, inventory), `game_client/` (client-side objects) |
| Rendering (client/editor only) | `graphics/` + `graphics_d3d11/` / `graphics_metal/`, `scene_graph/`, `terrain/`, `deferred_shading/`, `frame_ui/` |
| Audio | `audio/` + `fmod_audio/` (Win) / `null_audio/` |
| Navigation | `nav_mesh/`, `nav_build/` (Recast), `paging/` |
| Custom formats | `hpak/` (archive), `tex/` (texture), `simple_file_format/` (config) |

### Key Abstractions

**`FieldMap<T>`** (`src/shared/game/field_map.h`) — All game objects (units, players, items) expose their replicated properties through an indexed field map. This is the network serialization layer — only changed fields are sent on update.

**`signal<>` / `scoped_connection`** (`src/shared/base/signal.h`) — Observer pattern used everywhere for event handling. `scoped_connection` auto-disconnects on destruction, making lifetime management safe.

**`AbstractConnection<Protocol>`** (`src/shared/network/connection.h`) — Header-only ASIO template. Packet handling is via `IConnectionListener::connectionPacketReceived()` returning `PacketParseResult` (Pass / Block / Disconnect).

**`NonCopyable`** (`src/shared/base/non_copyable.h`) — Base class for all resource-managing objects.

**`RealmModule`** (`src/realm_server/modules/realm_module.h`) — Realm-side gameplay features (friends, guilds, bug reports) live in a module that registers its own client packet handlers and reacts to session hooks, instead of in `Player`. New realm features go here: add a folder-local module, register it in `program.cpp`, and give it a `game::Subsystem` (`src/shared/game/subsystem.h`) so it can be switched off at runtime (`subsystem <NAME> off`, realm `POST /subsystem`). Per-character state belongs in the module, keyed by guid. State that several players share belongs in a service (`src/realm_server/services/`), which modules reach by messages only; see [docs/realm-services.md](docs/realm-services.md).

**Game object naming convention**: server-side objects end in `_s` (e.g., `GameUnitS`, `GamePlayerS`); client-side end in `_c` (e.g., `GameUnitC`, `GamePlayerC`).

### Lua Scripting

Server scripts live in `data/scripts/`. Register creature event hooks with `RegisterCreatureScript(entryId, scriptTable)`. The script table provides callbacks: `OnGossipHello`, `OnGossipSelect`, `OnQuestAccept`, `OnQuestComplete`, etc.

## Database Migrations

Modifying the databases for the login server or realm server are automated. To create a new database migration you create a new .sql file with mysql syntax to do the db migration. The filename needs to be in the format "YYYYMMDD_OrderNumber_ChangeDescriptionShort", where OrderNumber is just used to ensure execution order in case of multiple migrations at the same date.

The file name is added to the databases "history" table with the filename (without .sql) as the migration names already applied.

When you create a database migration, and you want to also include the changes in the "*_db_full.sql", you need to add the INSERT call in the history table there as well, otherwise the server will try to apply the update you already applied a second time on server launch, which might fail (due to tables already existing, or being in a wrong state).

Migrations must be **additive**: the previous server build must keep working on the new
schema (add tables/columns; drop or rename only in a later release). Nightly deploys roll
back automatically by redeploying the previous images on the already-migrated database, so
a destructive migration turns a rollback into an outage.


## Localization

UI strings are localized. Localized strings are in formatted text files located in data/client/Locales/<locale_code>/Localization.txt.

UI lua files and xml files should not contain hardcoded strings, but string constants which then will be used as a key in Localization.txt.

If you add or modify localized strings, add them in all locales (at least as a placeholder).

### Names in translated texts

A text calls a spell, creature, item, place, quest or class by the name it has in that language.

- **Spell and talent texts** never contain the name of another spell. They write `$77n`, and the client puts
  in the name of spell 77 in the player's language (`$n` = the spell itself).
- **Everything else** (quests, gossip, triggers, tips, interface strings) has no placeholder. Look the names
  up first: `python tools/localization/name_check.py --names "Thalric Stonehammer" Haven`.
- **German** says Ihr/Euch to the player, never du (the check finds du/dich/dir/dein, not a bare "Nimm").
- **After every change to such a text or to a name** run `python tools/localization/name_check.py`. It must
  print "All names are consistent."; `tools/tests/test_localized_names.py` checks the same in the gate.
  Deliberate deviations go into `tools/localization/name_check_exceptions.json` with their reason.

### UI iteration without the client

`ui_test` (`cmake --build build --config Release -t ui_test`) renders GlueUI/GameUI with the real
frame_ui code outside the client, hot-reloads XML/Lua/TOC changes, and writes
`artifacts/ui_test/latest.png` plus `status.json` (errors, unmocked API calls) after every load.
The client's C++ Lua API is replaced by Lua mocks in `tools/ui_test/mocks/`; window states are
scenarios in `tools/ui_test/scenarios/`. Use it to check UI changes visually — see
[tools/ui_test/README.md](tools/ui_test/README.md).

Text property values in XML are automatically localized. In lua, you should use the `Localize("KEY")` method. If a key is not available in the current locales Localization.txt file, the KEY is printed as is.


### Game Data

All static game data (spells, items, creatures, quests, maps, etc.) is defined in Protobuf schemas at `src/shared/proto_data/*.proto`. The compiled data is loaded by the realm and world servers at startup from `data/editor/`.

The files are binary. `python tools/data_diff/gamedata.py diff [OLD [NEW]]` shows what changed in them
in readable form (default: newest nightly against the files on disk), and `gamedata.py setup` teaches
`git diff` and `git merge` to handle them in a checkout; see [tools/data_diff/README.md](tools/data_diff/README.md).

### Docker / Server Deployment

Three Dockerfiles: `Dockerfile.login_server`, `Dockerfile.realm_server`, `Dockerfile.world_server`. Orchestrated via `compose.yml`. Environment variables for MySQL connection, REST API credentials, realm/world registration hashes.

## World Building and Art Direction

Before any work on how the world looks (terrain, forests, water, roads, places, props, buildings, models and textures
for them, zone light), read [docs/world/art-direction.md](docs/world/art-direction.md) and follow it. In short: warm,
painted and stylized like Oakenshire today; ground plants in the colour of the ground; a strong warm sun instead of much
ambient light, subtle beams; composed forests with room to play instead of evenly spawned trees; large, deep waters next
to small brooks; every object placed for a reason. Build one piece, show it next to Oakenshire, then roll it out. New
verdicts of the user on the look of the world go into that file.

## Code Style

From `copilot-instructions.md` and `cmake/mmo_options.cmake` — enforced project-wide:

- **Braces:** Allman style — every `{` and `}` on its own line.
- **If blocks:** Always use braces, even for single-line bodies.
- **Indentation:** Tabs.
- **Member variables:** `m_camelCase` prefix.
- **Methods (public and private):** `PascalCase` — `GetLevel()`, `IsAlive()`, `SetPosition()`.
- **Local variables / free functions in anonymous namespaces:** `camelCase`.
- **Files:** `snake_case.cpp` / `snake_case.h`.
- **Headers:** `#pragma once` universally, Doxygen documentation on all public members.
- **Copyright header:** `// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.` on every source file.
- **Namespace:** Root is `mmo`; enum pseudo-namespaces use the pattern `namespace unit_state { enum Type { ... }; }`.

## Client Threading

The client uses a fork-join worker pool (`src/shared/base/task_system.h`) — "parallel
islands inside a single-threaded frame". Worker code must never touch `signal<>`, Lua,
`GraphicsDevice`, or resource managers; logging is safe (buffered off-main). See
[docs/threading.md](docs/threading.md) before adding any threaded code.

## Server Threading

Servers never initialize the TaskSystem. Beyond that the tiers differ, and the difference
matters:

- **Login server** — two io threads. Anything reaching across sessions must hop onto the
  target's strand via `AbstractConnection::Post`. Session lookups return `shared_ptr`, never
  raw pointers: the manager's mutex protects the list, not the lifetime of what comes out of it.
- **Realm and world servers** — single-threaded io, and they *depend* on it. Cross-session
  access uses raw `Player*` taken from the managers in ~30 places. Raising either tier's thread
  count requires doing the login server's `shared_ptr` + `Post` work there first. Raising the world tier's thread count also needs a `dtNavMeshQuery` per thread, because instances share one per map.
- **Database** — login and realm use a `DatabasePool` (`src/shared/base/database_pool.h`,
  `poolSize` connections, one thread each). Work is routed by key: same key, same FIFO queue,
  so per-character/account ordering holds, but different keys run concurrently on separate
  connections and can contend in InnoDB. Realm connections use READ COMMITTED to avoid gap-lock
  deadlocks in "DELETE WHERE owner, then INSERT" saves; keep new multi-row saves keyed by owner.
  On the realm, a character or an account is given to its next user only when the queue of its key is
  worked off (`AfterWrites`), so save under that key and before `CharacterClaims::EndUse`.
- **Nav mesh streaming (world server)** — nav mesh, static collision and water are loaded once per
  map (`MapStaticData`, handed out by `WorldInstanceManager`'s `MapStaticDataRegistry`) and shared by
  every instance of it; the first instance of a map starts a short-lived `nav::PageStreamer` thread
  that only reads page files through the asset registry, and the registry installs pages in 4 ms
  slices per tick, once per map. All instances share one `dtNavMeshQuery`, so nav queries are world
  thread only. Door state lives per instance in a `nav::InstanceQueryFilter`. Until a map is
  complete, `NavMapData` path/random-point queries load the pages they touch on demand, so
  any new nav query must go through `EnsureNavLoaded` first.
- **Map loading (world server)** — static collision and water come from thousands of small files, which
  takes long while no file is in the system's cache. `MapStaticDataRegistry::Prepare` loads them on a
  thread of its own (with short-lived reader threads, `parallel_load.h`), started for the hosted
  persistent maps when the node starts and otherwise when the realm orders a shard; the shard opens in a
  later world tick (`CreateInstanceWhenLoaded`). Never load a persistent map on the world thread: a node
  that is silent for 15 s counts as dead. These threads only use the asset registry and the log.

Anything owning an asio timer, acceptor, or work guard needs a `Stop()` wired into its tier's
shutdown handler, or the process will not exit. Verify with `python tools/shutdown_check.py`.
See [docs/testing-servers.md](docs/testing-servers.md).

## Error Handling

No exceptions (`SIMPLE_NO_EXCEPTIONS`). Use these macros from `src/shared/base/macros.h`:

- `ASSERT(x)` — debug invariant check.
- `VERIFY(x)` — assert in debug, evaluate-only in release.
- `UNREACHABLE()` — marks impossible code paths.
- `DLOG()` / `WLOG()` / `ELOG()` — debug / warning / error log output.

## Type Aliases

Defined in `src/shared/base/typedefs.h` and available globally:

```cpp
uint8, uint16, uint32, uint64   // unsigned
int8, int16, int32, int64       // signed
ObjectGuid  // uint64 — unique game object ID
GameTime    // uint64 — milliseconds
```

## Custom CMake Macros

`cmake/mmo_macros.cmake` provides convenience macros used in every `CMakeLists.txt`:

- `add_lib(name)` / `add_lib_recurse(name)` — static library from current directory.
- `add_exe(name)` / `add_exe_recurse(name)` — console executable.
- `add_gui_exe(name)` / `add_gui_exe_recurse(name)` — GUI/windowed executable (WIN32 + MACOSX_BUNDLE).

The `_recurse` variants scan subdirectories and automatically filter out `win/` folders on non-Windows and `macos/` folders on non-macOS.
