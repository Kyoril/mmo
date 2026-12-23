// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The 25 class bonuses of the attribute stages, played with the real spells, attributes and class stages
// from data/editor (tools/attributes/author_stages.py writes them): a character assigns 10 points, does what
// the bonus asks for, and gets the effect in the strength of stage 2. Other abilities leave the bonus alone.
// Texts, stage 3 values and the family masks are checked by tools/tests/test_attribute_stages.py.
//
// Abilities are really cast, without dice, so damage and healing are exact numbers. Auto-attacks and hits taken are
// raised as a landed swing raises them. The data comes from the data submodule, which the Linux gate does not copy:
// the cases skip there (WARN) instead of failing.

#include "game/aura.h"
#include "game/spell.h"
#include "game_server/spells/aura_container.h"
#include "shared/proto_data/attributes.pb.h"
#include "shared/proto_data/classes.pb.h"
#include "shared/proto_data/spells.pb.h"

#include "catch.hpp"
#include "persistent_pet_fixture.h"
#include "weapon_test_helpers.h"

#include <filesystem>
#include <fstream>

using namespace mmo;

namespace
{
	constexpr uint32 Might = 5;
	constexpr uint32 Finesse = 6;
	constexpr uint32 Fortitude = 7;
	constexpr uint32 Fervor = 8;
	constexpr uint32 Instinct = 9;

	constexpr uint32 Mage = 0;
	constexpr uint32 Warrior = 1;
	constexpr uint32 Cleric = 2;
	constexpr uint32 Acolyte = 3;
	constexpr uint32 Scout = 4;

	constexpr uint32 StageTwoPoints = 10;
	constexpr uint32 StageThreePoints = 15;

	// Abilities (data/editor spells.data)
	constexpr uint32 FrostArmorId = 6;
	constexpr uint32 FireBlastId = 7;
	constexpr uint32 FrostboltId = 18;
	constexpr uint32 FrostNovaId = 68;
	constexpr uint32 FireballId = 1427;
	constexpr uint32 SprintId = 10;
	constexpr uint32 BattlecryId = 9;
	constexpr uint32 ChargeId = 48;
	constexpr uint32 StrikeId = 71;
	constexpr uint32 ShieldSlamId = 142;
	constexpr uint32 CleaveId = 209;
	constexpr uint32 DivineVitalityId = 20;
	constexpr uint32 SmiteId = 57;
	constexpr uint32 HolyFireId = 58;
	constexpr uint32 HealingLightId = 61;
	constexpr uint32 RenewingLightId = 170;
	constexpr uint32 HymnOfDawnId = 1203;
	constexpr uint32 SanctuaryDomeId = 1214;
	constexpr uint32 DrinkId = 59;
	constexpr uint32 DrinkRankTwoId = 60;
	constexpr uint32 CorruptingTouchId = 24;
	constexpr uint32 ShadowboltId = 74;
	constexpr uint32 DrainEssenceId = 1331;
	constexpr uint32 DrainEssenceTickId = 1332;
	constexpr uint32 WastingPlagueId = 1334;
	constexpr uint32 RotFieldId = 1336;
	constexpr uint32 RuthlessStrikeId = 77;
	constexpr uint32 WoundingStrikeId = 160;
	constexpr uint32 QuickCutId = 163;
	constexpr uint32 EvasiveStepId = 166;
	constexpr uint32 ThrowingKnifeId = 167;
	constexpr uint32 TwinSlashId = 168;
	constexpr uint32 SteadyHandId = 1413;
	constexpr uint32 RiposteId = 1428;
	constexpr uint32 RiposteBuffId = 1429;

	/// A spell of the tests, behind the real ones
	constexpr uint32 TestBuffId = 9000;

	constexpr uint32 WeaponItemId = 1530;
	constexpr uint32 ArmorItemId = 1531;
	constexpr uint32 DummyUnitId = 1990;
	constexpr uint32 DummyFactionTemplate = 90;

	constexpr uint32 PlayerHealth = 1000;
	constexpr uint32 PlayerMana = 1000;
	constexpr uint32 DummyHealth = 100000;
	constexpr uint32 AttributeBase = 20;
	constexpr uint32 ItemArmor = 200;
	constexpr float WeaponDamage = 100.0f;

	const std::filesystem::path& EditorDataDir()
	{
		static const std::filesystem::path dir(MMO_TEST_EDITOR_DATA_DIR);
		return dir;
	}

	bool HasEditorData()
	{
		return std::filesystem::is_regular_file(EditorDataDir() / "spells.data") &&
			std::filesystem::is_regular_file(EditorDataDir() / "classes.data") &&
			std::filesystem::is_regular_file(EditorDataDir() / "attributes.data");
	}

	template<typename Message>
	bool ParseFile(const char* name, Message& message)
	{
		std::ifstream file(EditorDataDir() / name, std::ios::binary);
		return file && message.ParseFromIstream(&file);
	}

	struct StageBonusFixture : pet_tests::PersistentPetFixture
	{
		StageBonusFixture()
		{
			for (auto& levelValues : *mainClass->mutable_levelbasevalues())
			{
				levelValues.set_health(PlayerHealth);
				levelValues.set_mana(PlayerMana);
				levelValues.set_attributepoints(10000);
				levelValues.clear_attributes();
				for (uint32 id = 0; id < MaxAttributes; ++id)
				{
					levelValues.add_attributes(AttributeBase);
				}
			}

			auto* weapon = weapon_tests::AddEquipItem(project, WeaponItemId, weapon_tests::ClassWeapon, weapon_tests::SubTwoHandSword);
			weapon->set_durability(100);
			auto* armor = weapon_tests::AddEquipItem(project, ArmorItemId, weapon_tests::ClassArmor, 0);
			armor->set_inventorytype(inventory_type::Chest);
			armor->set_armor(ItemArmor);

			// Nothing crits by chance; tests that need a crit ask for it.
			SetCrits(false);

			// Players may attack a dummy, but it has no enemies: it never starts a fight on its own.
			auto* dummyFaction = project.factionTemplates.add(DummyFactionTemplate);
			dummyFaction->set_name("Dummies");
			dummyFaction->set_flags(0);
			dummyFaction->set_faction(2);
			dummyUnit = AddUnitEntry(DummyUnitId, "Training Dummy", 2);
			dummyUnit->set_factiontemplate(DummyFactionTemplate);
			// It fights back when it is hit, but only with one harmless swing.
			dummyUnit->set_meleeattacktime(3600000);
			dummyUnit->set_minmeleedmg(0.0f);
			dummyUnit->set_maxmeleedmg(0.0f);
		}

		/// Copies the real spells (without dice), the attribute stages and the stage spells of a class into the
		/// test project. The main class of the fixture plays that class.
		/// @returns False if the data submodule is not there.
		bool LoadStageData(const uint32 classId)
		{
			if (!HasEditorData())
			{
				return false;
			}

			proto::Spells spells;
			proto::Classes classes;
			proto::Attributes attributes;
			REQUIRE(ParseFile("spells.data", spells));
			REQUIRE(ParseFile("classes.data", classes));
			REQUIRE(ParseFile("attributes.data", attributes));

			for (const auto& spell : spells.entry())
			{
				if (auto* added = project.spells.add(spell.id()))
				{
					added->CopyFrom(spell);
					// The main class of the fixture has an id of its own.
					added->clear_classmask();
					added->clear_racemask();
					for (auto& effect : *added->mutable_effects())
					{
						effect.set_basedice(0);
						effect.set_diesides(0);
						effect.set_diceperlevel(0.0f);
					}
				}
			}

			for (const auto& attribute : attributes.entry())
			{
				project.attributes.add(attribute.id())->CopyFrom(attribute);
			}

			for (const auto& entry : classes.entry())
			{
				if (entry.id() == classId)
				{
					mainClass->mutable_attributestages()->CopyFrom(entry.attributestages());
					mainClass->set_powertype(entry.powertype());
				}
			}
			REQUIRE(mainClass->attributestages_size() == 10);
			return true;
		}

		/// A character of the loaded class with a weapon and points in the attributes.
		std::shared_ptr<GamePlayerS> SpawnWithPoints(const std::vector<uint32>& attributes, const uint32 points = StageTwoPoints)
		{
			auto player = SpawnPlayer(8);
			weapon_tests::Equip(*player, project, *project.items.getById(WeaponItemId), player_equipment_slots::Mainhand);
			for (const uint32 attribute : attributes)
			{
				Assign(*player, attribute, points);
			}
			Settle();

			// Damage is rolled up to one point above the maximum and the fraction of the roll counts as soon as
			// a percentage applies. This maximum leaves a single possible roll, so uses can be compared exactly.
			player->Set<float>(object_fields::MinDamage, WeaponDamage);
			player->Set<float>(object_fields::MaxDamage, WeaponDamage - 1.0f);
			player->Set<float>(object_fields::AttackPower, 0.0f);
			return player;
		}

		static void Assign(GamePlayerS& player, const uint32 attribute, const uint32 points)
		{
			for (uint32 i = 0; i < points; ++i)
			{
				REQUIRE(player.AddAttributePoint(attribute));
			}
		}

		/// What the bonus of an attribute casts when it triggers.
		uint32 EffectOf(const uint32 attribute, const uint32 stage = 2)
		{
			return project.spells.getById(PassiveOf(attribute, stage))->effects(0).triggerspell();
		}

		uint32 PassiveOf(const uint32 attribute, const uint32 stage = 2)
		{
			for (const auto& row : mainClass->attributestages())
			{
				if (row.attribute() == attribute && row.stage() == stage)
				{
					return row.spell();
				}
			}
			FAIL("no bonus for attribute " << attribute << " stage " << stage);
			return 0;
		}

		/// A creature without armor and with plenty of health that does not attack.
		std::shared_ptr<GameCreatureS> SpawnDummy(const Vector3& position = Vector3(3.0f, 0.0f, 0.0f))
		{
			auto creature = SpawnCreature(*dummyUnit, position);
			creature->Set<int32>(object_fields::Armor, 0);
			creature->Set<uint32>(object_fields::MaxHealth, DummyHealth);
			creature->Set<uint32>(object_fields::Health, DummyHealth);
			return creature;
		}

		void SetCrits(const bool always)
		{
			const float chance = always ? 100.0f : 0.0f;
			project.combatSettings.set_spell_default_crit_chance(chance);
			project.combatSettings.set_spell_weapon_default_crit_chance(chance);
		}

		static void SetPower(GamePlayerS& player, const uint32 field, const int32 value)
		{
			const uint32 maxField = field == object_fields::Mana ? object_fields::MaxMana
				: field == object_fields::Rage ? object_fields::MaxRage : object_fields::MaxEnergy;
			player.Set<int32>(maxField, field == object_fields::Mana ? static_cast<int32>(PlayerMana) : 100);
			player.Set<int32>(field, value);
		}

		/// Casts with full power, without cast time by default, and waits for projectiles and triggered casts.
		void Use(GamePlayerS& player, const uint32 spellId, const GameUnitS* target, const uint32 castTime = 0)
		{
			INFO("spell " << spellId);
			switch (project.spells.getById(spellId)->powertype())
			{
			case power_type::Rage:
				SetPower(player, object_fields::Rage, 100);
				break;
			case power_type::Energy:
				SetPower(player, object_fields::Energy, 100);
				break;
			default:
				SetPower(player, object_fields::Mana, PlayerMana);
				break;
			}

			if (target && target != &player)
			{
				player.SetFacing(player.GetAngle(*target));
			}
			REQUIRE(CastAt(player, spellId, target, castTime) == spell_cast_result::CastOkay);
			// A technique starts the auto-attack, whose swings would add damage, rage and crits of their own.
			player.StopAttack();
			RunFor(std::chrono::milliseconds(400 + castTime));
		}

		/// Direct damage of one use of an ability.
		uint32 DamageOf(GamePlayerS& player, const uint32 spellId, GameCreatureS& target)
		{
			const uint32 before = target.GetHealth();
			Use(player, spellId, &target);
			return before - target.GetHealth();
		}

		/// Healing of one use of an ability on a badly hurt target.
		uint32 HealingOf(GamePlayerS& player, const uint32 spellId, GameUnitS& target)
		{
			target.Set<uint32>(object_fields::MaxHealth, DummyHealth);
			target.Set<uint32>(object_fields::Health, 1);
			Use(player, spellId, &target);
			return target.GetHealth() - 1;
		}

		/// One auto-attack hit, raised the way a landed swing raises it.
		void SwingHit(GamePlayerS& player, GameUnitS& victim, const uint32 result = proc_ex_flags::NormalHit)
		{
			player.TriggerProcEvent(spell_proc_flags::DoneMeleeAutoAttack, &victim, 10, result, spell_school::Normal, false, 0);
			Settle();
		}

		/// The attacker swings at the player with this result.
		void SwingTaken(GamePlayerS& player, GameUnitS& attacker, const uint32 result = proc_ex_flags::NormalHit)
		{
			player.TriggerProcEvent(spell_proc_flags::TakenMeleeAutoAttack, &attacker, 10, result, spell_school::Normal, false, 0);
			Settle();
		}

		void KillCreature(GamePlayerS& player)
		{
			const auto& victim = victims.emplace_back(SpawnCreature(*boarUnit, Vector3(0.0f, 0.0f, 4.0f)));
			victim->Damage(victim->GetHealth(), spell_school::Normal, &player, damage_type::AttackSwing);
			REQUIRE_FALSE(victim->IsAlive());
			Settle();
		}

		/// Runs the deferred (triggered) casts.
		void Settle()
		{
			RunFor(std::chrono::milliseconds(50));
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

		/// Checks that the effect is there and runs out within the given time.
		static void CheckLasts(const GameUnitS& unit, const uint32 spellId, const GameTime duration)
		{
			const AuraContainer* aura = FindAura(unit, spellId);
			REQUIRE(aura);
			CHECK(aura->GetRemainingTime() <= duration);
			CHECK(aura->GetRemainingTime() > duration - 1000);
		}

		static float DamageTaken(const GameUnitS& unit, const GameUnitS& attacker)
		{
			const float melee = unit.GetIncomingDamageTakenMultiplier(&attacker, spell_dmg_class::Melee);
			CHECK(unit.GetIncomingDamageTakenMultiplier(&attacker, spell_dmg_class::None) == Approx(melee));
			return melee;
		}

		static float DamageDone(const GameUnitS& unit)
		{
			return unit.GetModifierValue(unit_mods::Damage, unit_mod_type::TotalPct);
		}

		static uint32 Percent(const uint32 value, const uint32 percent)
		{
			return static_cast<uint32>(static_cast<float>(value) * (1.0f + static_cast<float>(percent) / 100.0f) + 0.5f);
		}

		proto::UnitEntry* dummyUnit = nullptr;
		/// Killed creatures stay in the world, so they have to live as long as the test.
		std::vector<std::shared_ptr<GameCreatureS>> victims;
	};
}

#define REQUIRE_STAGE_DATA(classId) \
	if (!LoadStageData(classId)) \
	{ \
		WARN("Skipped: editor data not found at " << EditorDataDir().string()); \
		return; \
	}

// Warrior

TEST_CASE_METHOD(StageBonusFixture, "Warrior Might: the weapon technique after Charge deals more damage", "[stage_bonus][warrior]")
{
	REQUIRE_STAGE_DATA(Warrior);
	// This world has no nav mesh to run on: Charge does everything but the run.
	for (auto& chargeEffect : *project.spells.getById(ChargeId)->mutable_effects())
	{
		if (chargeEffect.type() == spell_effects::Charge)
		{
			chargeEffect.set_type(spell_effects::Dummy);
		}
	}
	// Shield Slam without a shield and below level 10
	project.spells.getById(ShieldSlamId)->clear_itemclass();
	project.spells.getById(ShieldSlamId)->set_spelllevel(1);
	const auto player = SpawnWithPoints({ Might });
	const auto dummy = SpawnDummy(Vector3(12.0f, 0.0f, 0.0f));
	const uint32 effect = EffectOf(Might);

	Use(*player, ChargeId, dummy.get());
	CheckLasts(*player, effect, 8000);

	// Shield Slam is no weapon technique: it neither profits nor uses the bonus up.
	const auto target = SpawnDummy(player->GetPosition() + Vector3(2.0f, 0.0f, 0.0f));
	const uint32 slam = DamageOf(*player, ShieldSlamId, *target);
	REQUIRE(slam > 0);
	CHECK(FindAura(*player, effect));

	const uint32 improved = DamageOf(*player, StrikeId, *target);
	CHECK_FALSE(FindAura(*player, effect));
	const uint32 normal = DamageOf(*player, StrikeId, *target);
	REQUIRE(normal > 100);
	CHECK(improved == Percent(normal, 20));
	CHECK(DamageOf(*player, ShieldSlamId, *target) == slam);

	// Every target of a Cleave takes more damage.
	project.spells.getById(CleaveId)->clear_itemclass();
	const auto beside = SpawnDummy(target->GetPosition() + Vector3(0.0f, 0.0f, 1.0f));
	const auto cleave = [&]
	{
		const uint32 before = beside->GetHealth();
		const uint32 first = DamageOf(*player, CleaveId, *target);
		return std::make_pair(first, before - beside->GetHealth());
	};
	const auto [first, second] = cleave();
	REQUIRE(first > 100);
	REQUIRE(second > 0);
	// In combat by now, so without another Charge
	SpellTargetMap self;
	self.SetTargetMap(spell_cast_target_flags::Self);
	player->CastSpell(self, *project.spells.getById(effect), 0, true, 0);
	REQUIRE(FindAura(*player, effect));
	const auto [improvedFirst, improvedSecond] = cleave();
	CHECK(improvedFirst == Percent(first, 20));
	CHECK(improvedSecond == Percent(second, 20));
	CHECK_FALSE(FindAura(*player, effect));
}

TEST_CASE_METHOD(StageBonusFixture, "Warrior Finesse: critical melee hits grant rage every 3 seconds", "[stage_bonus][warrior]")
{
	REQUIRE_STAGE_DATA(Warrior);
	const auto player = SpawnWithPoints({ Finesse });
	const auto dummy = SpawnDummy();
	SetPower(*player, object_fields::Rage, 0);

	SwingHit(*player, *dummy);
	CHECK(player->Get<int32>(object_fields::Rage) == 0);

	SwingHit(*player, *dummy, proc_ex_flags::NormalHit | proc_ex_flags::CriticalHit);
	CHECK(player->Get<int32>(object_fields::Rage) == 5);

	// Internal cooldown
	SwingHit(*player, *dummy, proc_ex_flags::NormalHit | proc_ex_flags::CriticalHit);
	CHECK(player->Get<int32>(object_fields::Rage) == 5);
	RunFor(std::chrono::milliseconds(3000));
	SwingHit(*player, *dummy, proc_ex_flags::NormalHit | proc_ex_flags::CriticalHit);
	CHECK(player->Get<int32>(object_fields::Rage) == 10);

	// A critical technique counts too.
	RunFor(std::chrono::milliseconds(3000));
	SetCrits(true);
	Use(*player, StrikeId, dummy.get());
	CHECK(player->Get<int32>(object_fields::Rage) == 100 - static_cast<int32>(project.spells.getById(StrikeId)->cost()) + 5);
}

TEST_CASE_METHOD(StageBonusFixture, "Warrior Fortitude: Battlecry heals once a minute", "[stage_bonus][warrior]")
{
	REQUIRE_STAGE_DATA(Warrior);
	const auto player = SpawnWithPoints({ Fortitude });
	const auto dummy = SpawnDummy();
	// Stage 1 of Fortitude: +5 % maximum health
	REQUIRE(player->GetMaxHealth() == 1050);
	player->Set<uint32>(object_fields::Health, 500);

	Use(*player, StrikeId, dummy.get());
	CHECK(player->GetHealth() == 500);

	Use(*player, BattlecryId, player.get());
	CHECK(player->GetHealth() == 584);
	Use(*player, BattlecryId, player.get());
	CHECK(player->GetHealth() == 584);
}

TEST_CASE_METHOD(StageBonusFixture, "Warrior Fervor: kills grant rage", "[stage_bonus][warrior]")
{
	REQUIRE_STAGE_DATA(Warrior);
	const auto player = SpawnWithPoints({ Fervor });
	const auto dummy = SpawnDummy();
	SetPower(*player, object_fields::Rage, 0);

	SwingHit(*player, *dummy);
	CHECK(player->Get<int32>(object_fields::Rage) == 0);
	KillCreature(*player);
	CHECK(player->Get<int32>(object_fields::Rage) == 8);
	KillCreature(*player);
	CHECK(player->Get<int32>(object_fields::Rage) == 16);
}

TEST_CASE_METHOD(StageBonusFixture, "Warrior Instinct: avoiding a hit raises the armor", "[stage_bonus][warrior]")
{
	REQUIRE_STAGE_DATA(Warrior);
	const auto player = SpawnWithPoints({ Instinct });
	weapon_tests::Equip(*player, project, *project.items.getById(ArmorItemId), player_equipment_slots::Chest);
	const auto dummy = SpawnDummy();
	const uint32 effect = EffectOf(Instinct);
	const int32 armor = player->Get<int32>(object_fields::Armor);
	REQUIRE(armor == static_cast<int32>(ItemArmor));

	SwingTaken(*player, *dummy);
	CHECK_FALSE(FindAura(*player, effect));

	const uint32 result = GENERATE(as<uint32>{}, proc_ex_flags::Dodge, proc_ex_flags::Parry, proc_ex_flags::NormalHit | proc_ex_flags::Block);
	SwingTaken(*player, *dummy, result);
	CheckLasts(*player, effect, 6000);
	CHECK(player->Get<int32>(object_fields::Armor) == armor * 110 / 100);
}

// Mage

TEST_CASE_METHOD(StageBonusFixture, "Mage Might: the damaging spell after a kill deals more damage", "[stage_bonus][mage]")
{
	REQUIRE_STAGE_DATA(Mage);
	const auto player = SpawnWithPoints({ Might });
	const auto dummy = SpawnDummy();
	const uint32 effect = EffectOf(Might);
	const uint32 normal = DamageOf(*player, FrostboltId, *dummy);
	REQUIRE(normal > 20);

	KillCreature(*player);
	CheckLasts(*player, effect, 10000);

	Use(*player, FrostArmorId, player.get());
	CHECK(FindAura(*player, effect));

	CHECK(DamageOf(*player, FrostboltId, *dummy) == Percent(normal, 12));
	CHECK_FALSE(FindAura(*player, effect));
	CHECK(DamageOf(*player, FrostboltId, *dummy) == normal);
}

TEST_CASE_METHOD(StageBonusFixture, "Mage Finesse: the spell after a crit is cast faster", "[stage_bonus][mage]")
{
	REQUIRE_STAGE_DATA(Mage);
	const auto player = SpawnWithPoints({ Finesse });
	const auto dummy = SpawnDummy();
	const uint32 effect = EffectOf(Finesse);

	Use(*player, FireBlastId, dummy.get());
	CHECK_FALSE(FindAura(*player, effect));

	SetCrits(true);
	Use(*player, FireBlastId, dummy.get());
	CheckLasts(*player, effect, 10000);
	CHECK(player->ModifyCastTime(FrostboltId, 1800) == 1500);
	CHECK(player->ModifyCastTime(FireballId, 1800) == 1500);

	// An instant spell can not be cast faster, so it leaves the bonus alone.
	SetCrits(false);
	Use(*player, FireBlastId, dummy.get());
	Use(*player, FrostArmorId, player.get());
	CHECK(FindAura(*player, effect));

	Use(*player, FrostboltId, dummy.get(), 400);
	CHECK_FALSE(FindAura(*player, effect));
	CHECK(player->ModifyCastTime(FrostboltId, 1800) == 1800);
}

TEST_CASE_METHOD(StageBonusFixture, "Mage Finesse, stage 3: the two spells after a crit are cast faster", "[stage_bonus][mage]")
{
	REQUIRE_STAGE_DATA(Mage);
	const auto player = SpawnWithPoints({ Finesse }, StageThreePoints);
	const auto dummy = SpawnDummy();
	const uint32 effect = EffectOf(Finesse, 3);
	const auto crit = [&]
	{
		SetCrits(true);
		Use(*player, FireBlastId, dummy.get());
		SetCrits(false);
		CheckLasts(*player, effect, 10000);
	};

	crit();
	CHECK(player->ModifyCastTime(FrostboltId, 1800) == 1500);
	Use(*player, FrostboltId, dummy.get(), 400);
	CHECK(player->ModifyCastTime(FrostboltId, 1800) == 1500);

	// A new crit renews both of them
	crit();
	Use(*player, FrostboltId, dummy.get(), 400);
	CHECK(player->ModifyCastTime(FireballId, 1800) == 1500);
	Use(*player, FireballId, dummy.get(), 400);
	CHECK_FALSE(FindAura(*player, effect));
	CHECK(player->ModifyCastTime(FrostboltId, 1800) == 1800);
}

TEST_CASE_METHOD(StageBonusFixture, "Mage Fortitude: Frost Nova lowers the damage taken", "[stage_bonus][mage]")
{
	REQUIRE_STAGE_DATA(Mage);
	const auto player = SpawnWithPoints({ Fortitude });
	const auto dummy = SpawnDummy();
	const auto other = SpawnDummy(Vector3(-3.0f, 0.0f, 0.0f));
	const uint32 effect = EffectOf(Fortitude);

	Use(*player, FrostboltId, dummy.get());
	CHECK(DamageTaken(*player, *dummy) == Approx(1.0f));

	// Two enemies hit, one effect
	Use(*player, FrostNovaId, nullptr);
	REQUIRE(other->GetHealth() < DummyHealth);
	CheckLasts(*player, effect, 8000);
	CHECK(DamageTaken(*player, *dummy) == Approx(0.9f));
}

TEST_CASE_METHOD(StageBonusFixture, "Mage Fervor: a kill raises the mana regeneration, also while casting", "[stage_bonus][mage]")
{
	REQUIRE_STAGE_DATA(Mage);
	mainClass->set_basemanaregenpertick(10.0f);
	const auto player = SpawnWithPoints({ Fervor });
	const auto dummy = SpawnDummy();
	const float regen = player->GetPowerRegenPerSecond(power_type::Mana);
	const float castingRegen = player->GetPowerRegenPerSecond(power_type::Mana, true);
	// Stage 1 of Fervor: +5 %
	REQUIRE(regen == Approx(5.25f));
	REQUIRE(castingRegen > 0.0f);

	Use(*player, FrostboltId, dummy.get());
	CHECK(player->GetPowerRegenPerSecond(power_type::Mana) == Approx(regen));

	KillCreature(*player);
	CheckLasts(*player, EffectOf(Fervor), 6000);
	// Percentages of the same kind add up: 5 % and 50 %.
	CHECK(player->GetPowerRegenPerSecond(power_type::Mana) == Approx(7.75f));
	CHECK(player->GetPowerRegenPerSecond(power_type::Mana, true) / castingRegen == Approx(1.55f / 1.05f));
}

TEST_CASE_METHOD(StageBonusFixture, "Mage Instinct: a melee hit taken gives speed every 15 seconds", "[stage_bonus][mage]")
{
	REQUIRE_STAGE_DATA(Mage);
	const auto player = SpawnWithPoints({ Instinct });
	const auto dummy = SpawnDummy();
	const uint32 effect = EffectOf(Instinct);
	const float speed = player->GetSpeed(movement_type::Run);

	SwingTaken(*player, *dummy, proc_ex_flags::Dodge);
	player->TriggerProcEvent(spell_proc_flags::TakenSpellMagicDmgClassNeg, dummy.get(), 10, proc_ex_flags::NormalHit, spell_school::Fire, false, 0);
	Settle();
	CHECK_FALSE(FindAura(*player, effect));

	SwingTaken(*player, *dummy);
	CheckLasts(*player, effect, 3000);
	CHECK(player->GetSpeed(movement_type::Run) == Approx(speed * 1.2f));

	// It runs out, and the internal cooldown is not over yet.
	RunFor(std::chrono::milliseconds(3100));
	CHECK(player->GetSpeed(movement_type::Run) == Approx(speed));
	SwingTaken(*player, *dummy);
	CHECK_FALSE(FindAura(*player, effect));
}

// Cleric

TEST_CASE_METHOD(StageBonusFixture, "Cleric Might: the heal after Smite or Holy Fire is stronger", "[stage_bonus][cleric]")
{
	REQUIRE_STAGE_DATA(Cleric);
	const auto player = SpawnWithPoints({ Might });
	const auto dummy = SpawnDummy();
	const uint32 effect = EffectOf(Might);
	const uint32 normal = HealingOf(*player, HealingLightId, *player);
	REQUIRE(normal > 50);
	CHECK_FALSE(FindAura(*player, effect));

	const uint32 trigger = GENERATE(as<uint32>{}, SmiteId, HolyFireId);
	Use(*player, trigger, dummy.get());
	CheckLasts(*player, effect, 10000);

	// Neither a buff nor a drink heals, although Drink has the family flag of Healing Light
	REQUIRE(project.spells.getById(DrinkId)->familyflags() == 1);
	for (const uint32 drink : { DrinkId, DrinkRankTwoId })
	{
		// The Smite started a fight, and the character is below level 5.
		auto& entry = *project.spells.getById(drink);
		entry.set_attributes(0, entry.attributes(0) & ~static_cast<uint32>(spell_attributes::NotInCombat));
		entry.set_baselevel(1);
		entry.set_spelllevel(1);
	}
	for (const uint32 other : { DivineVitalityId, DrinkId, DrinkRankTwoId })
	{
		Use(*player, other, player.get());
		CHECK(FindAura(*player, effect));
	}

	const uint32 improved = HealingOf(*player, HealingLightId, *player);
	CHECK_FALSE(FindAura(*player, effect));
	CHECK(static_cast<float>(improved) == Approx(static_cast<float>(normal) * 1.1f).margin(1.0));
	CHECK(HealingOf(*player, HealingLightId, *player) == normal);

	// Renewing Light uses the bonus and profits from it, also when it only refreshes a running one.
	auto& renewing = *project.spells.getById(RenewingLightId);
	renewing.set_spelllevel(1);
	renewing.set_baselevel(1);
	renewing.mutable_effects(0)->set_basepoints(200);
	renewing.mutable_effects(0)->set_amplitude(200);
	const auto tickOf = [&]
	{
		player->Set<uint32>(object_fields::Health, 1);
		REQUIRE(RunUntil([&] { return player->GetHealth() > 100; }));
		return static_cast<float>(player->GetHealth() - 1);
	};
	Use(*player, RenewingLightId, player.get());
	const float tick = tickOf();
	Use(*player, trigger, dummy.get());
	REQUIRE(FindAura(*player, effect));
	Use(*player, RenewingLightId, player.get());
	CHECK_FALSE(FindAura(*player, effect));
	CHECK(tickOf() == Approx(tick * 1.1f).margin(2.0));
	player->RemoveAllAurasFromCaster(player->GetGuid(), RenewingLightId);

	// So does Hymn of Dawn, for everybody it heals
	const uint32 hymn = HealingOf(*player, HymnOfDawnId, *player);
	REQUIRE(hymn > 20);
	Use(*player, trigger, dummy.get());
	CHECK(HealingOf(*player, HymnOfDawnId, *player) == Percent(hymn, 10));
	CHECK_FALSE(FindAura(*player, effect));
}

TEST_CASE_METHOD(StageBonusFixture, "Cleric Finesse: critical spells and heals restore mana every 3 seconds", "[stage_bonus][cleric]")
{
	REQUIRE_STAGE_DATA(Cleric);
	const auto player = SpawnWithPoints({ Finesse });
	const auto dummy = SpawnDummy();
	const auto manaAfter = [&](const uint32 spellId, const GameUnitS& target)
	{
		Use(*player, spellId, &target);
		return player->Get<uint32>(object_fields::Mana) + project.spells.getById(spellId)->cost();
	};

	CHECK(manaAfter(SmiteId, *dummy) == PlayerMana);

	SetCrits(true);
	CHECK(manaAfter(SmiteId, *dummy) == PlayerMana + 20);
	CHECK(manaAfter(SmiteId, *dummy) == PlayerMana);
	RunFor(std::chrono::milliseconds(3000));
	const uint32 heal = GENERATE(as<uint32>{}, HealingLightId, HymnOfDawnId);
	CHECK(manaAfter(heal, *player) == PlayerMana + 20);
}

TEST_CASE_METHOD(StageBonusFixture, "Cleric Fortitude: Healing Light protects its target", "[stage_bonus][cleric]")
{
	REQUIRE_STAGE_DATA(Cleric);
	const auto player = SpawnWithPoints({ Fortitude });
	const auto ally = SpawnPlayer(8);
	const auto dummy = SpawnDummy();
	const uint32 effect = EffectOf(Fortitude);

	Use(*player, DivineVitalityId, ally.get());
	CHECK_FALSE(FindAura(*ally, effect));

	Use(*player, HealingLightId, ally.get());
	CheckLasts(*ally, effect, 6000);
	CHECK(DamageTaken(*ally, *dummy) == Approx(0.97f));
	CHECK_FALSE(FindAura(*player, effect));
	CHECK(DamageTaken(*player, *dummy) == Approx(1.0f));

	Use(*player, HealingLightId, player.get());
	CHECK(DamageTaken(*player, *dummy) == Approx(0.97f));
}

TEST_CASE_METHOD(StageBonusFixture, "Cleric Fervor: Healing Light can make the next spell free", "[stage_bonus][cleric]")
{
	REQUIRE_STAGE_DATA(Cleric);
	// Every Healing Light procs instead of 5 % of them.
	auto* passive = project.spells.getById(PassiveOf(Fervor));
	REQUIRE(passive->procchance() == 5);
	passive->set_procchance(100);

	const auto player = SpawnWithPoints({ Fervor });
	const auto dummy = SpawnDummy();
	const uint32 effect = EffectOf(Fervor);
	const auto paidFor = [&](const uint32 spellId, const GameUnitS& target)
	{
		Use(*player, spellId, &target);
		return PlayerMana - player->Get<uint32>(object_fields::Mana);
	};

	CHECK(paidFor(SmiteId, *dummy) == project.spells.getById(SmiteId)->cost());
	CHECK_FALSE(FindAura(*player, effect));

	CHECK(paidFor(HealingLightId, *player) == project.spells.getById(HealingLightId)->cost());
	CheckLasts(*player, effect, 10000);
	const uint32 spell = GENERATE(as<uint32>{}, SmiteId, DivineVitalityId, HymnOfDawnId, SanctuaryDomeId);
	const GameUnitS& target = spell == SmiteId ? static_cast<const GameUnitS&>(*dummy) : *player;
	CHECK(paidFor(spell, target) == 0);
	CHECK_FALSE(FindAura(*player, effect));
	CHECK(paidFor(spell, target) == project.spells.getById(spell)->cost());
}

TEST_CASE_METHOD(StageBonusFixture, "Cleric Instinct: a melee hit taken speeds up the next Healing Light every 10 seconds", "[stage_bonus][cleric]")
{
	REQUIRE_STAGE_DATA(Cleric);
	const auto player = SpawnWithPoints({ Instinct });
	const auto dummy = SpawnDummy();
	const uint32 effect = EffectOf(Instinct);

	SwingTaken(*player, *dummy, proc_ex_flags::Dodge);
	CHECK(player->ModifyCastTime(HealingLightId, 1600) == 1600);

	SwingTaken(*player, *dummy);
	CheckLasts(*player, effect, 8000);
	CHECK(player->ModifyCastTime(HealingLightId, 1600) == 1100);
	CHECK(player->ModifyCastTime(SmiteId, 1500) == 1500);

	Use(*player, SmiteId, dummy.get());
	CHECK(FindAura(*player, effect));
	Use(*player, HealingLightId, player.get(), 600);
	CHECK_FALSE(FindAura(*player, effect));
	CHECK(player->ModifyCastTime(HealingLightId, 1600) == 1600);

	SwingTaken(*player, *dummy);
	CHECK_FALSE(FindAura(*player, effect));
}

// Acolyte

TEST_CASE_METHOD(StageBonusFixture, "Acolyte Might: Corrupting Touch ticks strengthen the next Shadowbolt up to five times", "[stage_bonus][acolyte]")
{
	REQUIRE_STAGE_DATA(Acolyte);
	project.spells.getById(CorruptingTouchId)->mutable_effects(0)->set_amplitude(100);
	const auto player = SpawnWithPoints({ Might });
	const auto dummy = SpawnDummy();
	const auto other = SpawnDummy(Vector3(-3.0f, 0.0f, 0.0f));
	const uint32 effect = EffectOf(Might);
	const uint32 normal = DamageOf(*player, ShadowboltId, *dummy);
	REQUIRE(normal > 20);
	CHECK_FALSE(FindAura(*player, effect));

	// Ticks of another spell do not count.
	project.spells.getById(WastingPlagueId)->mutable_effects(0)->set_amplitude(100);
	Use(*player, WastingPlagueId, other.get());
	REQUIRE(other->GetHealth() < DummyHealth);
	CHECK_FALSE(FindAura(*player, effect));

	Use(*player, CorruptingTouchId, other.get());
	REQUIRE(RunUntil([&] { const auto* aura = FindAura(*player, effect); return aura && aura->GetStackCount() >= 5; }));
	RunFor(std::chrono::milliseconds(300));
	CHECK(FindAura(*player, effect)->GetStackCount() == 5);
	CheckLasts(*player, effect, 10000);
	CHECK(player->GetTotalSpellMods(spell_mod_type::Pct, spell_mod_op::Damage, ShadowboltId) == 10);
	CHECK(player->GetTotalSpellMods(spell_mod_type::Pct, spell_mod_op::Damage, CorruptingTouchId) == 0);

	// The Shadowbolt uses up all stacks at once.
	other->RemoveAllAurasFromCaster(player->GetGuid(), CorruptingTouchId);
	Settle();
	CHECK(DamageOf(*player, ShadowboltId, *dummy) == Percent(normal, 10));
	CHECK_FALSE(FindAura(*player, effect));
	CHECK(DamageOf(*player, ShadowboltId, *dummy) == normal);
}

TEST_CASE_METHOD(StageBonusFixture, "Acolyte Finesse: a critical Shadowbolt raises periodic damage", "[stage_bonus][acolyte]")
{
	REQUIRE_STAGE_DATA(Acolyte);
	auto& touch = *project.spells.getById(CorruptingTouchId)->mutable_effects(0);
	touch.set_basepoints(100);
	touch.set_amplitude(200);
	const auto player = SpawnWithPoints({ Finesse });
	const auto dummy = SpawnDummy();
	const auto other = SpawnDummy(Vector3(-3.0f, 0.0f, 0.0f));
	const uint32 effect = EffectOf(Finesse);
	const auto tickOf = [&](GameCreatureS& target)
	{
		const uint32 before = target.GetHealth();
		REQUIRE(RunUntil([&] { return target.GetHealth() < before; }));
		return static_cast<float>(before - target.GetHealth());
	};
	const auto drain = [&]
	{
		const uint32 before = dummy->GetHealth();
		SetPower(*player, object_fields::Mana, PlayerMana);
		player->SetFacing(player->GetAngle(*dummy));
		REQUIRE(CastAt(*player, DrainEssenceId, dummy.get(), project.spells.getById(DrainEssenceId)->duration()) == spell_cast_result::CastOkay);
		REQUIRE(RunUntil([&] { return dummy->GetHealth() < before; }));
		player->CancelCast(spell_interrupt_flags::Any);
		return static_cast<float>(before - dummy->GetHealth());
	};
	auto& drainTick = *project.spells.getById(DrainEssenceTickId)->mutable_effects(0);
	drainTick.set_basepoints(200);
	drainTick.set_basedice(0);
	drainTick.set_diesides(0);
	drainTick.set_diceperlevel(0);

	const uint32 bolt = DamageOf(*player, ShadowboltId, *dummy);
	CHECK_FALSE(FindAura(*player, effect));
	const float drained = drain();
	Use(*player, CorruptingTouchId, other.get());
	const float normal = tickOf(*other);
	REQUIRE(normal >= 100.0f);

	SetCrits(true);
	Use(*player, DrainEssenceTickId, dummy.get());
	CHECK_FALSE(FindAura(*player, effect));
	Use(*player, ShadowboltId, dummy.get());
	CheckLasts(*player, effect, 10000);
	SetCrits(false);

	// The effect that already runs, and the ticks of a channel. Direct damage is not periodic damage.
	CHECK(tickOf(*other) == Approx(normal * 1.05f).margin(1.0));
	CHECK(drain() == Approx(drained * 1.05f).margin(1.0));
	CHECK(DamageOf(*player, ShadowboltId, *dummy) == bolt);
}

TEST_CASE_METHOD(StageBonusFixture, "The ticks of Rot Field have the bonuses for its cast and for periodic damage", "[stage_bonus][acolyte]")
{
	REQUIRE_STAGE_DATA(Acolyte);
	auto& rotField = *project.spells.getById(RotFieldId);
	rotField.set_duration(700);
	rotField.mutable_effects(0)->set_amplitude(200);
	rotField.set_baselevel(1);
	rotField.set_spelllevel(1);
	auto* buff = project.spells.add(TestBuffId);
	REQUIRE(buff);
	buff->set_name("Next Rot Field");
	buff->add_attributes(0);
	buff->add_attributes(0);
	buff->set_baseid(TestBuffId);
	buff->set_duration(10000);
	buff->set_proccharges(1);
	auto* effect = buff->add_effects();
	effect->set_type(spell_effects::ApplyAura);
	effect->set_aura(aura_type::AddPctModifier);
	effect->set_miscvaluea(spell_mod_op::Damage);
	effect->set_affectmask(rotField.familyflags());
	effect->set_basepoints(50);

	const auto player = SpawnWithPoints({ Finesse });
	const auto dummy = SpawnDummy();
	const auto apply = [&](const uint32 spellId)
	{
		SpellTargetMap self;
		self.SetTargetMap(spell_cast_target_flags::Self);
		player->CastSpell(self, *project.spells.getById(spellId), 0, true, 0);
		REQUIRE(FindAura(*player, spellId));
	};
	const auto cast = [&]
	{
		SetPower(*player, object_fields::Mana, PlayerMana);
		player->SetFacing(player->GetAngle(*dummy));
		REQUIRE(CastAt(*player, RotFieldId, dummy.get()) == spell_cast_result::CastOkay);
	};
	const auto tick = [&]
	{
		const uint32 before = dummy->GetHealth();
		REQUIRE(RunUntil([&] { return dummy->GetHealth() < before; }));
		return before - dummy->GetHealth();
	};

	cast();
	const uint32 normal = tick();
	REQUIRE(normal > 10);
	apply(EffectOf(Finesse));
	CHECK(tick() == Percent(normal, 5));
	player->RemoveAllAurasFromCaster(player->GetGuid(), EffectOf(Finesse));
	RunFor(std::chrono::milliseconds(700));

	apply(TestBuffId);
	cast();
	CHECK_FALSE(FindAura(*player, TestBuffId));
	CHECK(tick() == Percent(normal, 50));
	// Gained while the ground rots: not for this one, and not used by it
	apply(TestBuffId);
	CHECK(tick() == Percent(normal, 50));
	CHECK(FindAura(*player, TestBuffId));
}

TEST_CASE_METHOD(StageBonusFixture, "Acolyte Fortitude: kills heal", "[stage_bonus][acolyte]")
{
	REQUIRE_STAGE_DATA(Acolyte);
	const auto player = SpawnWithPoints({ Fortitude });
	const auto dummy = SpawnDummy();
	REQUIRE(player->GetMaxHealth() == 1050);
	player->Set<uint32>(object_fields::Health, 500);

	Use(*player, ShadowboltId, dummy.get());
	CHECK(player->GetHealth() == 500);
	KillCreature(*player);
	CHECK(player->GetHealth() == 552);
}

TEST_CASE_METHOD(StageBonusFixture, "Acolyte Fervor: Drain Essence ticks can restore mana", "[stage_bonus][acolyte]")
{
	REQUIRE_STAGE_DATA(Acolyte);
	// Every tick procs instead of 45 % of them.
	auto* passive = project.spells.getById(PassiveOf(Fervor));
	REQUIRE(passive->procchance() == 45);
	passive->set_procchance(100);
	const auto player = SpawnWithPoints({ Fervor });
	const auto dummy = SpawnDummy();
	SetPower(*player, object_fields::Mana, 500);

	const auto cast = [&](const uint32 spellId)
	{
		REQUIRE(CastAt(*player, spellId, dummy.get()) == spell_cast_result::CastOkay);
		RunFor(std::chrono::milliseconds(400));
		return player->Get<uint32>(object_fields::Mana);
	};
	player->SetFacing(player->GetAngle(*dummy));

	CHECK(cast(ShadowboltId) == 500 - project.spells.getById(ShadowboltId)->cost());
	SetPower(*player, object_fields::Mana, 500);
	// The channel casts this once per tick.
	REQUIRE(project.spells.getById(DrainEssenceTickId)->cost() == 0);
	CHECK(cast(DrainEssenceTickId) == 510);
	CHECK(cast(DrainEssenceTickId) == 520);
}

TEST_CASE_METHOD(StageBonusFixture, "Acolyte Instinct: melee attackers deal less damage", "[stage_bonus][acolyte]")
{
	REQUIRE_STAGE_DATA(Acolyte);
	const auto player = SpawnWithPoints({ Instinct });
	const auto dummy = SpawnDummy();
	const auto other = SpawnDummy(Vector3(-3.0f, 0.0f, 0.0f));
	const uint32 effect = EffectOf(Instinct);

	SwingTaken(*player, *dummy, proc_ex_flags::Dodge);
	SwingHit(*player, *dummy);
	CHECK(DamageDone(*dummy) == Approx(1.0f));

	SwingTaken(*player, *dummy);
	SwingTaken(*player, *dummy);
	CheckLasts(*dummy, effect, 6000);
	CHECK(DamageDone(*dummy) == Approx(0.95f));
	CHECK(DamageDone(*other) == Approx(1.0f));
	CHECK(DamageDone(*player) == Approx(1.0f));
}

// Scout

TEST_CASE_METHOD(StageBonusFixture, "Scout Might: the melee technique after Throwing Knife deals more damage", "[stage_bonus][scout]")
{
	REQUIRE_STAGE_DATA(Scout);
	const auto player = SpawnWithPoints({ Might });
	const auto dummy = SpawnDummy();
	const uint32 effect = EffectOf(Might);
	const uint32 normal = DamageOf(*player, RuthlessStrikeId, *dummy);
	REQUIRE(normal > 100);
	CHECK_FALSE(FindAura(*player, effect));

	const uint32 knife = DamageOf(*player, ThrowingKnifeId, *dummy);
	CheckLasts(*player, effect, 6000);
	CHECK(DamageOf(*player, ThrowingKnifeId, *dummy) == knife);
	Use(*player, EvasiveStepId, player.get());
	SwingHit(*player, *dummy);
	CHECK(FindAura(*player, effect));

	CHECK(DamageOf(*player, RuthlessStrikeId, *dummy) == Percent(normal, 15));
	CHECK_FALSE(FindAura(*player, effect));
	CHECK(DamageOf(*player, RuthlessStrikeId, *dummy) == normal);
}

TEST_CASE_METHOD(StageBonusFixture, "A guaranteed crit counts for both hits of Twin Slash", "[stage_bonus][scout]")
{
	REQUIRE_STAGE_DATA(Scout);
	const auto player = SpawnWithPoints({});
	const auto dummy = SpawnDummy();
	const auto beside = SpawnDummy(dummy->GetPosition() + Vector3(0.0f, 0.0f, 1.0f));
	const auto slash = [&]
	{
		const uint32 before = beside->GetHealth();
		const uint32 first = DamageOf(*player, TwinSlashId, *dummy);
		return std::make_pair(first, before - beside->GetHealth());
	};
	const auto [first, second] = slash();
	REQUIRE(first > 100);
	REQUIRE(second > 100);

	const float multiplier = player->GetCombatSettings().spell_weapon_crit_multiplier();
	REQUIRE(multiplier > 1.0f);
	Use(*player, SteadyHandId, player.get());
	REQUIRE(FindAura(*player, SteadyHandId));
	const auto [critFirst, critSecond] = slash();
	CHECK(critFirst == static_cast<uint32>(static_cast<float>(first) * multiplier));
	CHECK(critSecond == static_cast<uint32>(static_cast<float>(second) * multiplier));
	CHECK_FALSE(FindAura(*player, SteadyHandId));
	CHECK(slash() == std::make_pair(first, second));
}

TEST_CASE_METHOD(StageBonusFixture, "Scout Finesse: critical melee hits raise the attack speed", "[stage_bonus][scout]")
{
	REQUIRE_STAGE_DATA(Scout);
	const auto player = SpawnWithPoints({ Finesse });
	const auto dummy = SpawnDummy();
	const uint32 effect = EffectOf(Finesse);

	SwingHit(*player, *dummy);
	CHECK(player->GetAttackSpeedMultiplier() == Approx(1.0f));

	// Two crits, one effect
	SwingHit(*player, *dummy, proc_ex_flags::NormalHit | proc_ex_flags::CriticalHit);
	SetCrits(true);
	Use(*player, QuickCutId, dummy.get());
	CheckLasts(*player, effect, 6000);
	CHECK(player->GetAttackSpeedMultiplier() == Approx(1.04f));
}

TEST_CASE_METHOD(StageBonusFixture, "Scout Fortitude: Evasive Step heals", "[stage_bonus][scout]")
{
	REQUIRE_STAGE_DATA(Scout);
	const auto player = SpawnWithPoints({ Fortitude });
	REQUIRE(player->GetMaxHealth() == 1050);
	player->Set<uint32>(object_fields::Health, 500);

	Use(*player, SprintId, player.get());
	CHECK(player->GetHealth() == 500);
	Use(*player, EvasiveStepId, player.get());
	CHECK(player->GetHealth() == 552);
}

TEST_CASE_METHOD(StageBonusFixture, "Scout Fervor: Quick Cut can refund energy", "[stage_bonus][scout]")
{
	REQUIRE_STAGE_DATA(Scout);
	auto* passive = project.spells.getById(PassiveOf(Fervor));
	REQUIRE(passive->procchance() == 15);
	passive->set_procchance(100);
	// Energy would regenerate while the test waits.
	project.combatSettings.set_energy_regen_per_second(0.0f);

	const auto player = SpawnWithPoints({ Fervor });
	const auto dummy = SpawnDummy();

	Use(*player, RuthlessStrikeId, dummy.get());
	CHECK(player->Get<int32>(object_fields::Energy) == 100 - static_cast<int32>(project.spells.getById(RuthlessStrikeId)->cost()));
	Use(*player, QuickCutId, dummy.get());
	CHECK(player->Get<int32>(object_fields::Energy) == 120 - static_cast<int32>(project.spells.getById(QuickCutId)->cost()));
}

TEST_CASE_METHOD(StageBonusFixture, "Scout Instinct: a dodge gives speed", "[stage_bonus][scout]")
{
	REQUIRE_STAGE_DATA(Scout);
	const auto player = SpawnWithPoints({ Instinct });
	const auto dummy = SpawnDummy();
	const uint32 effect = EffectOf(Instinct);
	const float speed = player->GetSpeed(movement_type::Run);

	SwingTaken(*player, *dummy);
	SwingTaken(*player, *dummy, proc_ex_flags::Parry);
	CHECK_FALSE(FindAura(*player, effect));

	SwingTaken(*player, *dummy, proc_ex_flags::Dodge);
	CheckLasts(*player, effect, 4000);
	CHECK(player->GetSpeed(movement_type::Run) == Approx(speed * 1.15f));
}

// Several effects at once

TEST_CASE_METHOD(StageBonusFixture, "The effects of stage 2 and stage 3 replace each other", "[stage_bonus]")
{
	REQUIRE_STAGE_DATA(Mage);
	const auto player = SpawnWithPoints({ Might });
	KillCreature(*player);
	REQUIRE(FindAura(*player, EffectOf(Might)));

	// Stage 2 is gone, what it triggered runs on until stage 3 triggers.
	Assign(*player, Might, StageThreePoints - StageTwoPoints);
	REQUIRE(player->GetTotalSpellMods(spell_mod_type::Pct, spell_mod_op::Damage, FrostboltId) == 12);
	KillCreature(*player);
	CHECK(player->GetTotalSpellMods(spell_mod_type::Pct, spell_mod_op::Damage, FrostboltId) == 24);
	CHECK_FALSE(FindAura(*player, EffectOf(Might)));

	player->ResetAttributePoints();
	Assign(*player, Might, StageTwoPoints);
	KillCreature(*player);
	CHECK(player->GetTotalSpellMods(spell_mod_type::Pct, spell_mod_op::Damage, FrostboltId) == 12);
	CHECK_FALSE(FindAura(*player, EffectOf(Might, 3)));
}

TEST_CASE_METHOD(StageBonusFixture, "Stacks of stage 2 and stage 3 do not add up", "[stage_bonus]")
{
	REQUIRE_STAGE_DATA(Acolyte);
	const auto player = SpawnWithPoints({ Might });
	const auto dummy = SpawnDummy();
	const auto tick = [&]
	{
		player->TriggerProcEvent(spell_proc_flags::DonePeriodicDamage, dummy.get(), 10, proc_ex_flags::NormalHit, spell_school::Shadow, false,
			project.spells.getById(CorruptingTouchId)->familyflags());
		Settle();
	};
	tick();
	tick();
	REQUIRE(player->GetTotalSpellMods(spell_mod_type::Pct, spell_mod_op::Damage, ShadowboltId) == 4);

	Assign(*player, Might, StageThreePoints - StageTwoPoints);
	tick();
	CHECK(player->GetTotalSpellMods(spell_mod_type::Pct, spell_mod_op::Damage, ShadowboltId) == 4);
	CHECK_FALSE(FindAura(*player, EffectOf(Might)));
	tick();
	CHECK(player->GetTotalSpellMods(spell_mod_type::Pct, spell_mod_op::Damage, ShadowboltId) == 8);
}

TEST_CASE_METHOD(StageBonusFixture, "A bonus and a talent for the next technique keep their own charges", "[stage_bonus]")
{
	REQUIRE_STAGE_DATA(Scout);
	const auto player = SpawnWithPoints({ Might });
	const auto dummy = SpawnDummy();
	const uint32 effect = EffectOf(Might);
	SpellTargetMap self;
	self.SetTargetMap(spell_cast_target_flags::Self);
	player->CastSpell(self, *project.spells.getById(RiposteId), 0, true, 0);
	Settle();

	Use(*player, ThrowingKnifeId, dummy.get());
	SwingTaken(*player, *dummy, proc_ex_flags::Dodge);
	REQUIRE(FindAura(*player, effect));
	REQUIRE(FindAura(*player, RiposteBuffId));

	// Riposte is for Quick Cut only
	Use(*player, WoundingStrikeId, dummy.get());
	CHECK_FALSE(FindAura(*player, effect));
	CHECK(FindAura(*player, RiposteBuffId));

	Use(*player, ThrowingKnifeId, dummy.get());
	REQUIRE(FindAura(*player, effect));
	Use(*player, QuickCutId, dummy.get());
	CHECK_FALSE(FindAura(*player, effect));
	CHECK_FALSE(FindAura(*player, RiposteBuffId));
}

TEST_CASE_METHOD(StageBonusFixture, "Bonuses of a Cleric for the next spell keep their own charges", "[stage_bonus]")
{
	REQUIRE_STAGE_DATA(Cleric);
	project.spells.getById(PassiveOf(Fervor))->set_procchance(100);
	const auto player = SpawnWithPoints({ Might, Fervor, Instinct });
	const auto dummy = SpawnDummy();

	SwingTaken(*player, *dummy);
	Use(*player, SmiteId, dummy.get());
	REQUIRE(FindAura(*player, EffectOf(Might)));
	REQUIRE(FindAura(*player, EffectOf(Instinct)));

	Use(*player, HealingLightId, player.get(), 600);
	CHECK_FALSE(FindAura(*player, EffectOf(Might)));
	CHECK_FALSE(FindAura(*player, EffectOf(Instinct)));
	CHECK(FindAura(*player, EffectOf(Fervor)));

	// The free Smite uses up only the free spell, and strengthens the next heal again.
	Use(*player, SmiteId, dummy.get());
	CHECK_FALSE(FindAura(*player, EffectOf(Fervor)));
	CHECK(FindAura(*player, EffectOf(Might)));
}
