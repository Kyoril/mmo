// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "deps/lua/lua.hpp"

#include <fstream>
#include <sstream>
#include <string>

namespace
{
	std::string ReadTextFile(const std::string& path)
	{
		std::ifstream file(path, std::ios::binary);
		REQUIRE(file.is_open());

		std::ostringstream buffer;
		buffer << file.rdbuf();
		return buffer.str();
	}

	/// Runs the shipped handler of the WORLD_NOTICE event and returns the chat line it adds.
	std::string ShowNotice(const int notice)
	{
		const std::string script = ReadTextFile(std::string(MMO_UI_SCRIPT_DIR) + "/ChatFrame.lua");
		const size_t begin = script.find("local WORLD_NOTICE_KEYS");
		const size_t function = script.find("function ChatFrame_OnWorldNotice", begin);
		const size_t end = script.find("\nend", function);
		REQUIRE(begin != std::string::npos);
		REQUIRE(function != std::string::npos);
		REQUIRE(end != std::string::npos);

		const std::string code =
			"shown = ''\n"
			"ChatTypeInfo = { SYSTEM = { r = 1, g = 1, b = 1 } }\n"
			"ChatFrame = { AddMessage = function(self, text) shown = shown .. text end }\n"
			"function Localize(key) return key end\n"
			+ script.substr(begin, end + 4 - begin)
			+ "\nChatFrame_OnWorldNotice(ChatFrame, " + std::to_string(notice) + ")\nreturn shown";

		lua_State* state = luaL_newstate();
		luaL_openlibs(state);
		const bool succeeded = luaL_dostring(state, code.c_str()) == LUA_OK;
		const char* text = lua_tostring(state, -1);
		const std::string result = text ? text : "";
		lua_close(state);
		INFO(result);
		REQUIRE(succeeded);
		return result;
	}
}

TEST_CASE("The player is told why it is not in the world of its group", "[world_notice][localization]")
{
	CHECK(ShowNotice(0) == "WORLD_NOTICE_GROUP_FULL");
	CHECK(ShowNotice(1) == "WORLD_NOTICE_MOVE_PAUSED");
	CHECK(ShowNotice(7).empty());

	const std::string script = ReadTextFile(std::string(MMO_UI_SCRIPT_DIR) + "/ChatFrame.lua");
	CHECK(script.find("RegisterEvent(\"WORLD_NOTICE\", ChatFrame_OnWorldNotice)") != std::string::npos);

	for (const std::string locale : { "enUS", "deDE", "frFR", "ruRU" })
	{
		CAPTURE(locale);
		const std::string strings = ReadTextFile(std::string(MMO_CLIENT_LOCALES_DIR) + "/Locale_" + locale + "/Localization.txt");
		CHECK(strings.find("key = \"WORLD_NOTICE_GROUP_FULL\"") != std::string::npos);
		CHECK(strings.find("key = \"WORLD_NOTICE_MOVE_PAUSED\"") != std::string::npos);
	}
}
