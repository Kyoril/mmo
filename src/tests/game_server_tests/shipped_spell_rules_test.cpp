// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Rules the shipped spells and area triggers opt into with a flag of their own, where a missing flag
// goes unnoticed: running stops a cast, standing up ends resting and drinking, a campfire burns.

#include "real_data_fixture.h"

#include "game_server/world/regular_update.h"
#include "math/vector3.h"

using namespace mmo;
using namespace mmo::real_data;

namespace
{
	constexpr uint32 DrinkId = 59;
	constexpr uint32 ResurrectionId = 179;
	constexpr uint32 RestingId = 247;
	constexpr uint32 HymnOfDawnId = 1203;
	constexpr uint32 BurningId = 1450;

	MovementInfo RunningFrom(const GameUnitS& unit)
	{
		MovementInfo info = unit.GetMovementInfo();
		info.movementFlags |= movement_flags::Forward;
		return info;
	}
}

TEST_CASE_METHOD(RealDataFixture, "Running stops every class spell with a cast time", "[shipped_spells]")
{
	REQUIRE_REAL_DATA();
	const auto cleric = SpawnCharacter(Cleric);
	const CastPacketLog log(*cleric);
	Cast(*cleric, HymnOfDawnId, nullptr, Spell(HymnOfDawnId).casttime());
	REQUIRE(cleric->IsCasting());

	cleric->ApplyMovementInfo(RunningFrom(*cleric));
	CHECK_FALSE(cleric->IsCasting());
	CHECK(log.failures == 1);
	CHECK(log.CountGone(HymnOfDawnId) == 0);

	// Channels are always stopped by running.
	for (const auto& spell : project.spells.getTemplates().entry())
	{
		if (spell.classmask() != 0 && spell.casttime() > 0 && (spell.attributes(0) & spell_attributes::Channeled) == 0)
		{
			INFO("spell " << spell.id() << " " << spell.name());
			CHECK((spell.interruptflags() & spell_interrupt_flags::Movement) != 0);
		}
	}
}

TEST_CASE_METHOD(RealDataFixture, "A hit stops a resurrection", "[shipped_spells]")
{
	REQUIRE_REAL_DATA();
	CHECK((Spell(ResurrectionId).interruptflags() & spell_interrupt_flags::Damage) != 0);
}

TEST_CASE_METHOD(RealDataFixture, "Resting and drinking end when the character stands up or runs", "[shipped_spells]")
{
	REQUIRE_REAL_DATA();
	const auto player = SpawnCharacter(Mage);
	player->SetStandState(unit_stand_state::Sit);
	for (const uint32 spellId : { RestingId, DrinkId })
	{
		Cast(*player, spellId, nullptr);
		REQUIRE(RunUntil([&] { return player->HasAuraSpell(spellId); }));
	}

	SECTION("Standing up")
	{
		player->SetStandState(unit_stand_state::Stand);
	}

	SECTION("Running")
	{
		player->ApplyMovementInfo(RunningFrom(*player));
	}

	CHECK_FALSE(player->HasAuraSpell(RestingId));
	CHECK_FALSE(player->HasAuraSpell(DrinkId));
}

TEST_CASE_METHOD(RealDataFixture, "The campfire of Briarwatch Camp burns who stands in it", "[shipped_spells]")
{
	REQUIRE_REAL_DATA();
	REQUIRE(LoadManager(project.areaTriggers, "area_triggers.data"));
	// Hazards are read when an instance is created.
	world = &manager->CreateInstance(0);

	const Vector3 fire(-61.0f, 0.59f, 540.0f);
	const auto player = SpawnCharacter(Mage, 10, fire);
	const uint32 maxHealth = player->GetMaxHealth();

	GameTime now = GetAsyncTimeMs();
	const auto lostIn = [&](const GameTime duration)
	{
		player->Set<uint32>(object_fields::Health, maxHealth);
		for (const GameTime end = now + duration; now < end; now += 100)
		{
			world->Update(RegularUpdate(now, 0.1f));
		}
		return maxHealth - player->GetHealth();
	};

	// 5 % of the health at once and with every full second
	const uint32 lost = lostIn(3000);
	CHECK(player->IsAlive());
	CHECK(lost >= maxHealth * 3 * 5 / 100 - 3);
	CHECK(lost <= maxHealth * 4 * 5 / 100);

	player->SetGmInvisible(true);
	CHECK(lostIn(3000) == 0);
	player->SetGmInvisible(false);

	player->Relocate(fire + Vector3(3.0f, 0.0f, 0.0f), Radian(0.0f));
	CHECK(lostIn(3000) == 0);
}
