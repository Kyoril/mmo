// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// The realm hands its cached copy of a character to the next world node on every map transfer, and
// that node saves it again. A field the copy misses is therefore reset to its login value.

#include "catch.hpp"

#include "realm_server/sessions/character_snapshot.h"
#include "game_server/objects/game_player_s.h"
#include "base/timer_queue.h"
#include "shared/proto_data/project.h"
#include "asio/io_service.hpp"

#include <memory>
#include <set>

using namespace mmo;

namespace
{
	void AddEmote(proto::Project& project, const uint32 id)
	{
		project.emotes.add(id)->set_name("Test Emote");
	}
}

TEST_CASE("A snapshot carries bank slots, emotes, mood and poses", "[character_snapshot]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	AddEmote(project, 21);
	AddEmote(project, 22);

	const auto character = std::make_shared<GamePlayerS>(project, timers);
	character->Initialize();
	character->Set<uint32>(object_fields::BankBagSlotCount, 3);
	character->Set<uint32>(object_fields::MoodEmote, 11);
	character->Set<uint32>(object_fields::IdlePoseEmote, 12);
	character->Set<uint32>(object_fields::SitPoseEmote, 13);
	character->Set<uint32>(object_fields::SleepPoseEmote, 14);
	character->SetKnownEmotes({ 21, 22 });

	CharacterData data;
	data.emoteIds = { 21 };
	ApplyCharacterSnapshot(data, *character, 0);

	CHECK(data.bankBagSlotCount == 3);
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
