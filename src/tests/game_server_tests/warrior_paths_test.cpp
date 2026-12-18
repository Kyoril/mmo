// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The Warrior's weapon talent paths, played with the real talent and spell data from data/editor
// (tools/talent_trees/author_talent_trees.py writes it): Momentum stacks and follows the spear, Spear
// Whirl rolls it once per cast, Shatter Armor stacks per caster on a creature, Weapon Mastery applies
// the sub-passive of the equipped two-hand subclass, Frenzy and Twin Strike use the off hand, and the
// Bulwark talents (Iron Answer, Mirrored Shield) need a shield.
//
// Auto-attack hits are raised as the swing raises them (GameUnitS::TriggerProcEvent with
// DoneMeleeAutoAttack); Spear Whirl is really cast at three creatures. The data comes from the data
// submodule, which the Linux gate does not copy: the cases skip there (WARN) instead of failing.

#include "game_server/spells/aura_container.h"
#include "game/aura.h"
#include "shared/proto_data/items.pb.h"
#include "shared/proto_data/spells.pb.h"
#include "shared/proto_data/talent_tabs.pb.h"
#include "shared/proto_data/talents.pb.h"

#include "catch.hpp"
#include "persistent_pet_fixture.h"
#include "weapon_test_helpers.h"

#include <cmath>
#include <filesystem>
#include <fstream>

using namespace mmo;

namespace
{
	// Talents (data/editor talents.data, tab 4)
	constexpr uint32 WarriorTabId = 4;
	constexpr uint32 MomentumTalentId = 249;
	constexpr uint32 SpearWhirlTalentId = 250;
	constexpr uint32 WhirlingMomentumTalentId = 253;
	constexpr uint32 ShatterArmorTalentId = 257;
	constexpr uint32 WeaponMasteryTalentId = 258;
	constexpr uint32 FrenzyTalentId = 260;
	constexpr uint32 TwinStrikeTalentId = 261;
	constexpr uint32 IronhideTalentId = 15;
	constexpr uint32 IronAnswerTalentId = 127;
	constexpr uint32 MirroredShieldTalentId = 128;

	// Spells (data/editor spells.data)
	constexpr uint32 MomentumRankThreeId = 1130;
	constexpr uint32 MomentumBuffId = 1131;
	constexpr uint32 SpearWhirlId = 1132;
	constexpr uint32 SpearStormId = 1138;
	constexpr uint32 ShatteredArmorId = 1140;
	constexpr uint32 MasteryAxeId = 1142;
	constexpr uint32 MasterySwordId = 1143;
	constexpr uint32 MasteryMaceId = 1145;
	constexpr uint32 TwinStrikeId = 1152;
	constexpr uint32 IronhideRankTwoId = 140;
	constexpr uint32 MirroredShieldId = 1113;
	constexpr uint32 SurgingThrustEquipId = 1156;
	constexpr uint32 SurgingThrustHasteId = 1158;

	// Test items
	constexpr uint32 SpearItemId = 1520;
	constexpr uint32 TwoHandSwordItemId = 1521;
	constexpr uint32 TwoHandAxeItemId = 1522;
	constexpr uint32 TwoHandMaceItemId = 1523;
	constexpr uint32 OneHandSwordItemId = 1524;
	constexpr uint32 OffhandSwordItemId = 1525;
	constexpr uint32 ShieldItemId = 1526;
	constexpr uint32 MarrowpiercerItemId = 1527;
	constexpr uint32 SubOneHandSword = 1;
	constexpr uint32 SubShield = 9;
	constexpr uint32 SubTwoHandMace = 4;
	constexpr uint32 SubTwoHandAxe = 6;

	constexpr uint32 CreatureArmor = 1000;

	// The spells the weapon paths added (1156-1158: Marrowpiercer's equip effect); the fixture's own
	// test spells must not shadow them.
	constexpr uint32 FirstPathSpellId = 1128;
	constexpr uint32 LastPathSpellId = 1158;

	constexpr GameTime MomentumDuration = 30000;

	constexpr float MainhandDamage = 100.0f;
	constexpr uint32 OffhandDamage = 300;
	constexpr uint32 DummyHealth = 100000;
	constexpr uint32 DummyFactionTemplate = 90;
	constexpr uint32 DummyUnitId = 1990;

	const std::filesystem::path& EditorDataDir()
	{
		static const std::filesystem::path dir(MMO_TEST_EDITOR_DATA_DIR);
		return dir;
	}

	bool HasEditorData()
	{
		return std::filesystem::is_regular_file(EditorDataDir() / "spells.data") &&
			std::filesystem::is_regular_file(EditorDataDir() / "talents.data") &&
			std::filesystem::is_regular_file(EditorDataDir() / "talent_tabs.data");
	}

	template<typename Message>
	bool ParseFile(const std::filesystem::path& path, Message& message)
	{
		std::ifstream file(path, std::ios::binary);
		return file && message.ParseFromIstream(&file);
	}

	struct WarriorPathsFixture : pet_tests::PersistentPetFixture
	{
		WarriorPathsFixture()
		{
			for (int i = 0; i < mainClass->classlevels_size(); ++i)
			{
				mainClass->mutable_classlevels(i)->set_talentpoints(9);
			}

			spear = weapon_tests::AddEquipItem(project, SpearItemId, weapon_tests::ClassWeapon, weapon_tests::SubSpear, weapon_tests::SpearProficiency);
			twoHandSword = weapon_tests::AddEquipItem(project, TwoHandSwordItemId, weapon_tests::ClassWeapon, weapon_tests::SubTwoHandSword);
			twoHandAxe = weapon_tests::AddEquipItem(project, TwoHandAxeItemId, weapon_tests::ClassWeapon, SubTwoHandAxe);
			twoHandMace = weapon_tests::AddEquipItem(project, TwoHandMaceItemId, weapon_tests::ClassWeapon, SubTwoHandMace);
			oneHandSword = weapon_tests::AddEquipItem(project, OneHandSwordItemId, weapon_tests::ClassWeapon, SubOneHandSword);
			offhandSword = weapon_tests::AddEquipItem(project, OffhandSwordItemId, weapon_tests::ClassWeapon, SubOneHandSword);
			offhandSword->mutable_damage()->set_mindmg(static_cast<float>(OffhandDamage));
			offhandSword->mutable_damage()->set_maxdmg(static_cast<float>(OffhandDamage));
			offhandSword->set_delay(2000);
			offhandSword->set_durability(100);
			shield = weapon_tests::AddEquipItem(project, ShieldItemId, weapon_tests::ClassArmor, SubShield);
			shield->set_inventorytype(inventory_type::Shield);

			// Deterministic weapon techniques: no crit roll.
			project.combatSettings.set_spell_weapon_default_crit_chance(0.0f);

			boarUnit->set_armor(CreatureArmor);

			// Players may attack a dummy, but it has no enemies: it never starts a fight on its own.
			auto* dummyFaction = project.factionTemplates.add(DummyFactionTemplate);
			dummyFaction->set_name("Dummies");
			dummyFaction->set_flags(0);
			dummyFaction->set_faction(2);
			dummyUnit = AddUnitEntry(DummyUnitId, "Training Dummy", 2);
			dummyUnit->set_factiontemplate(DummyFactionTemplate);
		}

		/// Copies the real Warrior talent tab, its talents and every spell into the test project.
		/// @returns False if the data submodule is not there.
		bool LoadWarriorData()
		{
			if (!HasEditorData())
			{
				return false;
			}

			proto::Spells spells;
			proto::Talents talents;
			proto::TalentTabs tabs;
			REQUIRE(ParseFile(EditorDataDir() / "spells.data", spells));
			REQUIRE(ParseFile(EditorDataDir() / "talents.data", talents));
			REQUIRE(ParseFile(EditorDataDir() / "talent_tabs.data", tabs));

			for (uint32 id = FirstPathSpellId; id <= LastPathSpellId; ++id)
			{
				INFO("spell " << id);
				REQUIRE(project.spells.getById(id) == nullptr);
			}

			for (const auto& spell : spells.entry())
			{
				if (auto* added = project.spells.add(spell.id()))
				{
					added->CopyFrom(spell);
				}
			}

			for (const auto& tab : tabs.entry())
			{
				if (tab.id() == WarriorTabId)
				{
					REQUIRE(tab.class_id() == pet_tests::MainClassId);
					project.talentTabs.add(tab.id())->CopyFrom(tab);
				}
			}

			for (const auto& talent : talents.entry())
			{
				if (talent.tab() == WarriorTabId)
				{
					project.talents.add(talent.id())->CopyFrom(talent);
				}
			}

			for (uint32 id = FirstPathSpellId; id <= LastPathSpellId; ++id)
			{
				INFO("spell " << id);
				REQUIRE(project.spells.getById(id) != nullptr);
			}
			REQUIRE(project.talents.getById(MomentumTalentId));
			REQUIRE(project.talents.getById(WeaponMasteryTalentId));
			return true;
		}

		std::shared_ptr<GamePlayerS> SpawnWarrior(const proto::ItemEntry& weapon)
		{
			auto player = SpawnPlayer(4);
			player->AddProficiency(weapon_tests::SpearProficiency);
			weapon_tests::Equip(*player, project, weapon, player_equipment_slots::Mainhand);
			player->RefreshWeaponBoundAuras();
			return player;
		}

		/// Equips an item in the off hand and lets weapon-bound auras follow.
		void EquipOffhand(GamePlayerS& player, const proto::ItemEntry& item)
		{
			weapon_tests::Equip(player, project, item, player_equipment_slots::Offhand);
			player.RefreshWeaponBoundAuras();
		}

		/// Fixed main hand damage (equipping recomputes the fields, so this runs afterwards).
		static void SetMainhandDamage(GamePlayerS& player, const float damage)
		{
			player.Set<float>(object_fields::MinDamage, damage);
			player.Set<float>(object_fields::MaxDamage, damage);
			player.Set<float>(object_fields::AttackPower, 0.0f);
		}

		/// A creature without armor and with plenty of health that does not attack until it is attacked.
		std::shared_ptr<GameCreatureS> SpawnDummy()
		{
			auto creature = SpawnCreature(*dummyUnit);
			creature->Set<int32>(object_fields::Armor, 0);
			creature->Set<uint32>(object_fields::MaxHealth, DummyHealth);
			creature->Set<uint32>(object_fields::Health, DummyHealth);
			return creature;
		}

		static void SetRage(GamePlayerS& player, const int32 rage)
		{
			player.Set<int32>(object_fields::MaxRage, 100);
			player.Set<int32>(object_fields::Rage, rage);
		}

		void SwapWeapon(GamePlayerS& player, const proto::ItemEntry& weapon)
		{
			REQUIRE(player.GetInventory().RemoveItem(MainhandSlot()) == inventory_change_failure::Okay);
			weapon_tests::Equip(player, project, weapon, player_equipment_slots::Mainhand);
			player.RefreshWeaponBoundAuras();
		}

		static uint16 MainhandSlot()
		{
			return InventorySlot::FromRelative(player_inventory_slots::Bag_0, player_equipment_slots::Mainhand).GetAbsolute();
		}

		/// One auto-attack hit on the victim, raised the way a landed swing raises it.
		void AutoAttackHit(GamePlayerS& player, GameUnitS& victim)
		{
			player.TriggerProcEvent(spell_proc_flags::DoneMeleeAutoAttack, &victim, 10, proc_ex_flags::NormalHit, spell_school::Normal, false, 0);
			Settle();
		}

		/// Runs the deferred (triggered) casts.
		void Settle()
		{
			RunFor(std::chrono::milliseconds(50));
		}

		static const AuraContainer* FindAura(const GameUnitS& unit, const uint32 spellId, const uint64 casterId = 0)
		{
			const AuraContainer* found = nullptr;
			unit.ForEachAura([&found, spellId, casterId](const AuraContainer& aura)
				{
					if (aura.GetSpellId() == spellId && (casterId == 0 || aura.GetCasterId() == casterId))
					{
						found = &aura;
					}
				});
			return found;
		}

		static uint32 StacksOf(const GameUnitS& unit, const uint32 spellId, const uint64 casterId = 0)
		{
			const AuraContainer* aura = FindAura(unit, spellId, casterId);
			return aura ? aura->GetStackCount() : 0;
		}

		proto::ItemEntry* spear = nullptr;
		proto::ItemEntry* twoHandSword = nullptr;
		proto::ItemEntry* twoHandAxe = nullptr;
		proto::ItemEntry* twoHandMace = nullptr;
		proto::ItemEntry* oneHandSword = nullptr;
		proto::ItemEntry* offhandSword = nullptr;
		proto::ItemEntry* shield = nullptr;
		proto::UnitEntry* dummyUnit = nullptr;
	};
}

#define REQUIRE_WARRIOR_DATA() \
	if (!LoadWarriorData()) \
	{ \
		WARN("Skipped: editor data not found at " << EditorDataDir().string()); \
		return; \
	}

TEST_CASE_METHOD(WarriorPathsFixture, "Momentum stacks to five on spear hits and is gone after a weapon swap", "[warrior_paths]")
{
	REQUIRE_WARRIOR_DATA();
	// Every hit procs instead of 30% of them.
	project.spells.getById(MomentumRankThreeId)->set_procchance(100);

	const auto player = SpawnWarrior(*spear);
	const auto creature = SpawnCreature(*boarUnit);
	const uint32 baseAttackTime = player->GetAutoAttackTime(weapon_attack::BaseAttack);
	REQUIRE(player->LearnTalent(MomentumTalentId, 2, false));
	Settle();

	for (int hit = 0; hit < 7; ++hit)
	{
		AutoAttackHit(*player, *creature);
	}

	CHECK(StacksOf(*player, MomentumBuffId) == 5);
	CHECK(player->GetAutoAttackTime(weapon_attack::BaseAttack) == static_cast<uint32>(std::lround(baseAttackTime / 1.5)));

	SwapWeapon(*player, *twoHandSword);
	CHECK_FALSE(player->HasAuraSpell(MomentumBuffId));
	CHECK(player->GetAutoAttackTime(weapon_attack::BaseAttack) == baseAttackTime);
}

TEST_CASE_METHOD(WarriorPathsFixture, "Momentum never procs without a spear", "[warrior_paths]")
{
	REQUIRE_WARRIOR_DATA();
	project.spells.getById(MomentumRankThreeId)->set_procchance(100);

	const auto player = SpawnWarrior(*twoHandSword);
	const auto creature = SpawnCreature(*boarUnit);
	REQUIRE(player->LearnTalent(MomentumTalentId, 2, false));
	Settle();

	for (int hit = 0; hit < 50; ++hit)
	{
		player->TriggerProcEvent(spell_proc_flags::DoneMeleeAutoAttack, creature.get(), 10, proc_ex_flags::NormalHit, spell_school::Normal, false, 0);
	}
	Settle();

	CHECK_FALSE(player->HasAuraSpell(MomentumBuffId));
}

TEST_CASE_METHOD(WarriorPathsFixture, "Spear Whirl rolls Momentum once per cast", "[warrior_paths]")
{
	REQUIRE_WARRIOR_DATA();
	const auto player = SpawnWarrior(*spear);
	player->Set<float>(object_fields::MinDamage, 10.0f);
	player->Set<float>(object_fields::MaxDamage, 10.0f);
	REQUIRE(player->LearnTalent(SpearWhirlTalentId, 0, false));
	REQUIRE(player->LearnTalent(WhirlingMomentumTalentId, 0, false));
	Settle();

	std::vector<std::shared_ptr<GameCreatureS>> enemies;
	for (const Vector3& position : { Vector3(3.0f, 0.0f, 0.0f), Vector3(0.0f, 0.0f, 3.0f), Vector3(-3.0f, 0.0f, 0.0f) })
	{
		auto enemy = SpawnCreature(*rockUnit, position);
		enemy->Set<uint32>(object_fields::MaxHealth, 100000);
		enemy->Set<uint32>(object_fields::Health, 100000);
		enemies.push_back(enemy);
	}

	for (uint32 cast = 1; cast <= 2; ++cast)
	{
		player->Set<int32>(object_fields::Rage, 100);
		REQUIRE(CastAt(*player, SpearWhirlId, nullptr) == spell_cast_result::CastOkay);
		RunFor(std::chrono::milliseconds(300));
		CHECK(StacksOf(*player, MomentumBuffId) == cast);
	}

	for (const auto& enemy : enemies)
	{
		CHECK(enemy->GetHealth() < 100000);
	}
}

TEST_CASE_METHOD(WarriorPathsFixture, "Shatter Armor stacks on a creature and only from its caster", "[warrior_paths]")
{
	REQUIRE_WARRIOR_DATA();
	const auto first = SpawnWarrior(*twoHandSword);
	const auto second = SpawnWarrior(*twoHandSword);
	const auto creature = SpawnCreature(*boarUnit);
	REQUIRE(creature->Get<uint32>(object_fields::Armor) == CreatureArmor);
	REQUIRE(first->LearnTalent(ShatterArmorTalentId, 0, false));
	REQUIRE(second->LearnTalent(ShatterArmorTalentId, 0, false));
	Settle();

	for (int hit = 0; hit < 6; ++hit)
	{
		AutoAttackHit(*first, *creature);
	}
	CHECK(StacksOf(*creature, ShatteredArmorId, first->GetGuid()) == 5);
	CHECK(creature->Get<uint32>(object_fields::Armor) == 850);

	for (int hit = 0; hit < 6; ++hit)
	{
		AutoAttackHit(*second, *creature);
	}
	CHECK(StacksOf(*creature, ShatteredArmorId, first->GetGuid()) == 5);
	CHECK(StacksOf(*creature, ShatteredArmorId, second->GetGuid()) == 5);
	CHECK(creature->Get<uint32>(object_fields::Armor) < 850);

	SwapWeapon(*first, *oneHandSword);
	CHECK(StacksOf(*creature, ShatteredArmorId, first->GetGuid()) == 0);
	CHECK(StacksOf(*creature, ShatteredArmorId, second->GetGuid()) == 5);
	CHECK(creature->Get<uint32>(object_fields::Armor) == 850);
}

TEST_CASE_METHOD(WarriorPathsFixture, "Weapon Mastery follows the equipped subclass", "[warrior_paths]")
{
	REQUIRE_WARRIOR_DATA();
	const auto player = SpawnWarrior(*twoHandAxe);
	REQUIRE(player->LearnTalent(WeaponMasteryTalentId, 0, false));
	Settle();

	const auto applied = [&player](const uint32 spellId)
	{
		const AuraContainer* aura = FindAura(*player, spellId);
		REQUIRE(aura);
		return aura->IsApplied();
	};

	CHECK(applied(MasteryAxeId));
	CHECK_FALSE(applied(MasterySwordId));
	CHECK_FALSE(applied(MasteryMaceId));

	SwapWeapon(*player, *twoHandMace);
	CHECK_FALSE(applied(MasteryAxeId));
	CHECK_FALSE(applied(MasterySwordId));
	CHECK(applied(MasteryMaceId));

	player->ResetTalents();
	Settle();
	CHECK(FindAura(*player, MasteryAxeId) == nullptr);
	CHECK(FindAura(*player, MasterySwordId) == nullptr);
	CHECK(FindAura(*player, MasteryMaceId) == nullptr);
}

TEST_CASE_METHOD(WarriorPathsFixture, "Momentum at 5 stacks refreshes the duration on another proc", "[warrior_paths]")
{
	REQUIRE_WARRIOR_DATA();
	project.spells.getById(MomentumRankThreeId)->set_procchance(100);

	const auto player = SpawnWarrior(*spear);
	const auto creature = SpawnCreature(*boarUnit);
	REQUIRE(player->LearnTalent(MomentumTalentId, 2, false));
	Settle();
	for (int hit = 0; hit < 5; ++hit)
	{
		AutoAttackHit(*player, *creature);
	}
	REQUIRE(StacksOf(*player, MomentumBuffId) == 5);

	// Let the buff age, then hit once more at full stacks.
	RunFor(std::chrono::milliseconds(1500));
	REQUIRE(FindAura(*player, MomentumBuffId)->GetRemainingTime() <= MomentumDuration - 1400);

	AutoAttackHit(*player, *creature);
	const AuraContainer* aura = FindAura(*player, MomentumBuffId);
	REQUIRE(aura);
	CHECK(aura->GetStackCount() == 5);
	CHECK(aura->GetRemainingTime() > MomentumDuration - 500);
	CHECK(aura->GetRemainingTime() <= MomentumDuration);
}

TEST_CASE_METHOD(WarriorPathsFixture, "Spear Storm damage rises 10% per Momentum stack", "[warrior_paths]")
{
	REQUIRE_WARRIOR_DATA();
	project.spells.getById(MomentumRankThreeId)->set_procchance(100);

	const auto player = SpawnWarrior(*spear);
	const auto creature = SpawnCreature(*boarUnit);
	REQUIRE(player->LearnTalent(MomentumTalentId, 2, false));
	Settle();
	CHECK(player->GetTotalSpellMods(spell_mod_type::Pct, spell_mod_op::Damage, SpearStormId) == 0);

	for (int hit = 0; hit < 3; ++hit)
	{
		AutoAttackHit(*player, *creature);
	}
	REQUIRE(StacksOf(*player, MomentumBuffId) == 3);

	CHECK(player->GetTotalSpellMods(spell_mod_type::Pct, spell_mod_op::Damage, SpearStormId) == 30);
	// Only Spear Storm profits; Spear Whirl does not.
	CHECK(player->GetTotalSpellMods(spell_mod_type::Pct, spell_mod_op::Damage, SpearWhirlId) == 0);
}

TEST_CASE_METHOD(WarriorPathsFixture, "Frenzy grants rage on off-hand hits only", "[warrior_paths]")
{
	REQUIRE_WARRIOR_DATA();
	const auto player = SpawnWarrior(*oneHandSword);
	EquipOffhand(*player, *offhandSword);
	const auto creature = SpawnDummy();
	REQUIRE(player->LearnTalent(FrenzyTalentId, 1, false));
	Settle();
	SetRage(*player, 0);

	AutoAttackHit(*player, *creature);
	CHECK(player->Get<int32>(object_fields::Rage) == 0);

	player->TriggerProcEvent(static_cast<SpellProcFlags>(spell_proc_flags::DoneMeleeAutoAttack | spell_proc_flags::DoneOffhandAttack), creature.get(), 10, proc_ex_flags::NormalHit, spell_school::Normal, false, 0);
	Settle();
	CHECK(player->Get<int32>(object_fields::Rage) == 4);
}

TEST_CASE_METHOD(WarriorPathsFixture, "Frenzy's damage bonus applies at 50 rage", "[warrior_paths]")
{
	REQUIRE_WARRIOR_DATA();
	const auto player = SpawnWarrior(*oneHandSword);
	EquipOffhand(*player, *offhandSword);
	REQUIRE(player->LearnTalent(FrenzyTalentId, 1, false));
	Settle();

	SetRage(*player, 49);
	CHECK(player->GetPowerThresholdDamageMultiplier() == Approx(1.0f));
	SetRage(*player, 50);
	CHECK(player->GetPowerThresholdDamageMultiplier() == Approx(1.10f));
}

TEST_CASE_METHOD(WarriorPathsFixture, "Twin Strike hits with both weapons", "[warrior_paths]")
{
	REQUIRE_WARRIOR_DATA();
	const auto player = SpawnWarrior(*oneHandSword);
	EquipOffhand(*player, *offhandSword);
	SetMainhandDamage(*player, MainhandDamage);
	REQUIRE(project.combatSettings.offhand_damage_multiplier() == Approx(0.5f));
	const auto creature = SpawnDummy();
	player->SetFacing(player->GetAngle(*creature));
	REQUIRE(player->LearnTalent(TwinStrikeTalentId, 0, false));
	Settle();

	SetRage(*player, 100);
	REQUIRE(CastAt(*player, TwinStrikeId, creature.get()) == spell_cast_result::CastOkay);
	RunFor(std::chrono::milliseconds(300));

	// 70% of the main hand (100) plus 70% of the off hand (300 x 0.5).
	CHECK(DummyHealth - creature->GetHealth() == 175);
	CHECK(player->Get<int32>(object_fields::Rage) == 80);
}

TEST_CASE_METHOD(WarriorPathsFixture, "Twin Strike's off-hand hit triggers Frenzy, a main-hand technique does not", "[warrior_paths]")
{
	REQUIRE_WARRIOR_DATA();
	const auto player = SpawnWarrior(*oneHandSword);
	EquipOffhand(*player, *offhandSword);
	SetMainhandDamage(*player, MainhandDamage);
	const auto creature = SpawnDummy();
	player->SetFacing(player->GetAngle(*creature));
	REQUIRE(player->LearnTalent(FrenzyTalentId, 1, false));
	REQUIRE(player->LearnTalent(TwinStrikeTalentId, 0, false));
	Settle();

	// Twin Strike costs 20 rage and its off-hand hit gives 4 back.
	SetRage(*player, 40);
	REQUIRE(CastAt(*player, TwinStrikeId, creature.get()) == spell_cast_result::CastOkay);
	RunFor(std::chrono::milliseconds(300));
	CHECK(player->Get<int32>(object_fields::Rage) == 24);

	// The same technique with both hits on the main hand and no cost: no Frenzy rage.
	constexpr uint32 MainhandOnlyId = 1900;
	auto* mainhandOnly = project.spells.add(MainhandOnlyId);
	mainhandOnly->CopyFrom(*project.spells.getById(TwinStrikeId));
	mainhandOnly->set_id(MainhandOnlyId);
	mainhandOnly->set_cost(0);
	mainhandOnly->set_costpct(0);
	mainhandOnly->set_cooldown(0);
	mainhandOnly->set_category(0);
	for (int i = 0; i < mainhandOnly->effects_size(); ++i)
	{
		mainhandOnly->mutable_effects(i)->set_miscvaluea(0);
	}

	SetRage(*player, 40);
	REQUIRE(CastAt(*player, MainhandOnlyId, creature.get()) == spell_cast_result::CastOkay);
	RunFor(std::chrono::milliseconds(300));
	CHECK(player->Get<int32>(object_fields::Rage) == 40);
}

TEST_CASE_METHOD(WarriorPathsFixture, "Iron Answer counterattacks after a dodge", "[warrior_paths]")
{
	REQUIRE_WARRIOR_DATA();
	// Only the events raised below may trigger the answer: a swing of the dummy would be dodged and
	// answered too.
	project.combatSettings.set_base_dodge_chance(100.0f);

	const auto player = SpawnWarrior(*oneHandSword);
	EquipOffhand(*player, *shield);
	SetMainhandDamage(*player, MainhandDamage);
	const auto creature = SpawnDummy();
	REQUIRE(player->LearnTalent(IronAnswerTalentId, 0, false));
	Settle();

	// A landed hit does not answer.
	player->TriggerProcEvent(spell_proc_flags::TakenMeleeAutoAttack, creature.get(), 10, proc_ex_flags::NormalHit, spell_school::Normal, false, 0);
	RunFor(std::chrono::milliseconds(300));
	REQUIRE(creature->GetHealth() == DummyHealth);

	// A dodge answers with 75% weapon damage.
	player->TriggerProcEvent(spell_proc_flags::TakenMeleeAutoAttack, creature.get(), 0, proc_ex_flags::Dodge, spell_school::Normal, false, 0);
	RunFor(std::chrono::milliseconds(300));
	CHECK(DummyHealth - creature->GetHealth() == 75);

	// The next dodge within 4 sec does not answer again.
	player->TriggerProcEvent(spell_proc_flags::TakenMeleeAutoAttack, creature.get(), 0, proc_ex_flags::Dodge, spell_school::Normal, false, 0);
	RunFor(std::chrono::milliseconds(300));
	CHECK(DummyHealth - creature->GetHealth() == 75);
}

TEST_CASE_METHOD(WarriorPathsFixture, "Mirrored Shield blocks a fire spell but not a melee hit", "[warrior_paths]")
{
	REQUIRE_WARRIOR_DATA();
	const auto player = SpawnWarrior(*oneHandSword);
	EquipOffhand(*player, *shield);
	const auto creature = SpawnDummy();
	REQUIRE(player->LearnTalent(MirroredShieldTalentId, 0, false));
	Settle();

	SetRage(*player, 100);
	REQUIRE(CastAt(*player, MirroredShieldId, nullptr) == spell_cast_result::CastOkay);
	Settle();
	REQUIRE(player->HasAuraSpell(MirroredShieldId));
	CHECK(player->Get<int32>(object_fields::Rage) == 90);

	for (const uint32 school : { spell_school::Holy, spell_school::Fire, spell_school::Nature, spell_school::Frost, spell_school::Shadow, spell_school::Arcane })
	{
		INFO("school " << school);
		CHECK(player->IsImmuneToSchool(school));
	}

	const uint32 health = player->GetHealth();
	CHECK(player->Damage(10, spell_school::Fire, creature.get(), damage_type::MagicalAbility) == 0);
	CHECK(player->GetHealth() == health);

	CHECK_FALSE(player->IsImmuneToSchool(spell_school::Normal));
	CHECK(player->Damage(10, spell_school::Normal, creature.get(), damage_type::AttackSwing) == 10);
	CHECK(player->GetHealth() == health - 10);
}

TEST_CASE_METHOD(WarriorPathsFixture, "Bulwark talents are suspended without a shield", "[warrior_paths]")
{
	REQUIRE_WARRIOR_DATA();
	const auto player = SpawnWarrior(*oneHandSword);
	REQUIRE(player->LearnTalent(IronhideTalentId, 1, false));
	Settle();

	const AuraContainer* ironhide = FindAura(*player, IronhideRankTwoId);
	REQUIRE(ironhide);
	CHECK_FALSE(ironhide->IsApplied());

	EquipOffhand(*player, *shield);
	ironhide = FindAura(*player, IronhideRankTwoId);
	REQUIRE(ironhide);
	CHECK(ironhide->IsApplied());
}

TEST_CASE_METHOD(WarriorPathsFixture, "Marrowpiercer's equip effect hits for 45 and hastes without stacking, and stops while broken", "[warrior_paths]")
{
	REQUIRE_WARRIOR_DATA();
	// Every hit procs instead of 15% of them, and the damage never crits.
	project.spells.getById(SurgingThrustEquipId)->set_procchance(100);
	project.combatSettings.set_spell_default_crit_chance(0.0f);

	// A spear carrying the equip spell the way data/editor items.data gives it to Marrowpiercer.
	auto* marrowpiercer = weapon_tests::AddEquipItem(project, MarrowpiercerItemId, weapon_tests::ClassWeapon, weapon_tests::SubSpear, weapon_tests::SpearProficiency);
	marrowpiercer->set_durability(65);
	auto* equipSpell = marrowpiercer->add_spells();
	equipSpell->set_spell(SurgingThrustEquipId);
	equipSpell->set_trigger(item_spell_trigger::OnEquip);

	const auto player = SpawnWarrior(*marrowpiercer);
	Settle();
	REQUIRE(FindAura(*player, SurgingThrustEquipId));
	const float baseSpeed = player->GetAttackSpeedMultiplier();

	const auto dummy = SpawnDummy();
	AutoAttackHit(*player, *dummy);
	CHECK(dummy->Get<uint32>(object_fields::Health) == DummyHealth - 45);
	CHECK(StacksOf(*player, SurgingThrustHasteId) == 1);
	CHECK(player->GetAttackSpeedMultiplier() == Approx(baseSpeed + 0.15f));

	// A second proc refreshes the buff instead of stacking it.
	RunFor(std::chrono::milliseconds(1000));
	AutoAttackHit(*player, *dummy);
	const AuraContainer* haste = FindAura(*player, SurgingThrustHasteId);
	REQUIRE(haste);
	CHECK(haste->GetStackCount() <= 1);
	CHECK(haste->GetRemainingTime() > 5500);
	CHECK(player->GetAttackSpeedMultiplier() == Approx(baseSpeed + 0.15f));

	// Breaking the weapon removes its item stats and with them the equip aura (a broken weapon
	// counts as not equipped); repairing it casts the equip spell again.
	const auto item = player->GetInventory().GetItemAtSlot(MainhandSlot());
	REQUIRE(item);
	player->ApplyItemStats(*item, false);
	item->Set<uint32>(object_fields::Durability, 0);
	REQUIRE(item->IsBroken());
	Settle();
	CHECK(FindAura(*player, SurgingThrustEquipId) == nullptr);

	player->GetInventory().RepairItem(MainhandSlot());
	Settle();
	CHECK(FindAura(*player, SurgingThrustEquipId));
}
