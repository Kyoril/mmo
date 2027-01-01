// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game_server/loot_instance.h"

#include "game_server/objects/game_player_s.h"
#include "base/utilities.h"
#include "game_server/condition_mgr.h"

namespace mmo
{
	LootInstance::LootInstance(const proto::ItemManager& items, const ConditionMgr& conditionMgr, const uint64 lootGuid)
		: m_itemManager(items)
		, m_conditionMgr(conditionMgr)
		, m_lootGuid(lootGuid)
		, m_gold(0)
	{
	}

	LootInstance::LootInstance(const proto::ItemManager& items, const ConditionMgr& conditionMgr, const uint64 lootGuid, const proto::LootEntry* entry,
		const uint32 minGold, const uint32 maxGold, const std::vector<std::weak_ptr<GamePlayerS>>& lootRecipients,
		const LootMethod lootMethod, const uint64 lootMasterGuid)
		: m_itemManager(items)
		, m_conditionMgr(conditionMgr)
		, m_lootGuid(lootGuid)
		, m_gold(0)
		, m_lootMethod(lootMethod)
		, m_lootMasterGuid(lootMasterGuid)
	{
		m_recipients.reserve(lootRecipients.size());
		for (const auto& character : lootRecipients)
		{
			if (const auto strongChar = character.lock())
			{
				m_recipients.push_back(strongChar->GetGuid());
			}
		}
		
		if (entry)
		{
			GenerateItemsFromEntry(*entry, lootRecipients);
		}

		// Generate gold
		std::uniform_int_distribution goldDistribution(minGold, maxGold);
		m_gold = goldDistribution(randomGenerator);

	}

	LootInstance::LootInstance(const proto::ItemManager& items, const ConditionMgr& conditionMgr, const uint64 lootGuid,
		const std::vector<const proto::LootEntry*>& entries,
		const std::vector<std::weak_ptr<GamePlayerS>>& lootRecipients,
		const LootMethod lootMethod, const uint64 lootMasterGuid)
		: m_itemManager(items)
		, m_conditionMgr(conditionMgr)
		, m_lootGuid(lootGuid)
		, m_gold(0)
		, m_lootMethod(lootMethod)
		, m_lootMasterGuid(lootMasterGuid)
	{
		m_recipients.reserve(lootRecipients.size());
		for (const auto& character : lootRecipients)
		{
			if (const auto strongChar = character.lock())
			{
				m_recipients.push_back(strongChar->GetGuid());
			}
		}

		// Roll each assigned loot table independently and combine the results, summing up the gold
		// contributed by every loot table.
		uint32 totalGold = 0;
		for (const auto* entry : entries)
		{
			if (!entry)
			{
				continue;
			}

			GenerateItemsFromEntry(*entry, lootRecipients);

			std::uniform_int_distribution<uint32> goldDistribution(entry->minmoney(), entry->maxmoney());
			totalGold += goldDistribution(randomGenerator);
		}

		m_gold = totalGold;
	}

	void LootInstance::GenerateItemsFromEntry(const proto::LootEntry& entry, const std::vector<std::weak_ptr<GamePlayerS>>& lootRecipients)
	{
		for (int i = 0; i < entry.groups_size(); ++i)
		{
			const auto& group = entry.groups(i);

			std::uniform_real_distribution<float> lootDistribution(0.0f, 100.0f);
			float groupRoll = lootDistribution(randomGenerator);

			std::vector<const proto::LootDefinition*> equalChanced;
			std::vector<const proto::LootDefinition*> nonEqualChanced;
			for (int i = 0; i < group.definitions_size(); ++i)
			{
				const auto& def = group.definitions(i);

				// Is quest item?
				if (def.condition() != 0)
				{
					bool skipItem = true;
					for (const auto& weakPlayer : lootRecipients)
					{
						if (auto strongPlayer = weakPlayer.lock())
						{
							if (m_conditionMgr.PlayerMeetsCondition(*strongPlayer, def.condition()))
							{
								// At least one player meets the condition - do not skip the item
								skipItem = false;
								break;
							}
						}
					}

					// Skip this item if no eligible player meets the condition at all
					if (skipItem)
					{
						continue;
					}
				}

				if (def.dropchance() == 0.0f)
				{
					equalChanced.push_back(&def);
					continue;
				}

				if (def.dropchance() > 0.0f &&
					def.dropchance() >= groupRoll)
				{
					nonEqualChanced.push_back(&def);
				}
			}

			if (nonEqualChanced.empty() && !equalChanced.empty())
			{
				std::uniform_int_distribution<uint32> equalDistribution(0, equalChanced.size() - 1);
				uint32 index = equalDistribution(randomGenerator);
				AddLootItem(*equalChanced[index]);
			}
			else if (!nonEqualChanced.empty())
			{
				std::uniform_int_distribution<uint32> nonEqualDistribution(0, nonEqualChanced.size() - 1);
				uint32 index = nonEqualDistribution(randomGenerator);
				AddLootItem(*nonEqualChanced[index]);
			}
		}
	}

	bool LootInstance::IsEmpty() const
	{
		// Determine if there is gold to loot
		if (HasGold())
		{
			return false;
		}

		// There is no gold, but there are items available that we need to check one by one
		for (const auto& item : m_items)
		{
			// If the item hasn't been looted yet...
			if (!item.isLooted)
			{
				// Check if this is a party-shared loot item
				const auto* entry = m_itemManager.getById(item.definition.item());
				if (!entry)
					continue;

				if (entry->flags() & item_flags::PartyLoot)
				{
					// It is shared by the party, so we need to determine if at least one loot receiver 
					// can still loot this item
					for (const auto& guid : m_recipients)
					{
						auto dataIt = m_playerLootData.find(guid);
						if (dataIt == m_playerLootData.end())
						{
							// No shared loots for this player yet
							return false;
						}

						auto counterIt = dataIt->second.find(entry->id());
						if (counterIt == dataIt->second.end())
						{
							// No loots of this item by this player yet
							return false;
						}

						if (counterIt->second < item.count)
						{
							// Item not looted often enough by this player yet
							return false;
						}
					}
				}
				else
				{
					// This item is not shared, so it is available and we can stop here
					return false;
				}
			}
		}

		// No lootable items found - loot is empty
		return true;
	}

	bool LootInstance::ContainsLootFor(uint64 receiver) const
	{
		// Gold available?
		if (HasGold())
		{
			return true;
		}

		// Now check all items...
		for (uint8 slot = 0; slot < m_items.size(); ++slot)
		{
			auto& item = m_items[slot];

			// Item not looted?
			if (!item.isLooted)
			{
				// The loot master cannot take a master loot item, but has to open the corpse to hand it out.
				const uint8 slotType = GetSlotType(slot, receiver);
				const bool isMasterItemForMaster = slotType == loot_slot_type::Master && receiver == m_lootMasterGuid;
				if (slotType != loot_slot_type::AllowLoot && slotType != loot_slot_type::Owner && slotType != loot_slot_type::RollOngoing && !isMasterItemForMaster)
				{
					continue;
				}

				const auto* entry = m_itemManager.getById(item.definition.item());
				if (!entry)
				{
					continue;
				}

				// Check if item is a shared item...
				if (entry->flags() & item_flags::PartyLoot)
				{
					auto it = m_playerLootData.find(receiver);
					if (it == m_playerLootData.end())
					{
						// Not looted yet, so loot is available
						return true;
					}

					auto it2 = it->second.find(entry->id());
					if (it2 == it->second.end())
					{
						// This item hasn't been looted yet, so loot is available
						return true;
					}

					if (it2->second < item.count)
					{
						// Not enough items looted - so loot is available
						return true;
					}
				}
				else
				{
					// Item isn't looted and is not sharable - so loot is available
					return true;
				}
			}
		}

		// No lootable item is available for this player
		return false;
	}

	bool LootInstance::CanLootItem(uint8 slot, uint64 receiver) const
	{
		if (slot >= m_items.size())
		{
			return false;
		}

		const uint8 slotType = GetSlotType(slot, receiver);
		return slotType == loot_slot_type::AllowLoot || slotType == loot_slot_type::Owner;
	}

	bool LootInstance::IsThresholdItem(const LootItem& item) const
	{
		const auto* entry = m_itemManager.getById(item.definition.item());
		if (!entry)
		{
			return false;
		}

		// Party-shared items (quest drops) are handed to everybody once and never distributed.
		if (entry->flags() & item_flags::PartyLoot)
		{
			return false;
		}

		return entry->quality() >= m_lootThreshold;
	}

	void LootInstance::SetupGroupRollItems(const std::set<uint64>& nearbyPlayers)
	{
		// Not restricted to GroupLoot: MasterLoot falls back to rolls when the loot master was not
		// around for the kill.
		for (uint8 slot = 0; slot < m_items.size(); ++slot)
		{
			auto& item = m_items[slot];
			if (item.needsMasterAssignment || !IsThresholdItem(item))
			{
				continue;
			}

			item.needsGroupRoll = true;
			item.rollComplete = false;
			item.rollWinner = 0;

			LootRollData data;
			data.eligiblePlayers = nearbyPlayers;
			m_rollData[slot] = std::move(data);
		}
	}

	bool LootInstance::SetupMasterLootItems(const std::set<uint64>& candidates)
	{
		if (m_lootMasterGuid == 0 || !candidates.contains(m_lootMasterGuid))
		{
			return false;
		}

		m_masterLootCandidates = candidates;
		for (auto& item : m_items)
		{
			if (IsThresholdItem(item))
			{
				item.needsMasterAssignment = true;
			}
		}

		return true;
	}

	bool LootInstance::CanAssignMasterLoot(const uint8 slot, const uint64 assigner, const uint64 target) const
	{
		if (slot >= m_items.size())
		{
			return false;
		}

		const LootItem& item = m_items[slot];
		return item.needsMasterAssignment &&
			!item.isLooted &&
			assigner == m_lootMasterGuid &&
			m_masterLootCandidates.contains(target);
	}

	bool LootInstance::AssignMasterLoot(const uint8 slot, const uint64 assigner, const uint64 target)
	{
		if (!CanAssignMasterLoot(slot, assigner, target))
		{
			return false;
		}

		m_items[slot].isLooted = true;
		itemRemoved(slot);

		if (IsEmpty())
		{
			cleared();
		}

		return true;
	}

	void LootInstance::ExpireRolls()
	{
		// ResolveRoll erases from m_rollData and its signal handlers may hand the item out, so work on a
		// snapshot of the pending slots.
		std::vector<uint8> pendingSlots;
		pendingSlots.reserve(m_rollData.size());
		for (const auto& [slot, rollData] : m_rollData)
		{
			pendingSlots.push_back(slot);
		}

		for (const uint8 slot : pendingSlots)
		{
			auto rollIt = m_rollData.find(slot);
			if (rollIt == m_rollData.end())
			{
				continue;
			}

			for (const uint64 playerGuid : rollIt->second.eligiblePlayers)
			{
				if (!rollIt->second.votes.contains(playerGuid))
				{
					rollIt->second.votes[playerGuid] = roll_vote::Pass;
				}
			}

			ResolveRoll(slot);
		}
	}

	bool LootInstance::SubmitRollVote(uint8 slot, uint64 playerGuid, RollVote vote, const String& playerName)
	{
		if (slot >= m_items.size())
		{
			return false;
		}

		auto rollIt = m_rollData.find(slot);
		if (rollIt == m_rollData.end())
		{
			return false;
		}

		auto& rollData = rollIt->second;
		if (!rollData.eligiblePlayers.contains(playerGuid))
		{
			return false;
		}

		if (rollData.votes.contains(playerGuid))
		{
			return false;
		}

		rollData.votes[playerGuid] = vote;
		rollData.playerNames[playerGuid] = playerName;

		// Generate roll value for Need/Greed votes
		uint8 rollValue = 0;
		if (vote == roll_vote::Need || vote == roll_vote::Greed)
		{
			std::uniform_int_distribution<int> distribution(1, 100);
			rollValue = static_cast<uint8>(distribution(randomGenerator));
			rollData.rollValues[playerGuid] = rollValue;
		}

		// Fire signal to notify about the individual vote
		const uint32 itemId = m_items[slot].definition.item();
		rollVoted(m_lootGuid, slot, itemId, playerGuid, vote, rollValue, playerName);

		if (rollData.votes.size() >= rollData.eligiblePlayers.size())
		{
			ResolveRoll(slot);
		}

		return true;
	}

	void LootInstance::TakeGold()
	{
		if (!HasGold())
		{
			return;
		}

		// Remove gold
		m_gold = 0;

		// Notify all looting players
		goldRemoved();

		// Notify loot source object
		if (IsEmpty())
		{
			cleared();
		}
	}

	const LootItem* LootInstance::GetLootDefinition(uint8 slot) const
	{
		if (slot >= m_items.size()) {
			return nullptr;
		}

		return &m_items[slot];
	}

	bool LootInstance::TakeItem(uint8 slot, uint64 receiver)
	{
		// Check if slot is valid
		if (slot >= m_items.size())
		{
			return false;
		}

		if (!CanLootItem(slot, receiver))
		{
			return false;
		}

		// Check if item was already looted
		if (m_items[slot].isLooted)
		{
			return false;
		}

		// Request item entry for more data
		const auto* entry = m_itemManager.getById(m_items[slot].definition.item());
		if (!entry)
		{
			return false;
		}

		// If this item is a party-shared item...
		if (entry->flags() & item_flags::PartyLoot)
		{
			// We will simply increment the counter
			auto& data = m_playerLootData[receiver];
			data[entry->id()] = m_items[slot].count;
		}
		else
		{
			// This item is not shared, so it is looted now
			m_items[slot].isLooted = true;
		}

		// Notify all watching players
		itemRemoved(slot);

		// If everything has been looted, we will call the signal. This will most likely
		// update the corpse / game object, that owns this loot instance
		if (IsEmpty())
		{
			cleared();
		}

		return true;
	}

	void LootInstance::Serialize(io::Writer& writer, const uint64 receiver) const
	{
		// Write gold
		writer
			<< io::write<uint32>(m_gold);

		// Write placeholder item count (real value will be overwritten later)
		const size_t itemCountPos = writer.Sink().Position();
		writer
			<< io::write<uint8>(m_items.size());

		const auto dataIt = m_playerLootData.find(receiver);

		// Iterate through all loot items...
		uint8 realCount = 0;
		uint8 slot = 0;
		for (const auto& def : m_items)
		{
			if (const auto* itemEntry = m_itemManager.getById(def.definition.item()))
			{
				bool isLooted = def.isLooted;
				if (!isLooted &&					// Not yet looted
					(itemEntry->flags() & item_flags::PartyLoot) && // Shared item
					dataIt != m_playerLootData.end())		// Player loot data available
				{
					auto counterIt = dataIt->second.find(itemEntry->id());
					if (counterIt != dataIt->second.end())
					{
						isLooted = (counterIt->second >= def.count);
					}
				}

				// Only write item entry if the item hasn't been looted yet
				if (!isLooted)
				{
					if (def.needsGroupRoll && !def.rollComplete)
					{
						auto rollIt = m_rollData.find(slot);
						if (rollIt != m_rollData.end() && rollIt->second.eligiblePlayers.contains(receiver))
						{
							writer
								<< io::write<uint8>(slot)
								<< io::write<uint32>(def.definition.item())
								<< io::write<uint32>(def.count)
								<< io::write<uint32>(itemEntry->displayid())
								<< io::write<uint32>(0)
								<< io::write<uint32>(0)
								<< io::write<uint8>(loot_slot_type::RollOngoing);
							realCount++;
						}
						slot++;
						continue;
					}

					const uint8 slotType = GetSlotType(slot, receiver);
					if (slotType == loot_slot_type::Locked && def.rollComplete && def.rollWinner != receiver)
					{
						slot++;
						continue;
					}

					writer
						<< io::write<uint8>(slot)
						<< io::write<uint32>(def.definition.item())
						<< io::write<uint32>(def.count)
						<< io::write<uint32>(itemEntry->displayid())
						<< io::write<uint32>(0)	// RandomSuffixIndex TODO
						<< io::write<uint32>(0)	// RandomPropertyId TODO
						<< io::write<uint8>(slotType)
						;
					realCount++;
				}
			}

			slot++;
		}

		// Overwrite real item count
		writer.WritePOD(itemCountPos, realCount);
	}

	void LootInstance::ResolveRoll(uint8 slot)
	{
		if (slot >= m_items.size())
		{
			return;
		}

		auto rollIt = m_rollData.find(slot);
		if (rollIt == m_rollData.end())
		{
			return;
		}

		auto& rollData = rollIt->second;
		auto& item = m_items[slot];

		uint64 winnerGuid = 0;
		uint8 winningRoll = 0;
		RollVote winningVote = roll_vote::Pass;

		for (const auto& [playerGuid, vote] : rollData.votes)
		{
			if (vote != roll_vote::Need)
			{
				continue;
			}

			const uint8 rollValue = rollData.rollValues.count(playerGuid) ? rollData.rollValues[playerGuid] : 0;
			if (winnerGuid == 0 || rollValue > winningRoll)
			{
				winnerGuid = playerGuid;
				winningRoll = rollValue;
				winningVote = roll_vote::Need;
			}
		}

		if (winnerGuid == 0)
		{
			for (const auto& [playerGuid, vote] : rollData.votes)
			{
				if (vote != roll_vote::Greed)
				{
					continue;
				}

				const uint8 rollValue = rollData.rollValues.count(playerGuid) ? rollData.rollValues[playerGuid] : 0;
				if (winnerGuid == 0 || rollValue > winningRoll)
				{
					winnerGuid = playerGuid;
					winningRoll = rollValue;
					winningVote = roll_vote::Greed;
				}
			}
		}

		item.rollComplete = true;
		item.rollWinner = winnerGuid;

		String winnerName;
		if (winnerGuid != 0 && rollData.playerNames.count(winnerGuid))
		{
			winnerName = rollData.playerNames[winnerGuid];
		}

		rollWon(m_lootGuid, slot, item.definition.item(), winnerGuid, winningRoll, winningVote, winnerName);

		if (winnerGuid == 0)
		{
			// All players passed - item becomes free-for-all (anyone can loot it)
			// GetSlotType will return AllowLoot for all recipients since rollComplete is true
			// and rollWinner is 0
		}

		m_rollData.erase(rollIt);
	}

	uint8 LootInstance::GetSlotType(uint8 slot, uint64 receiver) const
	{
		if (slot >= m_items.size())
		{
			return loot_slot_type::Locked;
		}

		const auto& item = m_items[slot];
		if (item.needsGroupRoll)
		{
			if (!item.rollComplete)
			{
				auto rollIt = m_rollData.find(slot);
				if (rollIt != m_rollData.end() && rollIt->second.eligiblePlayers.contains(receiver))
				{
					return loot_slot_type::RollOngoing;
				}

				return loot_slot_type::Locked;
			}

			if (item.rollWinner != 0 && item.rollWinner != receiver)
			{
				return loot_slot_type::Locked;
			}

			// Roll is complete and receiver is the winner (or all passed) - allow looting
			return loot_slot_type::AllowLoot;
		}

		// Shown as such to everybody, the loot master included: it is handed out, never looted.
		if (item.needsMasterAssignment)
		{
			return loot_slot_type::Master;
		}

		const auto* itemEntry = m_itemManager.getById(item.definition.item());
		if (itemEntry && (itemEntry->flags() & item_flags::PartyLoot))
		{
			// Every player gets the shared item once. TakeItem records the count, and this is the
			// one place that reads it back: without it the same slot could be looted endlessly.
			return HasLootedPartyItem(item, *itemEntry, receiver) ? loot_slot_type::Locked : loot_slot_type::AllowLoot;
		}

		// Everything that is neither rolled on nor handed out by the loot master belongs to the party
		// member whose turn it is (in a group, the creature death state always designates one).
		switch (m_lootMethod)
		{
		case loot_method::MasterLoot:
		case loot_method::RoundRobin:
		case loot_method::GroupLoot:
			if (m_roundRobinLooter != 0 && receiver != m_roundRobinLooter)
			{
				return loot_slot_type::Locked;
			}
			break;

		default:
			break;
		}

		return loot_slot_type::AllowLoot;
	}

	bool LootInstance::HasLootedPartyItem(const LootItem& item, const proto::ItemEntry& entry, const uint64 receiver) const
	{
		const auto dataIt = m_playerLootData.find(receiver);
		if (dataIt == m_playerLootData.end())
		{
			return false;
		}

		const auto counterIt = dataIt->second.find(entry.id());
		return counterIt != dataIt->second.end() && counterIt->second >= item.count;
	}

	void LootInstance::AddLootItem(const proto::LootDefinition& def)
	{
		const auto* lootItem = m_itemManager.getById(def.item());
		if (!lootItem) {
			return;
		}

		uint32 dropCount = def.mincount();
		if (def.maxcount() > def.mincount())
		{
			std::uniform_int_distribution<uint32> dropDistribution(def.mincount(), def.maxcount());
			dropCount = dropDistribution(randomGenerator);
		}

		if (dropCount > lootItem->maxstack())
		{
			WLOG("Loot entry: Item's " << def.item() << " drop count was " << dropCount << " but max item stack count is " << lootItem->maxstack());
			dropCount = lootItem->maxstack();
		}

		// Always at least 1 item
		if (dropCount == 0) {
			dropCount = 1;
		}

		m_items.emplace_back(dropCount, def);
	}
}
