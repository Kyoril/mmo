// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "game_client/npc_dialog_rules.h"

using namespace mmo;

namespace
{
	/// An npc the player can talk to right now.
	npc_dialog_rules::DialogState MakeReachableNpc()
	{
		npc_dialog_rules::DialogState state;
		state.playerAlive = true;
		state.npcPresent = true;
		state.npcInRange = true;
		state.npcAlive = true;
		state.npcInCombat = false;
		state.npcHostile = false;
		return state;
	}

	/// Returns the body of a member function of the player controller.
	std::string ReadPlayerControllerFunction(const std::string& signature)
	{
		std::ifstream file(std::filesystem::path(MMO_CLIENT_SOURCE_DIR) / "player_controller.cpp", std::ios::binary);
		REQUIRE(file.is_open());

		std::ostringstream buffer;
		buffer << file.rdbuf();
		const std::string source = buffer.str();

		const size_t begin = source.find("void PlayerController::" + signature);
		REQUIRE(begin != std::string::npos);
		return source.substr(begin, source.find("\n\t}", begin) - begin);
	}
}

// The conditions are those of GameUnitS::IsInteractable: a dialog stays open as long as the server would open it.
TEST_CASE("An npc dialog closes as soon as the npc would not talk to the player anymore", "[npc_dialog_range]")
{
	npc_dialog_rules::DialogState state = MakeReachableNpc();
	CHECK_FALSE(npc_dialog_rules::MustClose(state));

	SECTION("The player or the npc moved out of range")
	{
		state.npcInRange = false;
		CHECK(npc_dialog_rules::MustClose(state));
	}

	SECTION("The npc is in combat")
	{
		state.npcInCombat = true;
		CHECK(npc_dialog_rules::MustClose(state));
	}

	SECTION("The npc died")
	{
		state.npcAlive = false;
		CHECK(npc_dialog_rules::MustClose(state));
	}

	SECTION("The npc is gone")
	{
		state.npcPresent = false;
		CHECK(npc_dialog_rules::MustClose(state));
	}

	SECTION("The npc became hostile")
	{
		state.npcHostile = true;
		CHECK(npc_dialog_rules::MustClose(state));
	}

	SECTION("The player died")
	{
		state.playerAlive = false;
		CHECK(npc_dialog_rules::MustClose(state));
	}
}

// The quest and gossip dialog was the one window the player controller never checked, and the others were
// checked only while the player moved.
TEST_CASE("The player controller checks every npc dialog on every update", "[npc_dialog_range]")
{
	const std::string check = ReadPlayerControllerFunction("CloseUnreachableNpcDialogs()");
	CHECK(check.find("m_questClient.CloseQuest();") != std::string::npos);
	CHECK(check.find("m_vendorClient.CloseVendor();") != std::string::npos);
	CHECK(check.find("m_trainerClient.CloseTrainer();") != std::string::npos);
	CHECK(check.find("m_bankClient.CloseBank();") != std::string::npos);

	// A statement of the function itself, not one inside a condition.
	const std::string update = ReadPlayerControllerFunction("Update(const float deltaSeconds)");
	CHECK(update.find("\n\t\tCloseUnreachableNpcDialogs();") != std::string::npos);

	// A quest that starts from an item in the bags has no npc to walk away from.
	CHECK(ReadPlayerControllerFunction("CloseUnreachableNpcDialogs()").find("IsItemGUID") != std::string::npos);
}
