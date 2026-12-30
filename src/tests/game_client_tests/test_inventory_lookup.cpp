// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Which item lies in an inventory slot, read from the replicated fields of the player and the bags, and
// where an item is found first.

#include "catch.hpp"

#include "game/field_map.h"
#include "game/inventory_fields.h"
#include "game_client/inventory_lookup.h"

#include <map>
#include <memory>

using namespace mmo;

namespace
{
	/// Stands in for the client objects, which need a scene: only the replicated fields matter here.
	class FieldObject
	{
	public:
		explicit FieldObject(const size_t fieldCount)
		{
			m_fields.Initialize(fieldCount);
		}

		template <class T>
		T Get(const uint32 field) const
		{
			return m_fields.GetFieldValue<T>(static_cast<uint16>(field));
		}

		void SetGuid(const uint32 field, const uint64 guid)
		{
			m_fields.SetFieldValue<uint64>(static_cast<uint16>(field), guid);
		}

		void SetNumSlots(const uint32 count)
		{
			m_fields.SetFieldValue<uint32>(object_fields::NumSlots, count);
		}

	private:
		FieldMap<uint32> m_fields;
	};

	constexpr uint8 Main = player_inventory_slots::Bag_0;

	constexpr uint16 Slot(const uint8 bag, const uint8 slot)
	{
		return static_cast<uint16>((bag << 8) | slot);
	}

	void PutIntoBag(FieldObject& bag, const uint8 slot, const uint64 guid)
	{
		bag.SetGuid(object_fields::Slot_1 + slot * 2, guid);
	}

	struct Fixture
	{
		FieldObject player{ object_fields::PlayerFieldCount };
		std::map<uint64, std::shared_ptr<FieldObject>> bags;

		void Put(const uint8 subslot, const uint64 guid)
		{
			player.SetGuid(GetInventorySlotField(subslot), guid);
		}

		/// Puts a bag into a slot of the main bag.
		FieldObject& PutBag(const uint8 subslot, const uint64 guid, const uint32 numSlots)
		{
			Put(subslot, guid);

			const auto bag = std::make_shared<FieldObject>(object_fields::BagFieldCount);
			bag->SetNumSlots(numSlots);
			bags[guid] = bag;
			return *bag;
		}

		auto FindBag() const
		{
			return [this](const uint64 guid) -> std::shared_ptr<FieldObject>
			{
				const auto it = bags.find(guid);
				return it != bags.end() ? it->second : nullptr;
			};
		}

		uint64 At(const uint16 slot) const
		{
			return GetItemGuidAtSlot(player, slot, FindBag());
		}

		std::optional<uint16> Find(const uint64 guid) const
		{
			return FindCarriedItem(player, FindBag(), [guid](const uint64 candidate) { return candidate == guid; });
		}
	};
}

TEST_CASE("Every slot of the main bag gives the item in it", "[inventory_lookup]")
{
	Fixture f;

	const int subslot = GENERATE(
		int(player_equipment_slots::Head),
		int(player_equipment_slots::Tabard),
		int(player_inventory_slots::Start),
		int(player_inventory_slots::End) - 1,
		int(player_inventory_pack_slots::Start),
		int(player_inventory_pack_slots::End) - 1,
		int(player_bank_item_slots::Start),
		int(player_bank_bag_slots::End) - 1,
		int(player_glider_slots::Slot),
		int(player_extra_bag_slots::Start),
		int(player_extra_bag_slots::End) - 1,
		int(player_realm_bag_slots::Start),
		int(player_realm_bag_slots::End) - 1);

	CHECK(f.At(Slot(Main, static_cast<uint8>(subslot))) == 0);
	f.Put(static_cast<uint8>(subslot), 0x1234567890ull);
	CHECK(f.At(Slot(Main, static_cast<uint8>(subslot))) == 0x1234567890ull);
}

TEST_CASE("Slots that hold no item of the player give nothing", "[inventory_lookup]")
{
	Fixture f;

	// The vendor's buyback is no part of the inventory, although it has fields.
	f.Put(player_buy_back_slots::Start, 5);
	CHECK(f.At(Slot(Main, player_buy_back_slots::Start)) == 0);

	CHECK(f.At(Slot(Main, player_realm_bag_slots::End)) == 0);
	CHECK(f.At(Slot(player_realm_bag_slots::End, 0)) == 0);
	CHECK(f.At(0xFFFF) == 0);

	// Only the bag slots can be looked into.
	PutIntoBag(f.PutBag(player_inventory_pack_slots::Start, 6, 4), 0, 7);
	CHECK(f.At(Slot(player_inventory_pack_slots::Start, 0)) == 0);
}

TEST_CASE("The content of every kind of bag is found up to its last slot", "[inventory_lookup]")
{
	Fixture f;

	const auto bagSlot = static_cast<uint8>(GENERATE(
		int(player_inventory_slots::Start),
		int(player_bank_bag_slots::Start),
		int(player_extra_bag_slots::Start),
		int(player_realm_bag_slots::Start)));

	CHECK(f.At(Slot(bagSlot, 0)) == 0);

	FieldObject& bag = f.PutBag(bagSlot, 100, 6);
	PutIntoBag(bag, 5, 200);
	PutIntoBag(bag, 6, 201);

	CHECK(f.At(Slot(bagSlot, 0)) == 0);
	CHECK(f.At(Slot(bagSlot, 5)) == 200);
	CHECK(f.At(Slot(bagSlot, 6)) == 0);

	// The object of the bag is not known (yet).
	f.bags.clear();
	CHECK(f.At(Slot(bagSlot, 5)) == 0);
}

TEST_CASE("An item is searched in the own bags first and in the realm bags last", "[inventory_lookup]")
{
	Fixture f;
	PutIntoBag(f.PutBag(player_realm_bag_slots::Start, 100, 4), 3, 200);
	CHECK(f.Find(200) == Slot(player_realm_bag_slots::Start, 3));

	PutIntoBag(f.PutBag(player_extra_bag_slots::Start, 101, 4), 2, 200);
	CHECK(f.Find(200) == Slot(player_extra_bag_slots::Start, 2));

	PutIntoBag(f.PutBag(player_inventory_slots::Start, 102, 4), 1, 200);
	CHECK(f.Find(200) == Slot(player_inventory_slots::Start, 1));

	f.Put(player_inventory_pack_slots::Start, 200);
	CHECK(f.Find(200) == Slot(Main, player_inventory_pack_slots::Start));
}

TEST_CASE("The item search leaves out the bank and worn items", "[inventory_lookup]")
{
	Fixture f;
	f.Put(player_equipment_slots::Head, 200);
	f.Put(player_bank_item_slots::Start, 200);
	PutIntoBag(f.PutBag(player_bank_bag_slots::Start, 100, 4), 0, 200);

	CHECK_FALSE(f.Find(200).has_value());
}
