// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "tutorial_module.h"

#include "sessions/player_manager.h"

#include "log/default_log_levels.h"

#include <algorithm>

namespace mmo
{
	TutorialModule::TutorialModule(AsyncTutorialDatabase& database, PlayerManager& playerManager)
		: m_database(database)
		, m_playerManager(playerManager)
	{
	}

	void TutorialModule::RegisterPacketHandlers(Player& player, Player::PacketHandlerHandleContainer& handlers)
	{
		handlers += player.RegisterAutoPacketHandler(game::client_realm_packet::TutorialLessonCompleted, [this, &player](game::IncomingPacket& packet)
		{
			return OnLessonCompleted(player, packet);
		});
		handlers += player.RegisterAutoPacketHandler(game::client_realm_packet::TutorialSetEnabled, [this, &player](game::IncomingPacket& packet)
		{
			return OnSetEnabled(player, packet);
		});
		handlers += player.RegisterAutoPacketHandler(game::client_realm_packet::TutorialReset, [this, &player](game::IncomingPacket& packet)
		{
			return OnReset(player, packet);
		});
	}

	void TutorialModule::OnEnteredWorld(Player& player)
	{
		if (!IsAvailableTo(player))
		{
			return;
		}

		const std::vector<uint32>& rewardedQuestIds = player.GetCharacterData().rewardedQuestIds;
		const bool introQuestRewarded = std::find(rewardedQuestIds.begin(), rewardedQuestIds.end(), game::TutorialIntroQuestId) != rewardedQuestIds.end();

		// The player may be gone by the time the state arrives, so it is looked up again.
		LoadState(player.GetAccountId(), introQuestRewarded, [this, characterGuid = player.GetCharacterGuid()](const game::TutorialState& state)
		{
			Player* player = m_playerManager.GetPlayerByCharacterGuid(characterGuid);
			if (!player || !IsAvailableTo(*player))
			{
				return;
			}

			player->SendPacket([&state](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::TutorialState);
				packet << state;
				packet.Finish();
			});
		});
	}

	void TutorialModule::LoadState(const uint64 accountId, const bool introQuestRewarded, LoadedCallback loaded)
	{
		auto handler = [accountId, introQuestRewarded, loaded = std::move(loaded)](const std::optional<TutorialAccountData>& data)
		{
			if (!data)
			{
				ELOG("Could not load the tutorial progress of account " << accountId);
				return;
			}

			game::TutorialState state;
			state.enabled = data->enabled;
			state.introQuestRewarded = introQuestRewarded;
			state.completedLessons = data->completedLessons;
			loaded(state);
		};

		m_database.asyncRequestKeyed(accountId, std::move(handler), &ITutorialDatabase::LoadTutorial, accountId);
	}

	bool TutorialModule::CompleteLesson(const uint64 accountId, const uint32 lessonId)
	{
		if (lessonId == 0 || lessonId > game::MaxTutorialLessonId)
		{
			return false;
		}

		m_database.asyncRequestKeyed(accountId, [](bool) {}, &ITutorialDatabase::AddTutorialLesson, accountId, static_cast<uint16>(lessonId));
		return true;
	}

	void TutorialModule::SetEnabled(const uint64 accountId, const bool enabled)
	{
		m_database.asyncRequestKeyed(accountId, [](bool) {}, &ITutorialDatabase::SetTutorialEnabled, accountId, enabled);
	}

	void TutorialModule::Reset(const uint64 accountId)
	{
		m_database.asyncRequestKeyed(accountId, [](bool) {}, &ITutorialDatabase::ResetTutorial, accountId);
	}

	PacketParseResult TutorialModule::OnLessonCompleted(Player& player, game::IncomingPacket& packet)
	{
		uint16 lessonId = 0;
		if (!(packet >> io::read<uint16>(lessonId)))
		{
			return PacketParseResult::Disconnect;
		}

		if (IsAvailableTo(player) && !CompleteLesson(player.GetAccountId(), lessonId))
		{
			WLOG("Account " << player.GetAccountId() << " completed the unknown tutorial lesson " << lessonId);
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult TutorialModule::OnSetEnabled(Player& player, game::IncomingPacket& packet)
	{
		uint8 enabled = 0;
		if (!(packet >> io::read<uint8>(enabled)))
		{
			return PacketParseResult::Disconnect;
		}

		if (IsAvailableTo(player))
		{
			SetEnabled(player.GetAccountId(), enabled != 0);
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult TutorialModule::OnReset(Player& player, game::IncomingPacket&)
	{
		if (IsAvailableTo(player))
		{
			Reset(player.GetAccountId());
		}

		return PacketParseResult::Pass;
	}
}
