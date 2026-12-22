// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "tutorial_client.h"

#include "quest_client.h"

#include "frame_ui/frame_mgr.h"
#include "game_client/game_player_c.h"
#include "game_client/object_mgr.h"
#include "log/default_log_levels.h"
#include "luabind_lambda.h"

namespace mmo
{
	extern uint32 g_mapId;

	namespace
	{
		constexpr const char* TutorialStateChangedEvent = "TUTORIAL_STATE_CHANGED";
	}

	TutorialClient::TutorialClient(RealmConnector& connector, const QuestClient& questClient, const proto_client::Project& project)
		: m_connector(connector)
		, m_questClient(questClient)
		, m_project(project)
	{
	}

	void TutorialClient::Initialize()
	{
		m_handlers += m_connector.RegisterAutoPacketHandler(game::realm_client_packet::TutorialState, *this, &TutorialClient::OnTutorialState);
	}

	void TutorialClient::Shutdown()
	{
		m_handlers.Clear();
		m_known = false;
		m_enabled = true;
		m_introQuestRewarded = false;
		m_completedLessons.clear();
	}

	void TutorialClient::RegisterScriptFunctions(lua_State* lua)
	{
#ifdef __INTELLISENSE__
#pragma warning(disable : 28)
#endif
		LUABIND_MODULE(lua,
			luabind::def_lambda("IsTutorialStateKnown", [this]() { return m_known; }),
			luabind::def_lambda("IsTutorialEnabled", [this]() { return m_known && m_enabled; }),
			luabind::def_lambda("IsTutorialIntroQuestRewarded", [this]() { return m_introQuestRewarded; }),
			luabind::def_lambda("IsTutorialLessonDone", [this](const int32 lessonId)
			{
				return lessonId > 0 && lessonId <= game::MaxTutorialLessonId && m_completedLessons.contains(static_cast<uint16>(lessonId));
			}),
			luabind::def_lambda("CompleteTutorialLesson", [this](const int32 lessonId) { CompleteLesson(lessonId); }),
			luabind::def_lambda("SetTutorialEnabled", [this](const bool enabled) { SetEnabled(enabled); }),
			luabind::def_lambda("ResetTutorial", [this]() { Reset(); }),
			luabind::def_lambda("IsInQuestArea", [this](const uint32 questId) { return IsInQuestArea(questId); }),
			luabind::def_lambda("GetQuestKillProgress", [this](const uint32 questId) { return GetQuestKillProgress(questId); }),
			luabind::def_lambda("IsInInstance", [this]() { return IsInInstance(); }),
			luabind::def_lambda("GetActiveClassId", []()
			{
				const auto player = ObjectMgr::GetActivePlayer();
				return player ? static_cast<int32>(player->GetActiveKnownClassId()) : -1;
			}),
			luabind::def_lambda("IsPlayerInCombat", []()
			{
				const auto player = ObjectMgr::GetActivePlayer();
				return player && player->IsInCombat();
			}),
			luabind::def_lambda("IsPlayerSitting", []()
			{
				const auto player = ObjectMgr::GetActivePlayer();
				return player && player->GetStandState() == unit_stand_state::Sit;
			}),
			luabind::def_lambda("IsPlayerGliding", []()
			{
				const auto player = ObjectMgr::GetActivePlayer();
				return player && player->IsGliding();
			}),
			luabind::def_lambda("IsPlayerSpellKnown", [](const uint32 spellId)
			{
				const auto player = ObjectMgr::GetActivePlayer();
				return player && player->HasSpell(spellId);
			}),
			luabind::def<std::function<void(float&, float&, float&)>>("GetPlayerPosition", [](float& out_x, float& out_y, float& out_z)
			{
				const auto player = ObjectMgr::GetActivePlayer();
				const Vector3 position = player ? player->GetPosition() : Vector3::Zero;
				out_x = position.x;
				out_y = position.y;
				out_z = position.z;
			}, luabind::meta::join<luabind::pure_out_value<1>, luabind::pure_out_value<2>, luabind::pure_out_value<3>>::type())
		);
#ifdef __INTELLISENSE__
#pragma warning(default : 28)
#endif
	}

	void TutorialClient::OnQuestRewarded(const uint32 questId)
	{
		if (questId == game::TutorialIntroQuestId)
		{
			m_introQuestRewarded = true;
		}
	}

	PacketParseResult TutorialClient::OnTutorialState(game::IncomingPacket& packet)
	{
		game::TutorialState state;
		if (!(packet >> state))
		{
			ELOG("Failed to read TutorialState packet");
			return PacketParseResult::Disconnect;
		}

		m_known = true;
		m_enabled = state.enabled;
		m_introQuestRewarded = m_introQuestRewarded || state.introQuestRewarded;
		m_completedLessons.clear();
		m_completedLessons.insert(state.completedLessons.begin(), state.completedLessons.end());

		FrameManager::Get().TriggerLuaEvent(TutorialStateChangedEvent);
		return PacketParseResult::Pass;
	}

	void TutorialClient::CompleteLesson(const int32 lessonId)
	{
		if (!m_known || lessonId <= 0 || lessonId > game::MaxTutorialLessonId)
		{
			return;
		}

		if (!m_completedLessons.insert(static_cast<uint16>(lessonId)).second)
		{
			return;
		}

		m_connector.sendSinglePacket([lessonId](game::OutgoingPacket& packet)
		{
			packet.Start(game::client_realm_packet::TutorialLessonCompleted);
			packet << io::write<uint16>(static_cast<uint16>(lessonId));
			packet.Finish();
		});
	}

	void TutorialClient::SetEnabled(const bool enabled)
	{
		if (!m_known || m_enabled == enabled)
		{
			return;
		}

		m_enabled = enabled;
		m_connector.sendSinglePacket([enabled](game::OutgoingPacket& packet)
		{
			packet.Start(game::client_realm_packet::TutorialSetEnabled);
			packet << io::write<uint8>(enabled ? 1 : 0);
			packet.Finish();
		});

		FrameManager::Get().TriggerLuaEvent(TutorialStateChangedEvent);
	}

	void TutorialClient::Reset()
	{
		if (!m_known)
		{
			return;
		}

		m_enabled = true;
		m_completedLessons.clear();
		m_connector.sendSinglePacket([](game::OutgoingPacket& packet)
		{
			packet.Start(game::client_realm_packet::TutorialReset);
			packet.Finish();
		});

		FrameManager::Get().TriggerLuaEvent(TutorialStateChangedEvent);
	}

	bool TutorialClient::IsInQuestArea(const uint32 questId) const
	{
		const auto player = ObjectMgr::GetActivePlayer();
		if (!player)
		{
			return false;
		}

		for (uint32 i = 0; i < m_questClient.GetNumQuestLogEntries(); ++i)
		{
			const QuestLogEntry* entry = m_questClient.GetQuestLogEntry(i);
			if (!entry || entry->questId != questId || !entry->quest)
			{
				continue;
			}

			const QuestInfo& info = *entry->quest;
			if (!info.hasObjectiveArea || info.objectiveAreaMapId != g_mapId)
			{
				return false;
			}

			const Vector3 position = player->GetPosition();
			const float dx = position.x - info.objectiveAreaX;
			const float dz = position.z - info.objectiveAreaZ;
			return dx * dx + dz * dz <= info.objectiveAreaRadius * info.objectiveAreaRadius;
		}

		return false;
	}

	uint32 TutorialClient::GetQuestKillProgress(const uint32 questId) const
	{
		for (uint32 i = 0; i < m_questClient.GetNumQuestLogEntries(); ++i)
		{
			const QuestLogEntry* entry = m_questClient.GetQuestLogEntry(i);
			if (entry && entry->questId == questId)
			{
				return entry->counters[0];
			}
		}

		return 0;
	}

	bool TutorialClient::IsInInstance() const
	{
		if (!ObjectMgr::GetActivePlayer())
		{
			return false;
		}

		const proto_client::MapEntry* map = m_project.maps.getById(g_mapId);
		return map && map->instancetype() != proto_client::MapEntry_MapInstanceType_GLOBAL;
	}
}
