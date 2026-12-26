// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
	std::string ReadTextFile(const std::filesystem::path& path)
	{
		std::ifstream file(path, std::ios::binary);
		REQUIRE(file.is_open());

		std::ostringstream buffer;
		buffer << file.rdbuf();
		return buffer.str();
	}

	/// Turns the file name of a client system into the name of the world state's member: spell_cast to m_spellCast.
	std::string ToMemberName(const std::string& fileName)
	{
		std::string name = "m_";
		bool isWordStart = false;
		for (const char c : fileName)
		{
			if (c == '_')
			{
				isWordStart = true;
				continue;
			}

			name += isWordStart ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
			isWordStart = false;
		}
		return name;
	}
}

// The spell cast had a reset nobody called. After a lost connection the client took the last spell for
// still being cast and refused every other one, because the server's packet that ends a cast never came.
TEST_CASE("Leaving the world resets every client system that asks for it", "[client_state]")
{
	const std::filesystem::path clientDir(MMO_CLIENT_SOURCE_DIR);
	const std::string worldState = ReadTextFile(clientDir / "game_states" / "world_state.cpp");

	// Every way out of the world runs through WorldState::OnLeave: logout, lost connection, failed entry.
	const size_t onLeave = worldState.find("void WorldState::OnLeave()");
	REQUIRE(onLeave != std::string::npos);
	const size_t onLeaveEnd = worldState.find("std::string_view WorldState::GetName()", onLeave);
	REQUIRE(onLeaveEnd != std::string::npos);
	CHECK(worldState.substr(onLeave, onLeaveEnd - onLeave).find("ResetSessionState();") != std::string::npos);

	const size_t reset = worldState.find("void WorldState::ResetSessionState()");
	REQUIRE(reset != std::string::npos);
	const std::string resetBody = worldState.substr(reset, worldState.find("\n\t}", reset) - reset);

	size_t systemCount = 0;
	for (const auto& entry : std::filesystem::directory_iterator(clientDir / "systems"))
	{
		if (entry.path().extension() != ".h" || ReadTextFile(entry.path()).find("void OnLeftWorld()") == std::string::npos)
		{
			continue;
		}

		++systemCount;
		const std::string call = ToMemberName(entry.path().stem().string()) + ".OnLeftWorld();";
		INFO(call);
		CHECK(resetBody.find(call) != std::string::npos);
	}

	CHECK(systemCount >= 3);
}
