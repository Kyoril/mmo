// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>

struct lua_State;

namespace mmo
{
	/// @brief Tells os.clock the time, in seconds.
	using LuaClock = std::function<double()>;

	/// @brief Memory a sandboxed Lua state may use. Has to outlive the state.
	struct LuaMemoryLimit final
	{
		size_t limit = 0;
		size_t used = 0;
	};

	/// @brief Creates a Lua state whose scripts run out of memory instead of taking all of the machine's.
	/// @param memory The limit, which is updated while the state lives.
	/// @return The new state without any library, or nullptr.
	lua_State* NewLimitedLuaState(LuaMemoryLimit& memory);

	/// @brief Opens the libraries for scripts nobody has read before: no files, no processes, no native code.
	///
	/// Leaves out io, os (except clock and time), package, debug, loadfile and string.dump. `load` takes source text only,
	/// `dofile` only source files inside the scenario folder.
	/// @param state The state to open the libraries in, in place of luaL_openlibs.
	/// @param scenarioDir The only folder dofile reads from.
	/// @param clock The time os.clock returns.
	void OpenSandboxedLibraries(lua_State* state, const std::filesystem::path& scenarioDir, LuaClock clock);

	/// @brief Replaces os.clock, creating the table `os` if it is missing.
	void SetLuaClock(lua_State* state, LuaClock clock);
}
