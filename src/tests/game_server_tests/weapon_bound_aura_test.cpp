// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Weapon-bound auras follow the equipped weapon: own buffs and debuffs the player put on enemies
// go away when the weapon type changes, weapon-bound passives are suspended without the weapon.

#include "game_server/spells/aura_container.h"
#include "game/aura.h"
#include "shared/proto_data/items.pb.h"
#include "shared/proto_data/spells.pb.h"

#include "catch.hpp"
#include "persistent_pet_fixture.h"
#include "weapon_test_helpers.h"

using namespace mmo;

namespace
{
	constexpr uint32 SpearBuffId = 720;
	constexpr uint32 SwordDebuffId = 721;
	constexpr uint32 SpearPassiveId = 722;
	constexpr uint32 SpearProcPassiveId = 723;
	constexpr uint32 ProcBuffId = 724;
	constexpr uint32 MomentumId = 725;

	constexpr uint32 SpearAId = 1500;
	constexpr uint32 SpearBId = 1501;
	constexpr uint32 SwordId = 1502;

	constexpr GameTime AuraDuration = 30000;

	struct WeaponBoundAuraFixture : pet_tests::PersistentPetFixture
	{
		WeaponBoundAuraFixture()
		{
			spearA = weapon_tests::AddEquipItem(project, SpearAId, weapon_tests::ClassWeapon, weapon_tests::SubSpear, weapon_tests::SpearProficiency);
			spearA->set_durability(50);
			spearB = weapon_tests::AddEquipItem(project, SpearBId, weapon_tests::ClassWeapon, weapon_tests::SubSpear, weapon_tests::SpearProficiency);
			sword = weapon_tests::AddEquipItem(project, SwordId, weapon_tests::ClassWeapon, weapon_tests::SubTwoHandSword);

			AddWeaponSpell(SpearBuffId, 0, 1u << weapon_tests::SubSpear);
			AddWeaponSpell(SwordDebuffId, 0, 1u << weapon_tests::SubTwoHandSword);

			auto* passive = AddWeaponSpell(SpearPassiveId, spell_attributes::Passive, 1u << weapon_tests::SubSpear);
			auto* passiveEffect = passive->add_effects();
			passiveEffect->set_index(0);
			passiveEffect->set_type(spell_effects::ApplyAura);
			passiveEffect->set_aura(aura_type::ModAttackSpeed);
			passiveEffect->set_basepoints(10);
			passiveEffect->set_targeta(spell_effect_targets::Caster);

			auto* procPassive = AddWeaponSpell(SpearProcPassiveId, spell_attributes::Passive, 1u << weapon_tests::SubSpear);
			procPassive->set_procchance(100);
			procPassive->set_procflags(spell_proc_flags::DoneMeleeAutoAttack);
			auto* procEffect = procPassive->add_effects();
			procEffect->set_index(0);
			procEffect->set_type(spell_effects::ApplyAura);
			procEffect->set_aura(aura_type::ProcTriggerSpell);
			procEffect->set_triggerspell(ProcBuffId);
			procEffect->set_targeta(spell_effect_targets::Caster);

			auto* procBuff = AddWeaponSpell(ProcBuffId, 0, 0);
			procBuff->set_itemclass(0);
			procBuff->set_duration(10000);
			auto* procBuffEffect = procBuff->add_effects();
			procBuffEffect->set_index(0);
			procBuffEffect->set_type(spell_effects::ApplyAura);
			procBuffEffect->set_aura(aura_type::Dummy);
			procBuffEffect->set_targeta(spell_effect_targets::Caster);

			auto* momentum = AddWeaponSpell(MomentumId, 0, 0);
			momentum->set_itemclass(0);
			momentum->set_stackamount(5);
			momentum->set_stack_reset_policy(1);
			momentum->set_duration(static_cast<uint32>(AuraDuration));
		}

		proto::SpellEntry* AddWeaponSpell(const uint32 id, const uint32 attributes, const uint32 mask)
		{
			auto* spell = project.spells.add(id);
			spell->set_name("Weapon Bound");
			spell->set_baseid(id);
			spell->add_attributes(attributes);
			spell->add_attributes(0);
			spell->set_itemclass(weapon_tests::ClassWeapon);
			spell->set_itemsubclassmask(mask);
			return spell;
		}

		/// Puts an aura of the spell, cast by the caster, on the target.
		void ApplyFrom(const GameUnitS& caster, GameUnitS& target, const uint32 spellId)
		{
			auto aura = std::make_shared<AuraContainer>(target, caster.GetGuid(), *project.spells.getById(spellId), AuraDuration, 0);
			target.ApplyAura(std::move(aura));
		}

		std::shared_ptr<GamePlayerS> SpawnArmedPlayer(const proto::ItemEntry& weapon)
		{
			auto player = SpawnPlayer(4);
			player->AddProficiency(weapon_tests::SpearProficiency);
			weapon_tests::Equip(*player, project, weapon, player_equipment_slots::Mainhand);
			return player;
		}

		static void Unequip(GamePlayerS& player)
		{
			REQUIRE(player.GetInventory().RemoveItem(MainhandSlot()) == inventory_change_failure::Okay);
		}

		static uint16 MainhandSlot()
		{
			return InventorySlot::FromRelative(player_inventory_slots::Bag_0, player_equipment_slots::Mainhand).GetAbsolute();
		}

		/// Breaks the main hand item the way durability-loss code would: remove its stats, then drop durability to 0.
		static void BreakMainhand(GamePlayerS& player)
		{
			const auto item = player.GetInventory().GetItemAtSlot(MainhandSlot());
			REQUIRE(item);
			player.ApplyItemStats(*item, false);
			item->Set<uint32>(object_fields::Durability, 0);
			REQUIRE(item->IsBroken());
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

		proto::ItemEntry* spearA = nullptr;
		proto::ItemEntry* spearB = nullptr;
		proto::ItemEntry* sword = nullptr;
	};
}

TEST_CASE_METHOD(WeaponBoundAuraFixture, "Changing to another weapon type removes own weapon-bound buffs", "[weapon_req]")
{
	const auto player = SpawnArmedPlayer(*spearA);
	ApplyFrom(*player, *player, SpearBuffId);
	REQUIRE(player->HasAuraSpell(SpearBuffId));

	Unequip(*player);
	weapon_tests::Equip(*player, project, *sword, player_equipment_slots::Mainhand);
	player->RefreshWeaponBoundAuras();

	CHECK_FALSE(player->HasAuraSpell(SpearBuffId));
}

TEST_CASE_METHOD(WeaponBoundAuraFixture, "Swapping to a weapon of the same subclass keeps weapon-bound auras", "[weapon_req]")
{
	const auto player = SpawnArmedPlayer(*spearA);
	ApplyFrom(*player, *player, SpearBuffId);
	ApplyFrom(*player, *player, SpearBuffId);
	const AuraContainer* before = FindAura(*player, SpearBuffId);
	REQUIRE(before);
	const uint32 stacks = before->GetStackCount();

	Unequip(*player);
	weapon_tests::Equip(*player, project, *spearB, player_equipment_slots::Mainhand);
	player->RefreshWeaponBoundAuras();

	const AuraContainer* after = FindAura(*player, SpearBuffId);
	REQUIRE(after);
	CHECK(after == before);
	CHECK(after->GetStackCount() == stacks);
}

TEST_CASE_METHOD(WeaponBoundAuraFixture, "A weapon that loses its proficiency counts as unequipped", "[weapon_req]")
{
	const auto player = SpawnArmedPlayer(*spearA);
	ApplyFrom(*player, *player, SpearBuffId);
	REQUIRE(player->HasAuraSpell(SpearBuffId));

	player->RemoveProficiency(weapon_tests::SpearProficiency);
	player->RefreshWeaponBoundAuras();

	CHECK_FALSE(player->HasAuraSpell(SpearBuffId));
}

TEST_CASE_METHOD(WeaponBoundAuraFixture, "Weapon-bound debuffs on enemies are removed when the caster swaps", "[weapon_req]")
{
	const auto player = SpawnArmedPlayer(*sword);
	const auto creature = SpawnCreature(*boarUnit);
	ApplyFrom(*player, *creature, SwordDebuffId);
	REQUIRE(creature->HasAuraSpellFromCaster(SwordDebuffId, player->GetGuid()));

	Unequip(*player);
	weapon_tests::Equip(*player, project, *spearA, player_equipment_slots::Mainhand);
	player->RefreshWeaponBoundAuras();

	CHECK_FALSE(creature->HasAuraSpellFromCaster(SwordDebuffId, player->GetGuid()));
	CHECK(player->GetWeaponBoundAuraTargets().empty());
}

TEST_CASE_METHOD(WeaponBoundAuraFixture, "Only the swapping caster's weapon-bound debuff is removed", "[weapon_req]")
{
	const auto playerA = SpawnArmedPlayer(*sword);
	const auto playerB = SpawnArmedPlayer(*sword);
	const auto creature = SpawnCreature(*boarUnit);
	ApplyFrom(*playerA, *creature, SwordDebuffId);
	ApplyFrom(*playerB, *creature, SwordDebuffId);
	REQUIRE(creature->HasAuraSpellFromCaster(SwordDebuffId, playerA->GetGuid()));
	REQUIRE(creature->HasAuraSpellFromCaster(SwordDebuffId, playerB->GetGuid()));

	Unequip(*playerA);
	weapon_tests::Equip(*playerA, project, *spearA, player_equipment_slots::Mainhand);
	playerA->RefreshWeaponBoundAuras();

	CHECK_FALSE(creature->HasAuraSpellFromCaster(SwordDebuffId, playerA->GetGuid()));
	CHECK(creature->HasAuraSpellFromCaster(SwordDebuffId, playerB->GetGuid()));
}

TEST_CASE_METHOD(WeaponBoundAuraFixture, "A debuff whose requirement still holds keeps its target tracked", "[weapon_req]")
{
	const auto player = SpawnArmedPlayer(*sword);
	const auto creature = SpawnCreature(*boarUnit);
	ApplyFrom(*player, *creature, SwordDebuffId);

	player->RefreshWeaponBoundAuras();

	CHECK(creature->HasAuraSpellFromCaster(SwordDebuffId, player->GetGuid()));
	CHECK(player->GetWeaponBoundAuraTargets().size() == 1);
}

TEST_CASE_METHOD(WeaponBoundAuraFixture, "Expired tracked targets are skipped on revalidation", "[weapon_req]")
{
	const auto player = SpawnArmedPlayer(*sword);
	std::weak_ptr<GameCreatureS> weakCreature;
	{
		auto creature = SpawnCreature(*boarUnit);
		ApplyFrom(*player, *creature, SwordDebuffId);
		weakCreature = creature;
		world->RemoveGameObject(*creature);
	}
	REQUIRE(RunUntil([&] { return weakCreature.expired(); }));
	REQUIRE(player->GetWeaponBoundAuraTargets().size() == 1);

	Unequip(*player);
	weapon_tests::Equip(*player, project, *spearA, player_equipment_slots::Mainhand);
	player->RefreshWeaponBoundAuras();

	CHECK(player->GetWeaponBoundAuraTargets().empty());
}

TEST_CASE_METHOD(WeaponBoundAuraFixture, "Despawned tracked targets are pruned on the next weapon-bound application", "[weapon_req]")
{
	const auto player = SpawnArmedPlayer(*sword);
	std::weak_ptr<GameCreatureS> weakCreature;
	{
		auto creature = SpawnCreature(*boarUnit);
		ApplyFrom(*player, *creature, SwordDebuffId);
		weakCreature = creature;
		world->RemoveGameObject(*creature);
	}
	REQUIRE(RunUntil([&] { return weakCreature.expired(); }));
	REQUIRE(player->GetWeaponBoundAuraTargets().size() == 1);

	const auto other = SpawnCreature(*boarUnit);
	ApplyFrom(*player, *other, SwordDebuffId);
	ApplyFrom(*player, *other, SwordDebuffId);

	REQUIRE(player->GetWeaponBoundAuraTargets().size() == 1);
	CHECK(player->GetWeaponBoundAuraTargets().front().lock() == other);
}

TEST_CASE_METHOD(WeaponBoundAuraFixture, "A weapon-bound passive is suspended without its weapon and resumes with it", "[weapon_req]")
{
	const auto player = SpawnArmedPlayer(*spearA);
	player->AddSpell(SpearPassiveId);
	const AuraContainer* passive = FindAura(*player, SpearPassiveId);
	REQUIRE(passive);
	REQUIRE(passive->IsApplied());

	Unequip(*player);
	player->RefreshWeaponBoundAuras();
	CHECK(FindAura(*player, SpearPassiveId) == passive);
	CHECK_FALSE(passive->IsApplied());
	CHECK(player->HasSpell(SpearPassiveId));

	weapon_tests::Equip(*player, project, *spearB, player_equipment_slots::Mainhand);
	player->RefreshWeaponBoundAuras();
	CHECK(FindAura(*player, SpearPassiveId) == passive);
	CHECK(passive->IsApplied());
}

TEST_CASE_METHOD(WeaponBoundAuraFixture, "Unlearning a suspended weapon-bound passive removes its aura", "[weapon_req]")
{
	const auto player = SpawnPlayer(4);
	player->AddSpell(SpearPassiveId);
	REQUIRE(FindAura(*player, SpearPassiveId));

	player->RemoveSpell(SpearPassiveId);

	CHECK(FindAura(*player, SpearPassiveId) == nullptr);
}

TEST_CASE_METHOD(WeaponBoundAuraFixture, "A weapon-bound buff restored on login without a weapon is removed after spawning", "[weapon_req]")
{
	const auto player = SpawnPlayer(4, false);
	ApplyFrom(*player, *player, SpearBuffId);
	REQUIRE(player->HasAuraSpell(SpearBuffId));

	world->AddGameObject(*player);

	CHECK(RunUntil([&] { return !player->HasAuraSpell(SpearBuffId); }, std::chrono::milliseconds(500)));
}

TEST_CASE_METHOD(WeaponBoundAuraFixture, "Learning the weapon proficiency resumes a suspended weapon-bound passive", "[weapon_req]")
{
	const auto player = SpawnPlayer(4);
	weapon_tests::Equip(*player, project, *spearA, player_equipment_slots::Mainhand);
	player->AddSpell(SpearPassiveId);
	player->RefreshWeaponBoundAuras();

	const AuraContainer* passive = FindAura(*player, SpearPassiveId);
	REQUIRE(passive);
	REQUIRE_FALSE(passive->IsApplied());

	player->AddProficiency(weapon_tests::SpearProficiency);

	CHECK(RunUntil([&] { return passive->IsApplied(); }, std::chrono::milliseconds(500)));
}

TEST_CASE_METHOD(WeaponBoundAuraFixture, "A suspended weapon-bound proc talent does not proc", "[weapon_req]")
{
	const auto creature = SpawnCreature(*boarUnit);

	SECTION("with the spear the talent procs")
	{
		const auto player = SpawnArmedPlayer(*spearA);
		player->AddSpell(SpearProcPassiveId);
		player->TriggerProcEvent(spell_proc_flags::DoneMeleeAutoAttack, creature.get(), 10, spell_proc_flags_ex::NormalHit);
		CHECK(RunUntil([&] { return player->HasAuraSpell(ProcBuffId); }, std::chrono::milliseconds(500)));
	}

	SECTION("with a two-handed sword the talent is suspended")
	{
		const auto player = SpawnArmedPlayer(*sword);
		player->AddSpell(SpearProcPassiveId);
		player->RefreshWeaponBoundAuras();
		player->TriggerProcEvent(spell_proc_flags::DoneMeleeAutoAttack, creature.get(), 10, spell_proc_flags_ex::NormalHit);
		RunFor(std::chrono::milliseconds(100));
		CHECK_FALSE(player->HasAuraSpell(ProcBuffId));
	}
}

TEST_CASE_METHOD(WeaponBoundAuraFixture, "A weapon-bound passive learned without its weapon starts suspended", "[weapon_req]")
{
	const auto player = SpawnPlayer(4);
	player->AddSpell(SpearPassiveId);

	const AuraContainer* passive = FindAura(*player, SpearPassiveId);
	REQUIRE(passive);
	CHECK_FALSE(passive->IsApplied());
}

TEST_CASE_METHOD(WeaponBoundAuraFixture, "Weapon-slot stat changes arm the deferred revalidation", "[weapon_req]")
{
	const auto player = SpawnArmedPlayer(*spearA);
	ApplyFrom(*player, *player, SpearBuffId);
	io.restart();
	io.poll();
	REQUIRE(player->HasAuraSpell(SpearBuffId));

	Unequip(*player);
	weapon_tests::Equip(*player, project, *sword, player_equipment_slots::Mainhand);
	CHECK(player->HasAuraSpell(SpearBuffId));

	CHECK(RunUntil([&] { return !player->HasAuraSpell(SpearBuffId); }, std::chrono::milliseconds(500)));
}

TEST_CASE_METHOD(WeaponBoundAuraFixture, "Momentum-style stacking refreshes duration at max stacks", "[weapon_req]")
{
	const auto player = SpawnPlayer(4);
	for (int i = 0; i < 5; ++i)
	{
		ApplyFrom(*player, *player, MomentumId);
	}

	const AuraContainer* momentum = FindAura(*player, MomentumId);
	REQUIRE(momentum);
	REQUIRE(momentum->GetStackCount() == 5);

	RunFor(std::chrono::milliseconds(100));
	const GameTime remainingBefore = momentum->GetRemainingTime();
	REQUIRE(remainingBefore < AuraDuration);

	ApplyFrom(*player, *player, MomentumId);
	CHECK(FindAura(*player, MomentumId) == momentum);
	CHECK(momentum->GetStackCount() == 5);
	CHECK(momentum->GetRemainingTime() > remainingBefore);
	CHECK(momentum->GetRemainingTime() > AuraDuration - 1000);
}

TEST_CASE_METHOD(WeaponBoundAuraFixture, "A broken weapon removes weapon-bound auras on revalidation", "[weapon_req]")
{
	const auto player = SpawnArmedPlayer(*spearA);
	player->AddSpell(SpearPassiveId);
	ApplyFrom(*player, *player, SpearBuffId);
	const AuraContainer* passive = FindAura(*player, SpearPassiveId);
	REQUIRE(passive);
	REQUIRE(passive->IsApplied());
	REQUIRE(player->HasAuraSpell(SpearBuffId));

	BreakMainhand(*player);

	CHECK(RunUntil([&] { return !player->HasAuraSpell(SpearBuffId); }, std::chrono::milliseconds(500)));
	CHECK(FindAura(*player, SpearPassiveId) == passive);
	CHECK_FALSE(passive->IsApplied());
}

TEST_CASE_METHOD(WeaponBoundAuraFixture, "Repairing a broken weapon restores weapon-bound passives", "[weapon_req]")
{
	const auto player = SpawnArmedPlayer(*spearA);
	player->AddSpell(SpearPassiveId);
	const AuraContainer* passive = FindAura(*player, SpearPassiveId);
	REQUIRE(passive);

	BreakMainhand(*player);
	REQUIRE(RunUntil([&] { return !passive->IsApplied(); }, std::chrono::milliseconds(500)));
	REQUIRE_FALSE(player->MeetsWeaponRequirement(*project.spells.getById(SpearPassiveId)));

	player->GetInventory().RepairItem(MainhandSlot());

	CHECK(RunUntil([&] { return passive->IsApplied(); }, std::chrono::milliseconds(500)));
	CHECK(player->MeetsWeaponRequirement(*project.spells.getById(SpearPassiveId)));
}
