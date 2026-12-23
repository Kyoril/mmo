// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "deps/lua/lua.hpp"

#include <fstream>
#include <memory>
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

	/// Runs the shipped GlueDialog.lua with stand-ins for the frames it touches.
	class DialogFixture
	{
	public:
		DialogFixture()
			: m_state(luaL_newstate(), &lua_close)
		{
			luaL_openlibs(m_state.get());
			Run(R"LUA(
				shownText, shows, hides, left, entered, sentences = nil, 0, 0, 0, 0, {}
				function Localize(key) return key == "LOGIN_QUEUE_TEXT" and "position %d" or key end
				GlueDialog = {}
				GlueDialogLabel = { SetText = function(self, text) shownText = text end }
				realmConnector = { LeaveLoginQueue = function() left = left + 1 end }
				function EnterWorld() entered = entered + 1 end
			)LUA");
			Run(ReadTextFile(std::string(MMO_UI_SCRIPT_DIR) + "/../GlueUI/GlueDialog.lua"));
			Run(R"LUA(
				function GlueDialog_Show(which, text) GlueDialog.which = which; shows = shows + 1; shownText = text end
				function GlueDialog_Hide() GlueDialog.which = nil; hides = hides + 1 end
			)LUA");
		}

		void Run(const std::string& code)
		{
			const bool succeeded = luaL_dostring(m_state.get(), code.c_str()) == LUA_OK;
			INFO((succeeded ? "" : lua_tostring(m_state.get(), -1)));
			REQUIRE(succeeded);
			lua_settop(m_state.get(), 0);
		}

		std::string Get(const std::string& expression)
		{
			Run("result = tostring(" + expression + ")");
			lua_getglobal(m_state.get(), "result");
			const std::string value = lua_tostring(m_state.get(), -1);
			lua_settop(m_state.get(), 0);
			return value;
		}

	private:
		std::unique_ptr<lua_State, decltype(&lua_close)> m_state;
	};
}

TEST_CASE_METHOD(DialogFixture, "The queue dialog shows the position and is updated in place", "[login_queue]")
{
	Run("LoginQueue_OnStatus(nil, 12)");
	CHECK(Get("GlueDialog.which") == "LOGIN_QUEUE");
	CHECK(Get("shownText") == "position 12");

	Run("LoginQueue_OnStatus(nil, 3)");
	CHECK(Get("shownText") == "position 3");
	CHECK(Get("shows") == "1");
}

TEST_CASE_METHOD(DialogFixture, "The queue dialog has one button, which leaves the queue", "[login_queue]")
{
	CHECK(Get("GlueDialogs['LOGIN_QUEUE'].button1") == "CANCEL");
	CHECK(Get("GlueDialogs['LOGIN_QUEUE'].button2") == "nil");

	Run("GlueDialogs['LOGIN_QUEUE'].OnAccept()");
	CHECK(Get("left") == "1");
}

TEST_CASE_METHOD(DialogFixture, "The character enters the world as soon as there is a place", "[login_queue]")
{
	Run("LoginQueue_OnStatus(nil, 1); LoginQueue_OnReady()");
	CHECK(Get("GlueDialog.which") == "nil");
	CHECK(Get("entered") == "1");
}

TEST_CASE("The queue text exists in every language", "[login_queue][localization]")
{
	for (const std::string locale : { "enUS", "deDE", "frFR", "ruRU" })
	{
		CAPTURE(locale);
		const std::string strings = ReadTextFile(std::string(MMO_CLIENT_LOCALES_DIR) + "/Locale_" + locale + "/Localization.txt");
		const size_t key = strings.find("key = \"LOGIN_QUEUE_TEXT\"");
		REQUIRE(key != std::string::npos);
		CHECK(strings.substr(key, strings.find('\n', key) - key).find("%d") != std::string::npos);
	}
}
