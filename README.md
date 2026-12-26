![Linux Servers](https://github.com/Kyoril/mmo/workflows/Linux%20Servers/badge.svg)  ![Discord](https://img.shields.io/discord/914458874034135072?label=discord)

If you want, you can support me on [ko-fi](https://ko-fi.com/kyoril)!

Character Selection             |  Group combat with spell effects
:-------------------------:|:-------------------------:
<img src="./screenshots/char_select.png" width="600">  |  <img src="./screenshots/party_combat_holy_fire.png" width="600">
Boss loot with group loot rolls  |  Party chat
<img src="./screenshots/boss_loot_roll.png" width="600">  |  <img src="./screenshots/party_chat.png" width="600">
Character sheet and inventory  |  Talents
<img src="./screenshots/character_inventory.png" width="600">  |  <img src="./screenshots/talents.png" width="600">
Spawn Editor        |  Unreal inspired material graph editor with PBR support
<img src="./screenshots/spawn_editor.png" width="600">  |  <img src="./screenshots/material_editor.png" width="600">
World Editor with Deferred Shading | 
<img src="./screenshots/world_editor.png" width="600">  |  <img src="./screenshots/editor_shadowmapping.png" width="600">


# What is this project about?
This project is an open-source engine and server ecosystem for building an MMORPG from scratch in C++, without a third-party game engine. It contains:

* Login, realm and world servers
* A native 3D game client (Direct3D 11 on Windows, Metal on macOS)
* A game editor for worlds, models, materials and game data
* Tools to build, distribute and update a game
* A playable sample game

The goal is a vertical slice of an MMORPG: one complete, polished part of a game that shows every system working together. It is not meant to become a massive commercial game.

# Documentation
The [wiki](https://github.com/Kyoril/mmo/wiki) contains the full documentation. Good starting points:

* [Getting Started](https://github.com/Kyoril/mmo/wiki/Getting-Started)
* [Building from Source](https://github.com/Kyoril/mmo/wiki/Building-from-Source)
* [Running a Local Server](https://github.com/Kyoril/mmo/wiki/Running-a-Local-Server)
* [Game Editor](https://github.com/Kyoril/mmo/wiki/Game-Editor)
* [Contributing](https://github.com/Kyoril/mmo/wiki/Contributing)
* [Running a realm of several processes](docs/realm-operations.md)

# Contact
If you want to contact the author of this project, feel free to join the Discord server at: https://discord.gg/WQEbswvMZG

# Supported platforms

| Component | Windows | Linux | macOS |
|---|---|---|---|
| Login, realm and world server | Yes | Yes | Yes |
| Game client | Yes (Direct3D 11) | No | Yes (Metal, Apple Silicon) |
| Editor | Yes | No | No |

There are no plans for a Linux client.

# What do I need to build?

* A 64-bit operating system
* A C++20 compiler: Visual Studio 2022 on Windows, GCC 11 or newer on Linux (GCC 13 recommended), Apple Clang on macOS
* CMake 3.12 or newer for the servers, 3.16 or newer for the client and the editor
* The MySQL or MariaDB client library
* OpenSSL development files
* Git
* Internet access, because the first configure downloads dependencies

# How to build on Windows
Clone the repository, configure it and build it:

```powershell
git clone https://github.com/Kyoril/mmo.git
cd mmo
git submodule update --init
cmake -S . -B build -DMMO_BUILD_CLIENT=ON -DMMO_BUILD_EDITOR=ON -DMMO_BUILD_TOOLS=ON
cmake --build build --config Release -j
```

You can also open the generated solution in `build/` with Visual Studio. The programs are written to `bin/`.

These options select what is built in addition to the servers:

* `MMO_BUILD_CLIENT`: The game client (on by default on Windows)
* `MMO_BUILD_EDITOR`: The editor
* `MMO_BUILD_TOOLS`: Tools for archives, navigation meshes and updates
* `MMO_BUILD_LAUNCHER`: The launcher, which downloads and patches the game client

# How to build on Linux
Only the servers are supported on Linux:

```bash
sudo apt-get install gcc-13 g++-13 cmake git zlib1g-dev libzstd-dev libssl-dev \
  libmariadb-dev-compat uuid-dev
git clone https://github.com/Kyoril/mmo.git
cd mmo
git submodule update --init
export CC=gcc-13 CXX=g++-13
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
```

See [Building from Source](https://github.com/Kyoril/mmo/wiki/Building-from-Source) for macOS, all options and the build targets.
