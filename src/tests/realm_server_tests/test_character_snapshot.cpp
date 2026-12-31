// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// The realm hands its cached copy of a character to the next world node on every map transfer, and
// that node saves it again. A field the copy misses is therefore reset to its login value.

#include "catch.hpp"

#include "realm_server/sessions/character_snapshot.h"
#include "game_server/objects/game_player_s.h"
#include "base/timer_queue.h"
#include "binary_io/container_source.h"
#include "binary_io/vector_sink.h"
#include "shared/proto_data/project.h"
#include "asio/io_service.hpp"

#include <memory>
#include <set>
#include <vector>

using namespace mmo;

namespace
{
	void AddEmote(proto::Project& project, const uint32 id)
	{
		project.emotes.add(id)->set_name("Test Emote");
	}
}

TEST_CASE("A snapshot carries bag and bank slots, emotes, mood and poses", "[character_snapshot]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	AddEmote(project, 21);
	AddEmote(project, 22);

	const auto character = std::make_shared<GamePlayerS>(project, timers);
	character->Initialize();
	character->Set<uint32>(object_fields::BankBagSlotCount, 3);
	character->Set<uint32>(object_fields::ExtraBagSlotCount, 2);
	character->Set<uint32>(object_fields::RealmBagSlotCount, 4);
	character->Set<uint32>(object_fields::LootToRealmBags, 1);
	character->Set<uint32>(object_fields::MoodEmote, 11);
	character->Set<uint32>(object_fields::IdlePoseEmote, 12);
	character->Set<uint32>(object_fields::SitPoseEmote, 13);
	character->Set<uint32>(object_fields::SleepPoseEmote, 14);
	character->SetKnownEmotes({ 21, 22 });

	CharacterData data;
	data.emoteIds = { 21 };
	ApplyCharacterSnapshot(data, *character, 0);

	CHECK(data.bankBagSlotCount == 3);
	CHECK(data.extraBagSlotCount == 2);
	CHECK(data.realmBagSlotCount == 4);
	CHECK(data.lootToRealmBags);
	CHECK(data.moodEmote == 11);
	CHECK(data.idlePoseEmote == 12);
	CHECK(data.sitPoseEmote == 13);
	CHECK(data.sleepPoseEmote == 14);
	CHECK(std::set<uint32>(data.emoteIds.begin(), data.emoteIds.end()) == std::set<uint32>{ 21, 22 });
}

TEST_CASE("A snapshot carries the time played", "[character_snapshot]")
{
	// The next node adds its own session time to this value, and plays the intro when it is zero.
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	const auto character = std::make_shared<GamePlayerS>(project, timers);
	character->Initialize();

	CharacterData data;
	data.timePlayed = 100;
	ApplyCharacterSnapshot(data, *character, 460);

	CHECK(data.timePlayed == 460);
}

TEST_CASE("A snapshot carries money, experience, powers and home", "[character_snapshot]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	const auto character = std::make_shared<GamePlayerS>(project, timers);
	character->Initialize();
	character->Set<uint32>(object_fields::Xp, 5);
	character->Set<uint32>(object_fields::Money, 6);
	character->Set<uint32>(object_fields::Mana, 7);
	character->Set<uint32>(object_fields::MaxMana, 8);
	character->SetBinding(2, Vector3(1.0f, 2.0f, 3.0f), Radian(0.5f));

	CharacterData data;
	ApplyCharacterSnapshot(data, *character, 0);

	CHECK(data.xp == 5);
	CHECK(data.money == 6);
	CHECK(data.mana == 7);
	CHECK(data.maxMana == 8);
	CHECK(data.bindMap == 2);
	CHECK(data.bindPosition == Vector3(1.0f, 2.0f, 3.0f));
}

TEST_CASE("A world node gets the bag slots and what is in the realm bags", "[character_snapshot]")
{
	ItemData item;
	item.entry = 5;
	item.slot = (player_realm_bag_slots::Start << 8) | 2;
	item.stackCount = 7;

	CharacterData sent;
	sent.bankBagSlotCount = 1;
	sent.extraBagSlotCount = 2;
	sent.realmBagSlotCount = 3;
	sent.lootToRealmBags = true;
	sent.items = { item };
	sent.sleepPoseEmote = 14;

	std::vector<char> buffer;
	io::VectorSink sink(buffer);
	io::Writer writer(sink);
	writer << sent;

	CharacterData received;
	io::ContainerSource source(buffer);
	io::Reader reader(source);
	REQUIRE(reader >> received);

	CHECK(received.bankBagSlotCount == 1);
	CHECK(received.extraBagSlotCount == 2);
	CHECK(received.realmBagSlotCount == 3);
	CHECK(received.lootToRealmBags);
	REQUIRE(received.items.size() == 1);
	CHECK(received.items[0].slot == item.slot);
	CHECK(received.items[0].stackCount == 7);

	// Comes after the slots.
	CHECK(received.sleepPoseEmote == 14);
}
