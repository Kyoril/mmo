# This file contains possible config options for the cmake project


# ===============================================================================
# OPTION DEFINITIONS
# ===============================================================================

# If enabled, assertions are enabled even in release builds
option(MMO_WITH_RELEASE_ASSERTS "Enables assertions in release builds." OFF)

# If enabled, CMake compiles several c++ files of a target as one (its built-in unity build). Meant for one-off
# full builds: a change to one file recompiles its whole batch, so leave it off for development.
option(MMO_UNITY_BUILD "combine cpp files to accelerate compilation" OFF)
mark_as_advanced(MMO_UNITY_BUILD)

# The number of c++ files to be batched together when unity build is enabled.
set(MMO_UNITY_FILES_PER_UNIT "8" CACHE STRING "Number of files per compilation unit in Unity build.")
mark_as_advanced(MMO_UNITY_FILES_PER_UNIT)

# Precompiled headers for the heavy targets, see mmo_precompiled_headers.cmake. Needs CMake 3.18.
option(MMO_PRECOMPILED_HEADERS "Use precompiled headers for the targets with the longest build times." ON)

# Whether developer commands will be available for the servers (things like create item for players, which you don't want
# on a public server to avoid GM power abuse, but which you might need on development servers to test certain things quickly).
option(MMO_WITH_DEV_COMMANDS "If checked, developer commands will be available." OFF)
option(MMO_MATERIAL_RUNTIME_COMPILE "Clients compile missing or stale material shaders at load time (development builds)." ON)

if (WIN32)
	option(MMO_BUILD_CLIENT "If checked, will try to build the client." ON)
else()
	option(MMO_BUILD_CLIENT "If checked, will try to build the client." OFF)
endif()

if (WIN32 OR APPLE)
	option(MMO_BUILD_LAUNCHER "If checked, will try to build the launcher." OFF)
endif()

option(MMO_WITH_DISCORD_RPC "If checked, will try to build the discord rpc and integrate it into the game client." OFF)
if (MMO_WITH_DISCORD_RPC)
	set(MMO_DISCORD_APP_ID "123456789" CACHE STRING "Discord application ID for the game client.")
endif()

# If enabled, the editor will be built. The editor can be used to modify static game data like creature spawns etc.
# However, it's a heavy tool with heavy dependencies and thus you might not want to build this yourself, so this option is 
# turned OFF by default.
option(MMO_BUILD_EDITOR "If checked, will try to build the editor. You will need to have QT 5 installed to build this." OFF)

# If enabled, additional tools (most likely console tools) are build for things like navmesh generation. This does not require
# additional dependencies, but is turned OFF so that the standard cmake options will simply build the servers to make things
# easier for linux builds.
option(MMO_BUILD_TOOLS "If checked, will try to build tools." OFF)

# If enabled, unit tests will be built.
option(MMO_BUILD_TESTS "If checked, will try to test programs." ON)

# The headless bot client and everything built on it (the e2e scenario client and the bot swarm).
# Defaults to following MMO_BUILD_TESTS, because the e2e client is part of the test story; turn it
# on explicitly to get the swarm without the unit tests.
option(MMO_BUILD_BOTS "If checked, builds the headless bot client and the e2e client." ${MMO_BUILD_TESTS})

# Projects kept outside this repository that build against it: each directory is added after
# everything here, so its targets link any library of this tree and its tests use mmo_add_test.
set(MMO_EXTERNAL_PROJECTS "" CACHE STRING "Directories of external projects to build along (separated by ;)")

# If enabled, disables MSVC iterator debugging in debug builds for better performance
option(MMO_DISABLE_ITERATOR_DEBUG "If checked, disables MSVC iterator debugging in debug builds." ON)

# MSVC has no thread sanitizer, so a data race cannot be proven absent on this toolchain.
# AddressSanitizer does not detect races either -- but it does detect what these races
# manifest as, which is use-after-free and heap corruption. Used together with the
# [.stress] tests. See docs/testing-servers.md.
option(MMO_ENABLE_ASAN "Build with AddressSanitizer. Use a separate build directory." OFF)

# If enabled, unit tests will be built.
set(MMO_SRP6_N "894B645E89E1535BBDAD5B8B290650530801B18EBFBF5E8FAB3C82872A3E9BB7" CACHE STRING "Hex representation of a prime number for srp6a calculations.")
set(MMO_SRP6_g "07" CACHE STRING "Hex representation of a prime number for srp6a calculations.")

# TODO: Add more options here as you need


# ===============================================================================
# OPTION APPLICATION
# ===============================================================================

if(MMO_WITH_DEV_COMMANDS)
	add_definitions("-DMMO_WITH_DEV_COMMANDS")
endif(MMO_WITH_DEV_COMMANDS)

if(MMO_MATERIAL_RUNTIME_COMPILE)
	add_definitions("-DMMO_MATERIAL_RUNTIME_COMPILE")
endif()

if (MMO_WITH_RELEASE_ASSERTS)
	add_definitions("-DMMO_ALWAYS_ASSERT")
endif()

if (MMO_BUILD_TESTS)
	enable_testing()
	add_definitions("-DMMO_BUILD_TESTS=1")
else()
	add_definitions("-DMMO_BUILD_TESTS=0")
endif()

if (MMO_BUILD_EDITOR)
	add_definitions("-DMMO_BUILD_EDITOR=1")
else()
	add_definitions("-DMMO_BUILD_EDITOR=0")
endif()

if (MMO_BUILD_LAUNCHER)
	add_definitions("-DMMO_BUILD_LAUNCHER=1")
else()
	add_definitions("-DMMO_BUILD_LAUNCHER=0")
endif()

if (MMO_BUILD_TOOLS)
	add_definitions("-DMMO_BUILD_TOOLS=1")
else()
	add_definitions("-DMMO_BUILD_TOOLS=0")
endif()

if (MMO_BUILD_CLIENT)
	add_definitions("-DMMO_BUILD_CLIENT=1")
else()
	add_definitions("-DMMO_BUILD_CLIENT=0")
endif()

# Apply MSVC iterator debug settings
if (MSVC AND MMO_DISABLE_ITERATOR_DEBUG)
	add_definitions("-D_ITERATOR_DEBUG_LEVEL=0")
endif()

# MSBuild builds projects one after another by default, so a compiler per core is only busy in the
# few large ones. With these two, "cmake --build build -j" (or MSBuild /m) builds projects in
# parallel while all of them together share one limit of compiler processes (CL_MPCount, one per
# core by default). Without the shared limit every project starts its own set, which has already
# run a 64 GB machine out of memory (C1060). Set here because every target has to see it,
# including the ones of protobuf, which are added right after this file.
if (CMAKE_GENERATOR MATCHES "Visual Studio")
	list(APPEND CMAKE_VS_GLOBALS "UseMultiToolTask=true" "EnforceProcessCountAcrossBuilds=true")
endif()

# Function to apply iterator debug settings to a target
function(apply_iterator_debug_to_target target_name)
	if (MSVC AND MMO_DISABLE_ITERATOR_DEBUG)
		target_compile_definitions(${target_name} PRIVATE _ITERATOR_DEBUG_LEVEL=0)
	endif()
endfunction()

# TODO: Add more option-specific settings here as you need

configure_file(${CMAKE_CURRENT_SOURCE_DIR}/config.h.in ${PROJECT_BINARY_DIR}/config.h @ONLY)

# Advanced default cmake options
mark_as_advanced(EXECUTABLE_OUTPUT_PATH LIBRARY_OUTPUT_PATH)

# Advanced mmo options
mark_as_advanced(MMO_SRP6_g MMO_SRP6_N)