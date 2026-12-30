// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "lua_sandbox.h"

#include "lua.hpp"

#include <cstdlib>
#include <new>
#include <string>
#include <system_error>

namespace mmo
{
	namespace
	{
		constexpr const char* ClockMetatable = "mmo.LuaClock";

		void* LimitedAlloc(void* userData, void* block, const size_t oldSize, const size_t newSize)
		{
			auto& memory = *static_cast<LuaMemoryLimit*>(userData);

			// Without a block, oldSize is the type of the new object.
			const size_t released = block ? oldSize : 0;
			if (newSize == 0)
			{
				std::free(block);
				memory.used -= released;
				return nullptr;
			}

			if (newSize > released && (newSize > memory.limit || memory.used - released > memory.limit - newSize))
			{
				return nullptr;
			}

			void* const result = std::realloc(block, newSize);
			if (result)
			{
				memory.used = memory.used - released + newSize;
			}
			return result;
		}

		int LuaReadClock(lua_State* state)
		{
			const auto* clock = static_cast<LuaClock*>(lua_touserdata(state, lua_upvalueindex(1)));
			lua_pushnumber(state, (*clock)());
			return 1;
		}

		int LuaDestroyClock(lua_State* state)
		{
			static_cast<LuaClock*>(lua_touserdata(state, 1))->~LuaClock();
			return 0;
		}

		/// load(text [, name [, mode [, env]]]) for source text only: bytecode can break out of the interpreter.
		int LuaLoadText(lua_State* state)
		{
			size_t size = 0;
			const char* text = luaL_checklstring(state, 1, &size);
			const char* name = luaL_optstring(state, 2, text);
			const bool hasEnvironment = !lua_isnone(state, 4);
			if (luaL_loadbufferx(state, text, size, name, "t") != LUA_OK)
			{
				lua_pushnil(state);
				lua_insert(state, -2);
				return 2;
			}

			if (hasEnvironment)
			{
				lua_pushvalue(state, 4);
				if (!lua_setupvalue(state, -2, 1))
				{
					lua_pop(state, 1);
				}
			}
			return 1;
		}

		/// Resolves links and "..", so that a file only counts as inside if it really is.
		bool IsInside(const std::filesystem::path& file, const std::filesystem::path& folder)
		{
			std::error_code ec;
			const auto root = std::filesystem::canonical(folder, ec);
			if (ec)
			{
				return false;
			}
			const auto target = std::filesystem::canonical(file, ec);
			if (ec)
			{
				return false;
			}
			const auto relative = target.lexically_relative(root);
			return !relative.empty() && !relative.is_absolute() && *relative.begin() != "..";
		}

		/// Loads the chunk of dofile and leaves it, or an error message, on the stack. Keeps C++ objects out of the
		/// function that raises Lua errors, which would skip their destructors.
		bool LoadScenarioFile(lua_State* state)
		{
			const std::string folder = lua_tostring(state, lua_upvalueindex(1));
			const std::string file = lua_tostring(state, 1);
			if (!IsInside(file, folder))
			{
				lua_pushfstring(state, "dofile: '%s' is not a file of the scenario folder", file.c_str());
				return false;
			}
			return luaL_loadfilex(state, file.c_str(), "t") == LUA_OK;
		}

		int LuaDoScenarioFile(lua_State* state)
		{
			luaL_checkstring(state, 1);
			lua_settop(state, 1);
			if (!LoadScenarioFile(state))
			{
				return lua_error(state);
			}
			lua_call(state, 0, LUA_MULTRET);
			return lua_gettop(state) - 1;
		}
	}

	lua_State* NewLimitedLuaState(LuaMemoryLimit& memory)
	{
		memory.used = 0;
		return lua_newstate(LimitedAlloc, &memory);
	}

	void OpenSandboxedLibraries(lua_State* state, const std::filesystem::path& scenarioDir, LuaClock clock)
	{
		constexpr luaL_Reg libraries[] = {
			{ "_G", luaopen_base },
			{ LUA_COLIBNAME, luaopen_coroutine },
			{ LUA_TABLIBNAME, luaopen_table },
			{ LUA_STRLIBNAME, luaopen_string },
			{ LUA_MATHLIBNAME, luaopen_math },
			{ LUA_UTF8LIBNAME, luaopen_utf8 },
			{ LUA_OSLIBNAME, luaopen_os },
		};
		for (const auto& library : libraries)
		{
			luaL_requiref(state, library.name, library.func, 1);
			lua_pop(state, 1);
		}

		// os keeps nothing but the time.
		lua_getglobal(state, LUA_OSLIBNAME);
		lua_getfield(state, -1, "time");
		lua_newtable(state);
		lua_insert(state, -2);
		lua_setfield(state, -2, "time");
		lua_setglobal(state, LUA_OSLIBNAME);
		lua_pop(state, 1);

		// luaL_requiref also remembers every library, with the full os among them.
		lua_pushnil(state);
		lua_setfield(state, LUA_REGISTRYINDEX, "_LOADED");

		SetLuaClock(state, std::move(clock));

		lua_getglobal(state, LUA_STRLIBNAME);
		lua_pushnil(state);
		lua_setfield(state, -2, "dump");
		lua_pop(state, 1);

		lua_pushnil(state);
		lua_setglobal(state, "loadfile");
		lua_pushcfunction(state, LuaLoadText);
		lua_setglobal(state, "load");
		lua_pushstring(state, scenarioDir.string().c_str());
		lua_pushcclosure(state, LuaDoScenarioFile, 1);
		lua_setglobal(state, "dofile");
	}

	void SetLuaClock(lua_State* state, LuaClock clock)
	{
		if (lua_getglobal(state, LUA_OSLIBNAME) != LUA_TTABLE)
		{
			lua_pop(state, 1);
			lua_newtable(state);
			lua_pushvalue(state, -1);
			lua_setglobal(state, LUA_OSLIBNAME);
		}

		new (lua_newuserdata(state, sizeof(LuaClock))) LuaClock(std::move(clock));
		if (luaL_newmetatable(state, ClockMetatable))
		{
			lua_pushcfunction(state, LuaDestroyClock);
			lua_setfield(state, -2, "__gc");
		}
		lua_setmetatable(state, -2);
		lua_pushcclosure(state, LuaReadClock, 1);
		lua_setfield(state, -2, "clock");
		lua_pop(state, 1);
	}
}
