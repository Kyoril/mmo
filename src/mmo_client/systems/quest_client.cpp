#include "quest_client.h"

#include "client_context.h"
#include "tutorial_client.h"

#include "frame_ui/frame_mgr.h"
#include "game/guid_utils.h"
#include "game/quest.h"
#include "game/quest_info.h"
#include "game_client/game_player_c.h"
#include "game_client/localized_names.h"
#include "game_client/object_mgr.h"
#include "base/clock.h"
#include "shared/client_data/proto_client/classes.pb.h"
#include "shared/client_data/proto_client/races.pb.h"
#include "unit_gossip_voice.h"

#include "luabind_lambda.h"

namespace mmo
{
	namespace
	{
		/// Builds a Lua table ({ id, name, command, icon }) for an emote entry, matching the
		/// table shape of the emote bindings in game_script.cpp. Returns nil for nullptr.
		luabind::object MakeEmoteObject(lua_State* luaState, const proto_client::EmoteEntry* emote)
		{
			if (!emote)
			{
				return luabind::object();
			}

			luabind::object result = luabind::newtable(luaState);
			result["id"] = emote->id();
			result["name"] = emote->name();
			result["command"] = emote->aliases_size() > 0 ? emote->aliases(0) : "";
			result["icon"] = emote->icon();
			return result;
		}

		/// Returns the author-provided objective text of the objective which refers to the given
		/// entry id, or an empty string when there is no such objective or it has no custom text.
		const String& FindObjectiveText(const std::vector<QuestRequiredItem>& objectives, const uint32 entry)
		{
			static const String s_noText;
			for (const auto& objective : objectives)
			{
				if (objective.itemId == entry)
				{
					return objective.text;
				}
			}
			return s_noText;
		}

		/// @copydoc FindObjectiveText
		const String& FindObjectiveText(const std::vector<QuestRequiredCreature>& objectives, const uint32 entry)
		{
			static const String s_noText;
			for (const auto& objective : objectives)
			{
				if (objective.creatureId == entry)
				{
					return objective.text;
				}
			}
			return s_noText;
		}

		/// @copydoc FindObjectiveText
		const String& FindObjectiveText(const std::vector<QuestRequiredObject>& objectives, const uint32 entry)
		{
			static const String s_noText;
			for (const auto& objective : objectives)
			{
				if (objective.objectId == entry)
				{
					return objective.text;
				}
			}
			return s_noText;
		}
	}

	QuestClient::QuestClient(RealmConnector& connector, DBQuestCache& questCache, const proto_client::SpellManager& spells, const proto_client::EmoteManager& emotes, DBItemCache& itemCache, DBCreatureCache& creatureCache, DBObjectCache& objectCache, const Localization& localization)
		: m_connector(connector)
		, m_questCache(questCache)
		, m_spells(spells)
		, m_emotes(emotes)
		, m_itemCache(itemCache)
		, m_creatureCache(creatureCache)
		, m_objectCache(objectCache)
		, m_localization(localization)
	{
	}

	void QuestClient::Initialize()
	{
		m_packetHandlers += m_connector.RegisterAutoPacketHandler(game::realm_client_packet::GossipMenu, *this, &QuestClient::OnGossipMenu);
		m_packetHandlers += m_connector.RegisterAutoPacketHandler(game::realm_client_packet::QuestGiverQuestList, *this, &QuestClient::OnQuestGiverQuestList);
		m_packetHandlers += m_connector.RegisterAutoPacketHandler(game::realm_client_packet::QuestGiverQuestDetails, *this, &QuestClient::OnQuestGiverQuestDetails);
		m_packetHandlers += m_connector.RegisterAutoPacketHandler(game::realm_client_packet::QuestGiverQuestComplete, *this, &QuestClient::OnQuestGiverQuestComplete);
		m_packetHandlers += m_connector.RegisterAutoPacketHandler(game::realm_client_packet::QuestGiverOfferReward, *this, &QuestClient::OnQuestGiverOfferReward);
		m_packetHandlers += m_connector.RegisterAutoPacketHandler(game::realm_client_packet::QuestGiverRequestItems, *this, &QuestClient::OnQuestGiverRequestItems);
		m_packetHandlers += m_connector.RegisterAutoPacketHandler(game::realm_client_packet::QuestUpdateAddItem, *this, &QuestClient::OnQuestUpdate);
		m_packetHandlers += m_connector.RegisterAutoPacketHandler(game::realm_client_packet::QuestUpdateAddKill, *this, &QuestClient::OnQuestUpdate);
		m_packetHandlers += m_connector.RegisterAutoPacketHandler(game::realm_client_packet::QuestUpdateComplete, *this, &QuestClient::OnQuestUpdate);
		m_packetHandlers += m_connector.RegisterAutoPacketHandler(game::realm_client_packet::QuestLogFull, *this, &QuestClient::OnQuestLogFull);
		m_packetHandlers += m_connector.RegisterAutoPacketHandler(game::realm_client_packet::GossipComplete, *this, &QuestClient::OnGossipComplete);
		m_packetHandlers += m_connector.RegisterAutoPacketHandler(game::realm_client_packet::QuestQueryResult, *this, &QuestClient::OnQuestQueryResult);
		m_packetHandlers += m_connector.RegisterAutoPacketHandler(game::realm_client_packet::QuestAccepted, *this, &QuestClient::OnQuestAccepted);
		m_packetHandlers += m_connector.RegisterAutoPacketHandler(game::realm_client_packet::QuestAbandoned, *this, &QuestClient::OnQuestAbandoned);
	}

	void QuestClient::Shutdown()
	{
		m_packetHandlers.Clear();

		CloseQuest();

		// A quest that keeps its log slot is not queried again, so one whose data was still on its way
		// would stay without it.
		m_questLog.fill(QuestLogEntry{});
		m_questLogQuests.clear();
		m_questObjectiveTexts.clear();
		m_selectedQuestLogQuest = 0;
	}

	void QuestClient::RegisterScriptFunctions(lua_State* luaState)
	{
		LUABIND_MODULE(luaState,
			luabind::scope(
				luabind::class_<QuestListEntry>("QuestListEntry")
				.def_readonly("id", &QuestListEntry::questId)
				.def_readonly("title", &QuestListEntry::questTitle)
				.def_readonly("icon", &QuestListEntry::menuIcon)
				.def_readonly("isActive", &QuestListEntry::isActive)
			),

			luabind::scope(
				luabind::class_<QuestInfo>("Quest")
				.def_readonly("id", &QuestInfo::id)
				.def_readonly("title", &QuestInfo::title)
				.def_readonly("rewardMoney", &QuestInfo::rewardMoney)
				.def_readonly("rewardXp", &QuestInfo::rewardXp)
				.def_readonly("rewardClassXp", &QuestInfo::rewardClassXp)
				.def_readonly("rewardSpellId", &QuestInfo::rewardSpellId)
				.def_readonly("rewardEmoteId", &QuestInfo::rewardEmoteId)
				.def_readonly("requiredClasses", &QuestInfo::requiredClasses)
				.def_readonly("flags", &QuestInfo::flags)
			),

			luabind::scope(
				luabind::class_<QuestRewardItem>("QuestRewardItem")
				.def_readonly("itemId", &QuestRewardItem::itemId)
				.def_readonly("count", &QuestRewardItem::count)
			),

			luabind::scope(
				luabind::class_<QuestLogEntry>("QuestLogEntry")
				.def_readonly("id", &QuestLogEntry::questId)
				.def_readonly("quest", &QuestLogEntry::quest)
				.def_readonly("status", &QuestLogEntry::status)
			),

			luabind::scope(
				luabind::class_<GossipMenuAction>("GossipMenuAction")
				.def_readonly("id", &GossipMenuAction::id)
				.def_readonly("text", &GossipMenuAction::text)
				.def_readonly("icon", &GossipMenuAction::icon)
			),

			luabind::scope(
				luabind::class_<QuestRewardItemDisplay>("QuestRewardItemDisplay")
				.def_readonly("itemId", &QuestRewardItemDisplay::itemId)
				.def_readonly("count", &QuestRewardItemDisplay::count)
				.def_readonly("displayId", &QuestRewardItemDisplay::displayId)
			),

			luabind::scope(
				luabind::class_<QuestDetails>("QuestDetails")
				.def_readonly("id", &QuestDetails::questId)
				.def_readonly("title", &QuestDetails::questTitle)
				.def_readonly("details", &QuestDetails::questDetails)
				.def_readonly("objectives", &QuestDetails::questObjectives)
				.def_readonly("offerReward", &QuestDetails::questOfferRewardText)
				.def_readonly("requestItems", &QuestDetails::questRequestItemsText)
				.def_readonly("rewardedXp", &QuestDetails::rewardXp)
				.def_readonly("rewardedClassXp", &QuestDetails::rewardClassXp)
				.def_readonly("rewardedMoney", &QuestDetails::rewardMoney)
				.def_readonly("rewardedSpell", &QuestDetails::rewardSpell)
			),

			luabind::def_lambda("IsQuestAllowedForClass", [](const QuestInfo* quest) -> bool
				{
					if (!quest)
					{
						return true;
					}

					const std::shared_ptr<GamePlayerC> player = ObjectMgr::GetActivePlayer();
					if (!player)
					{
						return true;
					}

					return IsQuestClassAllowed(quest->requiredClasses, player->Get<uint32>(object_fields::Class));
				}),
			luabind::def_lambda("IsClassUnlockQuest", [](const QuestInfo* quest) -> bool
				{
					return quest && (quest->flags & quest_flags::ClassUnlock) != 0;
				}),
			luabind::def_lambda("GetGreetingText", [this]() { return GetGreetingText(); }),
			luabind::def_lambda("GetNumAvailableQuests", [this]() { return GetNumAvailableQuests(); }),
			luabind::def_lambda("GetAvailableQuest", [this](uint32 index) { return GetAvailableQuest(index); }),
			luabind::def_lambda("QueryQuestDetails", [this](uint32 questId) { QueryQuestDetails(questId); }),
			luabind::def_lambda("GetQuestDetails", [this]() { return GetQuestDetails(); }),
			luabind::def_lambda("AcceptQuest", [this](uint32 questId) { AcceptQuest(questId); }),
			luabind::def_lambda("GetNumQuestLogEntries", [this]() { return GetNumQuestLogEntries(); }),
			luabind::def_lambda("GetQuestLogEntry", [this](uint32 index) { return GetQuestLogEntry(index); }),
			luabind::def_lambda("GetQuestLogTimeLeft", [this](uint32 questId) { return GetQuestLogTimeLeft(questId); }),
			luabind::def_lambda("GetNumGossipActions", [this]() { return GetNumGossipActions(); }),
			luabind::def_lambda("GetGossipAction", [this](int32 index) { return GetGossipAction(index); }),
			luabind::def_lambda("AbandonQuest", [this](uint32 questId) { AbandonQuest(questId); }),
			luabind::def_lambda("GetQuestReward", [this](uint32 rewardChoice) { GetQuestReward(rewardChoice); }),
			luabind::def_lambda("QuestLogSelectQuest", [this](uint32 questId) { QuestLogSelectQuest(questId); }),
			luabind::def_lambda("GetQuestLogSelection", [this]() { return GetSelectedQuestLogQuest(); }),
			luabind::def_lambda("GetQuestObjectiveCount", [this]() { return GetQuestObjectiveCount(); }),
			luabind::def_lambda("GetQuestObjectiveText", [this](uint32 index) { return GetQuestObjectiveText(index); }),
			luabind::def_lambda("GossipAction", [this](int32 index) { return ExecuteGossipAction(index); }),
			luabind::def_lambda("NotifyQuestDialogClosed", [this]() { CloseQuest(); }),
			luabind::def_lambda("GetQuestDetailsText", [this](const QuestInfo* quest) -> String { if (!quest) { return ""; } String questText = quest->description; ProcessQuestText(questText); return questText; }),
			luabind::def_lambda("GetQuestObjectivesText", [this](const QuestInfo* quest) -> String { if (!quest) { return ""; } String questText = quest->summary; ProcessQuestText(questText); return questText; }),
			luabind::def_lambda("GetQuestRewardItemCount", [this]() -> uint32 { return static_cast<uint32>(m_questDetails.rewardItems.size()); }),
			luabind::def_lambda("GetQuestRewardItem", [this](uint32 index) -> const QuestRewardItemDisplay* { if (index >= m_questDetails.rewardItems.size()) { return nullptr; } return &m_questDetails.rewardItems[index]; }),
			luabind::def_lambda("GetQuestRewardChoiceItemCount", [this]() -> uint32 { return static_cast<uint32>(m_questDetails.rewardItemsChoice.size()); }),
			luabind::def_lambda("GetQuestRewardChoiceItem", [this](uint32 index) -> const QuestRewardItemDisplay* { if (index >= m_questDetails.rewardItemsChoice.size()) { return nullptr; } return &m_questDetails.rewardItemsChoice[index]; }),
			luabind::def_lambda("GetQuestInfoRewardItemCount", [](const QuestInfo* quest) -> uint32 { if (!quest) { return 0; } return static_cast<uint32>(quest->rewardItems.size()); }),
			luabind::def_lambda("GetQuestInfoRewardItem", [](const QuestInfo* quest, uint32 index) -> const QuestRewardItem* { if (!quest || index >= quest->rewardItems.size()) { return nullptr; } return &quest->rewardItems[index]; }),
			luabind::def_lambda("GetQuestInfoChoiceItemCount", [](const QuestInfo* quest) -> uint32 { if (!quest) { return 0; } return static_cast<uint32>(quest->optionalItems.size()); }),
			luabind::def_lambda("GetQuestInfoChoiceItem", [](const QuestInfo* quest, uint32 index) -> const QuestRewardItem* { if (!quest || index >= quest->optionalItems.size()) { return nullptr; } return &quest->optionalItems[index]; }),
			luabind::def_lambda("GetQuestInfoRewardSpell", [this](const QuestInfo* quest) -> const proto_client::SpellEntry* { if (!quest || quest->rewardSpellId == 0) { return nullptr; } return m_spells.getById(quest->rewardSpellId); }),
			luabind::def_lambda("GetQuestRewardEmote", [this, luaState]() -> luabind::object
				{
					return MakeEmoteObject(luaState, m_questDetails.rewardEmote);
				}),
			luabind::def_lambda("GetQuestInfoRewardEmote", [this, luaState](const QuestInfo* quest) -> luabind::object
				{
					if (!quest || quest->rewardEmoteId == 0)
					{
						return luabind::object();
					}

					return MakeEmoteObject(luaState, m_emotes.getById(quest->rewardEmoteId));
				})
		);
	}

	void QuestClient::CloseQuest()
	{
		if (m_questGiverGuid == 0)
		{
			// Already closed - makes the Lua OnHide notification and the server
			// driven close path safely re-entrant.
			return;
		}

		UnitGossipVoice::Get().OnNpcDialogClosed(npc_dialog_source::Quest, m_questGiverGuid);

		m_gossipMenu = 0;
		m_questGiverGuid = 0;
		m_questDetails.Clear();
		m_greetingText.clear();
		m_questList.clear();
		m_gossipActions.clear();

		// Raise UI event to show the quest list window to the user
		FrameManager::Get().TriggerLuaEvent("QUEST_FINISHED");
	}

	const String& QuestClient::GetGreetingText() const
	{
		ASSERT(HasQuestGiver());

		return m_greetingText;
	}

	void QuestClient::QueryQuestDetails(uint32 questId)
	{
		ASSERT(questId != 0);
		ASSERT(HasQuestGiver());

		const auto it = std::find_if(m_questList.begin(), m_questList.end(), [questId](const QuestListEntry& entry)
		{
			return entry.questId == questId;
		});
		if (it == m_questList.end())
		{
			ELOG("Unable to query quest details for quest " << questId << ": Quest not in quest list");
			return;
		}

		if (it->isActive)
		{
			m_connector.QuestGiverCompleteQuest(m_questGiverGuid, questId);
		}
		else
		{
			m_connector.QuestGiverQueryQuest(m_questGiverGuid, questId);
		}
	}

	void QuestClient::AcceptQuest(const uint32 questId)
	{
		ASSERT(questId != 0);
		ASSERT(HasQuestGiver());
		ASSERT(HasQuest());

		m_connector.AcceptQuest(m_questGiverGuid, questId);
	}

	void QuestClient::UpdateQuestLog(const GamePlayerC& player)
	{
		m_questLogQuests.clear();

		bool relevantQuestChanges = false;
		bool selectedQuestExisted = false;

		for (uint32 i = 0; i < MaxQuestLogSize; ++i)
		{
			const QuestField field = player.Get<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)));

			if (!selectedQuestExisted && m_selectedQuestLogQuest != 0 && field.questId == m_selectedQuestLogQuest)
			{
				selectedQuestExisted = true;
			}

			// Quest id changed?
			if (field.questId != m_questLog[i].questId)
			{
				relevantQuestChanges = true;

				m_questLog[i].questId = field.questId;
				m_questLog[i].quest = nullptr;
				m_questLog[i].status = static_cast<QuestStatus>(field.status);
				std::memcpy(m_questLog[i].counters, field.counters, sizeof(m_questLog[i].counters));

				// Compute a local countdown deadline from the remaining time sent by the server.
				m_questLog[i].questTimer = field.questTimer;
				m_questLog[i].deadlineMs = (field.questTimer > 0)
					? (GetAsyncTimeMs() + static_cast<GameTime>(field.questTimer) * 1000)
					: 0;

				if (m_questLog[i].questId != 0)
				{
					m_questCache.Get(m_questLog[i].questId, [this, i](uint64 entry, const QuestInfo& info)
					{
						if (m_questLog[i].questId == entry)
						{
							m_questLog[i].quest = &info;
							// Quest data just arrived asynchronously — re-notify the UI so the
							// tracker and quest log can render now that quest is resolved.
							FrameManager::Get().TriggerLuaEvent("QUEST_LOG_UPDATE");
						}
					});
				}
			}
			else if (field.questId != 0)
			{
				// Did the quest status change?
				if (m_questLog[i].status != field.status)
				{
					relevantQuestChanges = true;
				}

				// Update counters
				m_questLog[i].status = static_cast<QuestStatus>(field.status);
				std::memcpy(m_questLog[i].counters, field.counters, sizeof(m_questLog[i].counters));

				// Only recompute the local deadline when the server's remaining-time value actually
				// changes, otherwise the countdown would keep resetting on every quest log update.
				if (m_questLog[i].questTimer != field.questTimer)
				{
					m_questLog[i].questTimer = field.questTimer;
					m_questLog[i].deadlineMs = (field.questTimer > 0)
						? (GetAsyncTimeMs() + static_cast<GameTime>(field.questTimer) * 1000)
						: 0;
				}
			}

			if(field.questId != 0)
			{
				m_questLogQuests.push_back(i);
			}
		}

		if (!selectedQuestExisted)
		{
			m_selectedQuestLogQuest = 0;
		}
		else
		{
			// Refresh objective text caches
			QuestLogSelectQuest(m_selectedQuestLogQuest);
		}

		// Either we got new quests, abandoned old ones or the status of a quest changed
		if (relevantQuestChanges)
		{
			RefreshQuestGiverStatus();
		}

		FrameManager::Get().TriggerLuaEvent("QUEST_LOG_UPDATE");
	}

	const QuestLogEntry* QuestClient::GetQuestLogEntry(uint32 index) const
	{
		if (index >= m_questLogQuests.size())
		{
			return nullptr;
		}

		return m_questLog.data() + m_questLogQuests[index];
	}

	uint32 QuestClient::GetQuestLogTimeLeft(const uint32 questId) const
	{
		for (const auto& entry : m_questLog)
		{
			if (entry.questId == questId && entry.deadlineMs > 0)
			{
				const GameTime now = GetAsyncTimeMs();
				if (entry.deadlineMs <= now)
				{
					return 0;
				}

				return static_cast<uint32>((entry.deadlineMs - now) / 1000);
			}
		}

		return 0;
	}

	void QuestClient::ProcessQuestText(String& questText)
	{
		// The quest log can ask for a text while there is no player object, for example between two maps.
		// The placeholders are dropped then, like those of an unknown class or race.
		const std::shared_ptr<GamePlayerC> player = ObjectMgr::GetActivePlayer();

		// Iterate over quest text until we find a '$' character. Take the special character after it and replace it with a dynamic value
		for (auto it = questText.begin(); it != questText.end();)
		{
			// Search for the first occurence of '$'
			if (*it != '$')
			{
				++it;
				continue;
			}

			// Remove the '$' character first
			it = questText.erase(it);

			// We found it, now check the next character
			if (it == questText.end())
			{
				break;
			}

			// Get next character and erase it as well
			const char command = *it;
			it = questText.erase(it);

			switch (command)
			{
			case 'n':
			case 'N':
				if (player)
				{
					it = questText.insert(it, player->GetName().begin(), player->GetName().end());
				}
				break;
			case 'c':
			case 'C':
				if (const proto_client::ClassEntry* classEntry = player ? player->GetClass() : nullptr)
				{
					const String& className = LocalizeClassDisplayName(classEntry->name());
					it = questText.insert(it, className.begin(), className.end());
				}
				break;
			case 'r':
			case 'R':
				if (const proto_client::RaceEntry* race = player ? player->GetRace() : nullptr)
				{
					const String& raceName = LocalizeRaceDisplayName(race->name());
					it = questText.insert(it, raceName.begin(), raceName.end());
				}
				break;
			default:
				break;
			}
		}
	}

	void QuestClient::QuestLogSelectQuest(uint32 questId)
	{
		m_questObjectiveTexts.clear();

		// Check if we know this quest
		const auto questLogEntryIt = std::find_if(m_questLog.begin(), m_questLog.end(), [questId](const QuestLogEntry& entry)
			{
				return entry.questId == questId;
			});

		if (questLogEntryIt == m_questLog.end())
		{
			ELOG("Quest " << questId << "is not in quest log");
			return;
		}

		// Check for quest details
		const QuestInfo* quest = m_questCache.Get(questId);
		if (!quest)
		{
			// Quest data not in cache yet — a server response is in flight.
			// This is a normal async race on login; not an error.
			DLOG("Quest " << questId << " not yet in cache, deferring objective text build");
			return;
		}

		m_selectedQuestLogQuest = questId;

		const String* monstersKilledFormat = m_localization.FindStringById("QUEST_MONSTERS_KILLED");
		const String* itemsGatheredFormat = m_localization.FindStringById("QUEST_ITEMS_NEEDED");
		const String* complete = m_localization.FindStringById("COMPLETE");

		// Used whenever an objective carries author-provided text instead of a generated wording.
		const String* objectiveProgressFormat = m_localization.FindStringById("QUEST_OBJECTIVE_PROGRESS");
		const char* objectiveProgress = objectiveProgressFormat ? objectiveProgressFormat->c_str() : "%s: %d/%d";

		char buffer[512];

		// Check for required creatures
		int counter = 0;
		for (const auto& creature : quest->requiredCreatures)
		{
			const CreatureInfo* creatureEntry = m_creatureCache.Get(creature.creatureId);
			if (!creatureEntry)
			{
				// Not in cache yet — register a callback to rebuild when data arrives.
				DLOG("Creature " << creature.creatureId << " not yet in cache, deferring objective text");
				m_creatureCache.Get(creature.creatureId, [this, questId](uint64, const CreatureInfo&)
				{
					if (m_selectedQuestLogQuest == questId)
					{
						QuestLogSelectQuest(questId);
						FrameManager::Get().TriggerLuaEvent("QUEST_LOG_UPDATE");
					}
				});
				++counter;
				continue;
			}

			ASSERT(counter < 4);
			if (!creature.text.empty())
			{
				// The objective is not completed by killing - the author worded it ("Sows returned").
				snprintf(buffer, 512, objectiveProgress, creature.text.c_str(), questLogEntryIt->counters[counter], creature.count);
			}
			else if (monstersKilledFormat)
			{
				snprintf(buffer, 512, monstersKilledFormat->c_str(), creatureEntry->name.c_str(), questLogEntryIt->counters[counter], creature.count);
			}
			else
			{
				snprintf(buffer, 512, "QUEST_MONSTERS_KILLED");
			}
			++counter;

			m_questObjectiveTexts.emplace_back(buffer);
		}

		// Object-use objectives occupy the counter slots after the creature objectives (author
		// requirement rows counter-based first: creatures, then objects, then items).
		const String* objectsUsedFormat = m_localization.FindStringById("QUEST_OBJECTS_USED");
		for (const auto& object : quest->requiredObjects)
		{
			const ObjectInfo* objectEntry = m_objectCache.Get(object.objectId);
			if (!objectEntry)
			{
				// Not in cache yet — register a callback to rebuild when data arrives.
				DLOG("Object " << object.objectId << " not yet in cache, deferring objective text");
				m_objectCache.Get(object.objectId, [this, questId](uint64, const ObjectInfo&)
				{
					if (m_selectedQuestLogQuest == questId)
					{
						QuestLogSelectQuest(questId);
						FrameManager::Get().TriggerLuaEvent("QUEST_LOG_UPDATE");
					}
				});
				++counter;
				continue;
			}

			ASSERT(counter < 4);
			if (!object.text.empty())
			{
				snprintf(buffer, 512, objectiveProgress, object.text.c_str(), questLogEntryIt->counters[counter], object.count);
			}
			else if (objectsUsedFormat)
			{
				snprintf(buffer, 512, objectsUsedFormat->c_str(), objectEntry->name.c_str(), questLogEntryIt->counters[counter], object.count);
			}
			else
			{
				snprintf(buffer, 512, "QUEST_OBJECTS_USED");
			}
			++counter;

			m_questObjectiveTexts.emplace_back(buffer);
		}

		for (const auto& item : quest->requiredItems)
		{
			const ItemInfo* itemEntry = m_itemCache.Get(item.itemId);
			if (!itemEntry)
			{
				// Not in cache yet — register a callback to rebuild when data arrives.
				DLOG("Item " << item.itemId << " not yet in cache, deferring objective text");
				m_itemCache.Get(item.itemId, [this, questId](uint64, const ItemInfo&)
				{
					if (m_selectedQuestLogQuest == questId)
					{
						QuestLogSelectQuest(questId);
						FrameManager::Get().TriggerLuaEvent("QUEST_LOG_UPDATE");
					}
				});
				continue;
			}

			const uint32 itemCount = std::min(item.count, ObjectMgr::GetItemCount(item.itemId));
			if (!item.text.empty())
			{
				snprintf(buffer, 512, objectiveProgress, item.text.c_str(), itemCount, item.count);
			}
			else if (itemsGatheredFormat)
			{
				snprintf(buffer, 512, itemsGatheredFormat->c_str(), itemEntry->name.c_str(), itemCount, item.count);
			}
			else
			{
				snprintf(buffer, 512, "QUEST_ITEMS_NEEDED");
			}

			m_questObjectiveTexts.emplace_back(buffer);
		}
	}

	uint32 QuestClient::GetSelectedQuestLogQuest() const
	{
		return m_selectedQuestLogQuest;
	}

	uint32 QuestClient::GetQuestObjectiveCount() const
	{
		return m_questObjectiveTexts.size();
	}

	const char* QuestClient::GetQuestObjectiveText(uint32 i)
	{
		if (i >= m_questObjectiveTexts.size())
		{
			return nullptr;
		}

		return m_questObjectiveTexts[i].c_str();
	}

	const GossipMenuAction* QuestClient::GetGossipAction(const int32 index) const
	{
		if (index < 0 || index >= static_cast<int32>(m_gossipActions.size()))
		{
			return nullptr;
		}

		return &m_gossipActions[index];
	}

	void QuestClient::ExecuteGossipAction(const int32 index) const
	{
		ASSERT(HasQuestGiver());
		ASSERT(m_gossipMenu != 0);

		if (index < 0 || index >= m_gossipActions.size())
		{
			ELOG("Invalid action index " << index);
			return;
		}

		m_connector.ExecuteGossipAction(m_questGiverGuid, m_gossipMenu, m_gossipActions[index].id);
	}

	void QuestClient::RequestRewardItemInfo(const uint32 itemId, const char* uiEvent)
	{
		if (itemId == 0 || m_itemCache.IsCached(itemId))
		{
			return;
		}

		const uint32 questId = m_questDetails.questId;
		m_itemCache.Get(itemId, [this, questId, uiEvent](uint64, const ItemInfo&)
		{
			// Only refresh if the dialog still shows the same quest.
			if (m_questDetails.questId == questId)
			{
				FrameManager::Get().TriggerLuaEvent(uiEvent);
			}
		});
	}

	bool QuestClient::HasQuestInQuestLog(uint32 questId)
	{
		// Check if we know that quest
		const auto it = std::find_if(m_questLog.begin(), m_questLog.end(), [questId](const QuestLogEntry& entry)
			{
				return entry.questId == questId;
			});

		return it != m_questLog.end();
	}

	void QuestClient::RefreshQuestGiverStatus()
	{
		ObjectMgr::ForEachObject<GameUnitC>([this](const std::shared_ptr<GameUnitC>& unit)
			{
				if (!unit)
				{
					return;
				}

				if (unit->Get<uint32>(object_fields::NpcFlags) & npc_flags::QuestGiver)
				{
					m_connector.UpdateQuestStatus(unit->GetGuid());
				}
			});
	}

	void QuestClient::AbandonQuest(uint32 questId)
	{
		// Check if we know that quest
		if (const auto it = std::find_if(m_questLog.begin(), m_questLog.end(), [questId](const QuestLogEntry& entry)
		{
			return entry.questId == questId;
		}); it == m_questLog.end())
		{
			ELOG("Unable to abandon quest " << questId << ": Quest not in quest log");
			return;
		}

		m_connector.AbandonQuest(questId);
	}

	void QuestClient::GetQuestReward(const uint32 rewardChoice) const
	{
		ASSERT(HasQuestGiver());
		ASSERT(HasQuest());

		m_connector.QuestGiverChooseQuestReward(m_questGiverGuid, m_questDetails.questId, rewardChoice);
	}

	PacketParseResult QuestClient::OnGossipMenu(game::IncomingPacket& packet)
	{
		m_questList.clear();
		m_gossipActions.clear();

		uint64 npcGuid;
		String menuText;
		uint8 showQuests;
		if (!(packet >> io::read<uint64>(npcGuid) >> io::read<uint32>(m_gossipMenu) >> io::read_container<uint16>(menuText, 512) >> io::read<uint8>(showQuests)))
		{
			ELOG("Failed to read GossipMenu packet");
			return PacketParseResult::Disconnect;
		}

		ASSERT(m_gossipMenu != 0);

		if (showQuests)
		{
			if (!ReadQuestList(packet))
			{
				return PacketParseResult::Disconnect;
			}
		}

		uint16 actionCount = 0;
		if (!(packet >> io::read<uint16>(actionCount)))
		{
			ELOG("Failed to read GossipMenu packet");
			return PacketParseResult::Disconnect;
		}

		for (uint16 i = 0; i < actionCount; ++i)
		{
			uint32 actionId;
			String actionText;
			uint8 actionIcon;
			if (!(packet >> io::read<uint32>(actionId) >> io::read<uint8>(actionIcon) >> io::read_container<uint8>(actionText)))
			{
				ELOG("Failed to read GossipMenu packet");
				return PacketParseResult::Disconnect;
			}

			m_gossipActions.emplace_back(actionId, actionIcon, std::move(actionText));
		}

		m_questGiverGuid = npcGuid;
		UnitGossipVoice::Get().OnNpcDialogOpened(npc_dialog_source::Quest, m_questGiverGuid);

		m_greetingText = std::move(menuText);
		ProcessQuestText(m_greetingText);

		// Raise UI event to show the quest list window to the user
		FrameManager::Get().TriggerLuaEvent("QUEST_GREETING");

		// Fire GOSSIP_SHOW for pure gossip menus (no quest list) — coexists with QUEST_GREETING per Research Pitfall 5
		// Quest givers only receive QUEST_GREETING (showQuests != 0)
		if (!showQuests)
		{
			FrameManager::Get().TriggerLuaEvent("GOSSIP_SHOW");
		}

		return PacketParseResult::Pass;
	}

	bool QuestClient::ReadQuestList(io::Reader& reader)
	{
		m_questList.clear();

		uint8 numQuests;
		if (!(reader >> io::read<uint8>(numQuests)))
		{
			ELOG("Failed to read QuestGiverQuestList packet");
			return false;
		}

		for (uint8 i = 0; i < numQuests; ++i)
		{
			QuestListEntry entry;
			if (!(reader
				>> io::read<uint32>(entry.questId)
				>> io::read<uint32>(entry.menuIcon)
				>> io::read<int32>(entry.questLevel)
				>> io::read_container<uint8>(entry.questTitle)))
			{
				m_questList.clear();

				ELOG("Failed to read QuestList entry");
				return false;
			}

			auto questLogIt = std::find_if(m_questLog.begin(), m_questLog.end(), [this, &entry](const QuestLogEntry& logEntry)
				{
					if (logEntry.questId == entry.questId)
					{
						return true;
					}
					return false;
				});
			entry.isActive = questLogIt != m_questLog.end();

			// Ensure we have the quest in the cache
			m_questCache.Get(entry.questId);

			// Add to list of quests
			m_questList.emplace_back(std::move(entry));
		}

		return true;
	}

	PacketParseResult QuestClient::OnQuestGiverQuestList(game::IncomingPacket& packet)
	{
		m_gossipActions.clear();

		if (!(packet
			>> io::read<uint64>(m_questGiverGuid)
			>> io::read_container<uint16>(m_greetingText, 512)))
		{
			ELOG("Failed to read QuestGiverQuestList packet");
			return PacketParseResult::Disconnect;
		}

		UnitGossipVoice::Get().OnNpcDialogOpened(npc_dialog_source::Quest, m_questGiverGuid);

		if (!ReadQuestList(packet))
		{
			return PacketParseResult::Disconnect;
		}

		ProcessQuestText(m_greetingText);

		// Raise UI event to show the quest list window to the user
		FrameManager::Get().TriggerLuaEvent("QUEST_GREETING");

		return PacketParseResult::Pass;
	}

	PacketParseResult QuestClient::OnQuestGiverQuestDetails(game::IncomingPacket& packet)
	{
		m_questDetails.Clear();

		if (!(packet >> io::read<uint64>(m_questGiverGuid) >> io::read<uint32>(m_questDetails.questId)))
		{
			ELOG("Failed to read QuestGiverQuestDetails packet");
			return PacketParseResult::Disconnect;
		}

		UnitGossipVoice::Get().OnNpcDialogOpened(npc_dialog_source::Quest, m_questGiverGuid);

		if (!(packet 
				>> io::read_container<uint8>(m_questDetails.questTitle)
				>> io::read_container<uint16>(m_questDetails.questDetails, 512)
				>> io::read_container<uint16>(m_questDetails.questObjectives, 512)
				>> io::read<uint32>(m_questDetails.suggestedPlayerCount)))
		{
			ELOG("Failed to read QuestGiverQuestDetails packet");
			return PacketParseResult::Disconnect;
		}

		// Process quest text
		ProcessQuestText(m_questDetails.questDetails);
		ProcessQuestText(m_questDetails.questObjectives);

		uint32 rewardItemsChoiceCount;
		uint32 rewardItemsCount;

		if (!(packet >> io::read<uint32>(rewardItemsChoiceCount)))
		{
			ELOG("Failed to read QuestGiverQuestDetails packet");
			return PacketParseResult::Disconnect;
		}

		for (uint32 i = 0; i < rewardItemsChoiceCount; ++i)
		{
			uint32 itemId, count, displayId;
			if (!(packet >> io::read<uint32>(itemId) >> io::read<uint32>(count) >> io::read<uint32>(displayId)))
			{
				ELOG("Failed to read QuestGiverQuestDetails packet");
				return PacketParseResult::Disconnect;
			}

			m_questDetails.rewardItemsChoice.push_back({ itemId, count, displayId });

			RequestRewardItemInfo(itemId, "QUEST_DETAIL");
		}

		if (!(packet >> io::read<uint32>(rewardItemsCount)))
		{
			ELOG("Failed to read QuestGiverQuestDetails packet");
			return PacketParseResult::Disconnect;
		}

		for (uint32 i = 0; i < rewardItemsCount; ++i)
		{
			uint32 itemId, count, displayId;
			if (!(packet >> io::read<uint32>(itemId) >> io::read<uint32>(count) >> io::read<uint32>(displayId)))
			{
				ELOG("Failed to read QuestGiverQuestDetails packet");
				return PacketParseResult::Disconnect;
			}

			m_questDetails.rewardItems.push_back({ itemId, count, displayId });

			RequestRewardItemInfo(itemId, "QUEST_DETAIL");
		}

		uint32 rewardSpellId = 0, rewardEmoteId = 0;
		if (!(packet >> io::read<uint32>(m_questDetails.rewardMoney) >> io::read<uint32>(m_questDetails.rewardXp) >> io::read<uint32>(rewardSpellId) >> io::read<uint32>(m_questDetails.rewardClassXp) >> io::read<uint32>(rewardEmoteId)))
		{
			ELOG("Failed to read QuestGiverQuestDetails packet");
			return PacketParseResult::Disconnect;
		}

		// Resolve reward spell and emote
		m_questDetails.rewardSpell = (rewardSpellId != 0) ? m_spells.getById(rewardSpellId) : nullptr;
		m_questDetails.rewardEmote = (rewardEmoteId != 0) ? m_emotes.getById(rewardEmoteId) : nullptr;

		// Ensure we have the quest in the cache
		m_questCache.Get(m_questDetails.questId);

		// Raise UI event to show the quest list window to the user
		FrameManager::Get().TriggerLuaEvent("QUEST_DETAIL");

		return PacketParseResult::Pass;
	}

	PacketParseResult QuestClient::OnQuestGiverQuestComplete(game::IncomingPacket& packet)
	{
		m_questDetails.Clear();

		if (!(packet >> io::read<uint64>(m_questGiverGuid) >> io::read<uint32>(m_questDetails.questId)))
		{
			ELOG("Failed to read QuestGiverOfferReward packet");
			return PacketParseResult::Disconnect;
		}

		uint32 rewardXp, rewardMoney;
		if (!(packet >> io::read<uint32>(rewardXp) >> io::read<uint32>(rewardMoney)))
		{
			ELOG("Failed to read QuestGiverOfferReward packet");
			return PacketParseResult::Disconnect;
		}

		if (TutorialClient* tutorialClient = GetClientContext().tutorialClient.get())
		{
			tutorialClient->OnQuestRewarded(m_questDetails.questId);
		}

		const QuestInfo* quest = m_questCache.Get(m_questDetails.questId);
		if (!quest)
		{
			ELOG("Unknown quest completed: " << m_questDetails.questId);
		}
		else
		{
			// Trigger event
			FrameManager::Get().TriggerLuaEvent("QUEST_REWARDED", quest->title, rewardXp, rewardMoney, m_questDetails.questId);
		}

		// Quest done
		CloseQuest();

		return PacketParseResult::Pass;
	}

	PacketParseResult QuestClient::OnQuestGiverOfferReward(game::IncomingPacket& packet)
	{
		m_questDetails.Clear();

		if (!(packet >> io::read<uint64>(m_questGiverGuid) >> io::read<uint32>(m_questDetails.questId)))
		{
			ELOG("Failed to read QuestGiverOfferReward packet");
			return PacketParseResult::Disconnect;
		}

		UnitGossipVoice::Get().OnNpcDialogOpened(npc_dialog_source::Quest, m_questGiverGuid);

		if (!(packet
			>> io::read_container<uint8>(m_questDetails.questTitle)
			>> io::read_container<uint16>(m_questDetails.questOfferRewardText, 512)))
		{
			ELOG("Failed to read QuestGiverOfferReward packet");
			return PacketParseResult::Disconnect;
		}

		// Read reward items choice
		uint32 rewardItemsChoiceCount;
		if (!(packet >> io::read<uint32>(rewardItemsChoiceCount)))
		{
			ELOG("Failed to read QuestGiverOfferReward packet");
			return PacketParseResult::Disconnect;
		}

		for (uint32 i = 0; i < rewardItemsChoiceCount; ++i)
		{
			uint32 itemId, count, displayId;
			if (!(packet >> io::read<uint32>(itemId) >> io::read<uint32>(count) >> io::read<uint32>(displayId)))
			{
				ELOG("Failed to read QuestGiverOfferReward packet");
				return PacketParseResult::Disconnect;
			}

			m_questDetails.rewardItemsChoice.push_back({ itemId, count, displayId });

			RequestRewardItemInfo(itemId, "QUEST_OFFER_REWARDS");
		}

		// Read reward items
		uint32 rewardItemsCount;
		if (!(packet >> io::read<uint32>(rewardItemsCount)))
		{
			ELOG("Failed to read QuestGiverOfferReward packet");
			return PacketParseResult::Disconnect;
		}

		for (uint32 i = 0; i < rewardItemsCount; ++i)
		{
			uint32 itemId, count, displayId;
			if (!(packet >> io::read<uint32>(itemId) >> io::read<uint32>(count) >> io::read<uint32>(displayId)))
			{
				ELOG("Failed to read QuestGiverOfferReward packet");
				return PacketParseResult::Disconnect;
			}

			m_questDetails.rewardItems.push_back({ itemId, count, displayId });

			RequestRewardItemInfo(itemId, "QUEST_OFFER_REWARDS");
		}

		// Read reward money, XP, spell and emote
		uint32 rewardSpellId = 0, rewardEmoteId = 0;
		if (!(packet >> io::read<uint32>(m_questDetails.rewardMoney) >> io::read<uint32>(m_questDetails.rewardXp) >> io::read<uint32>(rewardSpellId) >> io::read<uint32>(m_questDetails.rewardClassXp) >> io::read<uint32>(rewardEmoteId)))
		{
			ELOG("Failed to read QuestGiverOfferReward packet");
			return PacketParseResult::Disconnect;
		}

		m_questDetails.rewardSpell = (rewardSpellId != 0) ? m_spells.getById(rewardSpellId) : nullptr;
		m_questDetails.rewardEmote = (rewardEmoteId != 0) ? m_emotes.getById(rewardEmoteId) : nullptr;

		// Ensure we have the quest in the cache
		m_questCache.Get(m_questDetails.questId);

		// Process quest text
		ProcessQuestText(m_questDetails.questOfferRewardText);

		// Raise UI event to show the quest list window to the user
		FrameManager::Get().TriggerLuaEvent("QUEST_OFFER_REWARDS");

		return PacketParseResult::Pass;
	}

	PacketParseResult QuestClient::OnQuestGiverRequestItems(game::IncomingPacket& packet)
	{
		m_questDetails.Clear();

		if (!(packet >> io::read<uint64>(m_questGiverGuid) >> io::read<uint32>(m_questDetails.questId)))
		{
			ELOG("Failed to read QuestGiverRequestItems packet");
			return PacketParseResult::Disconnect;
		}

		UnitGossipVoice::Get().OnNpcDialogOpened(npc_dialog_source::Quest, m_questGiverGuid);

		if (!(packet
			>> io::read_container<uint8>(m_questDetails.questTitle)
			>> io::read_container<uint16>(m_questDetails.questRequestItemsText, 512)))
		{
			ELOG("Failed to read QuestGiverRequestItems packet");
			return PacketParseResult::Disconnect;
		}

		// Process quest text
		ProcessQuestText(m_questDetails.questRequestItemsText);

		// Raise UI event to show the quest list window to the user
		FrameManager::Get().TriggerLuaEvent("QUEST_REQUEST_ITEMS");

		return PacketParseResult::Pass;
	}

	PacketParseResult QuestClient::OnQuestUpdate(game::IncomingPacket& packet)
	{
		uint32 questId;
		if (!(packet >> io::read<uint32>(questId)))
		{
			ELOG("Failed to read QuestUpdate packet");
			return PacketParseResult::Disconnect;
		}

		// Get quest data
		const QuestInfo* quest = m_questCache.Get(questId);
		if (!quest)
		{
			ELOG("Received quest event for unknown quest " << questId);
			return PacketParseResult::Pass;
		}

		switch(packet.GetId())
		{
		case game::realm_client_packet::QuestUpdateAddItem:
		{
			uint32 entry, count, maxCount;
			if (!(packet >> io::read<uint32>(entry) >> io::read<uint32>(count) >> io::read<uint32>(maxCount)))
			{
				ELOG("Failed to read QuestUpdateAddItem packet");
				return PacketParseResult::Disconnect;
			}

			static const String s_itemGatheredFormat = "QUEST_ITEMS_NEEDED";
			const String* format = m_localization.FindStringById("QUEST_ITEMS_NEEDED");
			if (!format) format = &s_itemGatheredFormat;

			const ItemInfo* item = m_itemCache.Get(entry);

			// An objective the author worded himself keeps that wording in the progress message.
			const String& objectiveText = FindObjectiveText(quest->requiredItems, entry);

			char buffer[512];
			snprintf(buffer, 512, format->c_str(), objectiveText.empty() ? (item ? item->name.c_str() : "UNKNOWN") : objectiveText.c_str(), count, maxCount);
			FrameManager::Get().TriggerLuaEvent("UI_INFO_MESSAGE", buffer);

			// Item counts come from inventory, not mirrored quest fields, so the quest log
			// mirror change never fires for item objectives. Notify the tracker explicitly.
			FrameManager::Get().TriggerLuaEvent("QUEST_LOG_UPDATE");
		}
			break;
		case game::realm_client_packet::QuestUpdateAddKill:
		{
			uint32 entry, count, maxCount;
			uint64 guid;
			if (!(packet >> io::read<uint32>(entry) >> io::read<uint32>(count) >> io::read<uint32>(maxCount) >> io::read<uint64>(guid)))
			{
				ELOG("Failed to read QuestUpdateAddKill packet");
				return PacketParseResult::Disconnect;
			}

			ASSERT(entry);

			char buffer[512];

			// The same packet carries both creature kill credit and world-object use credit;
			// the credited object's guid tells them apart.
			// An objective the author worded himself keeps that wording in the progress message,
			// rendered with the plain "<text>: <have>/<need>" format instead of the generated one.
			static const String s_objectiveProgressFormat = "%s: %d/%d";
			const String* objectiveProgressFormat = m_localization.FindStringById("QUEST_OBJECTIVE_PROGRESS");
			if (!objectiveProgressFormat) objectiveProgressFormat = &s_objectiveProgressFormat;

			if (IsGameObjectGUID(guid))
			{
				static const String s_objectUsedFormat = "QUEST_OBJECTS_USED";
				const String* format = m_localization.FindStringById("QUEST_OBJECTS_USED");
				if (!format) format = &s_objectUsedFormat;

				const String& objectiveText = FindObjectiveText(quest->requiredObjects, entry);
				if (!objectiveText.empty())
				{
					snprintf(buffer, 512, objectiveProgressFormat->c_str(), objectiveText.c_str(), count, maxCount);
				}
				else
				{
					const ObjectInfo* object = m_objectCache.Get(entry);
					snprintf(buffer, 512, format->c_str(), object ? object->name.c_str() : "UNKNOWN", count, maxCount);
				}
			}
			else
			{
				static const String s_monsterKilledFormat = "QUEST_MONSTERS_KILLED";
				const String* format = m_localization.FindStringById("QUEST_MONSTERS_KILLED");
				if (!format) format = &s_monsterKilledFormat;

				const String& objectiveText = FindObjectiveText(quest->requiredCreatures, entry);
				if (!objectiveText.empty())
				{
					snprintf(buffer, 512, objectiveProgressFormat->c_str(), objectiveText.c_str(), count, maxCount);
				}
				else
				{
					const CreatureInfo* creature = m_creatureCache.Get(entry);
					snprintf(buffer, 512, format->c_str(), creature ? creature->name.c_str() : "UNKNOWN", count, maxCount);
				}
			}

			FrameManager::Get().TriggerLuaEvent("UI_INFO_MESSAGE", buffer);
		}
			break;
		case game::realm_client_packet::QuestUpdateComplete:
			{
			static const String s_monsterKilledFormat = "QUEST_REWARDED_TITLE";
			const String* format = m_localization.FindStringById("QUEST_REWARDED_TITLE");
			if (!format) format = &s_monsterKilledFormat;

			char buffer[512];
			snprintf(buffer, 512, format->c_str(), quest->title.c_str());
			FrameManager::Get().TriggerLuaEvent("UI_INFO_MESSAGE", buffer);

			RefreshQuestGiverStatus();
		}
			break;
		default:
			ELOG("Unhandled packet op code in " << __FUNCTION__);
			return PacketParseResult::Disconnect;
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult QuestClient::OnQuestLogFull(game::IncomingPacket& packet)
	{
		// Add a UI event to display an error message
		FrameManager::Get().TriggerLuaEvent("UI_ERROR_MESSAGE", "QUEST_LOG_FULL");

		return PacketParseResult::Pass;
	}

	PacketParseResult QuestClient::OnGossipComplete(game::IncomingPacket& packet)
	{
		// Notify Lua that the gossip session has ended (per CONTEXT.md locked decision: Fire GOSSIP_CLOSED following VendorClient pattern)
		FrameManager::Get().TriggerLuaEvent("GOSSIP_CLOSED");

		CloseQuest();

		return PacketParseResult::Pass;
	}

	PacketParseResult QuestClient::OnQuestQueryResult(game::IncomingPacket& packet)
	{
		uint64 id;
		bool succeeded;
		if (!(packet
			>> io::read_packed_guid(id)
			>> io::read<uint8>(succeeded)))
		{
			return PacketParseResult::Disconnect;
		}

		if (!succeeded)
		{
			ELOG("Quest query for id " << log_hex_digit(id) << " failed");
			m_questCache.NotifyQueryFailed(id);
			return PacketParseResult::Pass;
		}

		QuestInfo entry{ id };
		if (!(packet >> entry))
		{
			ELOG("Failed to read quest data");
			return PacketParseResult::Disconnect;
		}

		// Ensure items are known
		for (auto& item : entry.requiredItems)
		{
			m_itemCache.Get(item.itemId);
		}
		for (auto& item : entry.rewardItems)
		{
			if (!m_itemCache.IsCached(item.itemId))
			{
				// Refresh the quest log UI once the item data arrives so reward names resolve.
				m_itemCache.Get(item.itemId, [](uint64, const ItemInfo&)
				{
					FrameManager::Get().TriggerLuaEvent("QUEST_LOG_UPDATE");
				});
			}
		}
		for (auto& item : entry.optionalItems)
		{
			if (!m_itemCache.IsCached(item.itemId))
			{
				m_itemCache.Get(item.itemId, [](uint64, const ItemInfo&)
				{
					FrameManager::Get().TriggerLuaEvent("QUEST_LOG_UPDATE");
				});
			}
		}

		// Ensure creatures are known
		for (auto& creature : entry.requiredCreatures)
		{
			m_creatureCache.Get(creature.creatureId);
		}

		// Ensure world objects are known
		for (auto& object : entry.requiredObjects)
		{
			m_objectCache.Get(object.objectId);
		}

		m_questCache.NotifyObjectResponse(id, std::move(entry));
		return PacketParseResult::Pass;
	}

	PacketParseResult QuestClient::OnQuestAccepted(game::IncomingPacket& packet)
	{
		String questTitle;
		uint32 questId;
		if (!(packet >> io::read_container<uint8>(questTitle) >> io::read<uint32>(questId)))
		{
			ELOG("Failed to read QuestAccepted packet");
			return PacketParseResult::Disconnect;
		}

		// Trigger UI event
		FrameManager::Get().TriggerLuaEvent("QUEST_ACCEPTED", questTitle, questId);

		return PacketParseResult::Pass;
	}

	PacketParseResult QuestClient::OnQuestAbandoned(game::IncomingPacket& packet)
	{
		String questTitle;
		uint32 questId;
		if (!(packet >> io::read_container<uint8>(questTitle) >> io::read<uint32>(questId)))
		{
			ELOG("Failed to read QuestAbandoned packet");
			return PacketParseResult::Disconnect;
		}

		// Trigger UI event
		FrameManager::Get().TriggerLuaEvent("QUEST_ABANDONED", questTitle, questId);

		return PacketParseResult::Pass;
	}
}
