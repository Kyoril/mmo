// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "world_state.h"

#include "net/realm_connector.h"

#include "game/object_type_id.h"
#include "game_client/game_player_c.h"
#include "game_client/object_mgr.h"
#include "log/default_log_levels.h"
#include "game/time_of_day.h"
#include "game/subsystem.h"
#include "game/shutdown_countdown.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <iomanip>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace mmo
{
#ifdef MMO_WITH_DEV_COMMANDS
	namespace
	{
		// Safe parse helpers - use std::from_chars (no exceptions, no locale overhead).
		template<typename T>
		bool ParseUInt(const std::string &s, T &out)
		{
			const auto result = std::from_chars(s.data(), s.data() + s.size(), out);
			return result.ec == std::errc{} && result.ptr == s.data() + s.size();
		}

		bool ParseFloat(const std::string &s, float &out)
		{
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
			const auto result = std::from_chars(s.data(), s.data() + s.size(), out);
			return result.ec == std::errc{} && result.ptr == s.data() + s.size();
#else
			// MSVC older than VS 2019 16.4 may lack floating-point from_chars.
			// Fall back to strtof (sets errno, no exceptions).
			char *end = nullptr;
			errno = 0;
			out = std::strtof(s.c_str(), &end);
			return errno == 0 && end == s.c_str() + s.size();
#endif
		}

		std::vector<std::string> ParseCommandArgs(const std::string &args)
		{
			std::istringstream iss(args);
			std::vector<std::string> tokens;
			std::string token;
			while (iss >> token)
			{
				tokens.push_back(std::move(token));
			}
			return tokens;
		}
	}

	void WorldState::Command_LearnSpell(const std::string &cmd, const std::string &args) const
	{
		const auto tokens = ParseCommandArgs(args);
		if (tokens.size() != 1)
		{
			ELOG("Usage: learnspell <entry>");
			return;
		}

		uint32 entry = 0;
		if (!ParseUInt(tokens[0], entry))
		{
			ELOG("Invalid entry id: " + tokens[0]);
			return;
		}

		m_realmConnector.LearnSpell(entry);
	}

	void WorldState::Command_PetAdd(const std::string &cmd, const std::string &args) const
	{
		const auto tokens = ParseCommandArgs(args);
		uint32 entry = 0;
		if (tokens.size() != 1 || !ParseUInt(tokens[0], entry))
		{
			ELOG("Usage: petadd <petEntry>");
			return;
		}

		m_realmConnector.PetAdd(entry);
	}

	void WorldState::Command_PetRemove(const std::string &cmd, const std::string &args) const
	{
		const auto tokens = ParseCommandArgs(args);
		uint32 entry = 0;
		if (tokens.size() != 1 || !ParseUInt(tokens[0], entry))
		{
			ELOG("Usage: petremove <petEntry>");
			return;
		}

		m_realmConnector.PetRemove(entry);
	}

	void WorldState::Command_PetTame(const std::string &cmd, const std::string &args) const
	{
		m_realmConnector.PetTame();
	}

	void WorldState::Command_PetMake(const std::string &cmd, const std::string &args) const
	{
		m_realmConnector.PetMake();
	}

	void WorldState::Command_LearnEmote(const std::string &cmd, const std::string &args) const
	{
		const auto tokens = ParseCommandArgs(args);
		if (tokens.size() != 1)
		{
			ELOG("Usage: learnemote <entry>");
			return;
		}

		uint32 entry = 0;
		if (!ParseUInt(tokens[0], entry))
		{
			ELOG("Invalid entry id: " + tokens[0]);
			return;
		}

		m_realmConnector.LearnEmote(entry);
	}

	void WorldState::Command_CreateMonster(const std::string &cmd, const std::string &args) const
	{
		const auto tokens = ParseCommandArgs(args);
		if (tokens.size() != 1)
		{
			ELOG("Usage: createmonster <entry>");
			return;
		}

		uint32 entry = 0;
		if (!ParseUInt(tokens[0], entry))
		{
			ELOG("Invalid entry id: " + tokens[0]);
			return;
		}
		m_realmConnector.CreateMonster(entry);
	}

	void WorldState::Command_DestroyMonster(const std::string &cmd, const std::string &args) const
	{
		const auto tokens = ParseCommandArgs(args);
		if (tokens.size() > 1)
		{
			ELOG("Usage: destroymonster <entry>");
			return;
		}

		uint64 guid = 0;
		if (tokens.empty())
		{
			// There is no controlled unit while a map change is loading.
			const auto unit = m_playerController->GetControlledUnit();
			if (!unit)
			{
				ELOG("No player character available");
				return;
			}

			guid = unit->Get<uint64>(object_fields::TargetUnit);
		}
		else
		{
			if (!ParseUInt(tokens[0], guid))
			{
				ELOG("Invalid guid: " + tokens[0]);
				return;
			}
		}

		if (guid == 0)
		{
			ELOG("No target selected and no target guid provided to destroy!");
			return;
		}

		m_realmConnector.DestroyMonster(guid);
	}

	void WorldState::Command_FaceMe(const std::string &cmd, const std::string &args) const
	{
		// There is no controlled unit while a map change is loading.
		const auto unit = m_playerController->GetControlledUnit();
		if (!unit)
		{
			ELOG("No player character available");
			return;
		}

		const uint64 guid = unit->Get<uint64>(object_fields::TargetUnit);
		if (guid == 0)
		{
			ELOG("No target selected!");
			return;
		}

		m_realmConnector.FaceMe(guid);
	}

	void WorldState::Command_FollowMe(const std::string &cmd, const std::string &args) const
	{
		// There is no controlled unit while a map change is loading.
		const auto unit = m_playerController->GetControlledUnit();
		if (!unit)
		{
			ELOG("No player character available");
			return;
		}

		const uint64 guid = unit->Get<uint64>(object_fields::TargetUnit);
		if (guid == 0)
		{
			ELOG("No target selected!");
			return;
		}

		m_realmConnector.FollowMe(guid);
	}

	void WorldState::Command_LevelUp(const std::string &cmd, const std::string &args) const
	{
		const auto tokens = ParseCommandArgs(args);

		uint32 level = 1;
		if (!tokens.empty())
		{
			if (!ParseUInt(tokens[0], level))
			{
				ELOG("Invalid level value: " + tokens[0]);
				return;
			}
		}

		m_realmConnector.LevelUp(level);
	}

	void WorldState::Command_ClassLevelUp(const std::string &cmd, const std::string &args) const
	{
		const auto tokens = ParseCommandArgs(args);

		uint32 levels = 1;
		if (!tokens.empty())
		{
			if (!ParseUInt(tokens[0], levels))
			{
				ELOG("Invalid class level value: " + tokens[0]);
				return;
			}
		}

		m_realmConnector.ClassLevelUp(levels);
	}

	void WorldState::Command_GiveMoney(const std::string &cmd, const std::string &args) const
	{
		const auto tokens = ParseCommandArgs(args);
		if (tokens.empty())
		{
			ELOG("Usage: money <amount>");
			return;
		}

		uint32 money = 0;
		if (!ParseUInt(tokens[0], money))
		{
			ELOG("Invalid money amount: " + tokens[0]);
			return;
		}
		m_realmConnector.GiveMoney(money);
	}

	void WorldState::Command_AddItem(const std::string &cmd, const std::string &args) const
	{
		const auto tokens = ParseCommandArgs(args);
		if (tokens.empty())
		{
			ELOG("Usage: additem <item_id> [<count>]");
			return;
		}

		uint32 itemId = 0;
		if (!ParseUInt(tokens[0], itemId))
		{
			ELOG("Invalid item id: " + tokens[0]);
			return;
		}
		uint32 count = 1;

		if (tokens.size() > 1)
		{
			if (!ParseUInt(tokens[1], count))
			{
				ELOG("Invalid count: " + tokens[1]);
				return;
			}
		}

		m_realmConnector.AddItem(itemId, count);
	}

	void WorldState::Command_WorldPort(const std::string &cmd, const std::string &args) const
	{
		const auto tokens = ParseCommandArgs(args);
		if (tokens.empty())
		{
			ELOG("Usage: worldport <map_id> [<x>] [<y>] [<z>] [<facing degree>]");
			return;
		}

		// There is no controlled unit while a map change is loading.
		const auto unit = m_playerController->GetControlledUnit();
		if (!unit)
		{
			ELOG("No player character available");
			return;
		}

		Vector3 position = unit->GetPosition();
		Radian facing = unit->GetFacing();

		uint32 mapId = 0;
		if (!ParseUInt(tokens[0], mapId))
		{
			ELOG("Invalid map id: " + tokens[0]);
			return;
		}

		if (tokens.size() > 1)
		{
			if (!ParseFloat(tokens[1], position.x))
			{
				ELOG("Invalid x position: " + tokens[1]);
				return;
			}
		}
		if (tokens.size() > 2)
		{
			if (!ParseFloat(tokens[2], position.y))
			{
				ELOG("Invalid y position: " + tokens[2]);
				return;
			}
		}
		if (tokens.size() > 3)
		{
			if (!ParseFloat(tokens[3], position.z))
			{
				ELOG("Invalid z position: " + tokens[3]);
				return;
			}
		}
		if (tokens.size() > 4)
		{
			float facingDeg = 0.0f;
			if (!ParseFloat(tokens[4], facingDeg))
			{
				ELOG("Invalid facing degree: " + tokens[4]);
				return;
			}
			facing = Degree(facingDeg);
		}

		m_realmConnector.WorldPort(mapId, position, facing);
	}

	void WorldState::Command_Speed(const std::string &cmd, const std::string &args) const
	{
		const auto tokens = ParseCommandArgs(args);
		if (tokens.empty())
		{
			ELOG("Usage: speed <speed>");
			return;
		}

		float speed = 0.0f;
		if (!ParseFloat(tokens[0], speed))
		{
			ELOG("Invalid speed value: " + tokens[0]);
			return;
		}
		speed = std::min(50.0f, speed);
		if (speed <= 0.0f)
		{
			ELOG("Speed must be greater than 0!");
			return;
		}

		m_realmConnector.SetSpeed(speed);
	}

	void WorldState::Command_SwimSpeed(const std::string &cmd, const std::string &args) const
	{
		const auto tokens = ParseCommandArgs(args);
		if (tokens.empty())
		{
			ELOG("Usage: swimspeed <speed>");
			return;
		}

		float speed = 0.0f;
		if (!ParseFloat(tokens[0], speed) || !(speed > 0.0f))
		{
			ELOG("Invalid swim speed value: " + tokens[0]);
			return;
		}

		m_realmConnector.SetSwimSpeed(std::min(50.0f, speed));
	}

	void WorldState::Command_Summon(const std::string &cmd, const std::string &args) const
	{
		const auto tokens = ParseCommandArgs(args);
		if (tokens.empty())
		{
			ELOG("Usage: summon <playername>");
			return;
		}

		m_realmConnector.SummonPlayer(tokens[0]);
	}

	void WorldState::Command_Port(const std::string &cmd, const std::string &args) const
	{
		const auto tokens = ParseCommandArgs(args);
		if (tokens.empty())
		{
			ELOG("Usage: port <playername>");
			return;
		}

		m_realmConnector.TeleportToPlayer(tokens[0]);
	}

	void WorldState::Command_CheckLineOfSight(const std::string &cmd, const std::string &args) const
	{
		const auto player = ObjectMgr::GetActivePlayer();
		if (!player)
		{
			ELOG("checklos: no active player");
			return;
		}

		const uint64 targetGuid = player->Get<uint64>(object_fields::TargetUnit);
		if (targetGuid == 0)
		{
			ELOG("checklos: no target selected - select a unit first");
			return;
		}

		m_realmConnector.CheckLineOfSight(targetGuid);
	}

	void WorldState::Command_Pos(const std::string &cmd, const std::string &args) const
	{
		const auto player = ObjectMgr::GetActivePlayer();
		if (!player)
		{
			ELOG("pos: no active player");
			return;
		}

		const Vector3& pos = player->GetPosition();
		const float facingDeg = player->GetFacing().GetValueDegrees();
		const uint32 mapId = player->GetMapId();
		DLOG("Position: map=" << mapId
			<< " x=" << pos.x
			<< " y=" << pos.y
			<< " z=" << pos.z
			<< " facing=" << facingDeg);
	}

	void WorldState::Command_TargetInfo(const std::string &cmd, const std::string &args) const
	{
		const auto player = ObjectMgr::GetActivePlayer();
		if (!player)
		{
			ELOG("targetinfo: no active player");
			return;
		}

		const uint64 targetGuid = player->Get<uint64>(object_fields::TargetUnit);
		if (targetGuid == 0)
		{
			ELOG("targetinfo: no target selected");
			return;
		}

		const auto target = ObjectMgr::Get<GameObjectC>(targetGuid);
		if (!target)
		{
			ELOG("targetinfo: target not found in object manager");
			return;
		}

		const uint32 entry = target->Get<uint32>(object_fields::Entry);

		std::ostringstream oss;
		oss << "Target: guid=0x" << std::hex << targetGuid << std::dec
			<< " entry=" << entry;

		if (target->IsUnit())
		{
			const auto& unit = target->AsUnit();
			const uint32 level = unit.Get<uint32>(object_fields::Level);
			const uint32 health = unit.Get<uint32>(object_fields::Health);
			const uint32 maxHealth = unit.Get<uint32>(object_fields::MaxHealth);
			const Vector3& pos = unit.GetPosition();
			oss << " level=" << level
				<< " hp=" << health << "/" << maxHealth
				<< " pos=(" << pos.x << ", " << pos.y << ", " << pos.z << ")"
				<< " name=\"" << unit.GetName() << "\"";
		}

		if (target->GetTypeId() == ObjectTypeId::Player)
		{
			oss << " [PLAYER]";
		}
		else if (target->GetTypeId() == ObjectTypeId::Unit)
		{
			oss << " [CREATURE]";
		}

		DLOG(oss.str());
	}

	void WorldState::Command_Morph(const std::string &cmd, const std::string &args) const
	{
		const auto tokens = ParseCommandArgs(args);
		if (tokens.empty())
		{
			ELOG("Usage: morph <displayId>");
			return;
		}

		uint32 displayId = 0;
		if (!ParseUInt(tokens[0], displayId))
		{
			ELOG("Invalid display id: " + tokens[0]);
			return;
		}

		m_realmConnector.Morph(displayId);
	}

	void WorldState::Command_Kill(const std::string &cmd, const std::string &args) const
	{
		m_realmConnector.KillTarget();
	}

	void WorldState::Command_Revive(const std::string &cmd, const std::string &args) const
	{
		m_realmConnector.ReviveTarget();
	}

	void WorldState::Command_Godmode(const std::string &cmd, const std::string &args) const
	{
		// No argument toggles on, which is what you want when testing a long fight. An explicit
		// "0"/"off"/"false" turns it back off so the same session can verify that damage resumes.
		bool enable = true;
		if (!args.empty())
		{
			const String value = args.substr(0, args.find_first_of(" \t"));
			enable = !(value == "0" || value == "off" || value == "false");
		}

		m_realmConnector.CheatGodmode(enable);
		ILOG("Godmode " << (enable ? "enabled" : "disabled"));
	}

	void WorldState::Command_Invisible(const std::string &cmd, const std::string &args) const
	{
		// Same argument convention as godmode: no argument enables, "0"/"off"/"false" disables.
		bool enable = true;
		if (!args.empty())
		{
			const String value = args.substr(0, args.find_first_of(" \t"));
			enable = !(value == "0" || value == "off" || value == "false");
		}

		m_realmConnector.CheatInvisible(enable);
		ILOG("GM invisibility " << (enable ? "enabled" : "disabled"));
	}

	void WorldState::Command_Ghost(const std::string &cmd, const std::string &args) const
	{
		// No name stops ghosting; the realm answers with a system message either way.
		const auto tokens = ParseCommandArgs(args);
		m_realmConnector.CheatGhost(tokens.empty() ? String() : tokens[0]);
	}

	void WorldState::Command_Damage(const std::string &cmd, const std::string &args) const
	{
		if (args.empty())
		{
			ELOG("Usage: damage <amount>");
			return;
		}

		const int32 amount = std::atoi(args.c_str());
		if (amount <= 0)
		{
			ELOG("Damage amount must be a positive number");
			return;
		}

		m_realmConnector.CheatDamage(static_cast<uint32>(amount));
	}

	void WorldState::Command_ResetCooldowns(const std::string &cmd, const std::string &args) const
	{
		m_realmConnector.CheatResetCooldowns();
	}

	void WorldState::Command_Heal(const std::string &cmd, const std::string &args) const
	{
		m_realmConnector.CheatHeal();
	}

	void WorldState::Command_SetSubsystem(const std::string &cmd, const std::string &args) const
	{
		std::istringstream stream(args);
		std::string name;
		std::string state;
		stream >> name >> state;

		// Accept the script name in any case ("bug_report" as well as "BUG_REPORT").
		std::transform(name.begin(), name.end(), name.begin(), [](const unsigned char c) { return static_cast<char>(std::toupper(c)); });

		game::Subsystem subsystem;
		if (!game::FindSubsystemByName(name.c_str(), subsystem) || (state != "on" && state != "off"))
		{
			ELOG("Usage: subsystem <name> on|off (e.g. subsystem BUG_REPORT off)");
			return;
		}

		m_realmConnector.CheatSetSubsystem(subsystem, state == "on");
	}

	void WorldState::Command_RestorePower(const std::string &cmd, const std::string &args) const
	{
		m_realmConnector.CheatRestorePower();
	}

	void WorldState::Command_SetTime(const std::string &cmd, const std::string &args) const
	{
		std::istringstream stream(args);
		std::string timeArg;
		std::string transitionArg;
		stream >> timeArg >> transitionArg;

		if (timeArg.empty())
		{
			ILOG("Current time of day: " << FormatTimeOfDay(m_gameTime.GetTargetTime()));
			ELOG("Usage: settime <HH:MM[:SS]> [transition seconds] | settime reset [transition seconds]");
			return;
		}

		uint32 transitionMs = DefaultTimeOfDayTransitionMs;
		if (!transitionArg.empty())
		{
			uint32 transitionSeconds = 0;
			const auto [ptr, ec] = std::from_chars(transitionArg.data(), transitionArg.data() + transitionArg.size(), transitionSeconds);
			if (ec != std::errc() || ptr != transitionArg.data() + transitionArg.size() || transitionSeconds > MaxTimeOfDayTransitionMs / 1000)
			{
				ELOG("Transition must be a whole number of seconds between 0 and " << MaxTimeOfDayTransitionMs / 1000);
				return;
			}

			transitionMs = transitionSeconds * 1000;
		}

		if (timeArg == "reset")
		{
			m_realmConnector.CheatResetTimeOfDay(transitionMs);
			ILOG("Resetting the time of day to the server's system time");
			return;
		}

		GameTime timeOfDay = 0;
		if (!ParseTimeOfDay(timeArg, timeOfDay))
		{
			ELOG("Invalid time of day '" << timeArg << "', expected a 24 hour time like 21:30 or 06:15:00");
			return;
		}

		m_realmConnector.CheatSetTimeOfDay(timeOfDay, transitionMs);
		ILOG("Setting the time of day to " << FormatTimeOfDay(timeOfDay));
	}
#endif

	void WorldState::Command_Shutdown(const std::string &cmd, const std::string &args) const
	{
		std::istringstream stream(args);
		std::string arg;
		stream >> arg;

		if (arg.empty())
		{
			ELOG("Usage: shutdown <seconds | m:ss | h:mm:ss> | shutdown cancel");
			return;
		}

		if (arg == "cancel")
		{
			m_realmConnector.GmShutdown(game::gm_shutdown_action::Cancel, 0);
			ILOG("Requested cancellation of the pending realm shutdown");
			return;
		}

		uint32 delaySeconds = 0;
		if (!ParseShutdownDelay(arg, delaySeconds))
		{
			ELOG("Invalid shutdown delay '" << arg << "': expected seconds, m:ss or h:mm:ss, at most " << MaxShutdownDelaySeconds / 3600 << " hours");
			return;
		}

		m_realmConnector.GmShutdown(game::gm_shutdown_action::Start, delaySeconds);
		ILOG("Requested a realm shutdown in " << FormatShutdownTime(delaySeconds).time);
	}

	void WorldState::Command_Shards(const std::string &cmd, const std::string &args) const
	{
		m_realmConnector.GmShardList();
	}

	void WorldState::Command_ShardGoto(const std::string &cmd, const std::string &args) const
	{
		std::istringstream stream(args);
		std::string shard;
		stream >> shard;

		// No id is longer than its text form of 36 characters.
		if (shard.empty() || shard.size() > 36)
		{
			ELOG("Usage: shardgoto <id or start of the id, see 'shards'>");
			return;
		}

		m_realmConnector.GmShardGoto(shard);
	}

	void WorldState::Command_ShardClose(const std::string &cmd, const std::string &args) const
	{
		std::istringstream stream(args);
		std::string shard;
		stream >> shard;

		uint32 seconds = 0;
		const bool hasTime = static_cast<bool>(stream >> seconds);
		if (shard.empty() || shard.size() > 36 || (!hasTime && !stream.eof()))
		{
			ELOG("Usage: shardclose <id or start of the id, see 'shards'> [seconds]");
			return;
		}

		m_realmConnector.GmShardClose(shard, hasTime ? seconds : 0);
	}

	void WorldState::Command_ShardDrain(const std::string &cmd, const std::string &args) const
	{
		std::istringstream stream(args);
		std::string shard;
		stream >> shard;
		if (shard.empty() || shard.size() > 36)
		{
			ELOG("Usage: sharddrain <id or start of the id, see 'shards'>");
			return;
		}

		m_realmConnector.GmShardDrain(shard);
	}

	void WorldState::Command_Nodes(const std::string &cmd, const std::string &args) const
	{
		m_realmConnector.GmNodeList();
	}

	void WorldState::Command_NodeRetire(const std::string &cmd, const std::string &args) const
	{
		std::istringstream stream(args);
		std::string name;
		stream >> std::quoted(name);

		uint32 seconds = 0;
		const bool hasTime = static_cast<bool>(stream >> seconds);
		if (name.empty() || name.size() > 255 || (!hasTime && !stream.eof()))
		{
			ELOG("Usage: noderetire <name, see 'nodes'> [seconds]");
			return;
		}

		m_realmConnector.GmNodeRetire(name, hasTime ? seconds : 0);
	}

	void WorldState::Command_NodeRetireCancel(const std::string &cmd, const std::string &args) const
	{
		std::istringstream stream(args);
		std::string name;
		stream >> std::quoted(name);
		if (name.empty() || name.size() > 255)
		{
			ELOG("Usage: noderetirecancel <name, see 'nodes'>");
			return;
		}

		m_realmConnector.GmNodeRetireCancel(name);
	}
}
