// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The additional bag slots of the character (87 to 90) and the realm bag slots (91 to 94): what they
// take, what is stored there by itself, and that their content survives a reload.

#include "catch.hpp"

#include "bag_fixture.h"

using namespace mmo;
using namespace mmo::bag_tests;

namespace
{
	constexpr uint32 BindingBagId = 910;

	constexpr uint8 ExtraBag = player_extra_bag_slots::Start;
	constexpr uint8 RealmBag = player_realm_bag_slots::Start;

	struct BagSlotFixture : BagFixture
	{
		BagSlotFixture()
		{
			auto* bindingBag = AddItem(BindingBagId, 1, inventory_type::Bag, 1);
			bindingBag->set_containerslots(6);
			bindingBag->set_bonding(item_binding::BindWhenEquipped);
			bindingBag->set_armor(50);
		}

		void Unlock(const uint32 extraSlots, const uint32 realmSlots) const
		{
			player->Set<uint32>(object_fields::ExtraBagSlotCount, extraSlots);
			player->Set<uint32>(object_fields::RealmBagSlotCount, realmSlots);
		}

		/// Unlocks one slot of each kind and puts a bag into both. The backpack is empty afterwards.
		void PlaceBags()
		{
			Unlock(1, 1);
			Give(BagId, 2);
			REQUIRE(Swap(Slot(Main, Pack), Slot(Main, ExtraBag)).IsSuccess());
			REQUIRE(Swap(Slot(Main, Pack + 1), Slot(Main, RealmBag)).IsSuccess());
		}

		/// Stores an item as it comes from the realm when a character enters the world.
		void AddStored(const uint32 id, const InventorySlot slot, const uint16 count) const
		{
			ItemData data;
			data.entry = id;
			data.slot = slot.GetAbsolute();
			data.stackCount = count;
			inventory->AddRealmData(data);
		}

		bool IsBound(const InventorySlot slot) const
		{
			REQUIRE(At(slot));
			return (At(slot)->Get<uint32>(object_fields::ItemFlags) & item_flags::Bound) != 0;
		}
	};
}

TEST_CASE("The new bag slots follow the glider slot", "[bag_slots]")
{
	CHECK(player_extra_bag_slots::Start == player_glider_slots::Slot + 1);
	CHECK(Slot(Main, 87).IsBagPack());
	CHECK(Slot(87, 0).IsCarried());
	CHECK(Slot(Main, 91).IsRealmBag());
	CHECK(Slot(91, 0).IsRealmBagContent());
	CHECK(Slot(91, 0).IsStorage());
	CHECK_FALSE(Slot(91, 0).IsCarried());
	CHECK_FALSE(Slot(Main, 95).IsMovable());

	// The borders of both ranges
	CHECK_FALSE(Slot(Main, 86).IsBagPack());
	CHECK(Slot(Main, 90).IsBagPack());
	CHECK_FALSE(Slot(Main, 90).IsRealmBag());
	CHECK_FALSE(Slot(Main, 91).IsBagPack());
	CHECK(Slot(Main, 94).IsMovable());
	CHECK_FALSE(Slot(90, 0).IsRealmBagContent());
	CHECK_FALSE(Slot(95, 0).IsMovable());
	CHECK(CarriedBagSlots == std::array<uint8, 8>{ 19, 20, 21, 22, 87, 88, 89, 90 });
}

TEST_CASE("A bag slot that is not unlocked takes no bag", "[bag_slots]")
{
	BagSlotFixture f;
	f.Unlock(1, 1);
	f.Give(BagId, 4);

	CHECK(f.Swap(Slot(Main, Pack), Slot(Main, 87)).IsSuccess());
	CHECK(f.Swap(Slot(Main, Pack + 1), Slot(Main, 88)).GetError() == inventory_change_failure::MustPurchaseThatBagSlot);
	CHECK(f.Swap(Slot(Main, Pack + 2), Slot(Main, 91)).IsSuccess());
	CHECK(f.Swap(Slot(Main, Pack + 3), Slot(Main, 92)).GetError() == inventory_change_failure::MustPurchaseThatBagSlot);

	// A bag that is already in use does not get into a locked slot either
	CHECK(f.Swap(Slot(Main, 87), Slot(Main, 88)).GetError() == inventory_change_failure::MustPurchaseThatBagSlot);
	CHECK(f.CountAndVerify()[BagId] == 4);
}

TEST_CASE("The new bag slots take bags only", "[bag_slots]")
{
	BagSlotFixture f;
	f.Unlock(4, 4);
	f.Give(ClothId, 1);
	f.Give(QuiverId, 2);

	CHECK(f.Swap(Slot(Main, Pack), Slot(Main, ExtraBag)).GetError() == inventory_change_failure::NotABag);
	CHECK(f.Swap(Slot(Main, Pack), Slot(Main, RealmBag)).GetError() == inventory_change_failure::NotABag);
	CHECK(f.Swap(Slot(Main, Pack + 1), Slot(Main, RealmBag)).GetError() == inventory_change_failure::NotABag);

	// The quiver in an additional slot is the only one the character may have
	REQUIRE(f.Swap(Slot(Main, Pack + 1), Slot(Main, ExtraBag)).IsSuccess());
	CHECK(f.Swap(Slot(Main, Pack + 2), Slot(Main, FirstBagBar)).GetError() == inventory_change_failure::CanEquipOnlyOneQuiver);
}

TEST_CASE("Loot goes into additional bags but never into realm bags", "[bag_slots]")
{
	BagSlotFixture f;
	f.PlaceBags();
	f.Give(SwordId, 16);
	CHECK(f.inventory->GetFreeSlotCount() == 6);

	f.Give(ClothId, 20);
	REQUIRE(f.At(Slot(ExtraBag, 0)));
	CHECK(f.At(Slot(ExtraBag, 0))->GetStackCount() == 20);

	// Half a stack in the realm bag has room for more, and still nothing goes there
	REQUIRE(f.Split(Slot(ExtraBag, 0), Slot(RealmBag, 0), 10).IsSuccess());
	f.Give(ClothId, 10);
	CHECK(f.At(Slot(ExtraBag, 0))->GetStackCount() == 20);
	f.Give(SwordId, 5);
	CHECK(f.inventory->GetFreeSlotCount() == 0);

	CHECK(f.inventory->CreateItems(*f.project.items.getById(ClothId), 1) == inventory_change_failure::InventoryFull);
	CHECK(f.inventory->CanStoreItems(*f.project.items.getById(ClothId), 1) == inventory_change_failure::InventoryFull);
	CHECK(f.At(Slot(RealmBag, 0))->GetStackCount() == 10);
	CHECK(f.CountAndVerify()[ClothId] == 30);
}

TEST_CASE("Items move in and out of the bags in the new slots", "[bag_slots]")
{
	BagSlotFixture f;
	f.PlaceBags();
	f.Give(ClothId, 10);

	for (const uint8 bagSlot : { ExtraBag, RealmBag })
	{
		CAPTURE(bagSlot);

		// An empty bag does not go into itself, and one with something in it stays where it is
		CHECK(f.Swap(Slot(Main, bagSlot), Slot(bagSlot, 0)).GetError() == inventory_change_failure::BagsCantBeWrapped);
		REQUIRE(f.Swap(Slot(Main, Pack), Slot(bagSlot, 5)).IsSuccess());
		CHECK(f.At(Slot(bagSlot, 5))->Get<uint64>(object_fields::Contained) == f.At(Slot(Main, bagSlot))->GetGuid());
		CHECK(f.Swap(Slot(Main, bagSlot), Slot(Main, Pack + 1)).GetError() == inventory_change_failure::CanOnlyDoWithEmptyBags);

		// A new stack, as opposed to a moved one, knows its bag as well
		REQUIRE(f.Split(Slot(bagSlot, 5), Slot(bagSlot, 0), 4).IsSuccess());
		CHECK(f.At(Slot(bagSlot, 0))->Get<uint64>(object_fields::Contained) == f.At(Slot(Main, bagSlot))->GetGuid());
		CHECK(f.CountAndVerify()[ClothId] == 10);

		CHECK(f.Split(Slot(bagSlot, 5), Slot(bagSlot, 6), 1).IsFailure());
		REQUIRE(f.Swap(Slot(bagSlot, 0), Slot(bagSlot, 5)).IsSuccess());
		REQUIRE(f.Swap(Slot(bagSlot, 5), Slot(Main, Pack)).IsSuccess());
		CHECK(f.At(Slot(Main, Pack))->Get<uint64>(object_fields::Contained) == f.player->GetGuid());
		CHECK(f.CountAndVerify()[ClothId] == 10);
	}

	// The slot is free again once its content is removed
	REQUIRE(f.Swap(Slot(Main, Pack), Slot(RealmBag, 0)).IsSuccess());
	REQUIRE(f.inventory->RemoveItem(Slot(RealmBag, 0).GetAbsolute()) == inventory_change_failure::Okay);
	CHECK(f.CountAndVerify()[ClothId] == 0);
	CHECK(f.Swap(Slot(Main, RealmBag), Slot(Main, Pack)).IsSuccess());
}

TEST_CASE("Bags in the new slots survive a reload", "[bag_slots]")
{
	BagSlotFixture f;
	f.Unlock(1, 1);

	// The content comes before its bag, which the realm does not rule out
	f.AddStored(ClothId, Slot(ExtraBag, 2), 7);
	f.AddStored(PotionId, Slot(RealmBag, 3), 4);
	f.AddStored(BagId, Slot(Main, ExtraBag), 1);
	f.AddStored(BagId, Slot(Main, RealmBag), 1);
	std::vector<GameObjectS*> objects;
	f.inventory->ConstructFromRealmData(objects);
	CHECK(objects.size() == 4);

	const auto extraBag = f.At(Slot(Main, ExtraBag));
	const auto realmBag = f.At(Slot(Main, RealmBag));
	const auto cloth = f.At(Slot(ExtraBag, 2));
	const auto potion = f.At(Slot(RealmBag, 3));
	REQUIRE(extraBag);
	REQUIRE(realmBag);
	REQUIRE(cloth);
	REQUIRE(potion);

	CHECK(cloth->GetStackCount() == 7);
	CHECK(potion->GetStackCount() == 4);
	CHECK(f.player->Get<uint64>(object_fields::ExtraBagSlot_1) == extraBag->GetGuid());
	CHECK(f.player->Get<uint64>(object_fields::RealmBagSlot_1) == realmBag->GetGuid());
	CHECK(extraBag->Get<uint64>(object_fields::Slot_1 + 2 * 2) == cloth->GetGuid());
	CHECK(realmBag->Get<uint64>(object_fields::Slot_1 + 3 * 2) == potion->GetGuid());
	CHECK(cloth->Get<uint64>(object_fields::Contained) == extraBag->GetGuid());
	CHECK(potion->Get<uint64>(object_fields::Contained) == realmBag->GetGuid());
	f.CountAndVerify();
}

TEST_CASE("A realm bag slot neither binds a bag nor applies its stats", "[bag_slots]")
{
	BagSlotFixture f;
	f.Unlock(1, 1);
	const uint32 armor = f.player->Get<uint32>(object_fields::Armor);

	SECTION("When the bag is moved there")
	{
		f.Give(BindingBagId, 1);
		REQUIRE(f.Swap(Slot(Main, Pack), Slot(Main, RealmBag)).IsSuccess());
		CHECK_FALSE(f.IsBound(Slot(Main, RealmBag)));
		CHECK(f.player->Get<uint32>(object_fields::Armor) == armor);

		REQUIRE(f.Swap(Slot(Main, RealmBag), Slot(Main, ExtraBag)).IsSuccess());
		CHECK(f.IsBound(Slot(Main, ExtraBag)));
		CHECK(f.player->Get<uint32>(object_fields::Armor) == armor + 50);
	}

	SECTION("When the character enters the world with it")
	{
		f.AddStored(BindingBagId, Slot(Main, ExtraBag), 1);
		f.AddStored(BindingBagId, Slot(Main, RealmBag), 1);
		std::vector<GameObjectS*> objects;
		f.inventory->ConstructFromRealmData(objects);

		CHECK(f.IsBound(Slot(Main, ExtraBag)));
		CHECK_FALSE(f.IsBound(Slot(Main, RealmBag)));
		CHECK(f.player->Get<uint32>(object_fields::Armor) == armor + 50);
	}
}

TEST_CASE("A bag that is equipped without a target finds a free slot of the character", "[bag_slots]")
{
	BagSlotFixture f;
	f.Unlock(0, 4);
	f.Give(BagId, 6);
	for (uint8 i = 0; i < player_inventory_slots::Count_; ++i)
	{
		const auto slot = f.inventory->FindFreeBagPackSlot();
		REQUIRE(slot);
		CHECK(*slot == Slot(Main, FirstBagBar + i));
		REQUIRE(f.Swap(Slot(Main, Pack + i), *slot).IsSuccess());
	}

	// Neither the locked slots nor the empty realm bag slots are offered
	CHECK_FALSE(f.inventory->FindFreeBagPackSlot());

	f.Unlock(1, 4);
	const auto slot = f.inventory->FindFreeBagPackSlot();
	REQUIRE(slot);
	CHECK(*slot == Slot(Main, ExtraBag));
	REQUIRE(f.Swap(Slot(Main, Pack + 4), *slot).IsSuccess());
	CHECK_FALSE(f.inventory->FindFreeBagPackSlot());
}

TEST_CASE("Repairing everything reaches the additional bags", "[bag_slots]")
{
	BagSlotFixture f;
	f.AddItem(SwordId + 100, 1, inventory_type::MainHandWeapon, 2)->set_durability(40);
	f.PlaceBags();
	f.Give(SwordId + 100, 1);
	REQUIRE(f.Swap(Slot(Main, Pack), Slot(ExtraBag, 0)).IsSuccess());
	f.At(Slot(ExtraBag, 0))->Set<uint32>(object_fields::Durability, 5);

	f.inventory->RepairAllItems();

	CHECK(f.At(Slot(ExtraBag, 0))->Get<uint32>(object_fields::Durability) == 40);
}
