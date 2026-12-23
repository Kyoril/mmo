// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game_protocol/client_opcodes.h"
#include "game_protocol/game_protocol.h"
#include "game/gm_level.h"

#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace mmo;
using namespace mmo::game;

namespace
{
	/// The enumerators of client_realm_packet, read from the header itself.
	std::vector<std::string> ReadClientOpcodeNames()
	{
		std::ifstream file(MMO_GAME_PROTOCOL_HEADER);
		REQUIRE(file);
		std::stringstream content;
		content << file.rdbuf();

		std::string text = content.str();
		text = text.substr(text.find("namespace client_realm_packet"));
		text = text.substr(text.find("enum Type"));
		text = text.substr(text.find('{') + 1, text.find("};") - text.find('{') - 1);

		std::vector<std::string> names;
		std::istringstream lines(text);
		std::string line;
		const std::regex enumerator("^\\s*([A-Za-z_]\\w*)\\s*(=[^,]*)?,");
		while (std::getline(lines, line))
		{
			std::smatch match;
			if (std::regex_search(line, match, enumerator) && match[1] != "Count_")
			{
				names.push_back(match[1]);
			}
		}
		return names;
	}
}

TEST_CASE("Every client opcode is listed under its own name", "[client_opcodes]")
{
	const std::vector<std::string> names = ReadClientOpcodeNames();
	REQUIRE(names.size() == client_realm_packet::Count_);

	for (uint16 opCode = 0; opCode < client_realm_packet::Count_; ++opCode)
	{
		const ClientOpcodeInfo* info = GetClientOpcodeInfo(opCode);
		REQUIRE(info);
		CHECK(info->name == names[opCode]);
	}
	CHECK(GetClientOpcodeInfo(client_realm_packet::Count_) == nullptr);
	CHECK_FALSE(IsNodeOpcode(client_realm_packet::Count_));
}

TEST_CASE("Every GM opcode needs a GM level", "[client_opcodes]")
{
	for (uint16 opCode = 0; opCode < client_realm_packet::Count_; ++opCode)
	{
		const std::string name = GetClientOpcodeInfo(opCode)->name;
		const bool isGmOpcode = name.rfind("Cheat", 0) == 0 || name.rfind("Gm", 0) == 0;
		INFO(name);
		CHECK((GetClientOpcodeInfo(opCode)->minGmLevel > gm_level::Player) == isGmOpcode);
	}
}

TEST_CASE("A node refuses GM opcodes below their level", "[client_opcodes]")
{
	CHECK_FALSE(IsAllowedOnNode(client_realm_packet::CheatKill, gm_level::Player));
	CHECK(IsAllowedOnNode(client_realm_packet::CheatKill, gm_level::Gm));
	CHECK_FALSE(IsAllowedOnNode(client_realm_packet::CheatCheckLineOfSight, gm_level::Player));
	CHECK_FALSE(IsAllowedOnNode(client_realm_packet::CheatAddItem, gm_level::Gm));
	CHECK(IsAllowedOnNode(client_realm_packet::CheatAddItem, gm_level::SeniorGm));
}

TEST_CASE("Opcodes of the realm are not accepted by a node", "[client_opcodes]")
{
	for (const uint16 opCode : { client_realm_packet::EnterWorld, client_realm_packet::ChatMessage,
		client_realm_packet::MoveWorldPortAck, client_realm_packet::LogoutRequest, client_realm_packet::CheatGodmode,
		client_realm_packet::CheatInvisible, client_realm_packet::CheatGhost, client_realm_packet::GuildInvite })
	{
		INFO(GetClientOpcodeInfo(opCode)->name);
		CHECK_FALSE(IsNodeOpcode(opCode));
		CHECK_FALSE(IsAllowedOnNode(opCode, gm_level::Operator));
	}

	for (const uint16 opCode : { client_realm_packet::MoveHeartBeat, client_realm_packet::CastSpell,
		client_realm_packet::Emote, client_realm_packet::AreaTriggerTriggered, client_realm_packet::AreaTriggerLeft })
	{
		INFO(GetClientOpcodeInfo(opCode)->name);
		CHECK(IsAllowedOnNode(opCode, gm_level::Player));
	}
}

TEST_CASE("GM opcodes of the realm have the level the realm checks", "[client_opcodes]")
{
	const std::pair<uint16, uint8> expected[] =
	{
		{ client_realm_packet::CheatGhost, gm_level::Gm },
		{ client_realm_packet::CheatTeleportToPlayer, gm_level::Gm },
		{ client_realm_packet::CheatSetSubsystem, gm_level::Gm },
		{ client_realm_packet::CheatSetTimeOfDay, gm_level::Gm },
		{ client_realm_packet::CheatInvisible, gm_level::Gm },
		{ client_realm_packet::CheatGodmode, gm_level::SeniorGm },
		{ client_realm_packet::CheatSummon, gm_level::SeniorGm },
		{ client_realm_packet::GmShardList, gm_level::SeniorGm },
		{ client_realm_packet::GmShardGoto, gm_level::SeniorGm },
		{ client_realm_packet::GmShardDrain, gm_level::SeniorGm },
		{ client_realm_packet::GmNodeList, gm_level::SeniorGm },
		{ client_realm_packet::GmNodeRetire, gm_level::SeniorGm },
		{ client_realm_packet::GmNodeRetireCancel, gm_level::SeniorGm },
		{ client_realm_packet::GmShutdown, gm_level::Operator }
	};
	for (const auto& [opCode, level] : expected)
	{
		INFO(GetClientOpcodeInfo(opCode)->name);
		CHECK(GetClientOpcodeInfo(opCode)->minGmLevel == level);
	}
}
