// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The rows of the emote window: categories, folding, search and scrolling.

#include "catch.hpp"

#include <string>

#include "lua/lua.hpp"

namespace
{
	const char* g_catalogStubs = R"lua(
		TEXTS = {
			EMOTELIST_CATEGORY_GESTURES = "Gesten", EMOTELIST_CATEGORY_POSES = "Posen", EMOTELIST_CATEGORY_MOODS = "Stimmungen",
		};
		function Localize(key) return TEXTS[key] or key; end

		emotes = {
			{ id = 1, name = "Winken", commands = "wave hello hi", keywords = "hallo grüßen", type = 0 },
			{ id = 2, name = "Verbeugen", commands = "bow", keywords = "verneigen", type = 0 },
			{ id = 3, name = "Tanzen", commands = "dance", keywords = "party", type = 0 },
			{ id = 4, name = "Hinsetzen", commands = "sit", keywords = "ausruhen", type = 1 },
			{ id = 7, name = "Fröhlich", commands = "happy smile", keywords = "Ärgerlos", type = 2 },
			{ id = 10, name = "Entspannt stehen", commands = "", keywords = "", type = 3 },
			{ id = 12, name = "Pose wechseln", commands = "changepose", keywords = "", type = 4 },
		};

		-- "Gesten:3 1,2 3 Posen:3 ..." with "-" behind a folded category.
		function Describe(rows)
			local parts = {};
			for _, row in ipairs(rows) do
				if row.category then
					table.insert(parts, Localize(row.category.label) .. ":" .. row.count .. (row.collapsed and "-" or ""));
				else
					local ids = {};
					for _, emote in ipairs(row.emotes) do table.insert(ids, emote.id); end
					table.insert(parts, table.concat(ids, ","));
				end
			end
			return table.concat(parts, " ");
		end

		function Rows(query, collapsed)
			return EmoteCatalog.BuildRows(emotes, query or "", collapsed or {});
		end
	)lua";

	/// Loads the shipped scripts and returns what the expression evaluates to, as text.
	std::string Evaluate(const std::string& expression)
	{
		lua_State* state = luaL_newstate();
		REQUIRE(state != nullptr);
		luaL_openlibs(state);

		const std::string directory = MMO_UI_SCRIPT_DIR;
		const bool ok = luaL_dostring(state, g_catalogStubs) == LUA_OK &&
			luaL_dofile(state, (directory + "/Themes/Wayfinder/Search.lua").c_str()) == LUA_OK &&
			luaL_dofile(state, (directory + "/EmoteCatalog.lua").c_str()) == LUA_OK &&
			luaL_dostring(state, ("return tostring(" + expression + ")").c_str()) == LUA_OK;
		const std::string result = lua_tostring(state, -1);
		lua_close(state);
		if (!ok)
		{
			FAIL(result);
		}
		return result;
	}

	std::string Search(const std::string& query)
	{
		return Evaluate("Describe(Rows('" + query + "'))");
	}
}

TEST_CASE("Emotes are listed in pairs below the category their type belongs to", "[emote_catalog]")
{
	CHECK(Evaluate("Describe(Rows())") == "Gesten:3 1,2 3 Posen:3 4,10 12 Stimmungen:1 7");
	CHECK(Evaluate("Describe(EmoteCatalog.BuildRows({}, '', {}))") == "");

	// Categories without an emote have no header, and a type nobody knows yet stays reachable.
	CHECK(Evaluate("Describe(EmoteCatalog.BuildRows({ { id = 9, name = 'New', commands = '', keywords = '', type = 77 } }, '', {}))") == "Gesten:1 9");
}

TEST_CASE("A folded category keeps its header", "[emote_catalog]")
{
	CHECK(Evaluate("Describe(Rows('', { POSES = true }))") == "Gesten:3 1,2 3 Posen:3- Stimmungen:1 7");
}

TEST_CASE("The search looks at names, commands, keywords and categories", "[emote_catalog]")
{
	CHECK(Search("beug") == "Gesten:1 2");
	CHECK(Search("hallo") == "Gesten:1 1");
	CHECK(Search("hell") == "Gesten:1 1");
	CHECK(Search("stimm") == "Stimmungen:1 7");
	CHECK(Search("gibtesnicht") == "");
}

TEST_CASE("Words are found from their beginning, only names from the middle, too", "[emote_catalog]")
{
	// "party" and "ausruhen" contain these, but nobody looks for them that way.
	CHECK(Search("arty") == "");
	CHECK(Search("ruhen") == "");
	CHECK(Search("stehen") == "Posen:1 10");
}

TEST_CASE("The search ignores case, a leading slash and special characters", "[emote_catalog]")
{
	CHECK(Search("WINK") == "Gesten:1 1");
	CHECK(Search("FRÖH") == "Stimmungen:1 7");
	CHECK(Search("ärger") == "Stimmungen:1 7");
	CHECK(Search("/wave") == "Gesten:1 1");
	CHECK(Search("/") == Search(""));
	CHECK(Search("%") == "");
	CHECK(Search("  ") == Search(""));
}

TEST_CASE("Several words have to match all", "[emote_catalog]")
{
	CHECK(Search("posen setz") == "Posen:1 4");
	CHECK(Search("wink tanz") == "");
}

TEST_CASE("The search shows hits in folded categories", "[emote_catalog]")
{
	CHECK(Evaluate("Describe(Rows('wink', { GESTURES = true }))") == "Gesten:1 1");
}

TEST_CASE("The list scrolls by rows until the last one is completely visible", "[emote_catalog]")
{
	const std::string header = Evaluate("EmoteCatalog.HEADER_HEIGHT");
	const std::string all = Evaluate("3 * EmoteCatalog.HEADER_HEIGHT + 5 * EmoteCatalog.EMOTE_HEIGHT");
	CHECK(Evaluate("EmoteCatalog.GetMaxOffset(Rows(), " + all + ")") == "0");
	CHECK(Evaluate("EmoteCatalog.GetMaxOffset(Rows(), " + all + " - 1)") == "1");
	CHECK(Evaluate("EmoteCatalog.GetMaxOffset(Rows(), " + all + " - " + header + " - 1)") == "2");
	CHECK(Evaluate("EmoteCatalog.GetMaxOffset({}, 100)") == "0");

	CHECK(Evaluate("EmoteCatalog.CountVisible(Rows(), 0, " + all + ")") == "8");
	CHECK(Evaluate("EmoteCatalog.CountVisible(Rows(), 0, " + all + " - 1)") == "7");
	CHECK(Evaluate("EmoteCatalog.CountVisible(Rows(), 7, " + all + ")") == "1");
}

TEST_CASE("An emote is found again for its chat link", "[emote_catalog]")
{
	CHECK(Evaluate("EmoteCatalog.FindRow(Rows(), 10)") == "5");
	CHECK(Evaluate("EmoteCatalog.FindRow(Rows(), 99)") == "nil");
	CHECK(Evaluate("EmoteCatalog.GetCategory(emotes[6]).id") == "POSES");
}
