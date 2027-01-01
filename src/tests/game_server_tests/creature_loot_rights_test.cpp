// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// A creature is tagged by the single player who first engaged it, but the kill rewards — and with
// them the corpse — belong to that player's nearby group members as well. The death state records
// everyone who was rewarded on the generated loot instance, so the corpse ownership check has to
// honour that list; otherwise a grouped player cannot loot anything a party mate tagged.

#include "catch.hpp"

#include "game_server/condition_mgr.h"
#include "game_server/loot_instance.h"
#include "game_server/objects/game_creature_s.h"
#include "game_server/objects/game_player_s.h"
#include "base/timer_queue.h"
#include "shared/proto_data/project.h"
#include "shared/proto_data/loot_entry.pb.h"
#include "asio/io_service.hpp"

#include <memory>
#include <vector>

using namespace mmo;

namespace
{
	struct LootRightsFixture
	{
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		ConditionMgr conditionMgr{ project.conditions };
		proto::UnitEntry* entry = nullptr;
		proto::LootEntry lootEntry;

		LootRightsFixture()
		{
			auto* itemEntry = project.items.add(1);
			itemEntry->set_id(1);
			itemEntry->set_maxstack(20);

			entry = project.units.add(1);
			entry->set_name("Test Creature");
			entry->set_minlevel(1);
			entry->set_maxlevel(1);

			auto* group = lootEntry.add_groups();
			auto* def = group->add_definitions();
			def->set_item(1);
			def->set_dropchance(100.0f);
			def->set_mincount(1);
			def->set_maxcount(1);
		}

		std::shared_ptr<GamePlayerS> MakePlayer(const uint64 guid)
		{
			auto player = std::make_shared<GamePlayerS>(project, timers);
			player->Initialize();
			player->Set<uint64>(object_fields::Guid, guid, false);
			return player;
		}

		std::shared_ptr<GameCreatureS> MakeCreature()
		{
			auto creature = std::make_shared<GameCreatureS>(project, timers, *entry);
			creature->Initialize();
			creature->SetEntry(*entry);
			return creature;
		}

		/// Builds the loot instance the death state would generate for the given reward recipients.
		std::unique_ptr<LootInstance> MakeLoot(const uint64 lootGuid, const std::vector<std::weak_ptr<GamePlayerS>>& recipients)
		{
			return std::make_unique<LootInstance>(
				project.items,
				conditionMgr,
				lootGuid,
				&lootEntry,
				0, 0,
				recipients,
				loot_method::GroupLoot,
				0);
		}
	};
}

TEST_CASE_METHOD(LootRightsFixture, "The player who tagged a creature may loot it", "[creature][loot_rights]")
{
	const auto tagger = MakePlayer(71);
	const auto creature = MakeCreature();
	creature->AddLootRecipient(tagger->GetGuid());
	creature->SetUnitLoot(MakeLoot(creature->GetGuid(), { tagger }));

	CHECK(creature->IsLootRecipient(*tagger));
}

TEST_CASE_METHOD(LootRightsFixture, "A group member rewarded for the kill may loot a creature a party mate tagged", "[creature][loot_rights]")
{
	const auto tagger = MakePlayer(71);
	const auto groupMember = MakePlayer(72);

	const auto creature = MakeCreature();

	// Only the player who first engaged the creature ends up in the tag list.
	creature->AddLootRecipient(tagger->GetGuid());

	// The death state rewards every nearby group member and records them all on the loot instance.
	creature->SetUnitLoot(MakeLoot(creature->GetGuid(), { tagger, groupMember }));

	CHECK(creature->IsLootRecipient(*groupMember));
}

TEST_CASE_METHOD(LootRightsFixture, "A player who neither tagged nor was rewarded may not loot a creature", "[creature][loot_rights]")
{
	const auto tagger = MakePlayer(71);
	const auto stranger = MakePlayer(99);

	const auto creature = MakeCreature();
	creature->AddLootRecipient(tagger->GetGuid());
	creature->SetUnitLoot(MakeLoot(creature->GetGuid(), { tagger }));

	CHECK_FALSE(creature->IsLootRecipient(*stranger));
}

// The client turns the corpse's sparkle and the loot cursor on purely from unit_flags::Lootable
// (GameUnitC::CanBeLooted). That flag used to be broadcast to everyone, so a corpse another player
// had tagged advertised loot to bystanders whose loot attempt the server then refused.
TEST_CASE_METHOD(LootRightsFixture, "A corpse is only flagged lootable for the players who own it", "[creature][loot_rights]")
{
	const auto tagger = MakePlayer(71);
	const auto stranger = MakePlayer(99);

	const auto creature = MakeCreature();
	creature->AddLootRecipient(tagger->GetGuid());
	creature->SetUnitLoot(MakeLoot(creature->GetGuid(), { tagger }));

	REQUIRE((creature->Get<uint32>(object_fields::Flags) & unit_flags::Lootable) != 0);

	// The field values a bystander receives must not advertise the corpse as lootable...
	creature->PrepareDynamicFieldsFor(*stranger);
	CHECK((creature->Get<uint32>(object_fields::Flags) & unit_flags::Lootable) == 0);
	creature->ClearDynamicFields();

	// ...while the owner of the corpse still gets the loot affordance...
	creature->PrepareDynamicFieldsFor(*tagger);
	CHECK((creature->Get<uint32>(object_fields::Flags) & unit_flags::Lootable) != 0);
	creature->ClearDynamicFields();

	// ...and the authoritative flag survives the per-player masking unchanged.
	CHECK((creature->Get<uint32>(object_fields::Flags) & unit_flags::Lootable) != 0);
}

TEST_CASE_METHOD(LootRightsFixture, "Masking leaves a corpse without loot alone", "[creature][loot_rights]")
{
	const auto stranger = MakePlayer(99);

	const auto creature = MakeCreature();
	REQUIRE((creature->Get<uint32>(object_fields::Flags) & unit_flags::Lootable) == 0);

	creature->PrepareDynamicFieldsFor(*stranger);
	CHECK((creature->Get<uint32>(object_fields::Flags) & unit_flags::Lootable) == 0);
	creature->ClearDynamicFields();

	CHECK((creature->Get<uint32>(object_fields::Flags) & unit_flags::Lootable) == 0);
}

namespace
{
	/// Whether the field values sent to the given player advertise the corpse as lootable.
	bool IsShownAsLootable(GameCreatureS& creature, const GamePlayerS& player)
	{
		creature.PrepareDynamicFieldsFor(player);
		const bool shown = (creature.Get<uint32>(object_fields::Flags) & unit_flags::Lootable) != 0;
		creature.ClearDynamicFields();
		return shown;
	}
}

// Owning the kill is not enough in a party: while it is another member's turn, the server refuses to
// open a corpse that holds nothing but that member's items.
TEST_CASE_METHOD(LootRightsFixture, "A corpse holding only another member's items is not shown as lootable", "[creature][loot_rights]")
{
	const auto designated = MakePlayer(71);
	const auto other = MakePlayer(72);

	const auto creature = MakeCreature();
	auto loot = MakeLoot(creature->GetGuid(), { designated, other });
	loot->SetLootMethod(loot_method::GroupLoot, 2);
	loot->SetRoundRobinLooter(designated->GetGuid());
	creature->SetUnitLoot(std::move(loot));

	CHECK(IsShownAsLootable(*creature, *designated));
	CHECK_FALSE(IsShownAsLootable(*creature, *other));
}

TEST_CASE_METHOD(LootRightsFixture, "A corpse stops being shown as lootable once only another member's items are left", "[creature][loot_rights]")
{
	const auto designated = MakePlayer(71);
	const auto other = MakePlayer(72);
	const auto creature = MakeCreature();

	SECTION("the shared gold was taken")
	{
		auto loot = std::make_unique<LootInstance>(project.items, conditionMgr, creature->GetGuid(), &lootEntry, 5, 5,
			std::vector<std::weak_ptr<GamePlayerS>>{ designated, other }, loot_method::GroupLoot, 0);
		loot->SetLootMethod(loot_method::GroupLoot, 2);
		loot->SetRoundRobinLooter(designated->GetGuid());
		creature->SetUnitLoot(std::move(loot));
		REQUIRE(IsShownAsLootable(*creature, *other));
		creature->ClearFieldChanges();

		creature->GetLoot()->TakeGold();
	}

	SECTION("the roll was won by somebody else")
	{
		// A threshold of 0 makes the item of the fixture one the party rolls on.
		auto loot = MakeLoot(creature->GetGuid(), { designated, other });
		loot->SetLootMethod(loot_method::GroupLoot, 0);
		loot->SetRoundRobinLooter(designated->GetGuid());
		loot->SetupGroupRollItems({ designated->GetGuid(), other->GetGuid() });
		creature->SetUnitLoot(std::move(loot));
		REQUIRE(IsShownAsLootable(*creature, *other));
		creature->ClearFieldChanges();

		creature->GetLoot()->SubmitRollVote(0, designated->GetGuid(), roll_vote::Need, "A");
		creature->GetLoot()->SubmitRollVote(0, other->GetGuid(), roll_vote::Pass, "B");
	}

	// The flag itself did not change, so it has to be sent again for the client to learn of it.
	CHECK(creature->IsFieldChanged(object_fields::Flags));
	CHECK(IsShownAsLootable(*creature, *designated));
	CHECK_FALSE(IsShownAsLootable(*creature, *other));
}
