// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// What a class switch does to the spells of the shipped classes: Dual Wield belongs to the Warrior and
// the Scout and comes and goes with them, the racial abilities stay.

#include "real_data_fixture.h"

#include <algorithm>

using namespace mmo;
using namespace mmo::real_data;

namespace
{
	constexpr uint32 FrostArmorId = 6;
	constexpr uint32 StrikeId = 8;
	constexpr uint32 WoundingStrikeId = 76;
	constexpr uint32 DualWieldId = 181;
	constexpr uint32 CallOfTheWatchId = 250;
}

TEST_CASE_METHOD(RealDataFixture, "Dual Wield follows the Warrior and the Scout, racial abilities follow the character", "[class_switch]")
{
	REQUIRE_REAL_DATA();
	const auto player = SpawnCharacter(Mage);
	const auto& racials = project.races.getById(HumanRaceId)->racialspells();
	REQUIRE(std::find(racials.begin(), racials.end(), CallOfTheWatchId) != racials.end());
	for (const uint32 racial : racials)
	{
		player->AddSpell(racial);
	}

	const auto check = [&](const uint32 classSpell, const bool dualWield)
	{
		INFO("class " << player->GetClassEntry()->name());
		CHECK(player->HasSpell(classSpell));
		CHECK(player->HasSpell(DualWieldId) == dualWield);
		CHECK(player->CanDualWield() == dualWield);
		for (const uint32 racial : racials)
		{
			CHECK(player->HasSpell(racial));
		}
	};
	REQUIRE(player->ChangeClass(Warrior));
	check(StrikeId, true);

	REQUIRE(player->ChangeClass(Scout));
	check(WoundingStrikeId, true);
	CHECK_FALSE(player->HasSpell(StrikeId));

	REQUIRE(player->ChangeClass(Mage));
	check(FrostArmorId, false);
	Cast(*player, CallOfTheWatchId, nullptr);
	CHECK(RunUntil([&] { return player->HasAuraSpell(CallOfTheWatchId); }));

	REQUIRE(player->ChangeClass(Warrior));
	check(StrikeId, true);
}
