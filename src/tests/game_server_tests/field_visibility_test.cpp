// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Who is sent which field of a player or creature. Every field used to go to everybody in sight:
// a modified client could read the money, bags, quests and stats of all characters around, and each
// item sold in town cost a packet per bystander.

#include "catch.hpp"

#include "game/field_visibility.h"
#include "game/inventory_fields.h"
#include "game_server/inventory.h"
#include "game_server/objects/game_item_s.h"
#include "game_server/world/tile_subscriber.h"
#include "game_server/world/visibility_grid.h"
#include "game_server/world/visibility_tile.h"
#include "persistent_pet_fixture.h"
#include "test_unit_factory.h"

using namespace mmo;
using namespace mmo::pet_tests;

namespace
{
	/// A client which knows every object and applies what the server would send it.
	struct FieldWatcher final : TileSubscriber
	{
		explicit FieldWatcher(GameUnitS& unit)
			: unit(unit)
		{
		}

		GameUnitS& GetGameUnit() const override { return unit; }
		void NotifyObjectsUpdated(const std::vector<GameObjectS*>& objects) override { updates += objects.size(); }
		void NotifyObjectsSpawned(const std::vector<GameObjectS*>&, game::spawn_reason::Type) override {}
		void NotifyObjectsDespawned(const std::vector<GameObjectS*>&, game::despawn_reason::Type) override {}
		GameTime ClientToServerTime(const GameTime clientTimestamp) const override { return clientTimestamp; }
		GameTime ServerToClientTime(const GameTime serverTimestamp) const override { return serverTimestamp; }
		bool HasReceivedTimeSyncResponse() const override { return true; }
		void SendPacket(game::Protocol::OutgoingPacket&, const std::vector<char>&, bool) override {}
		bool IsObjectKnown(uint64) const override { return true; }

		GameUnitS& unit;
		size_t updates = 0;
	};

	struct FieldVisibilityFixture : PersistentPetFixture
	{
		std::shared_ptr<GamePlayerS> owner = SpawnPlayer();
		std::shared_ptr<GamePlayerS> bystander = SpawnPlayer();
		FieldWatcher ownerClient{ *owner };
		FieldWatcher bystanderClient{ *bystander };

		FieldVisibilityFixture()
		{
			Watchers().add(&ownerClient);
			Watchers().add(&bystanderClient);
			world->FlushObjectUpdate(owner->GetGuid());
			owner->ClearFieldChanges();
			ownerClient.updates = 0;
			bystanderClient.updates = 0;
		}

		~FieldVisibilityFixture()
		{
			Watchers().remove(&ownerClient);
			Watchers().remove(&bystanderClient);
		}

		VisibilityTile::Watchers& Watchers()
		{
			TileIndex2D index;
			owner->GetTileIndex(index);
			return world->GetGrid().RequireTile(index).GetWatchers();
		}

		/// Writes a block for a viewer and reads the fields back like a client does.
		static FieldMap<uint32> Receive(const GameObjectS& object, const FieldFilter& filter, const bool creation, const size_t fieldCount = object_fields::PlayerFieldCount)
		{
			std::vector<char> buffer;
			io::VectorSink sink(buffer);
			io::Writer writer(sink);
			object.WriteObjectUpdateBlock(writer, filter, creation);

			io::MemorySource source(buffer.data(), buffer.data() + buffer.size());
			io::Reader reader(source);
			uint8 typeId = 0, isCreation = 0;
			reader >> io::read<uint8>(typeId) >> io::read<uint8>(isCreation);
			if (!creation)
			{
				uint64 guid = 0;
				reader >> io::read_packed_guid(guid);
			}

			uint32 flags = 0;
			reader >> io::read<uint32>(flags);
			if (flags & object_update_flags::HasMovementInfo)
			{
				MovementInfo info;
				reader >> info;
			}

			FieldMap<uint32> fields;
			fields.Initialize(fieldCount);
			if (creation)
			{
				fields.DeserializeComplete(reader);
			}
			else
			{
				fields.DeserializeChanges(reader);
			}

			REQUIRE(reader);
			return fields;
		}

		static FieldFilter FilterFor(const GameObjectS& object, const GameUnitS& viewer)
		{
			const uint8 audience = object.GetFieldAudience(viewer);
			return object.GetFieldFilter(audience, audience);
		}
	};
}

TEST_CASE_METHOD(FieldVisibilityFixture, "Selling an item tells only the own client about the money", "[field_visibility]")
{
	owner->Set<uint32>(object_fields::Money, 1234);
	world->FlushObjectUpdate(owner->GetGuid());

	CHECK(ownerClient.updates == 1);
	CHECK(bystanderClient.updates == 0);
}

TEST_CASE_METHOD(FieldVisibilityFixture, "Health and auras still reach everybody in sight", "[field_visibility]")
{
	SECTION("Health")
	{
		owner->Set<uint32>(object_fields::Health, 7);
		world->FlushObjectUpdate(owner->GetGuid());
		CHECK(bystanderClient.updates == 1);
	}

	SECTION("An aura which comes with changes of private fields only")
	{
		owner->Set<int32>(object_fields::Stat, 99);
		owner->MarkAurasChanged();
		world->FlushObjectUpdate(owner->GetGuid());
		CHECK(bystanderClient.updates == 1);

		// Told once: the next private change stays private.
		owner->Set<int32>(object_fields::Stat, 100);
		world->FlushObjectUpdate(owner->GetGuid());
		CHECK(bystanderClient.updates == 1);
		CHECK(ownerClient.updates == 2);
	}
}

TEST_CASE_METHOD(FieldVisibilityFixture, "Blocks for a bystander carry no private value", "[field_visibility]")
{
	owner->Set<uint32>(object_fields::Money, 1234);
	owner->Set<uint64>(object_fields::PackSlot_1, 0x1122334455667788ull);
	owner->Set<uint32>(object_fields::QuestLogSlot_1, 42);
	owner->Set<uint32>(object_fields::Health, 7);
	owner->Set<uint32>(GetVisibleItemField(player_equipment_slots::Chest), 55);

	for (const bool creation : { true, false })
	{
		INFO("creation: " << creation);
		const auto seen = Receive(*owner, FilterFor(*owner, *bystander), creation);
		CHECK(seen.GetFieldValue<uint32>(object_fields::Money) == 0);
		CHECK(seen.GetFieldValue<uint64>(object_fields::PackSlot_1) == 0);
		CHECK(seen.GetFieldValue<uint32>(object_fields::QuestLogSlot_1) == 0);
		CHECK(seen.GetFieldValue<uint32>(object_fields::Health) == 7);
		CHECK(seen.GetFieldValue<uint32>(GetVisibleItemField(player_equipment_slots::Chest)) == 55);

		const auto own = Receive(*owner, FilterFor(*owner, *owner), creation);
		CHECK(own.GetFieldValue<uint32>(object_fields::Money) == 1234);
		CHECK(own.GetFieldValue<uint64>(object_fields::PackSlot_1) == 0x1122334455667788ull);
		CHECK(own.GetFieldValue<uint32>(object_fields::QuestLogSlot_1) == 42);
	}

	// Not even that something private has changed
	const auto changes = Receive(*owner, FilterFor(*owner, *bystander), false);
	CHECK_FALSE(changes.IsFieldMarkedAsChanged(object_fields::Money));
	CHECK(changes.IsFieldMarkedAsChanged(object_fields::Health));
}

TEST_CASE_METHOD(FieldVisibilityFixture, "A viewer who gains an audience is sent what it could not see before", "[field_visibility]")
{
	owner->Set<uint32>(object_fields::Money, 1234);
	owner->ClearFieldChanges();

	// Nothing has changed since, but the relation has.
	const FieldFilter gained = owner->GetFieldFilter(field_audience::All, field_audience::Everyone);
	REQUIRE(owner->HasFieldUpdateFor(gained));
	const auto received = Receive(*owner, gained, false);
	CHECK(received.GetFieldValue<uint32>(object_fields::Money) == 1234);
	CHECK_FALSE(received.IsFieldMarkedAsChanged(object_fields::Health));

	CHECK_FALSE(owner->HasFieldUpdateFor(owner->GetFieldFilter(field_audience::Everyone, field_audience::All)));
}

TEST_CASE_METHOD(FieldVisibilityFixture, "The stats of a pet are for its owner only", "[field_visibility]")
{
	owner->SetStoredPets({ MakeStoredPet(ImpPetId) });
	GameCreatureS* pet = Summon(*owner, ImpPetId);
	REQUIRE(pet);
	pet->Set<int32>(object_fields::Armor, 321);

	const auto own = Receive(*pet, FilterFor(*pet, *owner), true, object_fields::UnitFieldCount);
	const auto seen = Receive(*pet, FilterFor(*pet, *bystander), true, object_fields::UnitFieldCount);
	CHECK(own.GetFieldValue<int32>(object_fields::Armor) == 321);
	CHECK(seen.GetFieldValue<int32>(object_fields::Armor) == 0);
	CHECK(seen.GetFieldValue<uint32>(object_fields::MaxHealth) == pet->Get<uint32>(object_fields::MaxHealth));
}

TEST_CASE("Field filters follow the declared audience", "[field_visibility]")
{
	const uint8 audiences[] = { field_audience::Everyone, field_audience::Owner, field_audience::Group,
		field_audience::Friendly, field_audience::Hostile, field_audience::Group | field_audience::Friendly };

	const auto visible = [&audiences](const uint8 audience)
	{
		const FieldFilter filter{ audiences, audience, audience };
		std::vector<size_t> result;
		for (size_t i = 0; i < std::size(audiences); ++i)
		{
			if (filter.IsVisible(i))
			{
				result.push_back(i);
			}
		}
		return result;
	};

	CHECK(visible(field_audience::Everyone) == std::vector<size_t>{ 0 });
	CHECK(visible(field_audience::Everyone | field_audience::Group) == std::vector<size_t>{ 0, 2, 5 });
	CHECK(visible(field_audience::Everyone | field_audience::Friendly) == std::vector<size_t>{ 0, 3, 5 });
	CHECK(visible(field_audience::Everyone | field_audience::Hostile) == std::vector<size_t>{ 0, 4 });
	CHECK(visible(field_audience::All) == std::vector<size_t>{ 0, 1, 2, 3, 4, 5 });
}

TEST_CASE("Putting on a helmet leaves the unspent talent points alone", "[field_visibility][inventory_fields]")
{
	asio::io_service io;
	TimerQueue timers(io);
	proto::Project project;
	auto* entry = project.items.add(181);
	entry->set_name("Helmet");
	entry->set_maxstack(1);
	entry->set_inventorytype(inventory_type::Head);

	auto player = test::MakeUnit(project, timers);
	player->Set<uint32>(object_fields::TalentPoints, 3);

	// The creator of the helmet used to share its field with the talent points.
	auto item = std::make_shared<GameItemS>(project, *entry);
	item->Initialize();
	item->Set<uint64>(object_fields::Guid, CreateEntryGUID(7, entry->id(), GuidType::Item));
	player->GetInventory().AddItemToSlot(item, 0xFF00 | player_equipment_slots::Head);

	REQUIRE(player->Get<uint32>(GetVisibleItemField(player_equipment_slots::Head)) == 181);
	CHECK(player->Get<uint32>(object_fields::TalentPoints) == 3);
}
