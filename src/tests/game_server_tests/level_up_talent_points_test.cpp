// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game/aura.h"
#include "game_server/objects/game_player_s.h"
#include "game_server/spells/aura_container.h"
#include "test_unit_factory.h"
#include "base/timer_queue.h"
#include "shared/proto_data/project.h"
#include "shared/proto_data/classes.pb.h"
#include "asio/io_service.hpp"

#include "catch.hpp"

#include <vector>

using namespace mmo;

// Talent points are granted by the CLASS level curve (see proto_data/classes.proto:
// ClassLevelEntry.talentpoints and GamePlayerS::UpdateTotalTalentPoints), not by the character
// level. The level-up notification still reported the character level's levelbasevalues
// talentPoints, so the client printed "You have gained 1 talent point." on a character level up
// that granted none, while the class level up that actually granted them said nothing.

namespace
{
	/// Records the talent point counts the character level-up notification carries.
	struct LevelUpWatcher final : NetUnitWatcherS
	{
		/// What a level up reported, and what a save made at that moment would hold.
		struct LevelUp
		{
			uint32 newLevel;
			int32 health;
			int32 mana;
			std::array<int32, MaxAttributes> attributes;
			int32 attributePoints;
			uint32 savedLevel;
			uint32 savedXp;
			uint32 savedHealth;
		};

		std::vector<int32> talentPoints;
		std::vector<LevelUp> levelUps;

		/// The player whose state is recorded with every level up, if any.
		const GamePlayerS* player = nullptr;

		void OnLevelUp(const uint32 newLevel, const int32 healthDiff, const int32 manaDiff, const std::array<int32, MaxAttributes>& attributeDiffs,
			const int32 talentPointsGained, const int32 attributePoints) override
		{
			talentPoints.push_back(talentPointsGained);
			if (player)
			{
				levelUps.push_back(LevelUp{ newLevel, healthDiff, manaDiff, attributeDiffs, attributePoints,
					player->GetLevel(), player->Get<uint32>(object_fields::Xp), player->GetHealth() });
			}
		}

		// Pure virtuals from NetUnitWatcherS we don't need — stub them out.
		void OnTeleport(uint32, const Vector3&, const Radian&) override {}
		void OnAttackSwingEvent(AttackSwingEvent) override {}
		void OnXpLog(uint32) override {}
		void OnSpellDamageLog(uint64, uint32, uint8, DamageFlags, const proto::SpellEntry&, uint32) override {}
		void OnNonSpellDamageLog(uint64, uint32, DamageFlags) override {}
		void OnEnvironmentalDamageLog(uint64, uint32, EnvironmentalDamageType) override {}
		void OnSpeedChangeApplied(MovementType, float, uint32) override {}
		void OnRootChanged(bool, uint32) override {}
		void OnStunChanged(bool, uint32) override {}
		void OnSleepChanged(bool, uint32) override {}
		void OnFearChanged(bool, uint32) override {}
		void OnDisorientChanged(bool, uint32) override {}
		void OnPendingCharge(float, uint32) override {}
		void OnSpellModChanged(SpellModType, uint8, SpellModOp, int32) override {}
		void OnProficiencyChanged(uint32, bool) override {}
		void OnReviveOffer(uint64, uint32, uint32, uint32, const Vector3&, const Radian&) override {}
	};

	/// Records the class XP notifications, which announce a class rank up.
	struct ClassXpWatcher final : NetPlayerWatcher
	{
		struct Entry
		{
			uint8 classLevel;
			bool leveledUp;
			uint32 talentPointsGained;
		};

		std::vector<Entry> entries;

		void OnClassXpGained(uint32, uint32, const uint8 classLevel, uint32, uint32, const bool leveledUp, const uint32 talentPointsGained) override
		{
			entries.push_back(Entry{ classLevel, leveledUp, talentPointsGained });
		}

		// Pure virtuals from NetPlayerWatcher we don't need — stub them out.
		void OnQuestKillCredit(const proto::QuestEntry&, uint64, uint32, uint32, uint32) override {}
		void OnQuestItemCredit(const proto::QuestEntry&, uint32, uint32, uint32) override {}
		void OnQuestObjectRequirementMet(uint32) override {}
		void OnQuestDataChanged(uint32, const QuestStatusData&) override {}
		void OnQuestCompleted(uint64, uint32, uint32, uint32) override {}
		void OnItemAdded(uint16, uint16, bool, bool) override {}
		void OnObjectLoot() override {}
	};

	/// Builds a class that grants talent points on BOTH curves, so a wrong source is visible:
	/// one per character level (legacy data) and two per class level (the live source).
	proto::ClassEntry* MakeTalentPointClass(proto::Project& project)
	{
		proto::ClassEntry* cls = project.classes.add(1);
		cls->set_powertype(proto::ClassEntry_PowerType_MANA);

		for (uint32 i = 0; i < 3; ++i)
		{
			auto* levelValues = cls->add_levelbasevalues();
			levelValues->set_health(100);
			levelValues->set_mana(100);
			levelValues->add_attributes(10);
			levelValues->add_attributes(10);
			levelValues->add_attributes(10);
			levelValues->add_attributes(10);
			levelValues->add_attributes(10);
			levelValues->set_attributepoints(5);
			levelValues->set_talentpoints(1);

			cls->add_xptonextlevel(100);

			auto* classLevel = cls->add_classlevels();
			classLevel->set_xptonextlevel(100);
			classLevel->set_talentpoints(2);
		}

		return cls;
	}
}

TEST_CASE("A character level up does not claim talent points the class level curve grants", "[level_up_talent_points]")
{
	asio::io_service io;
	TimerQueue timers(io);
	proto::Project project;
	MakeTalentPointClass(project);

	const auto player = test::MakeUnit(project, timers);

	LevelUpWatcher watcher;
	player->SetNetUnitWatcher(&watcher);

	player->RewardExperience(100);

	REQUIRE(player->GetLevel() == 2);
	REQUIRE(watcher.talentPoints.size() == 1);
	CHECK(watcher.talentPoints.front() == 0);
}

TEST_CASE("A class rank up reports the talent points it granted", "[level_up_talent_points]")
{
	asio::io_service io;
	TimerQueue timers(io);
	proto::Project project;
	MakeTalentPointClass(project);

	const auto player = test::MakeUnit(project, timers);

	ClassXpWatcher watcher;
	player->SetPlayerWatcher(&watcher);

	// Not enough class XP for a rank up yet: nothing was granted.
	player->RewardClassExperience(50);
	REQUIRE(watcher.entries.size() == 1);
	CHECK_FALSE(watcher.entries.front().leveledUp);
	CHECK(watcher.entries.front().talentPointsGained == 0);

	// This crosses the class rank 1 -> 2 threshold, which grants two talent points.
	player->RewardClassExperience(50);
	REQUIRE(watcher.entries.size() == 2);
	CHECK(watcher.entries.back().classLevel == 2);
	CHECK(watcher.entries.back().leveledUp);
	CHECK(watcher.entries.back().talentPointsGained == 2);
}

TEST_CASE("Without a class level curve the character level keeps granting talent points", "[level_up_talent_points]")
{
	asio::io_service io;
	TimerQueue timers(io);
	proto::Project project;

	// Legacy class data: no classlevels, so UpdateTotalTalentPoints falls back to the character
	// level base values and the character level up is the correct place for the notice.
	proto::ClassEntry* cls = MakeTalentPointClass(project);
	cls->clear_classlevels();

	const auto player = test::MakeUnit(project, timers);

	LevelUpWatcher watcher;
	player->SetNetUnitWatcher(&watcher);

	player->RewardExperience(100);

	REQUIRE(player->GetLevel() == 2);
	REQUIRE(watcher.talentPoints.size() == 1);
	CHECK(watcher.talentPoints.front() == 1);
}

namespace
{
	constexpr uint32 GrowingAttribute = 0;

	/// Three levels whose base health and mana fall while the attribute both grow with rises: the
	/// maximums are 220 / 220, 235 / 229 and 250 / 238.
	proto::ClassEntry* MakeFallingBaseClass(proto::Project& project)
	{
		proto::ClassEntry* cls = MakeTalentPointClass(project);
		for (int i = 0; i < cls->levelbasevalues_size(); ++i)
		{
			auto* levelValues = cls->mutable_levelbasevalues(i);
			levelValues->set_health(100 - i * 5);
			levelValues->set_mana(100 - i * 11);
			levelValues->set_attributes(GrowingAttribute, 30 + i * 2);
		}

		auto* healthSource = cls->add_healthstatsources();
		healthSource->set_statid(GrowingAttribute);
		healthSource->set_factor(10.0f);
		auto* manaSource = cls->add_manastatsources();
		manaSource->set_statid(GrowingAttribute);
		manaSource->set_factor(10.0f);
		return cls;
	}
}

TEST_CASE("A level up reports how much the maximum health and mana really rose", "[level_up]")
{
	asio::io_service io;
	TimerQueue timers(io);
	proto::Project project;
	MakeFallingBaseClass(project);

	const auto player = test::MakeUnit(project, timers);
	REQUIRE(player->GetMaxHealth() == 220);

	int32 expectedHealth = 15;
	SECTION("Without auras")
	{
	}

	SECTION("With a percentage on maximum health")
	{
		auto* spell = project.spells.add(1700);
		spell->set_name("More Health");
		spell->add_attributes(0);
		spell->add_attributes(0);
		auto* effect = spell->add_effects();
		effect->set_index(0);
		effect->set_type(spell_effects::ApplyAura);
		effect->set_aura(aura_type::ModMaxHealthPct);
		effect->set_basepoints(20);
		auto container = std::make_shared<AuraContainer>(*player, player->GetGuid(), *spell, 0, 0);
		container->AddAuraEffect(spell->effects(0), 20);
		player->ApplyAura(std::move(container));
		REQUIRE(player->GetMaxHealth() == 264);
		expectedHealth = 18;
	}

	LevelUpWatcher watcher;
	watcher.player = player.get();
	player->SetNetUnitWatcher(&watcher);
	player->RewardExperience(100);

	REQUIRE(watcher.levelUps.size() == 1);
	const auto& levelUp = watcher.levelUps.front();
	CHECK(levelUp.newLevel == 2);
	CHECK(levelUp.health == expectedHealth);
	CHECK(levelUp.mana == 9);
	CHECK(levelUp.attributes[GrowingAttribute] == 2);
	CHECK(levelUp.attributes[1] == 0);
	CHECK(levelUp.attributePoints == 5);
	CHECK(levelUp.savedHealth == player->GetMaxHealth());
}

TEST_CASE("Every level of a grant that crosses two is reported with a consistent level and experience", "[level_up]")
{
	asio::io_service io;
	TimerQueue timers(io);
	proto::Project project;
	MakeFallingBaseClass(project);

	const auto player = test::MakeUnit(project, timers);
	LevelUpWatcher watcher;
	watcher.player = player.get();
	player->SetNetUnitWatcher(&watcher);

	SECTION("Below the maximum level")
	{
		player->Set<uint32>(object_fields::MaxLevel, 10);
		player->RewardExperience(230);
		CHECK(player->Get<uint32>(object_fields::Xp) == 30);
	}

	SECTION("Up to the maximum level")
	{
		// What is left over stays below the requirement of the next level, also in the save.
		player->Set<uint32>(object_fields::MaxLevel, 3);
		player->RewardExperience(500);
		CHECK(player->Get<uint32>(object_fields::Xp) == 99);
	}

	CHECK(player->GetLevel() == 3);
	REQUIRE(watcher.levelUps.size() == 2);
	for (uint32 i = 0; i < 2; ++i)
	{
		CHECK(watcher.levelUps[i].newLevel == i + 2);
		CHECK(watcher.levelUps[i].savedLevel == i + 2);
		CHECK(watcher.levelUps[i].health == 15);
		CHECK(watcher.levelUps[i].mana == 9);
	}

	// The last save holds what the character has
	CHECK(watcher.levelUps.back().savedXp == player->Get<uint32>(object_fields::Xp));
}
