// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The acolyte's trainer spells and talents, played with the shipped spells, creatures and pets. Whether
// the engine can do each of the mechanics is covered by acolyte_mechanics_test.cpp and
// pet_owner_auras_test.cpp with small spells of their own; here the shipped data has to fit together:
// proc flags, family masks, triggered spells and amounts.

#include "real_data_fixture.h"

#include <algorithm>
#include <limits>

using namespace mmo;
using namespace mmo::real_data;

namespace
{
	constexpr uint32 CorruptingTouchId = 24;
	constexpr uint32 PlaguebearerId = 63;
	constexpr uint32 EmbraceOfDreadId = 1328;
	constexpr uint32 CurseOfFrailtyId = 1330;
	constexpr uint32 DrainEssenceId = 1331;
	constexpr uint32 CurseOfTheMireId = 1333;
	constexpr uint32 WastingPlagueId = 1334;
	constexpr uint32 CallGloomlingsId = 1335;
	constexpr uint32 RotFieldId = 1336;
	constexpr uint32 RotFieldTickId = 1337;
	constexpr uint32 DarkBondOneId = 1340;
	constexpr uint32 DarkBondTwoId = 1341;
	constexpr uint32 SwarmLoreId = 1342;
	constexpr uint32 ShadowSympathyId = 1343;
	constexpr uint32 EmpowerDusklingId = 1345;
	constexpr uint32 GloomTetherId = 1346;
	constexpr uint32 SharedNightId = 1348;
	constexpr uint32 DarkTutelageId = 1350;
	constexpr uint32 SoulSiphonId = 1351;
	constexpr uint32 BroodHorrorId = 1352;
	constexpr uint32 MiasmaId = 1355;
	constexpr uint32 CreepingRotId = 1356;
	constexpr uint32 CreepingRotSlowId = 1357;
	constexpr uint32 VenomousBacklashId = 1358;
	constexpr uint32 TangledTongueId = 1360;
	constexpr uint32 GraspingDreadId = 1361;
	constexpr uint32 GraspingDreadRootId = 1362;
	constexpr uint32 WailOfTheLostId = 1363;
	constexpr uint32 LingeringDreadId = 1364;
	constexpr uint32 LingeringDreadAuraId = 1365;

	constexpr uint32 DusklingPetId = 1;
	constexpr uint32 GloomlingUnitId = 123;
	constexpr uint32 BroodHorrorUnitId = 124;

	struct AcolyteKitFixture : RealDataFixture
	{
		GameCreatureS* SummonDuskling(GamePlayerS& acolyte)
		{
			acolyte.SetStoredPets({ MakeStoredPet(DusklingPetId, 1, Acolyte) });
			return Summon(acolyte, DusklingPetId);
		}
	};
}

TEST_CASE_METHOD(AcolyteKitFixture, "Drain Essence heals its caster and with Shared Night the Duskling", "[acolyte_kit]")
{
	REQUIRE_REAL_DATA();
	SpeedUp({ DrainEssenceId }, 5);
	const auto acolyte = SpawnCharacter(Acolyte);
	const auto dummy = Spawn(TrainingDummyUnitId, Vector3(10.0f, 0.0f, 0.0f));
	GameCreatureS* duskling = SummonDuskling(*acolyte);
	acolyte->Set<uint32>(object_fields::Health, 1);
	duskling->Set<uint32>(object_fields::Health, 1);

	const auto drain = [&]
	{
		Cast(*acolyte, DrainEssenceId, dummy.get(), Spell(DrainEssenceId).casttime());
		REQUIRE(acolyte->IsCasting());
		REQUIRE(RunUntil([&] { return !acolyte->IsCasting(); }));
		Settle();
	};

	drain();
	const uint32 dealt = dummy->GetMaxHealth() - dummy->GetHealth();
	CHECK(dealt > 0);
	CHECK(acolyte->GetHealth() >= 1 + dealt);
	const uint32 healthBefore = duskling->GetHealth();

	acolyte->AddSpell(SharedNightId);
	drain();
	// It heals for at least 5 with every tick, far more than the Duskling regenerates meanwhile.
	CHECK(duskling->GetHealth() >= healthBefore + 5);
}

TEST_CASE_METHOD(AcolyteKitFixture, "The Duskling talents reach the Duskling", "[acolyte_kit]")
{
	REQUIRE_REAL_DATA();
	const auto acolyte = SpawnCharacter(Acolyte);
	GameCreatureS* duskling = SummonDuskling(*acolyte);
	const float baseHealth = static_cast<float>(duskling->GetMaxHealth());

	acolyte->AddSpell(DarkBondOneId);
	CHECK(duskling->GetMaxHealth() == Approx(baseHealth * 1.1f).margin(1.0));
	acolyte->AddSpell(DarkBondTwoId);
	CHECK(duskling->GetMaxHealth() == Approx(baseHealth * 1.2f).margin(1.0));

	acolyte->AddSpell(ShadowSympathyId);
	CHECK(duskling->GetIncomingDamageTakenMultiplier(nullptr, spell_dmg_class::Melee) == Approx(0.8f));

	Cast(*acolyte, EmpowerDusklingId, nullptr);
	CHECK(RunUntil([&] { return duskling->HasAuraSpell(EmpowerDusklingId); }));
	CHECK_FALSE(acolyte->HasAuraSpell(EmpowerDusklingId));
}

TEST_CASE_METHOD(AcolyteKitFixture, "Called Gloomlings fight the caster's target and leave again", "[acolyte_kit]")
{
	REQUIRE_REAL_DATA();
	const auto acolyte = SpawnCharacter(Acolyte);
	const auto dummy = Spawn(TrainingDummyUnitId, Vector3(10.0f, 0.0f, 0.0f));

	const auto lifetime = [&]
	{
		GameTime shortest = std::numeric_limits<GameTime>::max();
		for (const GameCreatureS* gloomling : CreaturesOf(*acolyte, GloomlingUnitId))
		{
			shortest = std::min(shortest, gloomling->GetDespawnTimerEnd());
		}
		return shortest - GetAsyncTimeMs();
	};
	const auto attacking = [&](const uint32 unitId)
	{
		const auto creatures = CreaturesOf(*acolyte, unitId);
		return !creatures.empty() && std::all_of(creatures.begin(), creatures.end(), [&](const GameCreatureS* creature) { return creature->GetVictim() == dummy.get(); });
	};

	SECTION("Without talents")
	{
		Cast(*acolyte, CallGloomlingsId, dummy.get());
		REQUIRE(RunUntil([&] { return CreaturesOf(*acolyte, GloomlingUnitId).size() == 2; }));
		CHECK(lifetime() <= 15000);
		CHECK(RunUntil([&] { return attacking(GloomlingUnitId); }));
	}

	SECTION("Swarm Lore calls a third one and keeps them longer")
	{
		acolyte->AddSpell(SwarmLoreId);
		Cast(*acolyte, CallGloomlingsId, dummy.get());
		REQUIRE(RunUntil([&] { return CreaturesOf(*acolyte, GloomlingUnitId).size() == 3; }));
		CHECK(lifetime() > 15000);
		CHECK(lifetime() <= 20000);
	}

	SECTION("They leave when their time is up")
	{
		Spell(CallGloomlingsId).set_duration(300);
		Cast(*acolyte, CallGloomlingsId, dummy.get());
		REQUIRE(RunUntil([&] { return !CreaturesOf(*acolyte, GloomlingUnitId).empty(); }));
		CHECK(RunUntil([&] { return CreaturesOf(*acolyte, GloomlingUnitId).empty(); }));
	}

	SECTION("The Brood Horror")
	{
		Cast(*acolyte, BroodHorrorId, dummy.get());
		REQUIRE(RunUntil([&] { return CreaturesOf(*acolyte, BroodHorrorUnitId).size() == 1; }));
		CHECK(RunUntil([&] { return attacking(BroodHorrorUnitId); }));
	}

	SECTION("Gloom Tether calls one from a tick of Corrupting Touch")
	{
		SpeedUp({ CorruptingTouchId }, 10);
		Spell(GloomTetherId).set_procchance(100);
		acolyte->AddSpell(GloomTetherId);
		Afflict(*acolyte, CorruptingTouchId, *dummy);
		CHECK(RunUntil([&] { return !CreaturesOf(*acolyte, GloomlingUnitId).empty(); }));
	}
}

TEST_CASE_METHOD(AcolyteKitFixture, "Talents change the cooldown and the duration of the acolyte's spells", "[acolyte_kit]")
{
	REQUIRE_REAL_DATA();
	const auto acolyte = SpawnCharacter(Acolyte);
	const auto cooldown = [&]
	{
		int32 value = Spell(CallGloomlingsId).cooldown();
		acolyte->ApplySpellMod(spell_mod_op::Cooldown, CallGloomlingsId, value);
		return value;
	};
	const auto duration = [&](const uint32 spellId)
	{
		int32 value = Spell(spellId).duration();
		acolyte->ApplySpellMod(spell_mod_op::Duration, spellId, value);
		return value;
	};
	const auto channelTime = [&] { return acolyte->ModifyCastTime(DrainEssenceId, Spell(DrainEssenceId).casttime()); };
	CHECK(cooldown() == 90000);
	CHECK(duration(RotFieldId) == 8000);
	CHECK(duration(DrainEssenceId) == 3000);
	CHECK(channelTime() == 3000);

	acolyte->AddSpell(DarkTutelageId);
	acolyte->AddSpell(CreepingRotId);
	acolyte->AddSpell(SoulSiphonId);
	CHECK(cooldown() == 60000);
	CHECK(duration(RotFieldId) == 12000);
	// The aura that ticks and the channel around it have to grow alike, by one tick.
	CHECK(duration(DrainEssenceId) == 4000);
	CHECK(channelTime() == 4000);
}

TEST_CASE_METHOD(AcolyteKitFixture, "The acolyte's curses replace each other, trigger the Dread talents and spare the plagues", "[acolyte_kit]")
{
	REQUIRE_REAL_DATA();
	const auto acolyte = SpawnCharacter(Acolyte);
	const auto dummy = Spawn(TrainingDummyUnitId, Vector3(10.0f, 0.0f, 0.0f));
	acolyte->AddSpell(LingeringDreadId);
	acolyte->AddSpell(GraspingDreadId);

	Afflict(*acolyte, CorruptingTouchId, *dummy);
	Afflict(*acolyte, WastingPlagueId, *dummy);

	Afflict(*acolyte, CurseOfFrailtyId, *dummy);
	CHECK(RunUntil([&] { return dummy->HasAuraSpell(LingeringDreadAuraId); }));
	CHECK_FALSE(dummy->HasAuraSpell(GraspingDreadRootId));

	Afflict(*acolyte, CurseOfTheMireId, *dummy);
	CHECK(RunUntil([&] { return dummy->HasAuraSpell(GraspingDreadRootId); }));
	CHECK_FALSE(dummy->HasAuraSpell(CurseOfFrailtyId));

	Afflict(*acolyte, TangledTongueId, *dummy);
	CHECK_FALSE(dummy->HasAuraSpell(CurseOfTheMireId));
	CHECK(dummy->GetCastingSpeedMultiplier() == Approx(1.3f));

	CHECK(dummy->HasAuraSpell(CorruptingTouchId));
	CHECK(dummy->HasAuraSpell(WastingPlagueId));
}

TEST_CASE_METHOD(AcolyteKitFixture, "Rot Field and its talents afflict who stands in it", "[acolyte_kit]")
{
	REQUIRE_REAL_DATA();
	SpeedUp({ RotFieldId }, 10);
	const auto acolyte = SpawnCharacter(Acolyte);
	const auto dummy = Spawn(TrainingDummyUnitId, Vector3(10.0f, 0.0f, 0.0f));
	const CastPacketLog log(*acolyte);

	Cast(*acolyte, RotFieldId, dummy.get());
	REQUIRE(RunUntil([&] { return log.CountGone(RotFieldTickId) >= 2; }));
	CHECK(dummy->GetHealth() < dummy->GetMaxHealth());
	CHECK_FALSE(dummy->HasAuraSpell(CreepingRotSlowId));
	CHECK_FALSE(dummy->HasAuraSpell(CorruptingTouchId));

	acolyte->AddSpell(CreepingRotId);
	acolyte->AddSpell(MiasmaId);
	Cast(*acolyte, RotFieldId, dummy.get());
	CHECK(RunUntil([&] { return dummy->HasAuraSpell(CreepingRotSlowId); }));
	REQUIRE(RunUntil([&] { return dummy->HasAuraSpell(CorruptingTouchId); }));
	CHECK(FindAura(*dummy, CorruptingTouchId)->GetCasterId() == acolyte->GetGuid());
}

TEST_CASE_METHOD(AcolyteKitFixture, "Embrace of Dread raises the damage of Wasting Plague by a fifth", "[acolyte_kit]")
{
	REQUIRE_REAL_DATA();
	SpeedUp({ WastingPlagueId }, 10);
	const auto acolyte = SpawnCharacter(Acolyte);

	const auto firstTick = [&](const Vector3& position)
	{
		const auto dummy = Spawn(TrainingDummyUnitId, position);
		const uint32 health = dummy->GetMaxHealth();
		dummy->Set<uint32>(object_fields::Health, health);
		Afflict(*acolyte, WastingPlagueId, *dummy);
		REQUIRE(RunUntil([&] { return dummy->GetHealth() < health; }));
		const uint32 damage = health - dummy->GetHealth();
		world->RemoveGameObject(*dummy);
		return damage;
	};

	const uint32 plain = firstTick(Vector3(10.0f, 0.0f, 5.0f));
	Cast(*acolyte, EmbraceOfDreadId, nullptr);
	REQUIRE(acolyte->HasAuraSpell(EmbraceOfDreadId));
	CHECK(firstTick(Vector3(10.0f, 0.0f, -5.0f)) == Approx(plain * 1.2).margin(1.0));
}

TEST_CASE_METHOD(AcolyteKitFixture, "Who hits an acolyte with Venomous Backlash in melee catches Wasting Plague", "[acolyte_kit]")
{
	REQUIRE_REAL_DATA();
	Spell(VenomousBacklashId).set_procchance(100);
	const auto acolyte = SpawnCharacter(Acolyte);
	const auto bandit = Spawn(ForestBanditUnitId, Vector3(3.0f, 0.0f, 0.0f));
	acolyte->AddSpell(VenomousBacklashId);

	acolyte->TriggerProcEvent(spell_proc_flags::TakenMeleeAutoAttack, bandit.get(), 10, proc_ex_flags::NormalHit, spell_school::Normal, false, 0);
	REQUIRE(RunUntil([&] { return bandit->HasAuraSpell(WastingPlagueId); }));
	CHECK(FindAura(*bandit, WastingPlagueId)->GetCasterId() == acolyte->GetGuid());
}

TEST_CASE_METHOD(AcolyteKitFixture, "Wail of the Lost fears three enemies nearby", "[acolyte_kit]")
{
	REQUIRE_REAL_DATA();
	const auto acolyte = SpawnCharacter(Acolyte);
	std::vector<std::shared_ptr<GameCreatureS>> bandits;
	for (const float z : { -3.0f, -1.0f, 1.0f, 3.0f })
	{
		bandits.push_back(Spawn(ForestBanditUnitId, Vector3(3.0f, 0.0f, z)));
	}

	Cast(*acolyte, WailOfTheLostId, nullptr);
	const auto feared = [&]
	{
		return std::count_if(bandits.begin(), bandits.end(), [](const auto& bandit) { return bandit->IsFeared(); });
	};
	CHECK(RunUntil([&] { return feared() >= 3; }));
	Settle();
	CHECK(feared() == 3);
}

TEST_CASE_METHOD(AcolyteKitFixture, "Plaguebearer spreads the acolyte's Corrupting Touch to two enemies around its dead victim", "[acolyte_kit]")
{
	REQUIRE_REAL_DATA();
	const auto acolyte = SpawnCharacter(Acolyte);
	const auto victim = Spawn(ForestBanditUnitId, Vector3(10.0f, 0.0f, 0.0f));
	std::vector<std::shared_ptr<GameCreatureS>> dummies;
	for (const float z : { -3.0f, 2.0f, 4.0f })
	{
		dummies.push_back(Spawn(TrainingDummyUnitId, Vector3(10.0f, 0.0f, z)));
	}
	const auto afflicted = [&]
	{
		return std::count_if(dummies.begin(), dummies.end(), [](const auto& dummy) { return dummy->HasAuraSpell(CorruptingTouchId); });
	};

	acolyte->AddSpell(PlaguebearerId);
	Afflict(*acolyte, CorruptingTouchId, *victim);
	victim->Damage(victim->GetHealth(), spell_school::Normal, acolyte.get(), damage_type::MagicalAbility);
	REQUIRE_FALSE(victim->IsAlive());

	CHECK(RunUntil([&] { return afflicted() >= 2; }));
	Settle();
	CHECK(afflicted() == 2);
}
