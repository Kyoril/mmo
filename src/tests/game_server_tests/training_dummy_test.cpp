// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// A training dummy in combat is refilled by a lethal hit instead of dying for a moment: what is aimed at
// it goes on. The rule itself is covered by unit_cannot_die_test.cpp, here the shipped creature and its
// combat script take the hit.

#include "real_data_fixture.h"

using namespace mmo;
using namespace mmo::real_data;

TEST_CASE_METHOD(RealDataFixture, "A lethal hit ends neither a debuff on a training dummy nor a channel at it", "[training_dummy]")
{
	REQUIRE_REAL_DATA();
	constexpr uint32 CorruptingTouchId = 24;
	constexpr uint32 DrainEssenceId = 1331;

	const auto acolyte = SpawnCharacter(Acolyte);
	const auto dummy = Spawn(TrainingDummyUnitId, Vector3(10.0f, 0.0f, 0.0f));
	int32 kills = 0;
	const scoped_connection onKilled{ dummy->killed.connect([&kills](GameUnitS*) { ++kills; }) };

	// The combat script that forbids dying exists only in combat.
	Afflict(*acolyte, CorruptingTouchId, *dummy);
	dummy->Damage(1, spell_school::Shadow, acolyte.get(), damage_type::MagicalAbility);
	REQUIRE(RunUntil([&] { return dummy->IsInCombat(); }));
	Cast(*acolyte, DrainEssenceId, dummy.get(), Spell(DrainEssenceId).casttime());
	REQUIRE(acolyte->IsCasting());

	dummy->Damage(dummy->GetMaxHealth() * 10, spell_school::Normal, acolyte.get(), damage_type::MagicalAbility);
	CHECK(kills == 0);
	CHECK(dummy->IsAlive());
	CHECK(dummy->GetHealth() == dummy->GetMaxHealth());
	CHECK(dummy->HasAuraSpell(CorruptingTouchId));
	CHECK(acolyte->IsCasting());

	dummy->Kill(acolyte.get());
	CHECK(kills == 0);
	CHECK(dummy->IsAlive());
}
