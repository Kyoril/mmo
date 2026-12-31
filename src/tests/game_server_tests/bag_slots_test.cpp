// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The additional bag slots of the character (87 to 90) and the realm bag slots (91 to 94): what they
// take, what is stored there by itself, what may go into realm bags, and that their content survives a reload.

#include "catch.hpp"

#include "bag_fixture.h"

using namespace mmo;
using namespace mmo::bag_tests;

namespace
{
	constexpr uint32 BindingBagId = 910;
	constexpr uint32 BindingSwordId = 911;
	constexpr uint32 BindingTwoHanderId = 912;
	constexpr uint32 ShieldId = 913;
	constexpr uint32 QuestItemId = 914;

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

			AddItem(BindingSwordId, 1, inventory_type::MainHandWeapon, 2)->set_bonding(item_binding::BindWhenEquipped);
			AddItem(BindingTwoHanderId, 1, inventory_type::TwoHandedWeapon, 2)->set_bonding(item_binding::BindWhenEquipped);
			AddItem(ShieldId, 1, inventory_type::Shield, 4);
			AddItem(QuestItemId, 20, inventory_type::NonEquip, QuestItemClass);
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

		void Bind(const InventorySlot slot) const
		{
			REQUIRE(At(slot));
			At(slot)->AddFlag<uint32>(object_fields::ItemFlags, item_flags::Bound);
		}

		/// Creates items in the backpack and moves them to a slot.
		void GiveAt(const uint32 id, const uint16 count, const InventorySlot slot)
		{
			REQUIRE_FALSE(At(Slot(Main, Pack)));
			Give(id, count);
			REQUIRE(Swap(Slot(Main, Pack), slot).IsSuccess());
		}

		bool Holds(const InventorySlot slot, const uint32 id) const
		{
			const auto item = At(slot);
			return item && item->GetEntry().id() == id;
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

TEST_CASE("An item that is bought back at a vendor never goes into a realm bag", "[bag_slots]")
{
	BagSlotFixture f;
	f.PlaceBags();
	f.GiveAt(ClothId, 5, Slot(RealmBag, 0));
	f.Give(ClothId, 5);
	REQUIRE(f.inventory->RemoveItem(Slot(Main, Pack).GetAbsolute(), 0, true) == inventory_change_failure::Okay);
	f.Give(SwordId, 22);
	REQUIRE(f.inventory->GetFreeSlotCount() == 0);

	CHECK(f.inventory->BuyBackItem(0) == inventory_change_failure::InventoryFull);
	CHECK(f.inventory->GetBuyBackItem(0));
	CHECK(f.At(Slot(RealmBag, 0))->GetStackCount() == 5);
	CHECK(f.CountAndVerify()[ClothId] == 5);

	const InventorySlot freeSlot = Slot(ExtraBag, 3);
	REQUIRE(f.inventory->RemoveItem(freeSlot.GetAbsolute()) == inventory_change_failure::Okay);
	CHECK(f.inventory->BuyBackItem(0) == inventory_change_failure::Okay);
	CHECK_FALSE(f.inventory->GetBuyBackItem(0));
	CHECK(f.Holds(freeSlot, ClothId));
	CHECK(f.At(Slot(RealmBag, 0))->GetStackCount() == 5);
	CHECK(f.CountAndVerify()[ClothId] == 10);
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

TEST_CASE("A bound item cannot enter a realm bag", "[bag_slots]")
{
	BagSlotFixture f;
	f.PlaceBags();
	const InventorySlot own = Slot(Main, Pack);
	const InventorySlot realm = Slot(RealmBag, 0);

	SECTION("When it is moved there")
	{
		f.Give(SwordId, 1);
		f.Bind(own);
		CHECK(f.Swap(own, realm).GetError() == inventory_change_failure::BoundItemInRealmBag);
		CHECK(f.Holds(own, SwordId));
		CHECK_FALSE(f.At(realm));
	}

	SECTION("When it trades places with an item from there")
	{
		f.GiveAt(SwordId, 1, realm);
		f.Give(ShieldId, 1);
		f.Bind(own);
		CHECK(f.Swap(realm, own).GetError() == inventory_change_failure::BoundItemInRealmBag);
		CHECK(f.Swap(own, realm).GetError() == inventory_change_failure::BoundItemInRealmBag);
		CHECK(f.Holds(own, ShieldId));
		CHECK(f.Holds(realm, SwordId));
	}

	SECTION("When a stack is split")
	{
		f.Give(ClothId, 10);
		f.Bind(own);
		CHECK(f.Split(own, realm, 4).GetError() == inventory_change_failure::BoundItemInRealmBag);
		CHECK(f.At(own)->GetStackCount() == 10);
		CHECK_FALSE(f.At(realm));
	}

	SECTION("When stacks are merged")
	{
		f.GiveAt(ClothId, 5, realm);
		f.Give(ClothId, 10);
		f.Bind(own);
		CHECK(f.Swap(own, realm).GetError() == inventory_change_failure::BoundItemInRealmBag);
		CHECK(f.At(own)->GetStackCount() == 10);
		CHECK(f.At(realm)->GetStackCount() == 5);
		CHECK_FALSE(f.IsBound(realm));

		// The other way round nothing enters the realm bag
		CHECK(f.Swap(realm, own).IsSuccess());
		CHECK(f.At(own)->GetStackCount() == 15);
		CHECK(f.IsBound(own));
		CHECK_FALSE(f.At(realm));
	}

	SECTION("When it was worn")
	{
		f.GiveAt(BindingSwordId, 1, Slot(Main, player_equipment_slots::Mainhand));
		CHECK(f.Swap(Slot(Main, player_equipment_slots::Mainhand), realm).GetError() == inventory_change_failure::BoundItemInRealmBag);
		CHECK(f.Holds(Slot(Main, player_equipment_slots::Mainhand), BindingSwordId));
	}

	f.CountAndVerify();
}

TEST_CASE("Quest items, quivers and bound bags stay out", "[bag_slots]")
{
	BagSlotFixture f;
	f.PlaceBags();
	f.Unlock(1, 2);
	const InventorySlot own = Slot(Main, Pack);
	const InventorySlot realm = Slot(RealmBag, 0);
	const InventorySlot freeRealmBagSlot = Slot(Main, RealmBag + 1);

	SECTION("Quest item")
	{
		f.Give(QuestItemId, 2);
		CHECK(f.Swap(own, realm).GetError() == inventory_change_failure::QuestItemInRealmBag);
		CHECK(f.Split(own, realm, 1).GetError() == inventory_change_failure::QuestItemInRealmBag);
		CHECK(f.At(own)->GetStackCount() == 2);
		CHECK_FALSE(f.At(realm));
	}

	SECTION("A bound quest item is refused as a quest item, all of them are bound when picked up")
	{
		f.Give(QuestItemId, 2);
		f.Bind(own);
		CHECK(f.Swap(own, realm).GetError() == inventory_change_failure::QuestItemInRealmBag);
		CHECK_FALSE(f.At(realm));
	}

	SECTION("Quiver")
	{
		f.Give(QuiverId, 1);
		CHECK(f.Swap(own, freeRealmBagSlot).GetError() == inventory_change_failure::NotABag);
		CHECK(f.Holds(own, QuiverId));
	}

	SECTION("Bound bag")
	{
		f.Give(BagId, 1);
		f.Bind(own);
		CHECK(f.Swap(own, freeRealmBagSlot).GetError() == inventory_change_failure::BoundItemInRealmBag);
		CHECK(f.Swap(own, Slot(Main, RealmBag)).GetError() == inventory_change_failure::BoundItemInRealmBag);
		CHECK(f.Swap(own, realm).GetError() == inventory_change_failure::BoundItemInRealmBag);
		CHECK(f.Holds(own, BagId));
		CHECK_FALSE(f.IsBound(Slot(Main, RealmBag)));
	}

	f.CountAndVerify();
}

TEST_CASE("A bag that trades places with a worn bag is bound", "[bag_slots]")
{
	BagSlotFixture f;
	f.PlaceBags();
	const InventorySlot worn = Slot(Main, ExtraBag);
	const InventorySlot own = Slot(Main, Pack);

	SECTION("With a realm bag")
	{
		const InventorySlot realm = Slot(Main, RealmBag);
		f.Give(BindingBagId, 1);
		REQUIRE(f.Swap(own, realm).IsSuccess());
		REQUIRE(f.Holds(own, BagId));
		REQUIRE_FALSE(f.IsBound(realm));

		// The worn bag is dragged, so the binding one lands in the source slot
		REQUIRE(f.Swap(worn, realm).IsSuccess());
		CHECK(f.Holds(worn, BindingBagId));
		CHECK(f.IsBound(worn));
		CHECK(f.Holds(realm, BagId));
		CHECK_FALSE(f.IsBound(realm));

		// Worn once, it is never shared again
		CHECK(f.Swap(worn, realm).GetError() == inventory_change_failure::BoundItemInRealmBag);
		CHECK(f.Swap(realm, worn).GetError() == inventory_change_failure::BoundItemInRealmBag);
	}

	SECTION("With a bag in the backpack")
	{
		f.Give(BindingBagId, 1);
		REQUIRE(f.Swap(worn, own).IsSuccess());
		CHECK(f.Holds(worn, BindingBagId));
		CHECK(f.IsBound(worn));
	}

	f.CountAndVerify();
}

TEST_CASE("Equipping from a realm bag puts the worn item into the own bags", "[bag_slots]")
{
	BagSlotFixture f;
	f.PlaceBags();
	const InventorySlot mainHand = Slot(Main, player_equipment_slots::Mainhand);
	const InventorySlot realm = Slot(RealmBag, 0);
	f.GiveAt(BindingSwordId, 1, realm);
	f.GiveAt(BindingSwordId, 1, mainHand);
	REQUIRE(f.IsBound(mainHand));
	REQUIRE_FALSE(f.IsBound(realm));
	const auto worn = f.At(mainHand);
	const auto stored = f.At(realm);

	REQUIRE(f.Swap(realm, mainHand).IsSuccess());
	CHECK(f.At(mainHand) == stored);
	CHECK(f.IsBound(mainHand));
	CHECK(f.At(Slot(Main, Pack)) == worn);
	CHECK_FALSE(f.At(realm));
	f.CountAndVerify();
}

TEST_CASE("Equipping from a realm bag needs room for everything that comes off", "[bag_slots]")
{
	BagSlotFixture f;
	f.PlaceBags();
	const InventorySlot mainHand = Slot(Main, player_equipment_slots::Mainhand);
	const InventorySlot offHand = Slot(Main, player_equipment_slots::Offhand);
	const InventorySlot realm = Slot(RealmBag, 0);
	f.GiveAt(BindingTwoHanderId, 1, realm);
	f.GiveAt(BindingSwordId, 1, mainHand);
	f.GiveAt(ShieldId, 1, offHand);

	// One slot is left
	f.Give(SwordId, 21);
	REQUIRE(f.inventory->GetFreeSlotCount() == 1);

	CHECK(f.Swap(realm, mainHand).GetError() == inventory_change_failure::InventoryFull);
	CHECK(f.Holds(realm, BindingTwoHanderId));
	CHECK_FALSE(f.IsBound(realm));
	CHECK(f.Holds(mainHand, BindingSwordId));
	CHECK(f.Holds(offHand, ShieldId));
	CHECK(f.inventory->GetFreeSlotCount() == 1);

	REQUIRE(f.inventory->RemoveItem(Slot(Main, Pack).GetAbsolute()) == inventory_change_failure::Okay);
	REQUIRE(f.Swap(realm, mainHand).IsSuccess());
	CHECK(f.Holds(mainHand, BindingTwoHanderId));
	CHECK_FALSE(f.At(offHand));
	CHECK_FALSE(f.At(realm));
	CHECK(f.inventory->GetFreeSlotCount() == 0);
	CHECK(f.inventory->GetItemCount(BindingSwordId) == 1);
	CHECK(f.inventory->GetItemCount(ShieldId) == 1);
	f.CountAndVerify();
}

TEST_CASE("Items are taken from own bags, then realm bags, then the bank", "[bag_slots]")
{
	BagSlotFixture f;
	f.PlaceBags();
	const InventorySlot own = Slot(ExtraBag, 0);
	const InventorySlot realm = Slot(RealmBag, 0);

	// The content of a bank bag has lower slot numbers than that of a realm bag, so the order is not that of the numbers
	f.player->Set<uint32>(object_fields::BankBagSlotCount, 1);
	f.GiveAt(BagId, 1, Slot(Main, player_bank_bag_slots::Start));
	const InventorySlot bank = Slot(player_bank_bag_slots::Start, 0);
	f.GiveAt(ClothId, 5, bank);
	f.GiveAt(ClothId, 5, realm);
	f.GiveAt(ClothId, 5, own);

	REQUIRE(f.inventory->RemoveItems(*f.project.items.getById(ClothId), 7) == inventory_change_failure::Okay);
	CHECK_FALSE(f.At(own));
	REQUIRE(f.At(realm));
	CHECK(f.At(realm)->GetStackCount() == 3);
	REQUIRE(f.At(bank));
	CHECK(f.At(bank)->GetStackCount() == 5);
	f.CountAndVerify();
}

TEST_CASE("An item that comes back from a refused mail returns to its realm bag", "[bag_slots]")
{
	BagSlotFixture f;
	f.PlaceBags();
	const InventorySlot realm = Slot(RealmBag, 2);
	const auto& cloth = *f.project.items.getById(ClothId);
	f.GiveAt(ClothId, 5, realm);
	f.Give(SwordId, 22);
	REQUIRE(f.inventory->GetFreeSlotCount() == 0);
	REQUIRE(f.inventory->RemoveItem(realm.GetAbsolute()) == inventory_change_failure::Okay);

	SECTION("Even if the own bags are full")
	{
		CHECK(f.inventory->RestoreItem(cloth, 5, realm.GetAbsolute()) == inventory_change_failure::Okay);
		REQUIRE(f.At(realm));
		CHECK(f.At(realm)->GetStackCount() == 5);
	}

	SECTION("Or goes to the own bags if the slot is taken")
	{
		REQUIRE(f.Swap(Slot(Main, Pack), realm).IsSuccess());
		CHECK(f.inventory->RestoreItem(cloth, 5, realm.GetAbsolute()) == inventory_change_failure::Okay);
		CHECK(f.Holds(realm, SwordId));
		CHECK(f.Holds(Slot(Main, Pack), ClothId));
	}

	SECTION("Or goes to another realm bag slot if the slot is taken and the own bags are full")
	{
		// An own stack has room for a part of it, which must not be filled up on the way
		REQUIRE(f.inventory->RemoveItem(Slot(Main, Pack).GetAbsolute()) == inventory_change_failure::Okay);
		f.Give(ClothId, 18);
		REQUIRE(f.Split(Slot(Main, Pack), realm, 1).IsSuccess());
		REQUIRE(f.inventory->GetFreeSlotCount() == 0);

		CHECK(f.inventory->RestoreItem(cloth, 5, realm.GetAbsolute()) == inventory_change_failure::Okay);
		CHECK(f.At(realm)->GetStackCount() == 1);
		CHECK(f.At(Slot(Main, Pack))->GetStackCount() == 17);
		REQUIRE(f.At(Slot(RealmBag, 0)));
		CHECK(f.At(Slot(RealmBag, 0))->GetStackCount() == 5);
		REQUIRE(f.inventory->RemoveItems(cloth, 18) == inventory_change_failure::Okay);
	}

	SECTION("Or goes to another realm bag slot if its bag is gone")
	{
		f.Unlock(1, 2);
		REQUIRE(f.Swap(Slot(Main, RealmBag), Slot(Main, RealmBag + 1)).IsSuccess());
		CHECK(f.inventory->RestoreItem(cloth, 5, realm.GetAbsolute()) == inventory_change_failure::Okay);
		REQUIRE(f.At(Slot(RealmBag + 1, 0)));
		CHECK(f.At(Slot(RealmBag + 1, 0))->GetStackCount() == 5);
	}

	CHECK(f.CountAndVerify()[ClothId] == 5);
}

TEST_CASE("The price of a bag slot depends on its kind and on how many there are", "[bag_slots]")
{
	CHECK(GetBagSlotPrice(bag_slot_kind::Character, 0) == 5000);
	CHECK(GetBagSlotPrice(bag_slot_kind::Character, 1) == 20000);
	CHECK(GetBagSlotPrice(bag_slot_kind::Character, 2) == 100000);
	CHECK(GetBagSlotPrice(bag_slot_kind::Character, 3) == 250000);
	CHECK(GetBagSlotPrice(bag_slot_kind::Character, 4) == 0);

	CHECK(GetBagSlotPrice(bag_slot_kind::Realm, 0) == 100000);
	CHECK(GetBagSlotPrice(bag_slot_kind::Realm, 1) == 500000);
	CHECK(GetBagSlotPrice(bag_slot_kind::Realm, 2) == 1000000);
	CHECK(GetBagSlotPrice(bag_slot_kind::Realm, 3) == 2000000);
	CHECK(GetBagSlotPrice(bag_slot_kind::Realm, 4) == 0);

	CHECK(GetBagSlotPrice(bag_slot_kind::Count_, 0) == 0);
}

TEST_CASE("Buying a bag slot takes its price and unlocks the next one", "[bag_slots]")
{
	BagSlotFixture f;
	const auto kind = GENERATE(bag_slot_kind::Character, bag_slot_kind::Realm);
	const bool isRealm = kind == bag_slot_kind::Realm;
	const auto other = isRealm ? bag_slot_kind::Character : bag_slot_kind::Realm;
	const uint32 price = isRealm ? 100000 : 5000;
	const InventorySlot slot = Slot(Main, isRealm ? RealmBag : ExtraBag);
	CAPTURE(kind);

	f.Give(BagId, 1);
	f.player->Set<uint32>(object_fields::Money, price + 7);
	REQUIRE(f.Swap(Slot(Main, Pack), slot).GetError() == inventory_change_failure::MustPurchaseThatBagSlot);

	CHECK(f.player->BuyBagSlot(kind, 0) == buy_bag_slot_result::Ok);
	CHECK(f.player->Get<uint32>(object_fields::Money) == 7);
	CHECK(f.player->GetBagSlotCount(kind) == 1);
	CHECK(f.player->GetBagSlotCount(other) == 0);
	CHECK(f.Swap(Slot(Main, Pack), slot).IsSuccess());
}

TEST_CASE("A purchase that is refused changes nothing", "[bag_slots]")
{
	BagSlotFixture f;
	uint32 money = 10000000;
	uint8 characterSlots = 0;

	SECTION("One copper is missing")
	{
		money = 4999;
		f.player->Set<uint32>(object_fields::Money, money);
		CHECK(f.player->BuyBagSlot(bag_slot_kind::Character, 0) == buy_bag_slot_result::NotEnoughMoney);
	}

	SECTION("The same request comes twice")
	{
		f.player->Set<uint32>(object_fields::Money, money);
		CHECK(f.player->BuyBagSlot(bag_slot_kind::Character, 0) == buy_bag_slot_result::Ok);
		CHECK(f.player->BuyBagSlot(bag_slot_kind::Character, 0) == buy_bag_slot_result::OutOfDate);
		money -= 5000;
		characterSlots = 1;
	}

	SECTION("The client expects more slots than there are")
	{
		f.player->Set<uint32>(object_fields::Money, money);
		CHECK(f.player->BuyBagSlot(bag_slot_kind::Character, 1) == buy_bag_slot_result::OutOfDate);
	}

	SECTION("The character is dead")
	{
		f.player->Set<uint32>(object_fields::Money, money);
		f.player->Set<uint32>(object_fields::Health, 0);
		CHECK(f.player->BuyBagSlot(bag_slot_kind::Character, 0) == buy_bag_slot_result::NotNow);
	}

	SECTION("The kind is unknown")
	{
		f.player->Set<uint32>(object_fields::Money, money);
		CHECK(f.player->BuyBagSlot(bag_slot_kind::Count_, 0) != buy_bag_slot_result::Ok);
		CHECK(f.player->BuyBagSlot(static_cast<bag_slot_kind::Type>(255), 0) != buy_bag_slot_result::Ok);
	}

	CHECK(f.player->Get<uint32>(object_fields::Money) == money);
	CHECK(f.player->GetExtraBagSlotCount() == characterSlots);
	CHECK(f.player->GetRealmBagSlotCount() == 0);
}

TEST_CASE("A character that is not in the world buys no bag slot", "[bag_slots]")
{
	BagSlotFixture f;
	GamePlayerS player(f.project, f.timers);
	player.Initialize();
	player.Set<uint32>(object_fields::Health, 1);
	player.Set<uint32>(object_fields::Money, 5000);

	CHECK(player.BuyBagSlot(bag_slot_kind::Character, 0) == buy_bag_slot_result::NotNow);
	CHECK(player.Get<uint32>(object_fields::Money) == 5000);
	CHECK(player.GetExtraBagSlotCount() == 0);
}

TEST_CASE("There are four bag slots of each kind to buy", "[bag_slots]")
{
	BagSlotFixture f;
	const auto kind = GENERATE(bag_slot_kind::Character, bag_slot_kind::Realm);
	CAPTURE(kind);
	f.player->Set<uint32>(object_fields::Money, 4000000);

	for (uint8 count = 0; count < 4; ++count)
	{
		REQUIRE(f.player->BuyBagSlot(kind, count) == buy_bag_slot_result::Ok);
	}
	const uint32 money = f.player->Get<uint32>(object_fields::Money);
	CHECK(money == 4000000 - (kind == bag_slot_kind::Realm ? 3600000 : 375000));

	CHECK(f.player->BuyBagSlot(kind, 4) == buy_bag_slot_result::AllBought);
	CHECK(f.player->Get<uint32>(object_fields::Money) == money);
	CHECK(f.player->GetBagSlotCount(kind) == 4);
}

namespace
{
	struct LootFixture : BagSlotFixture
	{
		LootFixture()
		{
			PlaceBags();
			REQUIRE(player->SetLootToRealmBags(true));
		}

		InventoryChangeFailure Loot(const uint32 id, const uint16 count, std::map<uint16, uint16>* addedBySlot = nullptr) const
		{
			return inventory->AddLoot(*project.items.getById(id), count, addedBySlot);
		}

		/// Puts items into a slot, whatever the rules for it are.
		void Put(const uint32 id, const InventorySlot slot, const uint16 count) const
		{
			AddStored(id, slot, count);
			std::vector<GameObjectS*> objects;
			inventory->ConstructFromRealmData(objects);
			REQUIRE(At(slot));
		}

		uint32 CountAt(const InventorySlot slot) const
		{
			const auto item = At(slot);
			return item ? item->GetStackCount() : 0;
		}

		/// Fills slots of a bag with swords.
		void Block(const uint8 bag, const uint8 first, const uint8 end) const
		{
			for (uint8 slot = first; slot < end; ++slot)
			{
				Put(SwordId, Slot(bag, slot), 1);
			}
		}

		/// Leaves no room in the backpack and in the bag of the character.
		void FillOwnBags() const
		{
			Block(Main, Pack, player_inventory_pack_slots::End);
			Block(ExtraBag, 0, 6);
		}
	};
}

TEST_CASE("Loot goes into realm bags only if the player chose that", "[bag_slots][realm_loot]")
{
	BagSlotFixture f;
	const auto& cloth = *f.project.items.getById(ClothId);

	CHECK_FALSE(f.player->IsLootToRealmBags());
	CHECK_FALSE(f.player->SetLootToRealmBags(true));
	CHECK_FALSE(f.player->IsLootToRealmBags());

	f.PlaceBags();
	REQUIRE(f.inventory->AddLoot(cloth, 3) == inventory_change_failure::Okay);
	CHECK(f.Holds(Slot(Main, Pack), ClothId));

	REQUIRE(f.player->SetLootToRealmBags(true));
	REQUIRE(f.inventory->AddLoot(cloth, 3) == inventory_change_failure::Okay);
	CHECK(f.Holds(Slot(RealmBag, 0), ClothId));

	REQUIRE(f.player->SetLootToRealmBags(false));
	REQUIRE(f.inventory->AddLoot(cloth, 3) == inventory_change_failure::Okay);
	CHECK(f.At(Slot(Main, Pack))->GetStackCount() == 6);
	CHECK(f.CountAndVerify()[ClothId] == 9);
}

TEST_CASE("Only loot goes into realm bags by itself", "[bag_slots][realm_loot]")
{
	LootFixture f;
	f.Put(ClothId, Slot(RealmBag, 0), 5);

	f.Give(ClothId, 3);
	CHECK(f.CountAt(Slot(RealmBag, 0)) == 5);
	CHECK(f.CountAt(Slot(Main, Pack)) == 3);
}

TEST_CASE("Loot that must not be shared stays with the character", "[bag_slots][realm_loot]")
{
	LootFixture f;
	constexpr uint32 Id = 950;
	auto* entry = f.AddItem(Id, 20, inventory_type::NonEquip, 7);

	SECTION("Bound when picked up")
	{
		entry->set_bonding(item_binding::BindWhenPickedUp);
	}

	SECTION("Quest item")
	{
		entry->set_itemclass(QuestItemClass);
	}

	SECTION("Conjured")
	{
		entry->set_flags(item_flags::Conjured);
	}

	REQUIRE(f.Loot(Id, 2) == inventory_change_failure::Okay);
	CHECK(f.Holds(Slot(Main, Pack), Id));
	CHECK_FALSE(f.At(Slot(RealmBag, 0)));
}

TEST_CASE("Every other item is looted into realm bags", "[bag_slots][realm_loot]")
{
	LootFixture f;
	const uint32 id = GENERATE(ClothId, SwordId, BagId, PotionId, BindingSwordId);
	CAPTURE(id);

	REQUIRE(f.Loot(id, 1) == inventory_change_failure::Okay);
	CHECK(f.Holds(Slot(RealmBag, 0), id));
	CHECK_FALSE(f.IsBound(Slot(RealmBag, 0)));
}

TEST_CASE("Loot fills stacks and free slots of the realm bags before the own bags", "[bag_slots][realm_loot]")
{
	LootFixture f;
	f.Put(ClothId, Slot(Main, Pack), 10);
	f.Block(RealmBag, 0, 1);
	f.Block(RealmBag, 3, 6);
	f.Put(ClothId, Slot(RealmBag, 2), 15);

	// 5 onto the stack, 20 into the free slot before it, 10 onto the own stack, 2 into a new one.
	std::map<uint16, uint16> added;
	REQUIRE(f.Loot(ClothId, 37, &added) == inventory_change_failure::Okay);
	CHECK(added == std::map<uint16, uint16>{
		{ Slot(RealmBag, 2).GetAbsolute(), 5 },
		{ Slot(RealmBag, 1).GetAbsolute(), 20 },
		{ Slot(Main, Pack).GetAbsolute(), 10 },
		{ Slot(Main, Pack + 1).GetAbsolute(), 2 } });
	CHECK(f.CountAndVerify()[ClothId] == 62);
}

TEST_CASE("Loot stays where it is if realm bags and own bags together have no room", "[bag_slots][realm_loot]")
{
	LootFixture f;
	f.FillOwnBags();
	f.Block(RealmBag, 1, 6);

	CHECK(f.Loot(ClothId, 21) == inventory_change_failure::InventoryFull);
	CHECK(f.CountAndVerify()[ClothId] == 0);

	// The realm bags alone are enough, even if the own bags are full.
	CHECK(f.Loot(ClothId, 20) == inventory_change_failure::Okay);
	CHECK(f.CountAt(Slot(RealmBag, 0)) == 20);
	CHECK(f.Loot(ClothId, 1) == inventory_change_failure::InventoryFull);
	CHECK(f.CountAndVerify()[ClothId] == 20);
}

TEST_CASE("Loot goes into the own bags if there is no bag in the realm slot", "[bag_slots][realm_loot]")
{
	BagSlotFixture f;
	f.Unlock(0, 1);
	REQUIRE(f.player->SetLootToRealmBags(true));

	REQUIRE(f.inventory->AddLoot(*f.project.items.getById(ClothId), 4) == inventory_change_failure::Okay);
	CHECK(f.Holds(Slot(Main, Pack), ClothId));
}

TEST_CASE("The carry limit counts loot in realm bags", "[bag_slots][realm_loot]")
{
	LootFixture f;
	constexpr uint32 Id = 951;
	f.AddItem(Id, 20, inventory_type::NonEquip, 7)->set_maxcount(3);

	REQUIRE(f.Loot(Id, 2) == inventory_change_failure::Okay);
	CHECK(f.Loot(Id, 2) == inventory_change_failure::CantCarryMoreOfThis);
	CHECK(f.Loot(Id, 1) == inventory_change_failure::Okay);
	CHECK(f.CountAt(Slot(RealmBag, 0)) == 3);
}
