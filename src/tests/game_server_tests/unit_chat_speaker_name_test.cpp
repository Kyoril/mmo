// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The chat line of a creature carries the name of its speaker. Every client gets that name in its own
// language, like the name it shows above the creature's head.

#include "catch.hpp"
#include "persistent_pet_fixture.h"

#include "base/localization.h"
#include "game/chat_type.h"
#include "game_protocol/game_incoming_packet.h"
#include "game_server/world/tile_subscriber.h"
#include "game_server/world/visibility_grid.h"
#include "game_server/world/visibility_tile.h"

using namespace mmo;
using namespace mmo::pet_tests;

namespace
{
	/// A client of a given language that remembers the last creature chat line it was sent.
	struct ChatWatcher final : TileSubscriber
	{
		ChatWatcher(GameUnitS& unit, const LocaleIndex locale)
			: unit(unit)
			, locale(locale)
		{
		}

		GameUnitS& GetGameUnit() const override { return unit; }
		LocaleIndex GetLocale() const override { return locale; }
		void NotifyObjectsUpdated(const std::vector<GameObjectS*>&) override {}
		void NotifyObjectsSpawned(const std::vector<GameObjectS*>&, game::spawn_reason::Type) override {}
		void NotifyObjectsDespawned(const std::vector<GameObjectS*>&, game::despawn_reason::Type) override {}
		GameTime ClientToServerTime(const GameTime clientTimestamp) const override { return clientTimestamp; }
		GameTime ServerToClientTime(const GameTime serverTimestamp) const override { return serverTimestamp; }
		bool HasReceivedTimeSyncResponse() const override { return true; }
		bool IsObjectKnown(uint64) const override { return true; }

		void SendPacket(game::Protocol::OutgoingPacket&, const std::vector<char>& buffer, bool) override
		{
			io::MemorySource source(buffer.data(), buffer.data() + buffer.size());
			game::IncomingPacket packet;
			REQUIRE(game::IncomingPacket::Start(packet, source) == receive_state::Complete);
			if (packet.GetId() != game::realm_client_packet::ChatMessage)
			{
				return;
			}

			uint64 guid = 0;
			uint8 type = 0, flags = 0;
			REQUIRE((packet >> io::read_packed_guid(guid) >> io::read<uint8>(type)
				>> io::read_limited_string<512>(message) >> io::read<uint8>(flags)
				>> io::read_container<uint8>(speaker)));
		}

		GameUnitS& unit;
		LocaleIndex locale;
		String message;
		String speaker;
	};

	struct UnitChatFixture : PersistentPetFixture
	{
		std::shared_ptr<GamePlayerS> player = SpawnPlayer();
		ChatWatcher english{ *player, LocaleIndex::enUS };
		ChatWatcher german{ *player, LocaleIndex::deDE };
		ChatWatcher french{ *player, LocaleIndex::frFR };
		std::shared_ptr<GameCreatureS> speaker;

		UnitChatFixture()
		{
			AddTranslation(*boarUnit->add_name_loc(), "Waldeber");
			speaker = SpawnCreature(*boarUnit);

			Watchers().add(&english);
			Watchers().add(&german);
			Watchers().add(&french);
		}

		~UnitChatFixture()
		{
			Watchers().remove(&english);
			Watchers().remove(&german);
			Watchers().remove(&french);
		}

		VisibilityTile::Watchers& Watchers()
		{
			TileIndex2D index;
			player->GetTileIndex(index);
			return world->GetGrid().RequireTile(index).GetWatchers();
		}

		static void AddTranslation(proto::LocalizedString& entry, const char* value)
		{
			entry.set_locale(static_cast<uint32>(LocaleIndex::deDE));
			entry.set_value(value);
		}
	};
}

TEST_CASE_METHOD(UnitChatFixture, "A creature's chat line names the speaker in the language of the client", "[unit_chat]")
{
	SECTION("Translated text")
	{
		google::protobuf::RepeatedPtrField<proto::LocalizedString> texts;
		AddTranslation(*texts.Add(), "Hallo!");
		speaker->ChatSay("Hello!", &texts);

		CHECK(german.message == "Hallo!");
	}

	SECTION("Text without translations")
	{
		speaker->ChatYell("Hello!");

		CHECK(german.message == "Hello!");
	}

	CHECK(german.speaker == "Waldeber");
	CHECK(english.message == "Hello!");
	CHECK(english.speaker == "Forest Boar");

	// No translation: the base name.
	CHECK(french.speaker == "Forest Boar");
}

TEST_CASE_METHOD(UnitChatFixture, "A creature with a name of its own speaks under that name in every language", "[unit_chat]")
{
	speaker->SetCustomName("Fido");
	speaker->ChatSay("Hello!");

	CHECK(english.speaker == "Fido");
	CHECK(german.speaker == "Fido");
}
