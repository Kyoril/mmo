// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Realm bags are shared by all characters of an account, and their content counts as owned for quests. Another
// character may take quest items out or put some in while this one is offline, so the stored status of a quest that
// asks for items is evaluated again when the character enters the world.

#include "bag_fixture.h"

#include "game/id_mask.h"
#include "game/quest.h"
#include "game_server/quest_status_data.h"

#include <utility>
#include <vector>

using namespace mmo;
using namespace mmo::bag_tests;

namespace
{
	constexpr uint32 TestQuestId = 500;
	constexpr uint32 BoarId = 77;

	struct QuestWatcher final : NetPlayerWatcher
	{
		void OnQuestKillCredit(const proto::QuestEntry&, uint64, uint32, uint32, uint32) override {}
		void OnQuestItemCredit(const proto::QuestEntry&, uint32, uint32, uint32) override {}
		void OnQuestObjectRequirementMet(uint32) override {}
		void OnQuestDataChanged(const uint32 questId, const QuestStatusData& data) override { changes.emplace_back(questId, data); }
		void OnQuestCompleted(uint64, uint32, uint32, uint32) override {}
		void OnItemAdded(uint16, uint16, bool, bool) override {}
		void OnObjectLoot() override {}

		std::vector<std::pair<uint32, QuestStatusData>> changes;
	};

	struct ItemQuestFixture : BagFixture
	{
		QuestWatcher questWatcher;
		proto::QuestEntry* quest = nullptr;

		ItemQuestFixture()
		{
			quest = project.quests.add(TestQuestId);
			quest->set_name("Supplies");
			quest->set_minlevel(1);
			player->SetPlayerWatcher(&questWatcher);
		}

		~ItemQuestFixture()
		{
			// The world, which still holds the player, outlives this watcher
			player->SetPlayerWatcher(&watcher);
		}

		void RequireItem(const uint32 itemId, const uint32 count) const
		{
			auto* requirement = quest->add_requirements();
			requirement->set_itemid(itemId);
			requirement->set_itemcount(count);
		}

		void RequireKills(const uint32 count) const
		{
			auto* requirement = quest->add_requirements();
			requirement->set_creatureid(BoarId);
			requirement->set_creaturecount(count);
		}

		/// Applies the quest the way it was saved, regardless of what the player owns.
		void Load(const QuestStatus status, const uint16 firstCounter = 0) const
		{
			QuestStatusData data;
			data.status = status;
			data.creatures[0] = firstCounter;
			player->SetQuestData(TestQuestId, data);
		}

		QuestField LogField() const
		{
			return player->Get<QuestField>(object_fields::QuestLogSlot_1);
		}

		/// Checks the status in the quest data, in the field the client sees and in the only notification.
		void CheckChangedTo(const QuestStatus status) const
		{
			CHECK(player->GetQuestStatus(TestQuestId) == status);
			CHECK(LogField().questId == TestQuestId);
			CHECK(LogField().status == static_cast<uint32>(status));
			REQUIRE(questWatcher.changes.size() == 1);
			CHECK(questWatcher.changes[0].first == TestQuestId);
			CHECK(questWatcher.changes[0].second.status == status);
		}

		void CheckUnchanged(const QuestStatus status) const
		{
			CHECK(player->GetQuestStatus(TestQuestId) == status);
			CHECK(LogField().status == static_cast<uint32>(status));
			CHECK(questWatcher.changes.empty());
		}
	};
}

TEST_CASE("A finished item quest is open again when the items are gone", "[item_quests]")
{
	ItemQuestFixture fixture;
	fixture.RequireItem(ClothId, 3);
	fixture.Load(quest_status::Complete);

	fixture.player->RevalidateItemQuests();

	fixture.CheckChangedTo(quest_status::Incomplete);
}

TEST_CASE("An open item quest is finished when the items are there", "[item_quests]")
{
	ItemQuestFixture fixture;
	fixture.RequireItem(ClothId, 3);
	fixture.Give(ClothId, 3);

	SECTION("It waits to be handed in")
	{
		fixture.Load(quest_status::Incomplete);
		fixture.player->RevalidateItemQuests();
		fixture.CheckChangedTo(quest_status::Complete);
	}

	SECTION("An auto-rewarded quest is rewarded")
	{
		fixture.quest->set_flags(quest_flags::AutoRewarded);
		fixture.Load(quest_status::Incomplete);
		fixture.player->RevalidateItemQuests();
		fixture.CheckChangedTo(quest_status::Complete);

		fixture.io.poll();
		CHECK(fixture.player->GetQuestStatus(TestQuestId) == quest_status::Rewarded);
		CHECK(fixture.inventory->GetItemCount(ClothId) == 0);
	}

	SECTION("Not while a class is active that the quest is not for")
	{
		fixture.quest->set_requiredclasses(IdMaskBit(pet_tests::OtherClassId));
		REQUIRE_FALSE(fixture.player->IsQuestClassAllowed(*fixture.quest));
		fixture.Load(quest_status::Incomplete);
		fixture.player->RevalidateItemQuests();
		fixture.CheckUnchanged(quest_status::Incomplete);
	}
}

TEST_CASE("Quests without item requirements and rewarded or failed quests are left alone", "[item_quests]")
{
	ItemQuestFixture fixture;

	SECTION("No item requirement")
	{
		// The stored progress alone would say something else
		fixture.RequireKills(5);
		fixture.Load(quest_status::Complete, 1);
		fixture.player->RevalidateItemQuests();
		fixture.CheckUnchanged(quest_status::Complete);
	}

	SECTION("Failed")
	{
		fixture.RequireItem(ClothId, 3);
		fixture.Give(ClothId, 3);
		fixture.Load(quest_status::Failed);
		fixture.player->RevalidateItemQuests();
		fixture.CheckUnchanged(quest_status::Failed);
	}

	SECTION("Rewarded")
	{
		fixture.RequireItem(ClothId, 3);
		fixture.Load(quest_status::Rewarded);
		fixture.player->RevalidateItemQuests();
		fixture.CheckUnchanged(quest_status::Rewarded);
	}
}

TEST_CASE("Kills of an item quest keep their progress", "[item_quests]")
{
	ItemQuestFixture fixture;
	fixture.RequireKills(5);
	fixture.RequireItem(ClothId, 3);

	SECTION("Items gone, kills done")
	{
		fixture.Load(quest_status::Complete, 5);
		fixture.player->RevalidateItemQuests();
		fixture.CheckChangedTo(quest_status::Incomplete);
		CHECK(fixture.questWatcher.changes[0].second.creatures[0] == 5);
		CHECK(fixture.LogField().counters[0] == 5);
	}

	SECTION("Items there, kills missing")
	{
		fixture.Give(ClothId, 3);
		fixture.Load(quest_status::Incomplete, 4);
		fixture.player->RevalidateItemQuests();
		fixture.CheckUnchanged(quest_status::Incomplete);
		CHECK(fixture.LogField().counters[0] == 4);
	}

	SECTION("A script finished the quest without all kills being counted")
	{
		fixture.Give(ClothId, 3);
		fixture.Load(quest_status::Complete, 1);
		fixture.player->RevalidateItemQuests();
		fixture.CheckUnchanged(quest_status::Complete);
	}
}

TEST_CASE("Handing in a quest with one of two items missing takes nothing", "[item_quests]")
{
	ItemQuestFixture fixture;
	fixture.RequireItem(ClothId, 2);
	fixture.RequireItem(PotionId, 1);
	fixture.Give(ClothId, 2);
	fixture.Load(quest_status::Complete);

	CHECK_FALSE(fixture.player->RewardQuest(fixture.player->GetGuid(), TestQuestId, 0));
	CHECK(fixture.inventory->GetItemCount(ClothId) == 2);
	CHECK(fixture.player->GetQuestStatus(TestQuestId) == quest_status::Complete);
}

TEST_CASE("A quest that asks for the same item twice needs both amounts", "[item_quests]")
{
	ItemQuestFixture fixture;
	fixture.RequireItem(ClothId, 3);
	fixture.RequireItem(ClothId, 2);
	fixture.Give(ClothId, 4);

	fixture.Load(quest_status::Complete);
	CHECK_FALSE(fixture.player->RewardQuest(fixture.player->GetGuid(), TestQuestId, 0));
	CHECK(fixture.inventory->GetItemCount(ClothId) == 4);

	fixture.player->RevalidateItemQuests();
	CHECK(fixture.player->GetQuestStatus(TestQuestId) == quest_status::Incomplete);

	// The fifth one completes it, and losing one opens it again
	fixture.Give(ClothId, 1);
	CHECK(fixture.player->GetQuestStatus(TestQuestId) == quest_status::Complete);
	REQUIRE(fixture.inventory->RemoveItem(Slot(Main, Pack).GetAbsolute(), 1) == inventory_change_failure::Okay);
	CHECK(fixture.player->GetQuestStatus(TestQuestId) == quest_status::Incomplete);

	fixture.Give(ClothId, 1);
	CHECK(fixture.player->RewardQuest(fixture.player->GetGuid(), TestQuestId, 0));
	CHECK(fixture.inventory->GetItemCount(ClothId) == 0);
}
