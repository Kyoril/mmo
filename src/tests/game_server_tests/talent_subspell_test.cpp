// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// A talent rank spell may be a passive whose TriggerSpell effects cast hidden passive sub-spells on
// the caster (Weapon Mastery: one sub-spell per weapon type). The sub-auras live and die with the
// talent: unlearning, resetting or replacing the rank removes them, re-learning creates them once.

#include "game_server/spells/aura_container.h"
#include "game/aura.h"
#include "shared/proto_data/items.pb.h"
#include "shared/proto_data/spells.pb.h"
#include "shared/proto_data/talents.pb.h"

#include "catch.hpp"
#include "persistent_pet_fixture.h"
#include "weapon_test_helpers.h"

using namespace mmo;

namespace
{
	constexpr uint32 TabId = 40;
	constexpr uint32 MasteryTalentId = 40;
	constexpr uint32 SpearTalentId = 41;

	constexpr uint32 SubAId = 780;
	constexpr uint32 SubBId = 781;
	constexpr uint32 SubCId = 782;
	constexpr uint32 SpearSubId = 783;
	constexpr uint32 RankOneId = 784;
	constexpr uint32 RankTwoId = 785;
	constexpr uint32 SpearRankId = 786;

	constexpr uint32 SpearItemId = 1510;

	struct TalentSubSpellFixture : pet_tests::PersistentPetFixture
	{
		TalentSubSpellFixture()
		{
			for (int i = 0; i < mainClass->classlevels_size(); ++i)
			{
				mainClass->mutable_classlevels(i)->set_talentpoints(5);
			}

			auto* tab = project.talentTabs.add(TabId);
			tab->set_name("Test");
			tab->set_class_id(pet_tests::MainClassId);

			AddSubSpell(SubAId, 0);
			AddSubSpell(SubBId, 0);
			AddSubSpell(SubCId, 0);
			AddSubSpell(SpearSubId, 1u << weapon_tests::SubSpear);

			AddRankSpell(RankOneId, { SubAId, SubBId });
			AddRankSpell(RankTwoId, { SubCId });
			AddRankSpell(SpearRankId, { SpearSubId });

			auto* mastery = project.talents.add(MasteryTalentId);
			mastery->set_tab(TabId);
			mastery->set_row(0);
			mastery->set_column(0);
			mastery->add_ranks(RankOneId);
			mastery->add_ranks(RankTwoId);

			auto* spear = project.talents.add(SpearTalentId);
			spear->set_tab(TabId);
			spear->set_row(0);
			spear->set_column(1);
			spear->add_ranks(SpearRankId);

			spearItem = weapon_tests::AddEquipItem(project, SpearItemId, weapon_tests::ClassWeapon, weapon_tests::SubSpear, weapon_tests::SpearProficiency);
		}

		proto::SpellEntry* AddPassive(const uint32 id)
		{
			auto* spell = project.spells.add(id);
			spell->set_name("Talent Sub Spell");
			spell->set_baseid(id);
			spell->add_attributes(spell_attributes::Passive);
			spell->add_attributes(0);
			return spell;
		}

		/// A hidden passive applying a dummy aura on its caster, optionally bound to a weapon subclass mask.
		void AddSubSpell(const uint32 id, const uint32 weaponMask)
		{
			auto* spell = AddPassive(id);
			if (weaponMask != 0)
			{
				spell->set_itemclass(weapon_tests::ClassWeapon);
				spell->set_itemsubclassmask(weaponMask);
			}

			auto* effect = spell->add_effects();
			effect->set_index(0);
			effect->set_type(spell_effects::ApplyAura);
			effect->set_aura(aura_type::Dummy);
			effect->set_targeta(spell_effect_targets::Caster);
		}

		/// A passive talent rank whose TriggerSpell effects cast the sub-spells on the caster.
		void AddRankSpell(const uint32 id, const std::vector<uint32>& subSpells)
		{
			auto* spell = AddPassive(id);
			int index = 0;
			for (const uint32 subSpell : subSpells)
			{
				auto* effect = spell->add_effects();
				effect->set_index(index++);
				effect->set_type(spell_effects::TriggerSpell);
				effect->set_triggerspell(subSpell);
				effect->set_targeta(spell_effect_targets::Caster);
			}
		}

		static uint32 CountAuras(const GameUnitS& unit, const uint32 spellId)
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

		static const AuraContainer* FindAura(const GameUnitS& unit, const uint32 spellId)
		{
			const AuraContainer* found = nullptr;
			unit.ForEachAura([&found, spellId](const AuraContainer& aura)
				{
					if (aura.GetSpellId() == spellId)
					{
						found = &aura;
					}
				});
			return found;
		}

		/// Runs the deferred trigger casts.
		void Settle()
		{
			RunFor(std::chrono::milliseconds(50));
		}

		proto::ItemEntry* spearItem = nullptr;
	};
}

TEST_CASE_METHOD(TalentSubSpellFixture, "A talent's triggered sub-auras are created on learning and removed on reset", "[talent_subspells]")
{
	const auto player = SpawnPlayer();
	REQUIRE(player->LearnTalent(MasteryTalentId, 0));
	Settle();
	CHECK(CountAuras(*player, SubAId) == 1);
	CHECK(CountAuras(*player, SubBId) == 1);

	// Sub-spells are cast, not learned: they never reach the known-spell list.
	CHECK_FALSE(player->HasSpell(SubAId));
	CHECK_FALSE(player->HasSpell(SubBId));

	player->ResetTalents();
	Settle();
	CHECK(CountAuras(*player, SubAId) == 0);
	CHECK(CountAuras(*player, SubBId) == 0);

	REQUIRE(player->LearnTalent(MasteryTalentId, 0));
	Settle();
	CHECK(CountAuras(*player, SubAId) == 1);
	CHECK(CountAuras(*player, SubBId) == 1);
}

TEST_CASE_METHOD(TalentSubSpellFixture, "A reset right after learning leaves no sub-aura behind", "[talent_subspells]")
{
	// The trigger casts are deferred: the reset runs before they do.
	const auto player = SpawnPlayer();
	REQUIRE(player->LearnTalent(MasteryTalentId, 0));
	player->ResetTalents();
	Settle();
	CHECK(CountAuras(*player, SubAId) == 0);
	CHECK(CountAuras(*player, SubBId) == 0);
}

TEST_CASE_METHOD(TalentSubSpellFixture, "The next talent rank replaces the previous rank's sub-auras", "[talent_subspells]")
{
	const auto player = SpawnPlayer();
	REQUIRE(player->LearnTalent(MasteryTalentId, 0));
	Settle();
	REQUIRE(CountAuras(*player, SubAId) == 1);

	REQUIRE(player->LearnTalent(MasteryTalentId, 1));
	Settle();
	CHECK(CountAuras(*player, SubAId) == 0);
	CHECK(CountAuras(*player, SubBId) == 0);
	CHECK(CountAuras(*player, SubCId) == 1);
}

TEST_CASE_METHOD(TalentSubSpellFixture, "A weapon-bound sub-aura starts suspended, follows the weapon and is removed on reset", "[talent_subspells]")
{
	const auto player = SpawnPlayer();
	player->AddProficiency(weapon_tests::SpearProficiency);
	REQUIRE(player->LearnTalent(SpearTalentId, 0));
	Settle();

	const AuraContainer* aura = FindAura(*player, SpearSubId);
	REQUIRE(aura);
	CHECK(CountAuras(*player, SpearSubId) == 1);
	CHECK_FALSE(aura->IsApplied());

	weapon_tests::Equip(*player, project, *spearItem, player_equipment_slots::Mainhand);
	player->RefreshWeaponBoundAuras();
	aura = FindAura(*player, SpearSubId);
	REQUIRE(aura);
	CHECK(aura->IsApplied());

	REQUIRE(player->GetInventory().RemoveItem(InventorySlot::FromRelative(player_inventory_slots::Bag_0, player_equipment_slots::Mainhand).GetAbsolute()) == inventory_change_failure::Okay);
	player->RefreshWeaponBoundAuras();
	aura = FindAura(*player, SpearSubId);
	REQUIRE(aura);
	CHECK_FALSE(aura->IsApplied());

	player->ResetTalents();
	Settle();
	CHECK(CountAuras(*player, SpearSubId) == 0);
}

TEST_CASE_METHOD(TalentSubSpellFixture, "Restoring talents on login creates the sub-auras exactly once", "[talent_subspells]")
{
	const auto player = SpawnPlayer();
	player->InitializeTalents({ { MasteryTalentId, 1 }, { SpearTalentId, 0 } });
	Settle();
	CHECK(CountAuras(*player, SubAId) == 0);
	CHECK(CountAuras(*player, SubCId) == 1);
	CHECK(CountAuras(*player, SpearSubId) == 1);

	// Sub-auras are passive and therefore never persisted: nothing comes back next to the fresh casts.
	for (const auto& persisted : player->GetPersistentAuras())
	{
		CHECK(persisted.spellId != SubCId);
		CHECK(persisted.spellId != SpearSubId);
	}
}
