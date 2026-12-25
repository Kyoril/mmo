# Build performance

What makes the C++ build fast, how it was measured, and what to look at when it gets slow again.

## In short

- **Always pass `-j`.** `cmake --build build --config Debug -j -t <targets>`. Without it MSBuild builds one
  project after another and leaves most cores idle.
- **Several sessions on one machine:** limit yourself, for example `-j 12 -- /p:CL_MPCount=12`. The first number
  limits the projects, the second the compiler processes of all projects together.
- **Precompiled headers are on by default with MSVC** (`MMO_PRECOMPILED_HEADERS`), off with gcc and clang. They live in
  [cmake/mmo_precompiled_headers.cmake](../cmake/mmo_precompiled_headers.cmake).
- **Ninja works too** and is a little faster than MSBuild. It needs a Visual Studio developer prompt (`vcvars64.bat`):
  `cmake -S . -B build -G "Ninja Multi-Config" ...`. A build directory cannot change its generator.

## Where the time went

Two thirds of the compile time was spent in about 300 files around `game_server` (its tests, the realm and the
world server), and in each of them almost all of it on headers: `realm_server/main.cpp` needed as long as
`realm_server/sessions/player.cpp`. Every such file parses asio, all generated game data classes (`proto_data/project.h`)
and, in tests, Catch, and then compiles the same inline functions from them again. That is what a precompiled
header takes away, so moving code between headers and source files would have gained far less.

## Precompiled headers

Four header sets, each compiled once by a small host target (`pch_*`) and shared by its group:

| Set | Contains | Used by |
|---|---|---|
| `pch_game_data` | standard library, asio, `proto_data/project.h` | `game_server`, the servers, `bot_core`, `e2e_client`, on Windows also `mmo_edit` |
| `pch_game_data_tests` | the same plus Catch | test suites of those |
| `pch_std` | standard library | client libraries with many files |
| `pch_std_tests` | the same plus Catch | the other larger suites |

- A set costs 160 to 520 MB of disk in a Debug build (about 1.4 GB together). Give a target an existing set
  instead of adding one.
- Only headers that rarely change belong in a set: touching one rebuilds every target that uses it.
- A source file still has to include what it uses. Precompiled headers hide a missing include; building with
  `-DMMO_PRECOMPILED_HEADERS=OFF` shows it.
- A new test suite with more than a handful of files gets one line in the list, nothing in its own `CMakeLists.txt`.

- **gcc does not gain from them.** Compiling the same eight files with and without (gcc 13, CPU time, alternating),
  only one was clearly faster with the header: gcc spends 1.6 s or more per file on loading the 420 MB set, often
  more than on parsing what the file includes. A whole build took 949 s with and 794 s without them.
- Trying them with gcc anyway: it rejects a header when a macro on the command line differs from the one the
  header was built with, and says so only as a warning (`-Winvalid-pch`). zlib's public `_LARGEFILE64_SOURCE`
  did that to 510 files. clang stops with an error in that case.

## Measurements

2026-12-23, 32 logical cores, 64 GB, Debug, limited to 12 compiler processes. Targets: `login_server realm_server
world_server e2e_client all_tests`. Other sessions were building at the same time, so the average CPU load of the
whole machine is part of every number; differences below about 20 % mean nothing.

| Full build | Time | CPU load |
|---|---|---|
| MSBuild without `-j` (as before) | 724 s | 59 % |
| MSBuild without `-j`, precompiled headers | 330 s | 28 % |
| MSBuild with `-j 12`, precompiled headers | 207 s | 46 % |
| Ninja | 384 s | 49 % |
| Ninja, precompiled headers | 152 s | 51 % |

| Rebuild after touching | MSBuild before | MSBuild now | Ninja before | Ninja now |
|---|---|---|---|---|
| nothing | 24 s | 17 s | 2 s | 2 s |
| one `.cpp` in `game_server` | 44 s | 24 s | 10 s | 4 s |
| `game_unit_s.h` | 425 s (92 % load) | 82 s | 149 s | 34 s |
| `spells.proto` | 397 s (68 % load) | 154 s | 295 s (80 % load) | 61 s |

The 174 files of the editor went from 233 s to 52 s (MSBuild, `-j 12`). A plain `-j` on all 32 cores never had less
than 12.9 GB of memory free, with other builds running.

## What was tried and dropped

- **Unity builds.** The old switch did not even configure. CMake's own unity build fails for protobuf, freetype,
  expat, lua, zlib and Recast and for at least twelve of our libraries (same names in anonymous namespaces, macros
  leaking between files). It would solve the same problem as the precompiled headers, with worse incremental builds.
- **Splitting headers.** Candidates from the include graph, with the number of files that would stop including the
  second header: `world_instance.h` to `nav_mesh/map.h` (188), `game_object_s.h` to `world_instance.h` (96),
  `game_player_s.h` to `game_unit_s.h` (64), `timer_queue.h` to asio (55). Not done: with precompiled headers there
  is little left to gain from them on Windows. They would help gcc, too.
- **`WIN32_LEAN_AND_MEAN` for the whole tree.** expat loses the declaration of `malloc` and truncates pointers.

## Finding out what is slow

- Ninja writes the time of every step into `build/.ninja_log`.
- `cl /Bt+ /d1reportTime` on one file prints the time per header, class and function.
- `vcperf` (ships with Visual Studio) records a whole build for Windows Performance Analyzer; it needs an
  administrator prompt.
