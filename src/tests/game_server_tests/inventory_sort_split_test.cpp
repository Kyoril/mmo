// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Sorting the inventory and splitting stacks. The slots and counts come from the client, so most of
// this checks that no request can create items, lose items or reach slots it must not reach.

#include "catch.hpp"

#include "bag_fixture.h"

#include <random>

using namespace mmo;
using namespace mmo::bag_tests;

TEST_CASE("Splitting a stack moves part of it to an empty slot", "[inventory_split]")
{
	BagFixture f;
	f.Give(ClothId, 10);
	f.At(Slot(Main, Pack))->AddFlag<uint32>(object_fields::ItemFlags, item_flags::Bound);

	REQUIRE(f.Split(Slot(Main, Pack), Slot(Main, Pack + 5), 4).IsSuccess());

	CHECK(f.At(Slot(Main, Pack))->GetStackCount() == 6);
	REQUIRE(f.At(Slot(Main, Pack + 5)));
	CHECK(f.At(Slot(Main, Pack + 5))->GetStackCount() == 4);
	CHECK((f.At(Slot(Main, Pack + 5))->Get<uint32>(object_fields::ItemFlags) & item_flags::Bound) != 0);
	CHECK(f.CountAndVerify()[ClothId] == 10);
}

TEST_CASE("A split with an invalid count or slot changes nothing", "[inventory_split]")
{
	BagFixture f;
	f.Give(ClothId, 10);
	f.Give(SwordId, 1);
	f.Give(BagId, 1);
	REQUIRE(f.Swap(Slot(Main, Pack + 2), Slot(Main, FirstBagBar)).IsSuccess());

	const InventorySlot cloth = Slot(Main, Pack);

	// Nothing, everything and more than there is. A count of 0 must not turn into a swap.
	CHECK(f.Split(cloth, Slot(Main, Pack + 5), 0).IsFailure());
	CHECK(f.Split(cloth, Slot(Main, Pack + 5), 10).IsFailure());
	CHECK(f.Split(cloth, Slot(Main, Pack + 5), 255).IsFailure());

	// Occupied slots, the same slot, and slots a loose item does not belong into.
	CHECK(f.Split(cloth, Slot(Main, Pack + 1), 4).IsFailure());
	CHECK(f.Split(cloth, cloth, 4).IsFailure());
	CHECK(f.Split(cloth, Slot(Main, player_equipment_slots::Mainhand), 4).IsFailure());
	CHECK(f.Split(cloth, Slot(Main, FirstBagBar + 1), 4).IsFailure());
	CHECK(f.Split(cloth, Slot(Main, player_bank_bag_slots::Start), 4).IsFailure());

	// Past the end of a bag, in a bag that is not there, buyback and slots that do not exist.
	CHECK(f.Split(cloth, Slot(FirstBagBar, 6), 4).IsFailure());
	CHECK(f.Split(cloth, Slot(FirstBagBar + 1, 0), 4).IsFailure());
	CHECK(f.Split(cloth, InventorySlot::FromAbsolute(player_buy_back_slots::Start), 4).IsFailure());
	CHECK(f.Split(cloth, Slot(Main, 200), 4).IsFailure());
	CHECK(f.Split(Slot(Main, Pack + 9), Slot(Main, Pack + 5), 1).IsFailure());

	CHECK(f.At(cloth)->GetStackCount() == 10);
	CHECK(f.CountAndVerify()[ClothId] == 10);
}

TEST_CASE("A stack can be split into bags and bank bags", "[inventory_split]")
{
	BagFixture f;
	f.player->Set<uint32>(object_fields::BankBagSlotCount, 7);
	f.Give(ClothId, 10);
	f.Give(BagId, 2);
	REQUIRE(f.Swap(Slot(Main, Pack + 1), Slot(Main, FirstBagBar)).IsSuccess());
	REQUIRE(f.Swap(Slot(Main, Pack + 2), Slot(Main, player_bank_bag_slots::Start)).IsSuccess());

	REQUIRE(f.Split(Slot(Main, Pack), Slot(FirstBagBar, 5), 3).IsSuccess());
	REQUIRE(f.Split(Slot(Main, Pack), Slot(player_bank_bag_slots::Start, 2), 2).IsSuccess());

	const auto bankBag = f.At(Slot(Main, player_bank_bag_slots::Start));
	CHECK(f.At(Slot(player_bank_bag_slots::Start, 2))->Get<uint64>(object_fields::Contained) == bankBag->GetGuid());
	CHECK(f.CountAndVerify()[ClothId] == 10);
}

TEST_CASE("A sold item cannot be moved out of its buyback slot", "[inventory_split]")
{
	BagFixture f;
	f.Give(ClothId, 10);
	REQUIRE(f.inventory->RemoveItem(Slot(Main, Pack).GetAbsolute(), 0, true) == inventory_change_failure::Okay);
	const InventorySlot sold = InventorySlot::FromAbsolute(player_buy_back_slots::Start);
	REQUIRE(f.At(sold));

	CHECK(f.Swap(sold, Slot(Main, Pack)).IsFailure());
	CHECK(f.Split(sold, Slot(Main, Pack), 5).IsFailure());
	CHECK(f.Sort().IsSuccess());

	CHECK(f.At(sold)->GetStackCount() == 10);
	CHECK(f.CountAndVerify()[ClothId] == 0);
}

TEST_CASE("Merging stacks keeps the total and the bound flag", "[inventory_split]")
{
	BagFixture f;
	f.Give(ClothId, 10);
	REQUIRE(f.Split(Slot(Main, Pack), Slot(Main, Pack + 1), 4).IsSuccess());
	f.At(Slot(Main, Pack + 1))->AddFlag<uint32>(object_fields::ItemFlags, item_flags::Bound);

	REQUIRE(f.Swap(Slot(Main, Pack + 1), Slot(Main, Pack)).IsSuccess());

	CHECK(f.At(Slot(Main, Pack))->GetStackCount() == 10);
	CHECK((f.At(Slot(Main, Pack))->Get<uint32>(object_fields::ItemFlags) & item_flags::Bound) != 0);
	CHECK_FALSE(f.At(Slot(Main, Pack + 1)));
	CHECK(f.CountAndVerify()[ClothId] == 10);
}

TEST_CASE("Sorting stacks up items and closes the gaps", "[inventory_sort]")
{
	BagFixture f;
	f.Give(ClothId, 12);
	f.Give(SwordId, 1);
	f.Give(PotionId, 3);
	f.Give(BagId, 1);
	REQUIRE(f.Swap(Slot(Main, Pack + 3), Slot(Main, FirstBagBar)).IsSuccess());
	REQUIRE(f.Split(Slot(Main, Pack), Slot(FirstBagBar, 3), 5).IsSuccess());
	REQUIRE(f.Split(Slot(Main, Pack), Slot(Main, Pack + 12), 2).IsSuccess());

	std::vector<uint64> destroyed;
	scoped_connection destroyedConnection{ f.inventory->itemInstanceDestroyed.connect([&destroyed](const std::shared_ptr<GameItemS>& item, uint16)
	{
		destroyed.push_back(item->GetGuid());
	}) };

	REQUIRE(f.Sort().IsSuccess());

	// Ordered by item class: potion (0), sword (2), cloth (7).
	REQUIRE(f.At(Slot(Main, Pack)));
	CHECK(f.At(Slot(Main, Pack))->GetEntry().id() == PotionId);
	CHECK(f.At(Slot(Main, Pack + 1))->GetEntry().id() == SwordId);
	CHECK(f.At(Slot(Main, Pack + 2))->GetEntry().id() == ClothId);
	CHECK(f.At(Slot(Main, Pack + 2))->GetStackCount() == 12);
	CHECK_FALSE(f.At(Slot(Main, Pack + 3)));
	CHECK(destroyed.size() == 2);

	auto counts = f.CountAndVerify();
	CHECK(counts[ClothId] == 12);
	CHECK(counts[SwordId] == 1);
	CHECK(counts[PotionId] == 3);
	CHECK(counts[BagId] == 1);

	// A second sort has nothing left to do.
	destroyed.clear();
	const auto first = f.At(Slot(Main, Pack));
	REQUIRE(f.Sort().IsSuccess());
	CHECK(f.At(Slot(Main, Pack)) == first);
	CHECK(destroyed.empty());
}

TEST_CASE("Sorting does not mix bound and unbound stacks", "[inventory_sort]")
{
	BagFixture f;
	f.Give(ClothId, 10);
	REQUIRE(f.Split(Slot(Main, Pack), Slot(Main, Pack + 7), 4).IsSuccess());
	f.At(Slot(Main, Pack + 7))->AddFlag<uint32>(object_fields::ItemFlags, item_flags::Bound);

	REQUIRE(f.Sort().IsSuccess());

	uint32 bound = 0;
	uint32 unbound = 0;
	for (uint8 slot = Pack; slot < player_inventory_pack_slots::End; ++slot)
	{
		if (const auto item = f.At(Slot(Main, slot)))
		{
			const bool isBound = (item->Get<uint32>(object_fields::ItemFlags) & item_flags::Bound) != 0;
			(isBound ? bound : unbound) += item->GetStackCount();
		}
	}
	CHECK(bound == 4);
	CHECK(unbound == 6);
	f.CountAndVerify();
}

TEST_CASE("Sorting leaves equipment, bank and quivers alone", "[inventory_sort]")
{
	BagFixture f;
	f.Give(ClothId, 10);
	f.Give(QuiverId, 1);
	REQUIRE(f.Swap(Slot(Main, Pack + 1), Slot(Main, FirstBagBar)).IsSuccess());
	REQUIRE(f.Split(Slot(Main, Pack), Slot(Main, player_bank_item_slots::Start + 3), 4).IsSuccess());

	REQUIRE(f.Sort().IsSuccess());

	CHECK(f.At(Slot(Main, player_bank_item_slots::Start + 3))->GetStackCount() == 4);
	CHECK(f.At(Slot(Main, FirstBagBar))->GetEntry().id() == QuiverId);
	for (uint8 slot = 0; slot < 6; ++slot)
	{
		CHECK_FALSE(f.At(Slot(FirstBagBar, slot)));
	}
	CHECK(f.CountAndVerify()[ClothId] == 10);
}

TEST_CASE("A full inventory can be sorted", "[inventory_sort]")
{
	BagFixture f;
	const uint16 slots = player_inventory_pack_slots::End - player_inventory_pack_slots::Start;
	f.Give(SwordId, slots / 2);
	f.Give(ClothId, (slots - slots / 2) * 20);
	REQUIRE(f.inventory->GetFreeSlotCount() == 0);
	REQUIRE(f.Swap(Slot(Main, Pack), Slot(Main, player_inventory_pack_slots::End - 1)).IsSuccess());

	REQUIRE(f.Sort().IsSuccess());

	CHECK(f.At(Slot(Main, Pack))->GetEntry().id() == SwordId);
	CHECK(f.inventory->GetFreeSlotCount() == 0);
	CHECK(f.CountAndVerify()[ClothId] == (slots - slots / 2) * 20);
}

TEST_CASE("Sorting keeps own bags and realm bags apart", "[inventory_sort]")
{
	BagFixture f;
	f.player->Set<uint32>(object_fields::RealmBagSlotCount, 1);
	const uint8 realmBag = player_realm_bag_slots::Start;
	f.Give(ClothId, 12);
	f.Give(SwordId, 1);
	f.Give(BagId, 1);
	REQUIRE(f.Swap(Slot(Main, Pack + 2), Slot(Main, realmBag)).IsSuccess());
	REQUIRE(f.Split(Slot(Main, Pack), Slot(realmBag, 3), 5).IsSuccess());
	REQUIRE(f.Swap(Slot(Main, Pack + 1), Slot(realmBag, 5)).IsSuccess());

	REQUIRE(f.Sort().IsSuccess());

	// Ordered by item class within the realm bags: sword (2), cloth (7). The two cloth stacks would fit into one.
	REQUIRE(f.At(Slot(realmBag, 0)));
	CHECK(f.At(Slot(realmBag, 0))->GetEntry().id() == SwordId);
	REQUIRE(f.At(Slot(realmBag, 1)));
	CHECK(f.At(Slot(realmBag, 1))->GetEntry().id() == ClothId);
	CHECK(f.At(Slot(realmBag, 1))->GetStackCount() == 5);
	CHECK_FALSE(f.At(Slot(realmBag, 2)));

	REQUIRE(f.At(Slot(Main, Pack)));
	CHECK(f.At(Slot(Main, Pack))->GetEntry().id() == ClothId);
	CHECK(f.At(Slot(Main, Pack))->GetStackCount() == 7);
	CHECK_FALSE(f.At(Slot(Main, Pack + 1)));
	f.CountAndVerify();
}

TEST_CASE("Sorting realm bags works with an empty backpack", "[inventory_sort]")
{
	BagFixture f;
	f.player->Set<uint32>(object_fields::RealmBagSlotCount, 1);
	const uint8 realmBag = player_realm_bag_slots::Start;
	f.Give(BagId, 1);
	REQUIRE(f.Swap(Slot(Main, Pack), Slot(Main, realmBag)).IsSuccess());
	f.Give(ClothId, 8);
	REQUIRE(f.Swap(Slot(Main, Pack), Slot(realmBag, 4)).IsSuccess());
	REQUIRE(f.Split(Slot(realmBag, 4), Slot(realmBag, 2), 3).IsSuccess());

	REQUIRE(f.Sort().IsSuccess());

	REQUIRE(f.At(Slot(realmBag, 0)));
	CHECK(f.At(Slot(realmBag, 0))->GetStackCount() == 8);
	CHECK_FALSE(f.At(Slot(realmBag, 2)));
	CHECK_FALSE(f.At(Slot(realmBag, 4)));
	CHECK_FALSE(f.At(Slot(Main, Pack)));
	CHECK(f.CountAndVerify()[ClothId] == 8);
}

TEST_CASE("Dead players can neither sort nor split", "[inventory_sort]")
{
	BagFixture f;
	f.Give(ClothId, 10);
	f.player->Kill(nullptr);

	CHECK(f.Sort().IsFailure());
	CHECK(f.Split(Slot(Main, Pack), Slot(Main, Pack + 1), 4).IsFailure());
	CHECK(f.CountAndVerify()[ClothId] == 10);
}

TEST_CASE("The free slot count stays right when items move through equipment and bank", "[inventory_split]")
{
	BagFixture f;
	const uint16 empty = f.inventory->GetFreeSlotCount();
	f.Give(ClothId, 10);
	REQUIRE(f.inventory->GetFreeSlotCount() == empty - 1);

	REQUIRE(f.Split(Slot(Main, Pack), Slot(Main, player_bank_item_slots::Start), 5).IsSuccess());
	CHECK(f.inventory->GetFreeSlotCount() == empty - 1);

	// Used to count up although no carried slot became free.
	REQUIRE(f.inventory->RemoveItem(Slot(Main, player_bank_item_slots::Start).GetAbsolute()) == inventory_change_failure::Okay);
	CHECK(f.inventory->GetFreeSlotCount() == empty - 1);
}

TEST_CASE("Split and sorted items survive saving and loading", "[inventory_sort][inventory_split]")
{
	BagFixture f;
	f.player->Set<uint32>(object_fields::BankBagSlotCount, 7);
	f.Give(ClothId, 15);
	f.Give(BagId, 2);
	const InventorySlot bankBag = Slot(Main, player_bank_bag_slots::Start);
	REQUIRE(f.Swap(Slot(Main, Pack + 1), Slot(Main, FirstBagBar)).IsSuccess());
	REQUIRE(f.Swap(Slot(Main, Pack + 2), bankBag).IsSuccess());
	REQUIRE(f.Split(Slot(Main, Pack), Slot(FirstBagBar, 2), 4).IsSuccess());
	REQUIRE(f.Split(Slot(Main, Pack), Slot(player_bank_bag_slots::Start, 2), 3).IsSuccess());
	REQUIRE(f.Sort().IsSuccess());
	const auto expected = f.CountAndVerify();

	std::vector<char> buffer;
	io::VectorSink sink{ buffer };
	io::Writer writer{ sink };
	writer << *f.inventory;

	f.player = f.SpawnPlayer();
	f.player->Set<uint32>(object_fields::BankBagSlotCount, 7);
	f.inventory = &f.player->GetInventory();
	io::MemorySource source{ buffer };
	io::Reader reader{ source };
	reader >> *f.inventory;
	std::vector<GameObjectS*> objects;
	f.inventory->ConstructFromRealmData(objects);

	CHECK(f.CountAndVerify() == expected);

	// The bag must know what is in it after loading, or it could be moved away from its content.
	REQUIRE(f.At(Slot(player_bank_bag_slots::Start, 2)));
	CHECK(f.Swap(bankBag, Slot(Main, Pack + 8)).IsFailure());
	CHECK(f.CountAndVerify() == expected);
}

namespace
{
	/// Fires random sort, split and swap requests at an inventory and checks after each that no item was created or lost.
	void CheckRandomInventoryRequests(const uint32 seed)
	{
		CAPTURE(seed);

		BagFixture f;
		f.player->Set<uint32>(object_fields::BankBagSlotCount, 3);
		f.player->Set<uint32>(object_fields::ExtraBagSlotCount, 2);
		f.player->Set<uint32>(object_fields::RealmBagSlotCount, 2);
		f.Give(ClothId, 47);
		f.Give(PotionId, 13);
		f.Give(SwordId, 2);
		f.Give(TwoHanderId, 1);
		f.Give(BagId, 3);
		f.Give(QuiverId, 1);
		const auto expected = f.CountAndVerify();

		std::mt19937 random(seed);
		const auto roll = [&random](const uint32 count) { return static_cast<uint32>(random() % count); };

		const auto randomSlot = [&]() -> InventorySlot
		{
			switch (roll(10))
			{
			case 0: return Slot(CarriedBagSlots[roll(8)], static_cast<uint8>(roll(8)));
			case 1: return Slot(static_cast<uint8>(player_bank_bag_slots::Start + roll(3)), static_cast<uint8>(roll(8)));
			case 2: return Slot(Main, static_cast<uint8>(roll(100)));
			case 3: return Slot(static_cast<uint8>(roll(256)), static_cast<uint8>(roll(256)));
			case 4: return Slot(Main, CarriedBagSlots[roll(8)]);
			case 5: return Slot(Main, static_cast<uint8>(player_realm_bag_slots::Start + roll(4)));
			case 6: return Slot(static_cast<uint8>(player_realm_bag_slots::Start + roll(4)), static_cast<uint8>(roll(8)));
			default: return Slot(Main, static_cast<uint8>(Pack + roll(16)));
			}
		};

		// What lies in the realm bags, per item.
		const auto countRealmBags = [&f]()
		{
			std::map<uint32, uint32> counts;
			for (uint8 bag = player_realm_bag_slots::Start; bag < player_realm_bag_slots::End; ++bag)
			{
				for (uint8 slot = 0; slot < BagFixture::CheckedSlotsPerBag; ++slot)
				{
					if (const auto item = f.At(Slot(bag, slot)))
					{
						counts[item->GetEntry().id()] += item->GetStackCount();
					}
				}
			}
			return counts;
		};

		uint32 succeeded = 0;
		uint32 sortedWithRealmItems = 0;
		for (uint32 step = 0; step < 2500; ++step)
		{
			CAPTURE(step);
			const InventorySlot from = randomSlot();
			const InventorySlot to = randomSlot();
			const uint32 action = roll(20);
			CAPTURE(from.GetAbsolute(), to.GetAbsolute(), action);
			const auto realmBefore = action == 0 ? countRealmBags() : std::map<uint32, uint32>{};
			const auto result = action == 0 ? f.Sort() : (action < 9 ? f.Split(from, to, static_cast<uint16>(roll(12))) : f.Swap(from, to));
			succeeded += result.IsSuccess() ? 1 : 0;

			// CountAndVerify adds entries with a count of 0, which there are none of here.
			REQUIRE(f.CountAndVerify() == expected);

			// Sorting takes nothing out of the realm bags and puts nothing into them. The total stays the same, so
			// this covers the other bags too.
			if (action == 0)
			{
				REQUIRE(countRealmBags() == realmBefore);
				sortedWithRealmItems += realmBefore.empty() ? 0 : 1;
			}
		}

		// Guards against a test that only ever gets refused.
		CHECK(succeeded > 100);
		CHECK(sortedWithRealmItems > 0);
	}
}

// One test case per seed, so the seeds can run in parallel processes: together they take minutes in Debug.
TEST_CASE("Random inventory requests never create or lose items (seed 1)", "[inventory_sort][inventory_split]")
{
	CheckRandomInventoryRequests(1);
}

TEST_CASE("Random inventory requests never create or lose items (seed 2)", "[inventory_sort][inventory_split]")
{
	CheckRandomInventoryRequests(2);
}

TEST_CASE("Random inventory requests never create or lose items (seed 3)", "[inventory_sort][inventory_split]")
{
	CheckRandomInventoryRequests(3);
}

TEST_CASE("Random inventory requests never create or lose items (seed 4)", "[inventory_sort][inventory_split]")
{
	CheckRandomInventoryRequests(4);
}

TEST_CASE("Random inventory requests never create or lose items (seed 5)", "[inventory_sort][inventory_split]")
{
	CheckRandomInventoryRequests(5);
}

TEST_CASE("Random inventory requests never create or lose items (seed 6)", "[inventory_sort][inventory_split]")
{
	CheckRandomInventoryRequests(6);
}
