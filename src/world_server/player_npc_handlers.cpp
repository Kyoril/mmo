// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "player.h"

#include "player_manager.h"
#include "lua_script_mgr.h"
#include "base/utilities.h"
#include "game/gossip.h"
#include "game_server/objects/game_creature_s.h"
#include "game_server/objects/game_object_s.h"
#include "game_server/objects/game_player_s.h"
#include "game_server/objects/game_bag_s.h"
#include "game_server/objects/game_world_object_s.h"
#include "proto_data/project.h"
#include "game/bank.h"
#include "game/loot.h"
#include "game/vendor.h"
#include "game_server/condition_mgr.h"
#include "game_server/gossip_menu_graph.h"

namespace mmo
{
	/// How far away from the quest giver a quest can still be accepted.
	static constexpr float QuestAcceptDistance = 30.0f;

	LuaScriptMgr* Player::GetScriptMgr() const
	{
		return m_worldInstance ? m_worldInstance->GetScriptMgr() : nullptr;
	}

	void Player::OnQuestGiverHello(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint64 questGiverGuid;
		if (!(contentReader >> io::read<uint64>(questGiverGuid)))
		{
			ELOG("Failed to read QuestGiverHello packet!");
			return;
		}
		OnServiceUsed(questGiverGuid);

		const GameCreatureS* unit = m_character->GetWorldInstance()->FindByGuid<GameCreatureS>(questGiverGuid);
		if (!unit)
		{
			return;
		}

		if (!unit->IsInteractable(*m_character))
		{
			return;
		}

		// Is this unit a quest giver?
		if (unit->GetEntry().quests_size() == 0 && unit->GetEntry().end_quests_size() == 0)
		{
			WLOG("Unit " << log_hex_digit(questGiverGuid) << " has no quests to offer or turn in!");
			return;
		}

		SendQuestGiverQuestList(*unit);
	}

	void Player::SendQuestGiverQuestList(const GameCreatureS& unit)
	{
		// Send the quest list to the client
		std::vector<char> buffer;
		io::VectorSink sink(buffer);
		typename game::Protocol::OutgoingPacket packet(sink);
		packet.Start(game::realm_client_packet::QuestGiverQuestList);
		packet << io::write<uint64>(unit.GetGuid()) << io::write_dynamic_range<uint16>(GetLocalizedString(unit.GetEntry().greeting_text(), unit.GetEntry().greeting_text_loc(), GetLocale()));	// TODO: 512 cap
		SerializeQuestList(unit, packet);
		packet.Finish();

		// Send proxy packet
		m_connector.SendProxyPacket(m_character->GetGuid(), packet.GetId(), packet.GetSize(), buffer);
	}

	bool Player::AcceptQuestAndNotify(const uint32 questId, const proto::QuestEntry& quest)
	{
		// We need this check since the quest can fail for various other reasons
		if (m_character->IsQuestlogFull())
		{
			SendPacket([](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::QuestLogFull);
				packet.Finish();
			});
			return false;
		}

		// Accept that quest
		if (!m_character->AcceptQuest(questId))
		{
			ELOG("Failed to accept quest " << questId);
			return false;
		}

		// Notify client that quest was accepted
		SendPacket([questId, quest = &quest, locale = GetLocale()](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::QuestAccepted);
			packet
				<< io::write_dynamic_range<uint8>(GetLocalizedString(quest->name(), quest->name_loc(), locale))
				<< io::write<uint32>(questId);
			packet.Finish();
		});

		return true;
	}

	void Player::OnAcceptQuest(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint64 questGiverGuid = 0;
		uint32 questId = 0;
		if (!(contentReader >> io::read<uint64>(questGiverGuid) >> io::read<uint32>(questId)))
		{
			ELOG("Failed to read AcceptQuest packet!");
			return;
		}
		OnServiceUsed(questGiverGuid);

		// Check if the quest exists
		const proto::QuestEntry* quest = m_project.quests.getById(questId);
		if (!quest)
		{
			WLOG("Tried to accept unknown quest id");
			return;
		}

		// Quest-starting items act as their own quest giver: validate against the player's
		// inventory instead of a world object.
		GameObjectS* questGiver = nullptr;
		if (IsItemGUID(questGiverGuid))
		{
			if (!ProvidesQuestFromItem(questGiverGuid, questId))
			{
				return;
			}
		}
		else
		{
			// Check if that object exists and provides the requested quest
			ASSERT(m_worldInstance);
			questGiver = m_worldInstance->FindByGuid<GameObjectS>(questGiverGuid);
			if (!questGiver || !questGiver->ProvidesQuest(questId))
			{
				return;
			}

			// The quest window stays open when the player walks a few steps, so this is far more than the
			// distance for talking. It keeps quests from being taken anywhere on the map.
			if (questGiver->GetSquaredDistanceTo(m_character->GetPosition(), true) > QuestAcceptDistance * QuestAcceptDistance)
			{
				WLOG("Player " << m_characterData.name << " tried to accept quest " << questId << " from too far away");
				return;
			}
		}

		if (!AcceptQuestAndNotify(questId, *quest))
		{
			return;
		}

		DLOG("Player " << m_characterData.name << " accepted quest " << questId << " from quest giver object " << log_hex_digit(questGiverGuid));

		if (questGiver && questGiver->IsUnit())
		{
			questGiver->AsUnit().RaiseTrigger(trigger_event::OnQuestAccept, { questId }, m_character.get());

			if (LuaScriptMgr* scripts = GetScriptMgr(); scripts && questGiver->GetTypeId() == ObjectTypeId::Unit)
			{
				scripts->OnQuestAccept(static_cast<GameCreatureS&>(*questGiver), *m_character, questId);
			}
		}

		// Ensure that the gossip menu is closed
		CloseGossip();

		// Immediately refresh interactability of nearby world objects gated on this quest
		RefreshQuestObjectInteractability(questId);
	}

	void Player::OnAbandonQuest(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint32 questId = 0;
		if (!(contentReader >> io::read<uint32>(questId)))
		{
			ELOG("Failed to read AbandonQuest packet!");
			return;
		}

		// Get quest info before abandoning
		const auto* quest = m_project.quests.getById(questId);
		if (!quest)
		{
			ELOG("Failed to abandon quest " << questId << ": quest not found");
			return;
		}

		if (!m_character->AbandonQuest(questId))
		{
			ELOG("Failed to abandon quest " << questId);
			return;
		}

		// Notify client that quest was abandoned
		SendPacket([questId, quest, locale = GetLocale()](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::QuestAbandoned);
			packet
				<< io::write_dynamic_range<uint8>(GetLocalizedString(quest->name(), quest->name_loc(), locale))
				<< io::write<uint32>(questId);
			packet.Finish();
		});
	}

	void Player::OnQuestGiverQueryQuest(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint64 questGiverGuid = 0;
		uint32 questId = 0;
		if (!(contentReader >> io::read<uint64>(questGiverGuid) >> io::read<uint32>(questId)))
		{
			ELOG("Failed to read AcceptQuest packet!");
			return;
		}
		OnServiceUsed(questGiverGuid);

		const auto* quest = m_project.quests.getById(questId);
		if (!quest)
		{
			return;
		}

		ASSERT(m_worldInstance);

		// Quest-starting items can be queried as quest givers as well.
		if (IsItemGUID(questGiverGuid))
		{
			if (!ProvidesQuestFromItem(questGiverGuid, questId))
			{
				return;
			}

			SendQuestDetails(questGiverGuid, *quest);
			return;
		}

		GameObjectS* questGiverObject = m_worldInstance->FindByGuid<GameObjectS>(questGiverGuid);
		if (!questGiverObject)
		{
			return;
		}

		if (!questGiverObject->ProvidesQuest(questId))
		{
			return;
		}

		if (!questGiverObject->IsInteractable(*m_character))
		{
			return;
		}

		SendQuestDetails(questGiverGuid, *quest);
	}

	bool Player::ProvidesQuestFromItem(const uint64 itemGuid, const uint32 questId) const
	{
		uint16 itemSlot = 0;
		if (!m_character->GetInventory().FindItemByGUID(itemGuid, itemSlot))
		{
			return false;
		}

		const auto item = m_character->GetInventory().GetItemAtSlot(itemSlot);
		if (!item)
		{
			return false;
		}

		return item->GetEntry().questentry() == questId;
	}

	void Player::QuestGiverChooseQuestReward(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint64 questGiverGuid = 0;
		uint32 questId = 0, rewardChoice = 0;
		if (!(contentReader >> io::read<uint64>(questGiverGuid) >> io::read<uint32>(questId) >> io::read<uint32>(rewardChoice)))
		{
			ELOG("Failed to read QuestGiverChooseQuestReward packet!");
			return;
		}
		OnServiceUsed(questGiverGuid);

		// Find quest giver
		GameCreatureS* questGiver = m_character->GetWorldInstance()->FindByGuid<GameCreatureS>(questGiverGuid);
		if (!questGiver)
		{
			ELOG("Unable to find quest giver!");
			return;
		}

		const auto* quest = m_project.quests.getById(questId);
		if (!quest)
		{
			return;
		}

		ASSERT(m_worldInstance);

		GameObjectS* questGiverObject = m_worldInstance->FindByGuid<GameObjectS>(questGiverGuid);
		if (!questGiverObject)
		{
			return;
		}

		if (!questGiverObject->EndsQuest(questId))
		{
			return;
		}

		if (!questGiverObject->IsInteractable(*m_character))
		{
			return;
		}

		// Reward this quest
		if (bool result = m_character->RewardQuest(questGiverGuid, questId, rewardChoice))
		{
			// Immediately remove interactability from world objects gated on this quest
			RefreshQuestObjectInteractability(questId);

			// RewardQuest already cast rewardspellcast on the player. The quest giver may react too,
			// e.g. cast a reward spell on the player itself.
			questGiver->RaiseTrigger(trigger_event::OnQuestReward, { questId }, m_character.get());

			if (LuaScriptMgr* scripts = GetScriptMgr(); scripts && questGiver->GetTypeId() == ObjectTypeId::Unit)
			{
				scripts->OnQuestComplete(static_cast<GameCreatureS&>(*questGiver), *m_character, questId);
			}

			// Quality of life: keep the conversation going after a turn-in instead of just closing
			// the dialog.

			// 1) If this quest has a follow-up in the chain that this NPC offers and the player is
			//    eligible for, jump straight into its details (saves the player two extra clicks).
			if (uint32 nextQuestId = quest->nextchainquestid(); nextQuestId &&
				questGiverObject->ProvidesQuest(nextQuestId) &&
				m_character->GetQuestStatus(nextQuestId) == quest_status::Available)
			{
				if (const auto* nextQuestEntry = m_project.quests.getById(nextQuestId))
				{
					SendQuestDetails(questGiverGuid, *nextQuestEntry);
					return;
				}
			}

			// 2) Otherwise inspect the quests this NPC still has for the player. This mirrors the
			//    set shown by SerializeQuestList (turn-ins + newly available quests).
			uint32 singleAvailableQuest = 0;
			uint32 singleCompletableQuest = 0;
			uint32 relevantQuestCount = 0;

			for (const auto& endQuestId : questGiver->GetEntry().end_quests())
			{
				const QuestStatus status = m_character->GetQuestStatus(endQuestId);
				if (status == quest_status::Incomplete || status == quest_status::Complete)
				{
					relevantQuestCount++;
					if (status == quest_status::Complete)
					{
						singleCompletableQuest = endQuestId;
					}
				}
			}

			for (const auto& offeredQuestId : questGiver->GetEntry().quests())
			{
				if (m_character->GetQuestStatus(offeredQuestId) == quest_status::Available)
				{
					relevantQuestCount++;
					singleAvailableQuest = offeredQuestId;
				}
			}

			// Nothing left to talk about: let the dialog close.
			if (relevantQuestCount == 0)
			{
				return;
			}

			// Exactly one relevant quest that the player can act on right now: open it directly.
			if (relevantQuestCount == 1)
			{
				if (singleAvailableQuest != 0)
				{
					if (const auto* nextQuestEntry = m_project.quests.getById(singleAvailableQuest))
					{
						SendQuestDetails(questGiverGuid, *nextQuestEntry);
						return;
					}
				}
				else if (singleCompletableQuest != 0)
				{
					if (const auto* completableEntry = m_project.quests.getById(singleCompletableQuest))
					{
						SendQuestReward(questGiverGuid, *completableEntry);
						return;
					}
				}
			}

			// More than one relevant quest (or a single in-progress one): reopen the quest list.
			std::vector<char> buffer;
			io::VectorSink sink(buffer);
			typename game::Protocol::OutgoingPacket listPacket(sink);
			listPacket.Start(game::realm_client_packet::QuestGiverQuestList);
			listPacket << io::write<uint64>(questGiverGuid) << io::write_dynamic_range<uint16>(GetLocalizedString(questGiver->GetEntry().greeting_text(), questGiver->GetEntry().greeting_text_loc(), GetLocale()));
			SerializeQuestList(*questGiver, listPacket);
			listPacket.Finish();

			m_connector.SendProxyPacket(m_character->GetGuid(), listPacket.GetId(), listPacket.GetSize(), buffer);
		}
	}

	void Player::OnQuestGiverStatusQuery(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint64 questGiverGuid;
		if (!(contentReader >> io::read<uint64>(questGiverGuid)))
		{
			ELOG("Failed to read QuestGiverStatusQuery packet!");
			return;
		}

		// Find quest giver
		GameCreatureS* questGiver = m_character->GetWorldInstance()->FindByGuid<GameCreatureS>(questGiverGuid);
		if (!questGiver)
		{
			ELOG("Unable to find quest giver!");
			return;
		}

		QuestgiverStatus status = questGiver->GetQuestGiverStatus(*m_character);
		SendPacket([questGiverGuid, status](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::QuestGiverStatus);
				packet << io::write<uint64>(questGiverGuid) << io::write<uint8>(status);
				packet.Finish();
			});
	}

	void Player::OnQuestGiverCompleteQuest(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint64 questGiverGuid = 0;
		uint32 questId = 0;
		if (!(contentReader >> io::read<uint64>(questGiverGuid) >> io::read<uint32>(questId)))
		{
			ELOG("Failed to read AcceptQuest packet!");
			return;
		}
		OnServiceUsed(questGiverGuid);

		const auto* quest = m_project.quests.getById(questId);
		if (!quest)
		{
			ELOG("Tried to complete unknown quest " << questId);
			return;
		}

		ASSERT(m_worldInstance);

		GameObjectS* questGiverObject = m_worldInstance->FindByGuid<GameObjectS>(questGiverGuid);
		if (!questGiverObject)
		{
			ELOG("Unable to find questgiver object " << log_hex_digit(questGiverGuid) << " while trying to complete quest " << questId);
			return;
		}

		if (!questGiverObject->EndsQuest(questId))
		{
			ELOG("Quest " << questId << " is not ended by questgiver " << log_hex_digit(questGiverGuid));
			return;
		}

		if (!questGiverObject->IsInteractable(*m_character))
		{
			return;
		}

		// Class-gated quests are frozen while a non-matching class is active: neither the
		// request-items dialog nor the reward dialog may open.
		if (!m_character->IsQuestClassAllowed(*quest))
		{
			return;
		}

		// Check the quest status
		const QuestStatus questStatus = m_character->GetQuestStatus(questId);
		if (questStatus != quest_status::Complete)
		{
			SendPacket([questGiverGuid, quest, this, questStatus](game::OutgoingPacket& packet)
				{
					packet.Start(game::realm_client_packet::QuestGiverRequestItems);
					packet
						<< io::write<uint64>(questGiverGuid)
						<< io::write<uint32>(quest->id())
						<< io::write_dynamic_range<uint8>(GetLocalizedString(quest->name(), quest->name_loc(), GetLocale()))
						<< io::write_dynamic_range<uint16>(GetLocalizedString(quest->requestitemstext(), quest->requestitemstext_loc(), GetLocale()));

					const size_t itemCountPos = packet.Sink().Position();
					uint16 itemCount = 0;
					packet << io::write<uint16>(itemCount);

					for (const auto& request : quest->requirements())
					{
						if (request.itemid() == 0)
						{
							continue;
						}

						itemCount++;
						packet
							<< io::write<uint32>(request.itemid())
							<< io::write<uint32>(request.itemcount());
						const auto* item = m_project.items.getById(request.itemid());
						packet
							<< io::write<uint32>(item ? item->displayid() : 0);
					}

					packet.Sink().Overwrite(itemCountPos, reinterpret_cast<const char*>(&itemCount), sizeof(itemCount));
					packet.Finish();
				});
			return;
		}

		SendQuestReward(questGiverGuid, *quest);
	}

	void Player::OnTrainerBuySpell(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint64 trainerGuid;
		uint32 spellId;
		if (!(contentReader >> io::read<uint64>(trainerGuid) >> io::read<uint32>(spellId)))
		{
			ELOG("Failed to read TrainerBuySpell packet!");
			return;
		}
		OnServiceUsed(trainerGuid);

		DLOG("Player wants to buy trainer spell " << spellId << " from trainer " << log_hex_digit(trainerGuid));

		ASSERT(m_character);
		ASSERT(m_character->GetWorldInstance());

		if (m_character->HasSpell(spellId))
		{
			ELOG("Player already knows that spell!");
			return;
		}

		GameCreatureS* trainerNpc = m_character->GetWorldInstance()->FindByGuid<GameCreatureS>(trainerGuid);
		if (!trainerNpc)
		{
			ELOG("Unable to find trainer npc!");
			return;
		}

		const auto* trainerEntry = m_project.trainers.getById(trainerNpc->GetEntry().trainerentry());
		if (!trainerEntry)
		{
			ELOG("Trainer npc does not seem to be an actual trainer!");
			return;
		}

		// Check basic interaction
		if (!trainerNpc->IsInteractable(*m_character))
		{
			return;
		}

		// A class trainer only sells to players whose active class matches its class.
		if (!IsTrainerClassAllowed(*trainerEntry))
		{
			SendTrainerBuyError(trainerGuid, trainer_result::FailedWrongClass);
			return;
		}

		for (const auto& trainerSpellEntry : trainerEntry->spells())
		{
			if (trainerSpellEntry.spell() == spellId)
			{
				const proto::SpellEntry* spellEntry = m_project.spells.getById(spellId);
				if (!spellEntry)
				{
					ELOG("Unknown spell " << spellId << " offered by trainer id " << log_hex_digit(trainerEntry->id()) << ", can't buy spell!");
					return;
				}

				// Follow-up ranks of a talent spell need the talent. The client never asks for this (its
				// trainer list shows the rank locked), so no error code is sent. Checked before any money
				// is taken: a dormant rank the player already owns must not be sold twice.
				if (!m_character->IsTalentGateSatisfied(*spellEntry))
				{
					WLOG("Player " << log_hex_digit(m_character->GetGuid()) << " tried to buy spell " << spellId << " without its required talent");
					return;
				}

				// Class trainers gate their spells by the player's CLASS level (so a fresh class
				// has to be leveled up first); other trainer types keep using the character level.
				const bool useClassLevel = trainerEntry->type() == proto::TrainerEntry_TrainerType_CLASS_TRAINER;
				const uint32 effectiveLevel = useClassLevel ? m_character->GetActiveClassLevel() : m_character->GetLevel();
				if (effectiveLevel < trainerSpellEntry.reqlevel())
				{
					SendTrainerBuyError(trainerGuid, trainer_result::FailedLevelTooLow);
					return;
				}

				if (trainerSpellEntry.reqskill() != 0)
				{
					const TradeSkillData* skill = m_character->GetTradeSkills().Get(trainerSpellEntry.reqskill());
					if (!skill || skill->value < trainerSpellEntry.reqskillval())
					{
						SendTrainerBuyError(trainerGuid, trainer_result::FailedSkillTooLow);
						return;
					}
				}

				if (!m_character->ConsumeMoney(trainerSpellEntry.spellcost()))
				{
					SendTrainerBuyError(trainerGuid, trainer_result::FailedNotEnoughMoney);
					return;
				}

				m_character->AddSpell(spellId);
				SendTrainerBuySucceeded(trainerGuid, spellId);
				return;
			}
		}
	}

	void Player::OnTrainerMenu(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint64 trainerGuid;
		if (!(contentReader >> io::read<uint64>(trainerGuid)))
		{
			ELOG("Failed to read TrainerMenu packet!");
			return;
		}
		OnServiceUsed(trainerGuid);

		const GameCreatureS* unit = m_character->GetWorldInstance()->FindByGuid<GameCreatureS>(trainerGuid);
		if (!unit)
		{
			return;
		}

		DLOG("Requested trainer menu from npc " << log_hex_digit(trainerGuid) << " (" << unit->GetEntry().name() << ")");

		// Is this unit a trainer?
		const proto::UnitEntry& unitEntry = unit->GetEntry();
		const proto::TrainerEntry* trainer = nullptr;
		if (unitEntry.trainerentry() != 0)
		{
			trainer = m_project.trainers.getById(unitEntry.trainerentry());
		}

		if (!trainer)
		{
			return;
		}

		HandleTrainerGossip(*trainer, *unit);
	}

	void Player::OnListInventory(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint64 vendorGuid;
		if (!(contentReader >> io::read<uint64>(vendorGuid)))
		{
			ELOG("Failed to read ListInventory packet!");
			return;
		}
		OnServiceUsed(vendorGuid);

		const GameCreatureS* unit = m_character->GetWorldInstance()->FindByGuid<GameCreatureS>(vendorGuid);
		if (!unit)
		{
			return;
		}

		DLOG("Requested vendor inventory from npc " << log_hex_digit(vendorGuid) << " (" << unit->GetEntry().name() << ")");

		// Is this unit a trainer?
		const proto::UnitEntry& unitEntry = unit->GetEntry();
		const proto::VendorEntry* vendor = nullptr;
		if (unitEntry.vendorentry() != 0)
		{
			vendor = m_project.vendors.getById(unitEntry.vendorentry());
		}

		if (!vendor)
		{
			return;
		}

		HandleVendorGossip(*vendor, *unit);
	}

	void Player::OnBankerActivate(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint64 bankerGuid;
		if (!(contentReader >> io::read<uint64>(bankerGuid)))
		{
			ELOG("Failed to read BankerActivate packet!");
			return;
		}
		OnServiceUsed(bankerGuid);

		const GameCreatureS* unit = m_character->GetWorldInstance()->FindByGuid<GameCreatureS>(bankerGuid);
		if (!unit)
		{
			return;
		}

		if ((unit->Get<uint32>(object_fields::NpcFlags) & npc_flags::Banker) == 0)
		{
			WLOG("Npc " << log_hex_digit(bankerGuid) << " (" << unit->GetEntry().name() << ") is not a banker");
			return;
		}

		HandleBankerGossip(*unit);
	}

	void Player::HandleBankerGossip(const GameCreatureS& bankerUnit)
	{
		constexpr float interactionDistance = 5.0f;

		if (!bankerUnit.IsAlive() ||
			bankerUnit.UnitIsEnemy(*m_character) ||
			!m_character->IsAlive() ||
			m_character->GetSquaredDistanceTo(bankerUnit.GetPosition(), true) > interactionDistance * interactionDistance)
		{
			return;
		}

		m_activeBankerGuid = bankerUnit.GetGuid();
		SendShowBank(bankerUnit.GetGuid());
	}

	bool Player::IsBankAccessible() const
	{
		constexpr float interactionDistance = 5.0f;

		if (m_activeBankerGuid == 0 || !m_character->GetWorldInstance())
		{
			return false;
		}

		const GameCreatureS* banker = m_character->GetWorldInstance()->FindByGuid<GameCreatureS>(m_activeBankerGuid);
		if (!banker || !banker->IsAlive() || banker->UnitIsEnemy(*m_character) || !m_character->IsAlive())
		{
			return false;
		}

		return m_character->GetSquaredDistanceTo(banker->GetPosition(), true) <= interactionDistance * interactionDistance;
	}

	bool Player::CheckBankSlotAccess(const uint16 srcAbsolute, const uint16 dstAbsolute)
	{
		const InventorySlot srcSlot = InventorySlot::FromAbsolute(srcAbsolute);
		const InventorySlot dstSlot = InventorySlot::FromAbsolute(dstAbsolute);

		const bool touchesBank =
			srcSlot.IsBankItem() || srcSlot.IsBankBag() || srcSlot.IsBankBagContent() ||
			dstSlot.IsBankItem() || dstSlot.IsBankBag() || dstSlot.IsBankBagContent();
		if (!touchesBank)
		{
			return true;
		}

		if (!IsBankAccessible())
		{
			// Terminate the bank session: the banker died, despawned, turned hostile or
			// someone moved out of range. A locally modified UI can keep the bank frame
			// open, so every bank slot operation has to be rejected from here on.
			m_activeBankerGuid = 0;

			SendInventoryError(inventory_change_failure::TooFarAwayFromBank);
			return false;
		}

		OnServiceUsed(m_activeBankerGuid);
		return true;
	}

	void Player::OnBuyBankBagSlot(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint64 bankerGuid;
		if (!(contentReader >> io::read<uint64>(bankerGuid)))
		{
			ELOG("Failed to read BuyBankBagSlot packet!");
			return;
		}
		OnServiceUsed(bankerGuid);

		if (bankerGuid != m_activeBankerGuid || !IsBankAccessible())
		{
			m_activeBankerGuid = 0;

			SendBuyBankBagSlotResult(buy_bank_bag_slot_result::FailedNotBanker);
			return;
		}

		const uint8 slotCount = m_character->GetBankBagSlotCount();
		const uint32 price = GetBankBagSlotPrice(slotCount);
		if (price == 0)
		{
			SendBuyBankBagSlotResult(buy_bank_bag_slot_result::FailedTooMany);
			return;
		}

		const uint32 money = m_character->Get<uint32>(object_fields::Money);
		if (money < price)
		{
			SendBuyBankBagSlotResult(buy_bank_bag_slot_result::FailedInsufficientFunds);
			return;
		}

		m_character->Set<uint32>(object_fields::Money, money - price);
		m_character->Set<uint32>(object_fields::BankBagSlotCount, slotCount + 1);
		SendBuyBankBagSlotResult(buy_bank_bag_slot_result::Ok);
	}

	void Player::SendShowBank(const uint64 bankerGuid)
	{
		SendPacket([bankerGuid](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::ShowBank);
				packet << io::write<uint64>(bankerGuid);
				packet.Finish();
			});
	}

	void Player::SendBuyBankBagSlotResult(const buy_bank_bag_slot_result::Type result)
	{
		SendPacket([result, this](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::BuyBankBagSlotResult);
				packet
					<< io::write<uint8>(result)
					<< io::write<uint8>(m_character->GetBankBagSlotCount());
				packet.Finish();
			});
	}

	void Player::OnSellItem(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint64 vendorGuid, itemGuid;
		if (!(contentReader >> io::read<uint64>(vendorGuid) >> io::read<uint64>(itemGuid)))
		{
			return;
		}
		OnServiceUsed(vendorGuid);

		// Find vendor
		GameCreatureS* vendor = m_character->GetWorldInstance()->FindByGuid<GameCreatureS>(vendorGuid);
		if (!vendor)
		{
			return;
		}

		// Check basic interaction
		if (!vendor->IsInteractable(*m_character))
		{
			return;
		}

		// Any friendly NPC used to buy anything.
		if (vendor->GetEntry().vendorentry() == 0)
		{
			WLOG("Player tried to sell an item to an npc that is not a vendor");
			return;
		}

		uint16 itemSlot = 0;
		if (!m_character->GetInventory().FindItemByGUID(itemGuid, itemSlot))
		{
			SendInventoryError(inventory_change_failure::ItemNotFound);
			return;
		}

		// FindItemByGUID searches the bank and the buyback slots too: bank items are only reachable
		// at a banker, and an item that is already sold must not be sold a second time.
		const InventorySlot slot = InventorySlot::FromAbsolute(itemSlot);
		if (slot.IsBuyBack() ||
			((slot.IsBankItem() || slot.IsBankBag() || slot.IsBankBagContent()) && !IsBankAccessible()))
		{
			SendInventoryError(inventory_change_failure::ItemNotFound);
			return;
		}

		// An item offered in a trade must stay where it is until the trade ends, or the partner
		// accepts one item and receives whatever is put into the emptied slot.
		if (IsInventorySlotTradeLocked(itemSlot))
		{
			SendInventoryError(inventory_change_failure::CannotTradeThat);
			return;
		}

		// Find the item by it's guid
		const auto item = m_character->GetInventory().GetItemAtSlot(itemSlot);
		if (!item)
		{
			SendInventoryError(inventory_change_failure::ItemNotFound);
			return;
		}

		const uint16 stack = static_cast<uint16>(item->GetStackCount());
		const uint64 sellValue = static_cast<uint64>(stack) * item->GetEntry().sellprice();
		if (sellValue == 0)
		{
			SendInventoryError(inventory_change_failure::CannotTradeThat);
			return;
		}

		// Check for gold overflow and prevent sell if so
		if (sellValue > std::numeric_limits<uint32>::max() - m_character->Get<uint32>(object_fields::Money))
		{
			SendInventoryError(inventory_change_failure::TooMuchGold);
			return;
		}
		const uint32 money = static_cast<uint32>(sellValue);

		const InventoryCommandFactory& factory = m_character->GetInventory().GetCommandFactory();

		const std::unique_ptr<IInventoryCommand> command = factory.CreateSellItem(InventorySlot::FromAbsolute(itemSlot), stack);
		command->Execute()
			.OnSuccess([this, money, vendorGuid]()
				{
					m_character->Set<uint32>(object_fields::Money, m_character->Get<uint32>(object_fields::Money) + money);

					// The item is now offered for buyback, so the open vendor window has to learn about it.
					SendBuyBackList(vendorGuid);
				})
			.OnFailure([this](const InventoryChangeFailure error)
				{
					SendInventoryError(error);
				});

	}

	void Player::OnBuyBackItem(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint64 vendorGuid = 0;
		uint32 buyBackSlot = 0;
		if (!(contentReader >> io::read<uint64>(vendorGuid) >> io::read<uint32>(buyBackSlot)))
		{
			ELOG("Failed to read BuyBackItem packet!");
			return;
		}
		OnServiceUsed(vendorGuid);

		if (!m_character->IsAlive())
		{
			SendInventoryError(inventory_change_failure::YouAreDead);
			return;
		}

		ASSERT(m_character->GetWorldInstance());
		const GameCreatureS* vendor = m_character->GetWorldInstance()->FindByGuid<GameCreatureS>(vendorGuid);
		if (!vendor || !vendor->IsInteractable(*m_character))
		{
			return;
		}

		// Buying back is part of the vendor interaction, so it needs an actual vendor npc.
		if (vendor->GetEntry().vendorentry() == 0)
		{
			WLOG("Player tried to buy an item back from an npc that is not a vendor");
			return;
		}

		if (buyBackSlot >= player_buy_back_slots::Count_)
		{
			SendInventoryError(inventory_change_failure::ItemNotFound);
			return;
		}

		Inventory& inventory = m_character->GetInventory();
		const auto item = inventory.GetBuyBackItem(static_cast<uint8>(buyBackSlot));
		if (!item)
		{
			SendInventoryError(inventory_change_failure::ItemNotFound);
			return;
		}

		// The player pays back exactly what the vendor paid them for the item.
		const uint32 price = inventory.GetBuyBackPrice(static_cast<uint8>(buyBackSlot));
		const uint32 money = m_character->Get<uint32>(object_fields::Money);
		if (money < price)
		{
			SendInventoryError(inventory_change_failure::NotEnoughMoney);
			return;
		}

		if (const auto result = inventory.BuyBackItem(static_cast<uint8>(buyBackSlot)); result != inventory_change_failure::Okay)
		{
			SendInventoryError(result);
			return;
		}

		m_character->Set<uint32>(object_fields::Money, money - price);

		SendBuyBackList(vendorGuid);
	}

	void Player::SendBuyBackList(const uint64 vendorGuid)
	{
		const Inventory& inventory = m_character->GetInventory();

		SendPacket([&inventory, vendorGuid](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::BuyBackList);
				packet << io::write<uint64>(vendorGuid);

				// Count first: the packet announces how many entries follow.
				uint8 count = 0;
				for (uint8 slot = 0; slot < player_buy_back_slots::Count_; ++slot)
				{
					if (inventory.GetBuyBackItem(slot))
					{
						++count;
					}
				}

				packet << io::write<uint8>(count);

				for (uint8 slot = 0; slot < player_buy_back_slots::Count_; ++slot)
				{
					const auto item = inventory.GetBuyBackItem(slot);
					if (!item)
					{
						continue;
					}

					packet
						<< io::write<uint32>(slot)
						<< io::write<uint32>(item->GetEntry().id())
						<< io::write<uint32>(item->GetEntry().displayid())
						<< io::write<uint32>(item->GetStackCount())
						<< io::write<uint32>(inventory.GetBuyBackPrice(slot))
						<< io::write<uint32>(item->Get<uint32>(object_fields::Durability))
						;
				}

				packet.Finish();
			});
	}

	void Player::OnBuyItem(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint64 vendorGuid = 0;
		uint32 item = 0;
		uint8 count = 0;
		if (!(contentReader >> io::read<uint64>(vendorGuid) >> io::read<uint32>(item) >> io::read<uint8>(count)))
		{
			WLOG("Failed to read BuyItem packet!");
			return;
		}
		OnServiceUsed(vendorGuid);

		if (count == 0) count = 1;

		if (!m_character->IsAlive())
		{
			WLOG("Can't buy items while character is dead!");
			SendInventoryError(inventory_change_failure::YouAreDead);
			return;
		}

		// Find item entry
		const proto::ItemEntry* itemEntry = m_project.items.getById(item);
		if (itemEntry == nullptr)
		{
			WLOG("Player wants to buy unknown item!");
			SendInventoryError(inventory_change_failure::ItemNotFound);
			return;
		}

		uint32 buyCount = itemEntry->buycount();
		if (buyCount == 0) buyCount = 1;

		// Computed wide: this used to be a uint8, so count 128 of an item sold in pairs wrapped to 0,
		// which priced the purchase at 0 while CreateItems still handed out one item.
		const uint64 totalCount = static_cast<uint64>(count) * buyCount;
		if (totalCount > std::numeric_limits<uint16>::max())
		{
			WLOG("Player tried to buy " << totalCount << " items at once");
			SendInventoryError(inventory_change_failure::ItemNotFound);
			return;
		}

		ASSERT(m_character->GetWorldInstance());
		const GameCreatureS* vendor = m_character->GetWorldInstance()->FindByGuid<GameCreatureS>(vendorGuid);
		if (!vendor)
		{
			WLOG("Unable to find vendor npc!");
			SendInventoryError(inventory_change_failure::ItemNotFound);
			return;
		}

		// Check basic interaction
		if (!vendor->IsInteractable(*m_character))
		{
			return;
		}

		const auto* vendorEntry = m_project.vendors.getById(vendor->GetEntry().vendorentry());
		if (vendorEntry == nullptr || vendorEntry->items_size() <= 0)
		{
			WLOG("Npc has no vendor entry assigned and thus does not sell anything!");
			SendInventoryError(inventory_change_failure::ItemNotFound);
			return;
		}

		if (auto vendorItemEntryIt = std::find_if(vendorEntry->items().begin(), vendorEntry->items().end(), [item](const proto::VendorItemEntry& vendorItem)
			{
				return vendorItem.item() == item;
			}); vendorItemEntryIt == vendorEntry->items().end())
		{
			WLOG("Vendor does not sell item!");
			SendInventoryError(inventory_change_failure::ItemNotFound);
			return;
		}

		// Take money
		// 64-bit so an expensive item times a large count cannot wrap to a small price.
		const uint64 price = static_cast<uint64>(itemEntry->buyprice()) * totalCount;
		const uint32 money = m_character->Get<uint32>(object_fields::Money);
		if (money < price)
		{
			WLOG("Not enough money to buy item from vendor");
			SendInventoryError(inventory_change_failure::NotEnoughMoney);
			return;
		}

		std::map<uint16, uint16> addedBySlot;
		if (auto result = m_character->GetInventory().CreateItems(*itemEntry, static_cast<uint16>(totalCount), &addedBySlot); result != inventory_change_failure::Okay)
		{
			WLOG("Failed to create items in inventory!");
			SendInventoryError(inventory_change_failure::InventoryFull);
			return;
		}

		m_character->Set<uint32>(object_fields::Money, money - static_cast<uint32>(price));

		// Send push notifications
		for (auto& slot : addedBySlot)
		{
			auto item = m_character->GetInventory().GetItemAtSlot(slot.first);
			if (item)
			{
				// TODO: Send notification
			}
		}
	}

	void Player::OnGossipHello(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint64 objectGuid;
		if (!(contentReader >> io::read<uint64>(objectGuid)))
		{
			WLOG("Failed to read object guid");
			return;
		}
		OnServiceUsed(objectGuid);

		GameCreatureS* unit = m_character->GetWorldInstance()->FindByGuid<GameCreatureS>(objectGuid);
		if (!unit)
		{
			return;
		}

		if (!unit->IsInteractable(*m_character))
		{
			return;
		}

		// Talking to an NPC interrupts auras flagged to break on talking (gossip interaction).
		m_character->RemoveAurasByInterrupt(spell_aura_interrupt_flags::Talk);

		if (LuaScriptMgr* scripts = GetScriptMgr())
		{
			scripts->OnGossipHello(*unit, *m_character);
		}

		// Lets search for npc's gossip menu entries and check conditions
		const proto::GossipMenuEntry* gossipMenuToSend = nullptr;
		for (const auto gossip : unit->GetEntry().gossip_menus())
		{
			const auto* gossipMenu = m_project.gossipMenus.getById(gossip);
			if (!gossipMenu)
			{
				ELOG("Gossip menu " << gossip << " not found but assigned to npc " << unit->GetEntry().id() << " (" << unit->GetEntry().name() << ")");
				continue;
			}

			// Has this gossip menu a condition?
			if (gossipMenu->conditionid() == 0)
			{
				// No condition means we are always going to use this menu!
				gossipMenuToSend = gossipMenu;
				break;
			}
			else
			{
				if (m_conditionMgr.PlayerMeetsCondition(*m_character, gossipMenu->conditionid()))
				{
					gossipMenuToSend = gossipMenu;
					break;
				}
			}
		}

		// Has a gossip menu to send?
		if (gossipMenuToSend != nullptr)
		{
			DLOG("Sending gossip menu " << gossipMenuToSend->name() << " to player");
			SendGossipMenu(*unit, *gossipMenuToSend);
		}
		else
		{
			// TODO: Validate if this is the right thing for us to do here

			// Is this unit a trainer?
			const proto::UnitEntry& unitEntry = unit->GetEntry();
			const proto::TrainerEntry* trainer = nullptr;
			const proto::VendorEntry* vendor = nullptr;
			if (unitEntry.trainerentry() != 0)
			{
				trainer = m_project.trainers.getById(unitEntry.trainerentry());
			}

			if (unitEntry.vendorentry() != 0)
			{
				vendor = m_project.vendors.getById(unitEntry.vendorentry());
			}

			if (vendor && !trainer)
			{
				HandleVendorGossip(*vendor, *unit);
			}
			else if (trainer && !vendor)
			{
				HandleTrainerGossip(*trainer, *unit);
			}
			else
			{
				// Fallback: the client routed the interaction through GossipHello due to the npc flags, but there
				// is no gossip menu to show. If the npc has quests to offer or turn in for this player right now,
				// behave like OnQuestGiverHello would so the interaction doesn't silently do nothing.
				const QuestgiverStatus questGiverStatus = unit->GetQuestGiverStatus(*m_character);
				if (questGiverStatus == questgiver_status::Available ||
					questGiverStatus == questgiver_status::Incomplete ||
					questGiverStatus == questgiver_status::Reward)
				{
					ELOG("Npc " << unitEntry.id() << " (" << unitEntry.name() << ") has no gossip menu assigned but its npc flags made the client "
						<< "use the gossip route for interaction: falling back to quest giver quest list. Assign a proper gossip menu to this npc!");
					SendQuestGiverQuestList(*unit);
				}
			}
		}
	}

	void Player::HandleGossipAction(GameCreatureS& unit, uint32 menuId, const proto::GossipMenuOption& action)
	{
		switch (action.action_type())
		{
		case gossip_actions::None:
			CloseGossip();
			break;

		case gossip_actions::GossipMenu:
			{
				const auto* menu = m_project.gossipMenus.getById(action.action_param());
				if (!menu)
				{
					ELOG("Gossip menu " << action.action_param() << " not found but assigned to npc " << unit.GetEntry().id() << " (" << unit.GetEntry().name() << ")");
					return;
				}

				SendGossipMenu(unit, *menu);
			}
			break;

		case gossip_actions::Trainer:
			{
				const auto* trainer = m_project.trainers.getById(unit.GetEntry().trainerentry());
				if (!trainer)
				{
					ELOG("Trainer " << unit.GetEntry().trainerentry() << " not found but assigned to npc " << unit.GetEntry().id() << " (" << unit.GetEntry().name() << ")");
					return;
				}
				SendTrainerList(*trainer, unit);
			}
			break;

		case gossip_actions::Vendor:
			{
				const auto* vendor = m_project.vendors.getById(unit.GetEntry().vendorentry());
				if (!vendor)
				{
					ELOG("Vendor " << unit.GetEntry().vendorentry() << " not found but assigned to npc " << unit.GetEntry().id() << " (" << unit.GetEntry().name() << ")");
					return;
				}
				SendVendorInventory(*vendor, unit);
			}
			break;

		case gossip_actions::Trigger:
			unit.RaiseTrigger(trigger_event::OnGossipAction, { menuId, action.id() }, m_character.get());
			CloseGossip();
			break;

		case gossip_actions::Banker:
			HandleBankerGossip(unit);
			CloseGossip();
			break;
		}
	}

	void Player::CloseGossip()
	{
		SendPacket([](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::GossipComplete);
				packet.Finish();
			});
	}

	void Player::OnGossipAction(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint64 objectGuid;
		uint32 menuId;
		uint32 actionId;
		if (!(contentReader >> io::read<uint64>(objectGuid) >> io::read<uint32>(menuId) >> io::read<uint32>(actionId)))
		{
			WLOG("Failed to read object guid");
			return;
		}
		OnServiceUsed(objectGuid);

		GameCreatureS* unit = m_character->GetWorldInstance()->FindByGuid<GameCreatureS>(objectGuid);
		if (!unit)
		{
			return;
		}

		if (!unit->IsInteractable(*m_character))
		{
			return;
		}

		// Check if this npc has the gossip menu and if the gossip menu and the gossip actions are available and usable for the player
		const proto::GossipMenuEntry* rootMenu = GetActiveGossipMenuFromNpc(*unit);
		if (!rootMenu)
		{
			ELOG("Player tried to interact with npc which does not offer a gossip menu at all for the player");
			return;
		}

		// The option may sit on a sub page of the dialogue (a menu opened by a GossipMenu option),
		// so every page the player can reach from the npc's menu is accepted - and no other.
		const proto::GossipMenuEntry* gossipMenu = FindReachableGossipMenu(*rootMenu, menuId,
			[this](const uint32 id) { return m_project.gossipMenus.getById(id); },
			[this](const uint32 conditionId) { return m_conditionMgr.PlayerMeetsCondition(*m_character, conditionId); });
		if (!gossipMenu)
		{
			ELOG("Player tried to interact with npc with wrong gossip menu id");
			return;
		}

		// Now find the gossip action
		for (const mmo::proto::GossipMenuOption& action : gossipMenu->options())
		{
			if (action.id() == actionId)
			{
				if (action.conditionid() != 0)
				{
					if (!m_conditionMgr.PlayerMeetsCondition(*m_character, action.conditionid()))
					{
						ELOG("Player tried to interact with npc with gossip action " << actionId << "  in menu " << menuId << " but condition is not met");
						return;
					}
				}

				if (LuaScriptMgr* scripts = GetScriptMgr())
				{
					scripts->OnGossipSelect(*unit, *m_character, actionId);
				}

				// Handle the gossip action
				HandleGossipAction(*unit, gossipMenu->id(), action);
				return;
			}
		}

		ELOG("Player tried to execute gossip action " << actionId << " but menu " << menuId << " does not offer this action for the player");
	}

	void Player::OnLearnTalent(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint32 talentId, rank;
		if (!(contentReader >> io::read<uint32>(talentId) >> io::read<uint8>(rank)))
		{
			ELOG("Failed to read learn talent packet!");
			return;
		}

		if (!m_character->LearnTalent(talentId, rank))
		{
			ELOG("Failed to learn talent " << talentId << " rank " << rank << " for player");
		}
	}

	const proto::GossipMenuEntry* Player::GetActiveGossipMenuFromNpc(const GameCreatureS& npc) const
	{
		// Lets search for npc's gossip menu entries and check conditions
		for (const auto gossip : npc.GetEntry().gossip_menus())
		{
			const auto* gossipMenu = m_project.gossipMenus.getById(gossip);
			if (!gossipMenu)
			{
				ELOG("Gossip menu " << gossip << " not found but assigned to npc " << npc.GetEntry().id() << " (" << npc.GetEntry().name() << ")");
				continue;
			}

			// Has this gossip menu a condition?
			if (gossipMenu->conditionid() == 0)
			{
				// No condition means we are always going to use this menu!
				return gossipMenu;
			}

			if (m_conditionMgr.PlayerMeetsCondition(*m_character, gossipMenu->conditionid()))
			{
				return gossipMenu;
			}
		}

		return nullptr;
	}

	void Player::OnUseObject(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		// Read the object guid from the packet
		uint64 objectGuid;
		if (!(contentReader >> io::read<uint64>(objectGuid)))
		{
			ELOG("Failed to read UseObject packet - malformed packet");
			return;
		}

		// World instance must exist
		ASSERT(m_worldInstance);

		// Find the world object in the current instance
		GameWorldObjectS* worldObject = m_worldInstance->FindByGuid<GameWorldObjectS>(objectGuid);
		if (!worldObject)
		{
			WLOG("UseObject: world object not found for guid " << log_hex_digit(objectGuid));
			return;
		}

		// Only service objects like mailboxes may be used directly without a spell cast;
		// everything else has to go through the OpenLock spell path so lock checks can't be skipped.
		// Game masters in godmode are exempt: they open everything, whatever its lock.
		ASSERT(m_character);
		if (worldObject->GetType() != GameWorldObjectType::Mailbox && !m_character->IsGodmode())
		{
			WLOG("UseObject: object " << log_hex_digit(objectGuid) << " is not directly usable");
			return;
		}

		if (m_character->GetSquaredDistanceTo(worldObject->GetPosition(), true) >= LootDistance * LootDistance)
		{
			WLOG("UseObject: object " << log_hex_digit(objectGuid) << " is too far away");
			return;
		}

		// Delegate to the world object, which performs the IsUsable() check internally
		// (checks Disabled flag, RequiresQuest flag, and active quest status)
		worldObject->UseUnlocked(*m_character);
	}
}
