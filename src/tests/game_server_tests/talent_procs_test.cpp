// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Proc talents of the Mage and the Scout and an equip proc, played with the shipped spells and items:
// proc flags, family masks and triggered spells of the data have to fit together. The proc rules
// themselves are covered by aura_proc_family_test.cpp and acolyte_mechanics_test.cpp.

#include "real_data_fixture.h"
#include "weapon_test_helpers.h"

using namespace mmo;
using namespace mmo::real_data;

namespace
{
	constexpr uint32 FireBlastId = 7;
	constexpr uint32 FrostNovaId = 68;
	constexpr uint32 FrostbrittleId = 1014;
	constexpr uint32 BrittleId = 1015;
	constexpr uint32 SmolderingWoundsId = 1021;
	constexpr uint32 SmolderingWoundsBurnId = 1022;
	constexpr uint32 StokeTheFlamesId = 1023;
	constexpr uint32 StokeTheFlamesBuffId = 1024;

	constexpr uint32 WoundingStrikeId = 76;
	constexpr uint32 KnockoutId = 161;
	constexpr uint32 QuickCutId = 163;
	constexpr uint32 QuickCutEnergyId = 164;
	constexpr uint32 WoundedId = 165;
	constexpr uint32 EvasiveStepId = 166;
	constexpr uint32 SlipperyId = 1420;
	constexpr uint32 SlipperyEnergyId = 1432;
	constexpr uint32 CheapShotId = 1421;
	constexpr uint32 CheapShotDebuffId = 1433;
	constexpr uint32 SmokeAndMirrorsId = 1426;
	constexpr uint32 CounterstrikeId = 1435;
	constexpr uint32 RiposteId = 1428;
	constexpr uint32 RiposteBuffId = 1429;
	constexpr uint32 OpportunistId = 1430;
	constexpr uint32 OpportunistEnergyId = 1431;

	constexpr uint32 CoffinNailDaggerItemId = 117;
	constexpr uint32 CoffinNailProcId = 273;
	constexpr uint32 CoffinRotId = 274;

	struct TalentProcFixture : RealDataFixture
	{
		void Swing(GamePlayerS& player, GameUnitS& other, const uint32 procFlags, const uint32 result)
		{
			player.TriggerProcEvent(static_cast<SpellProcFlags>(procFlags), &other, 10, result, spell_school::Normal, false, 0);
		}
	};
}

TEST_CASE_METHOD(TalentProcFixture, "The mage's fire and frost talents answer their spells", "[talent_procs]")
{
	REQUIRE_REAL_DATA();
	const auto mage = SpawnCharacter(Mage);
	const auto dummy = Spawn(TrainingDummyUnitId, Vector3(5.0f, 0.0f, 0.0f));
	for (const uint32 talent : { FrostbrittleId, SmolderingWoundsId, StokeTheFlamesId })
	{
		mage->AddSpell(talent);
	}

	Cast(*mage, FrostNovaId, nullptr);
	CHECK(RunUntil([&] { return dummy->HasAuraSpell(BrittleId); }));
	CHECK_FALSE(mage->HasAuraSpell(StokeTheFlamesBuffId));

	// Brittle raises the chance to be crit, which must not decide the next check.
	dummy->RemoveAuraBySpellId(BrittleId);
	Cast(*mage, FireBlastId, dummy.get());
	CHECK(RunUntil([&] { return mage->HasAuraSpell(StokeTheFlamesBuffId); }));
	Settle();
	CHECK_FALSE(dummy->HasAuraSpell(SmolderingWoundsBurnId));

	SetSpellCrits(true);
	Cast(*mage, FireBlastId, dummy.get());
	CHECK(RunUntil([&] { return dummy->HasAuraSpell(SmolderingWoundsBurnId); }));
}

TEST_CASE_METHOD(TalentProcFixture, "Quick Cut ignores the global cooldown and restores energy only against a wounded target", "[talent_procs]")
{
	REQUIRE_REAL_DATA();
	const auto scout = SpawnCharacter(Scout);
	const auto dummy = Spawn(TrainingDummyUnitId, Vector3(2.0f, 0.0f, 0.0f));
	const CastPacketLog log(*scout);

	Cast(*scout, QuickCutId, dummy.get());
	Settle();
	CHECK(log.CountGone(QuickCutId) == 1);
	CHECK(log.CountGone(QuickCutEnergyId) == 0);

	Cast(*scout, WoundingStrikeId, dummy.get());
	REQUIRE(RunUntil([&] { return dummy->HasAuraSpell(WoundedId); }));

	// Quick Cut's own cooldown is out of the way; the global one of Wounding Strike runs.
	scout->SetCooldown(QuickCutId, 0);
	scout->SetGlobalCooldown(5000);
	SpellTargetMap target;
	target.SetTargetMap(spell_cast_target_flags::Unit);
	target.SetUnitTarget(dummy->GetGuid());
	CHECK(scout->CastSpell(target, Spell(KnockoutId), 0, false, 0, true) == spell_cast_result::FailedNotReady);
	CHECK(scout->CastSpell(target, Spell(QuickCutId), 0, false, 0, true) == spell_cast_result::CastOkay);
	CHECK(RunUntil([&] { return log.CountGone(QuickCutEnergyId) == 1; }));
}

TEST_CASE_METHOD(TalentProcFixture, "The Trickster talents answer harmless spells and dodges", "[talent_procs]")
{
	REQUIRE_REAL_DATA();
	const auto scout = SpawnCharacter(Scout);
	const auto dummy = Spawn(TrainingDummyUnitId, Vector3(2.0f, 0.0f, 0.0f));
	const CastPacketLog log(*scout);
	for (const uint32 talent : { SlipperyId, CheapShotId, RiposteId, OpportunistId })
	{
		scout->AddSpell(talent);
	}

	SECTION("Spells that deal no damage")
	{
		Cast(*scout, KnockoutId, dummy.get());
		CHECK(RunUntil([&] { return dummy->HasAuraSpell(CheapShotDebuffId); }));
		CHECK(log.CountGone(SlipperyEnergyId) == 0);

		Cast(*scout, EvasiveStepId, nullptr);
		CHECK(RunUntil([&] { return log.CountGone(SlipperyEnergyId) == 1; }));
	}

	SECTION("Dodges")
	{
		Cast(*scout, SmokeAndMirrorsId, nullptr);
		Swing(*scout, *dummy, spell_proc_flags::TakenMeleeAutoAttack, proc_ex_flags::NormalHit);
		Settle();
		CHECK_FALSE(scout->HasAuraSpell(RiposteBuffId));
		CHECK(log.CountGone(OpportunistEnergyId) == 0);
		CHECK(log.CountGone(CounterstrikeId) == 0);

		Swing(*scout, *dummy, spell_proc_flags::TakenMeleeAutoAttack, proc_ex_flags::Dodge);
		CHECK(RunUntil([&] { return scout->HasAuraSpell(RiposteBuffId); }));
		CHECK(RunUntil([&] { return log.CountGone(OpportunistEnergyId) == 1; }));
		CHECK(RunUntil([&] { return log.CountGone(CounterstrikeId) == 1; }));

		Cast(*scout, QuickCutId, dummy.get());
		CHECK(RunUntil([&] { return !scout->HasAuraSpell(RiposteBuffId); }));
	}
}

TEST_CASE_METHOD(TalentProcFixture, "Hits with the Coffin Nail Dagger leave Coffin Rot", "[talent_procs]")
{
	REQUIRE_REAL_DATA();
	Spell(CoffinNailProcId).set_procchance(100);
	const auto scout = SpawnCharacter(Scout);
	const auto dummy = Spawn(TrainingDummyUnitId, Vector3(2.0f, 0.0f, 0.0f));
	const auto* dagger = project.items.getById(CoffinNailDaggerItemId);
	REQUIRE(dagger);
	scout->AddProficiency(dagger->requiredproficiency());

	Swing(*scout, *dummy, spell_proc_flags::DoneMeleeAutoAttack, proc_ex_flags::NormalHit);
	Settle();
	REQUIRE_FALSE(dummy->HasAuraSpell(CoffinRotId));

	weapon_tests::Equip(*scout, project, *dagger, player_equipment_slots::Mainhand);
	REQUIRE(RunUntil([&] { return scout->HasAuraSpell(CoffinNailProcId); }));
	Swing(*scout, *dummy, spell_proc_flags::DoneMeleeAutoAttack, proc_ex_flags::NormalHit);
	CHECK(RunUntil([&] { return dummy->HasAuraSpell(CoffinRotId); }));
}
