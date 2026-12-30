// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "ui_test/lua_sandbox.h"

#include "lua.hpp"

#include <filesystem>
#include <fstream>
#include <string>

using namespace mmo;

namespace
{
	/// A sandbox with a scenario folder of its own and a file next to it that must stay out of reach.
	struct Sandbox
	{
		Sandbox()
			: root(std::filesystem::temp_directory_path() / ("ui_test_sandbox_" + std::to_string(reinterpret_cast<uintptr_t>(this))))
			, scenarios(root / "scenarios")
		{
			std::filesystem::create_directories(scenarios);
			std::ofstream(scenarios / "world.lua") << "world = (world or 0) + 1 return 'loaded'";
			std::ofstream(root / "outside.lua") << "return 'outside'";
			state = NewLimitedLuaState(memory);
			OpenSandboxedLibraries(state, scenarios, [this]() { return now; });
		}

		~Sandbox()
		{
			lua_close(state);
			std::error_code ec;
			std::filesystem::remove_all(root, ec);
		}

		/// Runs `return <expression>` and returns its first value as text, or the error.
		std::string Eval(const std::string& expression)
		{
			lua_settop(state, 0);
			if (luaL_loadstring(state, ("return tostring((" + expression + "))").c_str()) == LUA_OK)
			{
				lua_pcall(state, 0, 1, 0);
			}
			const char* text = lua_tostring(state, -1);
			return text ? text : "<none>";
		}

		std::string DoFile(const std::filesystem::path& file)
		{
			return Eval("select(2, pcall(dofile, [[" + file.generic_string() + "]]))");
		}

		std::filesystem::path root;
		std::filesystem::path scenarios;
		LuaMemoryLimit memory{ 32 * 1024 * 1024 };
		double now = 1.5;
		lua_State* state = nullptr;
	};
}

TEST_CASE("The sandbox offers no way to files, processes or native code", "[lua_sandbox]")
{
	Sandbox sandbox;
	const char* const name = GENERATE("io", "package", "require", "debug", "loadfile", "string.dump", "(''):rep(0).dump",
		"os.execute", "os.getenv", "os.remove", "os.rename", "os.exit", "os.tmpname", "os.setlocale");
	CAPTURE(name);
	CHECK(sandbox.Eval(name) == "nil");
}

TEST_CASE("The sandbox keeps what scenarios need", "[lua_sandbox]")
{
	Sandbox sandbox;
	CHECK(sandbox.Eval("os.clock()") == "1.5");
	sandbox.now = 2.5;
	CHECK(sandbox.Eval("os.clock()") == "2.5");
	CHECK(sandbox.Eval("type(os.time())") == "number");
	CHECK(sandbox.Eval("table.concat({ ('a'):upper(), math.floor(2.5), utf8.char(66) })") == "A2B");
	CHECK(sandbox.Eval("pcall(error)") == "false");
}

TEST_CASE("load takes text and refuses bytecode", "[lua_sandbox]")
{
	Sandbox sandbox;
	CHECK(sandbox.Eval("load('return 7')()") == "7");
	CHECK(sandbox.Eval("load('return x', 'chunk', 't', { x = 9 })()") == "9");
	CHECK(sandbox.Eval("load('return', 'chunk', 'b') ~= nil") == "true");
	CHECK(sandbox.Eval("load('=')") == "nil");
	CHECK(sandbox.Eval("load('\\27Lua', 'chunk', 'b')") == "nil");
}

TEST_CASE("dofile only reads the scenario folder", "[lua_sandbox]")
{
	Sandbox sandbox;
	CHECK(sandbox.DoFile(sandbox.scenarios / "world.lua") == "loaded");
	CHECK(sandbox.Eval("world") == "1");
	CHECK(sandbox.DoFile(sandbox.scenarios / "../outside.lua").find("not a file of the scenario folder") != std::string::npos);
	CHECK(sandbox.DoFile(sandbox.root / "outside.lua").find("not a file of the scenario folder") != std::string::npos);
	CHECK(sandbox.DoFile(sandbox.scenarios / "missing.lua").find("not a file of the scenario folder") != std::string::npos);

	// Creating links needs a right not every account has.
	std::error_code ec;
	std::filesystem::create_symlink(sandbox.root / "outside.lua", sandbox.scenarios / "link.lua", ec);
	if (!ec)
	{
		CHECK(sandbox.DoFile(sandbox.scenarios / "link.lua").find("not a file of the scenario folder") != std::string::npos);
	}
}

TEST_CASE("A script that wants all memory gets an error", "[lua_sandbox]")
{
	Sandbox sandbox;
	CHECK(sandbox.Eval("select(2, pcall(string.rep, 'x', 1 << 30))").find("memory") != std::string::npos);
	CHECK(sandbox.Eval("select(2, pcall(function() local t = {} for i = 1, 1e9 do t[i] = ('x'):rep(1000) .. i end end))") == "not enough memory");
	CHECK(sandbox.memory.used <= sandbox.memory.limit);
	CHECK(sandbox.Eval("1 + 1") == "2");
}
