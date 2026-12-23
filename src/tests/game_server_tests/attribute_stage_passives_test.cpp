// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Attribute stages: 5, 10 and 15 assigned points grant passive spells. They are derived from the
// points, so they are neither known spells nor saved, and every world a character enters grants them anew.

#include "game/attribute.h"
#include "game/aura.h"
#include "game/spell.h"
#include "game_server/character_data.h"
#include "game_server/spells/aura_container.h"

#include "catch.hpp"
#include "persistent_pet_fixture.h"

#include <algorithm>
#include <chrono>
#include <thread>

using namespace mmo;

namespace
{
	constexpr uint32 PowerId = 5;
	constexpr uint32 FortitudeId = 7;

	constexpr uint32 PowerStageOne = 2101;
	constexpr uint32 FortitudeStageOne = 2102;
	constexpr uint32 MainPowerTwo = 2110;
	constexpr uint32 MainPowerThree = 2111;
	constexpr uint32 MainFortitudeTwo = 2112;
	constexpr uint32 MainFortitudeThree = 2113;
	constexpr uint32 OtherPowerTwo = 2120;
	constexpr uint32 OtherPowerThree = 2121;
	constexpr uint32 OtherFortitudeTwo = 2122;
	constexpr uint32 OtherFortitudeThree = 2123;

	constexpr uint32 KnownPassive = 2190;
	constexpr uint32 PlusTwentyBuff = 2191;
	constexpr uint32 MissingSpell = 9999;

	// What the bonuses add to the attribute they belong to, so the value shows which are in effect
	constexpr int32 StageOneBonus = 100;
	constexpr int32 StageTwoBonus = 1000;
	constexpr int32 StageThreeBonus = 3000;
	constexpr int32 KnownPassiveBonus = 500;

	/// Base value of every attribute of the test classes
	constexpr uint32 BaseValue = 20;

	using Spells = std::vector<uint32>;

	struct AttributeStageFixture : pet_tests::PersistentPetFixture
	{
		AttributeStageFixture()
		{
			for (uint32 id = PowerId; id < MaxAttributes; ++id)
			{
				auto* attribute = project.attributes.add(id);
				attribute->set_name("Attribute");
				attribute->add_stagethresholds(5);
				attribute->add_stagethresholds(10);
				attribute->add_stagethresholds(15);
			}
			project.attributes.getById(PowerId)->set_stagespell(PowerStageOne);
			project.attributes.getById(FortitudeId)->set_stagespell(FortitudeStageOne);

			for (auto* entry : { mainClass, otherClass })
			{
				// One health per point of Fortitude
				auto* healthSource = entry->add_healthstatsources();
				healthSource->set_statid(FortitudeId);
				healthSource->set_factor(1.0f);

				// And one mana, so losing the bonuses lowers both maximums
				auto* manaSource = entry->add_manastatsources();
				manaSource->set_statid(FortitudeId);
				manaSource->set_factor(1.0f);

				for (auto& levelValues : *entry->mutable_levelbasevalues())
				{
					levelValues.set_attributepoints(10000);
					levelValues.clear_attributes();
					for (uint32 id = 0; id < MaxAttributes; ++id)
					{
						levelValues.add_attributes(BaseValue);
					}
				}
			}

			AddStage(*mainClass, PowerId, 2, MainPowerTwo);
			AddStage(*mainClass, PowerId, 3, MainPowerThree);
			AddStage(*mainClass, FortitudeId, 2, MainFortitudeTwo);
			AddStage(*mainClass, FortitudeId, 3, MainFortitudeThree);
			AddStage(*otherClass, PowerId, 2, OtherPowerTwo);
			AddStage(*otherClass, PowerId, 3, OtherPowerThree);
			AddStage(*otherClass, FortitudeId, 2, OtherFortitudeTwo);
			AddStage(*otherClass, FortitudeId, 3, OtherFortitudeThree);

			AddStatSpell(PowerStageOne, spell_attributes::Passive, PowerId, StageOneBonus);
			AddStatSpell(FortitudeStageOne, spell_attributes::Passive, FortitudeId, StageOneBonus);
			for (const uint32 id : { MainPowerTwo, OtherPowerTwo })
			{
				AddStatSpell(id, spell_attributes::Passive, PowerId, StageTwoBonus);
			}
			for (const uint32 id : { MainPowerThree, OtherPowerThree })
			{
				AddStatSpell(id, spell_attributes::Passive, PowerId, StageThreeBonus);
			}
			for (const uint32 id : { MainFortitudeTwo, OtherFortitudeTwo })
			{
				AddStatSpell(id, spell_attributes::Passive, FortitudeId, StageTwoBonus);
			}
			for (const uint32 id : { MainFortitudeThree, OtherFortitudeThree })
			{
				AddStatSpell(id, spell_attributes::Passive, FortitudeId, StageThreeBonus);
			}

			AddStatSpell(KnownPassive, spell_attributes::Passive, FortitudeId, KnownPassiveBonus);
			AddStatSpell(PlusTwentyBuff, 0, PowerId, 20);
		}

		static void AddStage(proto::ClassEntry& entry, const uint32 attribute, const uint32 stage, const uint32 spell)
		{
			auto* classStage = entry.add_attributestages();
			classStage->set_attribute(attribute);
			classStage->set_stage(stage);
			classStage->set_spell(spell);
		}

		void AddStatSpell(const uint32 id, const uint32 attributesA, const uint32 attribute, const int32 amount)
		{
			auto* spell = project.spells.add(id);
			spell->set_name("Stage bonus");
			spell->add_attributes(attributesA);
			spell->add_attributes(0);
			auto* effect = spell->add_effects();
			effect->set_index(0);
			effect->set_type(spell_effects::ApplyAura);
			effect->set_aura(aura_type::ModStat);
			effect->set_miscvaluea(static_cast<int32>(attribute));
			effect->set_basepoints(amount);
			effect->set_targeta(spell_effect_targets::Caster);
		}

		static void Assign(GamePlayerS& player, const uint32 attribute, const uint32 points)
		{
			for (uint32 i = 0; i < points; ++i)
			{
				REQUIRE(player.AddAttributePoint(attribute));
			}
		}

		static CharacterClassData MakeSpending(const GamePlayerS& player, const uint32 attribute, const uint32 points, const uint32 classId = pet_tests::MainClassId)
		{
			CharacterClassData spending;
			spending.classId = classId;
			spending.classLevel = 1;
			spending.attributePointsSpent[attribute] = points;
			spending.attributeLayout = player.GetAttributeLayout();
			return spending;
		}

		static uint32 CountAuras(const GamePlayerS& player, const uint32 spellId)
		{
			uint32 count = 0;
			player.ForEachAura([&count, spellId](const AuraContainer& aura)
				{
					if (aura.GetSpellId() == spellId)
					{
						++count;
					}
				});
			return count;
		}

		/// Checks that exactly these stage spells are in effect, each with one applied aura.
		static void CheckStages(const GamePlayerS& player, const Spells& expected)
		{
			CHECK(player.GetActiveStageSpells() == expected);

			Spells auras;
			player.ForEachAura([&auras](const AuraContainer& aura)
				{
					if (aura.GetSpellId() < KnownPassive)
					{
						CHECK(aura.IsApplied());
						auras.push_back(aura.GetSpellId());
					}
				});
			std::sort(auras.begin(), auras.end());
			CHECK(auras == expected);
		}

		static uint32 GetAttribute(const GamePlayerS& player, const uint32 attribute)
		{
			return player.Get<uint32>(object_fields::Stat + attribute);
		}

		/// Enters a world as RealmConnector::SpawnCharacter and Player::OnSpawned do it: the points
		/// before, the passives when the character spawned, and the health it brings along after them.
		std::shared_ptr<GamePlayerS> EnterWorld(WorldInstance& instance, const CharacterClassData& spending, const uint32 health, const Spells& knownSpells = {})
		{
			auto player = SpawnPlayer(4, false);
			player->SetKnownSpells(knownSpells);
			REQUIRE(player->ApplyAttributeSpending(spending));
			CHECK(player->GetActiveStageSpells().empty());
			player->Set<uint32>(object_fields::Health, std::min(health, player->GetMaxHealth()));

			GamePlayerS& character = *player;
			const scoped_connection onSpawned{ character.spawned.connect([&character, health](WorldInstance&)
				{
					character.ActivatePassiveSpells();
					character.Set<uint32>(object_fields::Health, std::min(health, character.GetMaxHealth()));
				}) };
			instance.AddGameObject(character);
			return player;
		}
	};
}

TEST_CASE_METHOD(AttributeStageFixture, "Assigned points grant and exchange the stage bonuses", "[attribute_stages]")
{
	const auto player = SpawnPlayer();

	Assign(*player, PowerId, 4);
	CheckStages(*player, {});
	CHECK(GetAttribute(*player, PowerId) == BaseValue + 4);

	Assign(*player, PowerId, 1);
	CheckStages(*player, { PowerStageOne });
	CHECK(GetAttribute(*player, PowerId) == BaseValue + 5 + StageOneBonus);

	Assign(*player, PowerId, 4);
	CheckStages(*player, { PowerStageOne });

	Assign(*player, PowerId, 1);
	CheckStages(*player, { PowerStageOne, MainPowerTwo });
	CHECK(GetAttribute(*player, PowerId) == BaseValue + 10 + StageOneBonus + StageTwoBonus);

	Assign(*player, PowerId, 5);
	CheckStages(*player, { PowerStageOne, MainPowerThree });
	CHECK(GetAttribute(*player, PowerId) == BaseValue + 15 + StageOneBonus + StageThreeBonus);
}

TEST_CASE_METHOD(AttributeStageFixture, "Resetting the points removes the stage bonuses and caps health", "[attribute_stages]")
{
	const auto player = SpawnPlayer();
	const uint32 maxHealthBefore = player->GetMaxHealth();

	Assign(*player, FortitudeId, 15);
	CheckStages(*player, { FortitudeStageOne, MainFortitudeThree });
	REQUIRE(player->GetMaxHealth() > maxHealthBefore);
	player->Set<uint32>(object_fields::Health, player->GetMaxHealth());

	player->ResetAttributePoints();
	CheckStages(*player, {});
	CHECK(GetAttribute(*player, FortitudeId) == BaseValue);
	CHECK(player->GetMaxHealth() == maxHealthBefore);
	CHECK(player->GetHealth() == maxHealthBefore);
}

TEST_CASE_METHOD(AttributeStageFixture, "Reaching stage 3 at full health costs no health", "[attribute_stages]")
{
	// Stage 2 goes before stage 3 comes, which lowers the maximum for a moment.
	const auto player = SpawnPlayer();
	Assign(*player, FortitudeId, 14);
	const uint32 health = player->GetMaxHealth();
	player->Set<uint32>(object_fields::Health, health);

	Assign(*player, FortitudeId, 1);
	CheckStages(*player, { FortitudeStageOne, MainFortitudeThree });
	CHECK(player->GetMaxHealth() > health);
	CHECK(player->GetHealth() == health);
}

TEST_CASE_METHOD(AttributeStageFixture, "Applying saved spending grants each stage bonus once", "[attribute_stages]")
{
	const auto player = SpawnPlayer();
	uint32 stageTwoApplied = 0;
	const scoped_connection onAura{ player->auraApplyChanged.connect([&stageTwoApplied](const AuraContainer& aura, const bool)
		{
			if (aura.GetSpellId() == MainPowerTwo)
			{
				++stageTwoApplied;
			}
		}) };

	const CharacterClassData spending = MakeSpending(*player, PowerId, 15);
	REQUIRE(player->ApplyAttributeSpending(spending));
	CheckStages(*player, { PowerStageOne, MainPowerThree });

	// The stages are worked out once for the result, not for every replayed point
	CHECK(stageTwoApplied == 0);

	REQUIRE(player->ApplyAttributeSpending(spending));
	CheckStages(*player, { PowerStageOne, MainPowerThree });
	CHECK(GetAttribute(*player, PowerId) == BaseValue + 15 + StageOneBonus + StageThreeBonus);

	// Nothing spent, and spending of another attribute layout
	REQUIRE(player->ApplyAttributeSpending(MakeSpending(*player, PowerId, 0)));
	CheckStages(*player, {});

	REQUIRE(player->ApplyAttributeSpending(spending));
	CharacterClassData outdated = spending;
	outdated.attributeLayout += 1;
	CHECK_FALSE(player->ApplyAttributeSpending(outdated));
	CheckStages(*player, {});
}

TEST_CASE_METHOD(AttributeStageFixture, "Replayed spending fills the replicated points up to 255", "[attribute_stages]")
{
	const auto player = SpawnPlayer(10);
	const auto assigned = [&player](const uint32 attribute)
	{
		return (player->Get<uint32>(object_fields::AttributePointsAssigned + attribute / 4) >> ((attribute % 4) * 8)) & 0xFF;
	};

	REQUIRE(player->ApplyAttributeSpending(MakeSpending(*player, PowerId, 15)));
	CHECK(assigned(PowerId) == 15);

	REQUIRE(player->ApplyAttributeSpending(MakeSpending(*player, PowerId, 255)));
	CHECK(assigned(PowerId) == 255);

	REQUIRE(player->ApplyAttributeSpending(MakeSpending(*player, PowerId, 300)));
	CHECK(player->GetAttributePointsByAttribute(PowerId) == 300);
	CHECK(assigned(PowerId) == 255);
	CHECK(assigned(PowerId - 1) == 0);
	CHECK(assigned(PowerId + 1) == 0);
}

TEST_CASE_METHOD(AttributeStageFixture, "Switching the class exchanges the stage bonuses", "[attribute_stages]")
{
	const auto player = SpawnPlayer();
	Assign(*player, PowerId, 15);
	Assign(*player, FortitudeId, 5);
	const Spells mainStages{ PowerStageOne, FortitudeStageOne, MainPowerThree };
	CheckStages(*player, mainStages);

	REQUIRE(player->ChangeClass(pet_tests::OtherClassId));
	CheckStages(*player, {});
	CHECK(GetAttribute(*player, PowerId) == BaseValue);

	Assign(*player, PowerId, 10);
	Assign(*player, FortitudeId, 15);
	const Spells otherStages{ PowerStageOne, FortitudeStageOne, OtherPowerTwo, OtherFortitudeThree };
	CheckStages(*player, otherStages);

	REQUIRE(player->ChangeClass(pet_tests::MainClassId));
	CheckStages(*player, mainStages);
	CHECK(GetAttribute(*player, PowerId) == BaseValue + 15 + StageOneBonus + StageThreeBonus);
	CHECK(GetAttribute(*player, FortitudeId) == BaseValue + 5 + StageOneBonus);
	CHECK(player->GetHealth() == player->GetMaxHealth());

	REQUIRE(player->ChangeClass(pet_tests::OtherClassId));
	CheckStages(*player, otherStages);
	CHECK(GetAttribute(*player, PowerId) == BaseValue + 10 + StageOneBonus + StageTwoBonus);
	CHECK(GetAttribute(*player, FortitudeId) == BaseValue + 15 + StageOneBonus + StageThreeBonus);
}

TEST_CASE_METHOD(AttributeStageFixture, "Stage bonuses survive death and resurrection", "[attribute_stages]")
{
	const auto player = SpawnPlayer();
	Assign(*player, FortitudeId, 10);
	const Spells stages{ FortitudeStageOne, MainFortitudeTwo };
	const uint32 maxHealth = player->GetMaxHealth();

	player->Kill(nullptr);
	REQUIRE_FALSE(player->IsAlive());
	CheckStages(*player, stages);
	CHECK(player->GetMaxHealth() == maxHealth);

	// Points assigned while dead count at once and do not bring the character back
	Assign(*player, FortitudeId, 5);
	CheckStages(*player, { FortitudeStageOne, MainFortitudeThree });
	CHECK(player->GetHealth() == 0);

	player->Set<uint32>(object_fields::Health, player->GetMaxHealth() / 2);
	player->OnResurrected();
	CheckStages(*player, { FortitudeStageOne, MainFortitudeThree });
}

TEST_CASE_METHOD(AttributeStageFixture, "Paths that strip auras leave the stage bonuses alone", "[attribute_stages]")
{
	const auto player = SpawnPlayer();
	Assign(*player, PowerId, 15);
	const Spells stages{ PowerStageOne, MainPowerThree };

	player->RemoveAurasFromOtherCasters();
	CheckStages(*player, stages);

	player->RemoveAurasByInterrupt(0xFFFFFFFF);
	CheckStages(*player, stages);

	player->RefreshWeaponBoundAuras();
	CheckStages(*player, stages);

	player->ResetTalents();
	CheckStages(*player, stages);
}

TEST_CASE_METHOD(AttributeStageFixture, "Stage spells are neither known nor saved", "[attribute_stages]")
{
	const auto player = SpawnPlayer();
	uint32 learned = 0;
	const scoped_connection onLearned{ player->spellLearned.connect([&learned](GameUnitS&, const proto::SpellEntry&) { ++learned; }) };

	Assign(*player, PowerId, 15);
	CheckStages(*player, { PowerStageOne, MainPowerThree });

	CHECK(learned == 0);
	CHECK(player->GetSpells().empty());
	CHECK(player->GetKnownSpellIds().empty());
	CHECK(player->GetPersistentAuras().empty());
	for (const CharacterClassData& classData : player->GetKnownClasses())
	{
		CHECK(classData.talentRanks.empty());
	}
}

TEST_CASE_METHOD(AttributeStageFixture, "Bonuses from items and buffs do not reach a stage", "[attribute_stages]")
{
	const auto player = SpawnPlayer();
	Assign(*player, PowerId, 4);

	REQUIRE(CastAt(*player, PlusTwentyBuff, nullptr) == spell_cast_result::CastOkay);
	REQUIRE(CountAuras(*player, PlusTwentyBuff) == 1);
	REQUIRE(GetAttribute(*player, PowerId) == BaseValue + 4 + 20);
	player->RefreshAttributeStages();
	CHECK(player->GetActiveStageSpells().empty());

	// Equipment adds to the same modifier
	player->UpdateModifierValue(GameUnitS::GetUnitModByStat(PowerId), unit_mod_type::TotalValue, 20.0f, true);
	player->RefreshAttributeStages();
	CHECK(player->GetActiveStageSpells().empty());

	Assign(*player, PowerId, 1);
	CHECK(player->GetActiveStageSpells() == Spells{ PowerStageOne });
}

TEST_CASE_METHOD(AttributeStageFixture, "A stage spell missing in the data is skipped", "[attribute_stages]")
{
	project.attributes.getById(PowerId)->set_stagespell(MissingSpell);

	const auto player = SpawnPlayer();
	Assign(*player, PowerId, 10);
	CheckStages(*player, { MainPowerTwo });

	player->ResetAttributePoints();
	CheckStages(*player, {});
}

TEST_CASE_METHOD(AttributeStageFixture, "Login applies the stage bonuses once and keeps the saved health", "[attribute_stages]")
{
	const auto reference = SpawnPlayer();
	Assign(*reference, FortitudeId, 15);
	const uint32 fullHealth = reference->GetMaxHealth();

	const auto player = EnterWorld(*world, MakeSpending(*reference, FortitudeId, 15), fullHealth);
	CheckStages(*player, { FortitudeStageOne, MainFortitudeThree });
	CHECK(GetAttribute(*player, FortitudeId) == BaseValue + 15 + StageOneBonus + StageThreeBonus);
	CHECK(player->GetMaxHealth() == fullHealth);
	CHECK(player->GetHealth() == fullHealth);
}

TEST_CASE_METHOD(AttributeStageFixture, "A character entering the world dead stays dead and has its stage bonuses", "[attribute_stages]")
{
	const auto reference = SpawnPlayer();
	const auto player = EnterWorld(*world, MakeSpending(*reference, FortitudeId, 15), 0);
	CheckStages(*player, { FortitudeStageOne, MainFortitudeThree });
	CHECK(player->GetHealth() == 0);
}

TEST_CASE_METHOD(AttributeStageFixture, "Another world node grants the stage bonuses once and keeps the health", "[attribute_stages]")
{
	const auto player = SpawnPlayer();
	player->AddSpell(KnownPassive);
	Assign(*player, FortitudeId, 15);
	const uint32 maxHealth = player->GetMaxHealth();
	const uint32 maxMana = player->Get<uint32>(object_fields::MaxMana);
	player->Set<uint32>(object_fields::Health, maxHealth);
	player->Set<uint32>(object_fields::Mana, maxMana);

	// The character is saved and handed over when it leaves, as Player::OnDespawned does it
	uint32 savedHealth = 0;
	uint32 savedMana = 0;
	const scoped_connection onDespawned{ player->despawned.connect([&](GameObjectS&)
		{
			savedHealth = player->GetHealth();
			savedMana = player->Get<uint32>(object_fields::Mana);
			CHECK(player->GetPersistentAuras().empty());
		}) };
	world->RemoveGameObject(*player);
	CHECK(savedHealth == maxHealth);
	CHECK(savedMana == maxMana);
	CheckStages(*player, {});

	// Without its bonuses the character has room for less than what was saved
	REQUIRE(player->Get<uint32>(object_fields::MaxMana) < maxMana);

	WorldInstance& otherShard = manager->CreateInstance(0);
	const auto arrived = EnterWorld(otherShard, MakeSpending(*player, FortitudeId, 15), savedHealth, { KnownPassive });
	CheckStages(*arrived, { FortitudeStageOne, MainFortitudeThree });
	CHECK(CountAuras(*arrived, KnownPassive) == 1);
	CHECK(GetAttribute(*arrived, FortitudeId) == BaseValue + 15 + StageOneBonus + StageThreeBonus + KnownPassiveBonus);
	CHECK(arrived->GetMaxHealth() == maxHealth);
	CHECK(arrived->GetHealth() == maxHealth);
	CHECK(arrived->Get<uint32>(object_fields::MaxMana) == maxMana);
}

TEST_CASE_METHOD(AttributeStageFixture, "What regenerated since the last settlement survives a despawn and a change of the bonuses", "[attribute_stages]")
{
	// 100 mana per second
	mainClass->set_basemanaregenpertick(200.0f);
	const auto player = SpawnPlayer();
	Assign(*player, FortitudeId, 4);
	player->StartRegeneration();

	player->SettleRegeneration();
	player->Set<uint32>(object_fields::Mana, 0);
	std::this_thread::sleep_for(std::chrono::milliseconds(200));

	SECTION("Despawn")
	{
		// An aura on an attribute, whose removal changes the maximum
		project.attributes.getById(FortitudeId)->set_stagethresholds(0, 4);
		player->RefreshAttributeStages();
		REQUIRE(player->GetActiveStageSpells() == Spells{ FortitudeStageOne });
		player->SettleRegeneration();
		player->Set<uint32>(object_fields::Mana, 0);
		std::this_thread::sleep_for(std::chrono::milliseconds(200));

		uint32 savedMana = 0;
		const scoped_connection onDespawned{ player->despawned.connect([&](GameObjectS&) { savedMana = player->Get<uint32>(object_fields::Mana); }) };
		world->RemoveGameObject(*player);
		CHECK(savedMana >= 19);
	}

	SECTION("Change of the bonuses")
	{
		project.attributes.getById(FortitudeId)->set_stagethresholds(0, 4);
		player->RefreshAttributeStages();
		REQUIRE(player->GetActiveStageSpells() == Spells{ FortitudeStageOne });
		CHECK(player->Get<uint32>(object_fields::Mana) >= 19);
	}
}
