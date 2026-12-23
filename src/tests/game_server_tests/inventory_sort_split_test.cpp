// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Sorting the inventory and splitting stacks. The slots and counts come from the client, so most of
// this checks that no request can create items, lose items or reach slots it must not reach.

#include "catch.hpp"

#include "persistent_pet_fixture.h"

#include "game/inventory_fields.h"
#include "game_server/inventory.h"
#include "game_server/inventory_command_factory.h"
#include "game_server/inventory_types.h"
#include "game_server/objects/game_bag_s.h"
#include "game_server/objects/game_item_s.h"

#include <map>
#include <random>
#include <set>

using namespace mmo;

namespace
{
	constexpr uint32 ClothId = 900;
	constexpr uint32 SwordId = 901;
	constexpr uint32 BagId = 902;
	constexpr uint32 QuiverId = 903;
	constexpr uint32 PotionId = 904;
	constexpr uint32 TwoHanderId = 905;

	constexpr uint8 Main = player_inventory_slots::Bag_0;
	constexpr uint8 Pack = player_inventory_pack_slots::Start;
	constexpr uint8 FirstBagBar = player_inventory_slots::Start;

	InventorySlot Slot(const uint8 bag, const uint8 slot)
	{
		return InventorySlot::FromRelative(bag, slot);
	}

	struct SortSplitFixture : pet_tests::PersistentPetFixture
	{
		std::shared_ptr<GamePlayerS> player;
		Inventory* inventory = nullptr;

		SortSplitFixture()
		{
			AddItem(ClothId, 20, inventory_type::NonEquip, 7);
			AddItem(SwordId, 1, inventory_type::MainHandWeapon, 2);
			AddItem(BagId, 1, inventory_type::Bag, 1)->set_containerslots(6);
			AddItem(QuiverId, 1, inventory_type::Quiver, 1)->set_containerslots(6);
			AddItem(PotionId, 5, inventory_type::NonEquip, 0);
			AddItem(TwoHanderId, 1, inventory_type::TwoHandedWeapon, 2);

			player = SpawnPlayer();
			inventory = &player->GetInventory();
		}

		proto::ItemEntry* AddItem(const uint32 id, const uint32 maxStack, const uint32 inventoryType, const uint32 itemClass)
		{
			auto* entry = project.items.add(id);
			entry->set_name("Item " + std::to_string(id));
			entry->set_maxstack(maxStack);
			entry->set_inventorytype(inventoryType);
			entry->set_itemclass(itemClass);
			entry->set_sellprice(10);
			return entry;
		}

		void Give(const uint32 id, const uint16 count)
		{
			REQUIRE(inventory->CreateItems(*project.items.getById(id), count) == inventory_change_failure::Okay);
		}

		std::shared_ptr<GameItemS> At(const InventorySlot slot) const
		{
			return inventory->GetItemAtSlot(slot.GetAbsolute());
		}

		InventoryResult<void> Swap(const InventorySlot from, const InventorySlot to) const
		{
			return inventory->GetCommandFactory().CreateSwapItems(from, to)->Execute();
		}

		InventoryResult<void> Split(const InventorySlot from, const InventorySlot to, const uint16 count) const
		{
			return inventory->GetCommandFactory().CreateSplitStack(from, to, count)->Execute();
		}

		InventoryResult<void> Sort() const
		{
			return inventory->GetCommandFactory().CreateSortInventory()->Execute();
		}

		/// Every slot a player can own items in, buyback excluded.
		static std::vector<InventorySlot> OwnedSlots()
		{
			std::vector<InventorySlot> slots;
			for (uint32 absolute = 0; absolute <= 0xFFFF; ++absolute)
			{
				const InventorySlot slot = InventorySlot::FromAbsolute(static_cast<uint16>(absolute));
				if (slot.IsMovable())
				{
					slots.push_back(slot);
				}
			}
			return slots;
		}

		/// Counts what really lies in the slots and checks all bookkeeping against it.
		std::map<uint32, uint32> CountAndVerify() const
		{
			static const std::vector<InventorySlot> slots = OwnedSlots();

			std::map<uint32, uint32> counts;
			std::set<uint64> guids;
			for (const InventorySlot slot : slots)
			{
				const auto item = At(slot);
				const uint64 guid = item ? item->GetGuid() : 0;

				// What the client is told must match what the server has. A slot outside of any bag holds nothing.
				uint64 shownGuid = 0;
				if (slot.GetBag() == Main)
				{
					shownGuid = player->Get<uint64>(GetInventorySlotField(slot.GetSlot()));
				}
				else if (const auto bag = inventory->GetBagAtSlot(Slot(Main, slot.GetBag()).GetAbsolute()); bag && slot.GetSlot() < bag->GetSlotCount())
				{
					shownGuid = bag->Get<uint64>(object_fields::Slot_1 + slot.GetSlot() * 2);
				}

				// The random tests get here millions of times. In Debug the macros of Catch took most of their minutes,
				// so they only run for a slot that is wrong or holds an item.
				if (shownGuid != guid)
				{
					CAPTURE(slot.GetAbsolute());
					REQUIRE(shownGuid == guid);
				}

				if (!item)
				{
					continue;
				}

				CAPTURE(slot.GetAbsolute());
				REQUIRE(guids.insert(guid).second);
				REQUIRE(item->GetStackCount() >= 1);
				REQUIRE(item->GetStackCount() <= item->GetEntry().maxstack());
				counts[item->GetEntry().id()] += item->GetStackCount();
			}

			for (const uint32 id : { ClothId, SwordId, BagId, QuiverId, PotionId, TwoHanderId })
			{
				REQUIRE(inventory->GetItemCount(id) == counts[id]);
			}
			return counts;
		}
	};
}

TEST_CASE("Splitting a stack moves part of it to an empty slot", "[inventory_split]")
{
	SortSplitFixture f;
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
	SortSplitFixture f;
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
	SortSplitFixture f;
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
	SortSplitFixture f;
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
	SortSplitFixture f;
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
	SortSplitFixture f;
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
	SortSplitFixture f;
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
	SortSplitFixture f;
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
	SortSplitFixture f;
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

TEST_CASE("Dead players can neither sort nor split", "[inventory_sort]")
{
	SortSplitFixture f;
	f.Give(ClothId, 10);
	f.player->Kill(nullptr);

	CHECK(f.Sort().IsFailure());
	CHECK(f.Split(Slot(Main, Pack), Slot(Main, Pack + 1), 4).IsFailure());
	CHECK(f.CountAndVerify()[ClothId] == 10);
}

TEST_CASE("The free slot count stays right when items move through equipment and bank", "[inventory_split]")
{
	SortSplitFixture f;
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
	SortSplitFixture f;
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

		SortSplitFixture f;
		f.player->Set<uint32>(object_fields::BankBagSlotCount, 3);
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
			switch (roll(8))
			{
			case 0: return Slot(static_cast<uint8>(FirstBagBar + roll(4)), static_cast<uint8>(roll(8)));
			case 1: return Slot(static_cast<uint8>(player_bank_bag_slots::Start + roll(3)), static_cast<uint8>(roll(8)));
			case 2: return Slot(Main, static_cast<uint8>(roll(90)));
			case 3: return Slot(static_cast<uint8>(roll(256)), static_cast<uint8>(roll(256)));
			case 4: return Slot(Main, static_cast<uint8>(FirstBagBar + roll(4)));
			default: return Slot(Main, static_cast<uint8>(Pack + roll(16)));
			}
		};

		uint32 succeeded = 0;
		for (uint32 step = 0; step < 2500; ++step)
		{
			CAPTURE(step);
			const InventorySlot from = randomSlot();
			const InventorySlot to = randomSlot();
			const uint32 action = roll(20);
			CAPTURE(from.GetAbsolute(), to.GetAbsolute(), action);
			const auto result = action == 0 ? f.Sort() : (action < 9 ? f.Split(from, to, static_cast<uint16>(roll(12))) : f.Swap(from, to));
			succeeded += result.IsSuccess() ? 1 : 0;

			// CountAndVerify adds entries with a count of 0, which there are none of here.
			REQUIRE(f.CountAndVerify() == expected);
		}

		// Guards against a test that only ever gets refused.
		CHECK(succeeded > 100);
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
