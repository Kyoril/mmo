// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Rules the shipped spells and area triggers opt into with a flag of their own, where a missing flag
// goes unnoticed: running stops a cast, standing up ends resting and drinking, a campfire burns,
// Battlecry is on a character only once.

#include "real_data_fixture.h"

#include "game_server/world/regular_update.h"
#include "math/vector3.h"

using namespace mmo;
using namespace mmo::real_data;

namespace
{
	constexpr uint32 BattlecryId = 9;
	constexpr uint32 ElixirOfMightId = 40;
	constexpr uint32 DrinkId = 59;
	constexpr uint32 ResurrectionId = 179;
	constexpr uint32 RestingId = 247;
	constexpr uint32 HymnOfDawnId = 1203;
	constexpr uint32 BurningId = 1450;

	/// The attribute Battlecry raises (attributes.data)
	constexpr uint8 Might = 5;
	constexpr uint64 PartyId = 77;
	constexpr GameTime BattlecryDuration = 120000;

	uint32 CountAuras(const GameUnitS& unit, const uint32 spellId)
	{
		uint32 count = 0;
		unit.ForEachAura([&count, spellId](const AuraContainer& aura)
			{
				if (aura.GetSpellId() == spellId)
				{
					++count;
				}
			});
		return count;
	}

	/// The Might all auras of the unit add together.
	int32 MightFromAuras(const GameUnitS& unit)
	{
		return static_cast<int32>(unit.GetModifierValue(GameUnitS::GetUnitModByStat(Might), unit_mod_type::TotalValue));
	}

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

TEST_CASE_METHOD(RealDataFixture, "Battlecry is unique per target without a stacking category", "[shipped_spells][battlecry]")
{
	REQUIRE_REAL_DATA();
	const proto::SpellEntry& battlecry = Spell(BattlecryId);
	CHECK(battlecry.stacking_rule() == static_cast<uint32>(SpellStackingRule::UniquePerTarget));
	CHECK(battlecry.stacking_category_id() == 0);
}

TEST_CASE_METHOD(RealDataFixture, "Battlecry of several warriors does not add up", "[shipped_spells][battlecry]")
{
	REQUIRE_REAL_DATA();

	// 10 Might from a warrior of level 1, 12 from level 5 on
	const auto weak = SpawnCharacter(Warrior, 1);
	const auto strong = SpawnCharacter(Warrior, 5, Vector3(2.0f, 0.0f, 0.0f));
	const auto equal = SpawnCharacter(Warrior, 5, Vector3(0.0f, 0.0f, 2.0f));
	const auto mage = SpawnCharacter(Mage, 5, Vector3(2.0f, 0.0f, 2.0f));
	const auto party = { weak, strong, equal, mage };
	for (const auto& member : party)
	{
		member->SetGroupId(PartyId);
		REQUIRE(MightFromAuras(*member) == 0);
	}

	const auto checkParty = [&](const GamePlayerS& caster, const int32 might)
	{
		for (const auto& member : party)
		{
			INFO("member " << member->GetGuid());
			CHECK(CountAuras(*member, BattlecryId) == 1);
			CHECK(member->HasAuraSpellFromCaster(BattlecryId, caster.GetGuid()));
			CHECK(MightFromAuras(*member) == might);
		}
	};

	Cast(*weak, BattlecryId, nullptr);
	checkParty(*weak, 10);

	// A stronger one replaces it, and so does one of the same strength: the last cast counts.
	Cast(*strong, BattlecryId, nullptr);
	checkParty(*strong, 12);
	Cast(*equal, BattlecryId, nullptr);
	checkParty(*equal, 12);

	// A weaker one leaves the stronger one alone.
	Cast(*weak, BattlecryId, nullptr);
	checkParty(*equal, 12);

	// Other spells that raise Might still count on top.
	Cast(*mage, ElixirOfMightId, nullptr);
	CHECK(CountAuras(*mage, BattlecryId) == 1);
	CHECK(MightFromAuras(*mage) == 16);
}

TEST_CASE_METHOD(RealDataFixture, "A new Battlecry lasts its full duration", "[shipped_spells][battlecry]")
{
	REQUIRE_REAL_DATA();
	const auto first = SpawnCharacter(Warrior, 5);
	const auto second = SpawnCharacter(Warrior, 5, Vector3(2.0f, 0.0f, 0.0f));
	first->SetGroupId(PartyId);
	second->SetGroupId(PartyId);

	// The first warrior's Battlecry is about to run out.
	const proto::SpellEntry& battlecry = Spell(BattlecryId);
	{
		// Only the unit may keep the container: an aura stops working when it is destroyed.
		auto old = std::make_shared<AuraContainer>(*first, first->GetGuid(), battlecry, BattlecryDuration, 0);
		old->AddAuraEffect(battlecry.effects(0), 12);
		old->SetInitialRemainingTime(20000);
		first->ApplyAura(std::move(old));
	}
	REQUIRE(FindAura(*first, BattlecryId));
	REQUIRE(FindAura(*first, BattlecryId)->GetRemainingTime() <= 20000);

	GamePlayerS* caster = nullptr;
	SECTION("Cast by the same warrior")
	{
		caster = first.get();
	}

	SECTION("Cast by another warrior")
	{
		caster = second.get();
	}

	Cast(*caster, BattlecryId, nullptr);
	CHECK(CountAuras(*first, BattlecryId) == 1);
	CHECK(MightFromAuras(*first) == 12);
	const AuraContainer* aura = FindAura(*first, BattlecryId);
	REQUIRE(aura);
	CHECK(aura->GetCasterId() == caster->GetGuid());
	CHECK(aura->GetRemainingTime() > BattlecryDuration - 20000);
	CHECK(aura->GetRemainingTime() <= BattlecryDuration);
}
