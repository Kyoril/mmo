// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "world_merge_client.h"

#include "base/clock.h"
#include "frame_ui/frame_mgr.h"
#include "game/world_closing_notice.h"
#include "log/default_log_levels.h"
#include "luabind_lambda.h"

namespace mmo
{
	namespace
	{
		constexpr const char* WorldMergeChangedEvent = "WORLD_MERGE_CHANGED";
		constexpr const char* WorldMergeGroupSwitchEvent = "WORLD_MERGE_GROUP_SWITCH";
	}

	WorldMergeClient::WorldMergeClient(RealmConnector& connector)
		: m_connector(connector)
	{
	}

	void WorldMergeClient::Initialize()
	{
		m_handlers += m_connector.RegisterAutoPacketHandler(game::realm_client_packet::WorldClosing, *this, &WorldMergeClient::OnWorldClosing);
	}

	void WorldMergeClient::Shutdown()
	{
		m_handlers.Clear();
		Forget();
	}

	void WorldMergeClient::RegisterScriptFunctions(lua_State* lua)
	{
#ifdef __INTELLISENSE__
#pragma warning(disable : 28)
#endif
		LUABIND_MODULE(lua,
			luabind::def_lambda("GetWorldMergeTime", [this]() { return GetRemainingSeconds(); }),
			luabind::def_lambda("IsWorldSwitchPending", [this]() { return m_isSwitchPending; }),
			luabind::def_lambda("SwitchWorldNow", [this]() { SwitchNow(); })
		);
#ifdef __INTELLISENSE__
#pragma warning(default : 28)
#endif
	}

	PacketParseResult WorldMergeClient::OnWorldClosing(game::IncomingPacket& packet)
	{
		uint8 type = 0;
		uint32 seconds = 0;
		std::string name;
		if (!(packet >> io::read<uint8>(type) >> io::read<uint32>(seconds) >> io::read_container<uint8>(name)) ||
			type >= game::world_closing_notice::Count_)
		{
			ELOG("Failed to read WorldClosing packet");
			return PacketParseResult::Disconnect;
		}

		if (type == game::world_closing_notice::StaysOpen || type == game::world_closing_notice::Ended)
		{
			Forget();
		}
		else
		{
			m_isClosing = true;
			m_closesAt = GetAsyncTimeMs() + static_cast<GameTime>(seconds) * 1000;
			if (type == game::world_closing_notice::SwitchFailed)
			{
				m_isSwitchPending = false;
			}
		}

		FrameManager::Get().TriggerLuaEvent(WorldMergeChangedEvent);
		if (type == game::world_closing_notice::GroupSwitches && !m_isSwitchPending)
		{
			FrameManager::Get().TriggerLuaEvent(WorldMergeGroupSwitchEvent, name);
		}
		return PacketParseResult::Pass;
	}

	int32 WorldMergeClient::GetRemainingSeconds() const
	{
		if (!m_isClosing)
		{
			return -1;
		}

		const GameTime now = GetAsyncTimeMs();
		return m_closesAt > now ? static_cast<int32>((m_closesAt - now + 999) / 1000) : 0;
	}

	void WorldMergeClient::SwitchNow()
	{
		if (!m_isClosing || m_isSwitchPending)
		{
			return;
		}

		m_isSwitchPending = true;
		m_connector.sendSinglePacket([](game::OutgoingPacket& packet)
		{
			packet.Start(game::client_realm_packet::SwitchWorldNow);
			packet.Finish();
		});

		FrameManager::Get().TriggerLuaEvent(WorldMergeChangedEvent);
	}

	void WorldMergeClient::Forget()
	{
		m_isClosing = false;
		m_isSwitchPending = false;
		m_closesAt = 0;
	}
}
