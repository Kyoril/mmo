// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// What a player character does with its breath: which auras and states change it, what the client gets to
// know, and drowning. Swim speed auras are here as well, they belong to the same kind of effects.

#include "test_unit_factory.h"

#include "game/aura.h"
#include "game/spell.h"
#include "game/spell_target_map.h"
#include "game_server/spells/aura_container.h"
#include "asio/io_service.hpp"

#include "catch.hpp"

#include <chrono>
#include <deque>

using namespace mmo;
using namespace mmo::test;

namespace
{
	constexpr float diving = 5.0f;
	constexpr float floating = 1.5f;

	struct BreathFixture
	{
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;

		// Declared before the player, whose auras refer to them
		std::deque<proto::SpellEntry> spells;
		std::shared_ptr<GamePlayerS> player;

		void Create()
		{
			player = MakeUnit(project, timers);
			player->Set<uint64>(object_fields::Guid, 1);
		}

		uint32 AddAura(const aura_type::Type type, const int32 basePoints)
		{
			proto::SpellEntry& spell = spells.emplace_back(MakeSpell());
			const uint32 id = 5000 + static_cast<uint32>(spells.size());
			spell.set_id(id);
			spell.set_baseid(id);
			auto* effect = spell.add_effects();
			effect->set_index(0);
			effect->set_type(spell_effects::ApplyAura);
			effect->set_aura(type);
			effect->set_basepoints(basePoints);
			effect->set_targeta(spell_effect_targets::Caster);

			auto aura = std::make_shared<AuraContainer>(*player, player->GetGuid(), spell, 0, 0);
			aura->AddAuraEffect(*effect, basePoints);
			player->ApplyAura(std::move(aura));
			return id;
		}

		float Field(const uint32 field) const
		{
			return player->Get<float>(field);
		}
	};
}

TEST_CASE("The breath of a character runs down only under water", "[breath]")
{
	BreathFixture f;
	f.project.combatSettings.set_breath_duration_seconds(45.0f);
	f.Create();

	// The duration is game data
	CHECK(f.Field(object_fields::MaxBreath) == Approx(45.0f));

	f.player->ApplyWaterDepth(floating);
	CHECK(f.Field(object_fields::BreathRate) == 0.0f);

	f.player->ApplyWaterDepth(diving);
	CHECK(f.Field(object_fields::BreathRate) == -1.0f);

	f.player->ApplyWaterDepth(floating);
	CHECK(f.Field(object_fields::BreathRate) >= 0.0f);
	CHECK_FALSE(f.player->GetBreath().IsSubmerged());
}

TEST_CASE("Auras change the breath or switch it off", "[breath]")
{
	BreathFixture f;
	f.Create();
	f.player->ApplyWaterDepth(diving);

	f.AddAura(aura_type::ModMaxBreathPct, 100);
	CHECK(f.Field(object_fields::MaxBreath) == Approx(60.0f));
	const uint32 malus = f.AddAura(aura_type::ModMaxBreathPct, -50);
	CHECK(f.Field(object_fields::MaxBreath) == Approx(45.0f));
	f.player->RemoveAllAurasFromCaster(f.player->GetGuid(), malus);
	CHECK(f.Field(object_fields::MaxBreath) == Approx(60.0f));

	const uint32 first = f.AddAura(aura_type::WaterBreathing, 0);
	const uint32 second = f.AddAura(aura_type::WaterBreathing, 0);
	CHECK(f.Field(object_fields::MaxBreath) == 0.0f);
	CHECK(f.Field(object_fields::BreathRate) == 0.0f);
	f.player->RemoveAllAurasFromCaster(f.player->GetGuid(), first);
	CHECK(f.Field(object_fields::MaxBreath) == 0.0f);
	f.player->RemoveAllAurasFromCaster(f.player->GetGuid(), second);
	CHECK(f.Field(object_fields::MaxBreath) == Approx(60.0f));
	CHECK(f.Field(object_fields::Breath) == Approx(60.0f));
	CHECK(f.Field(object_fields::BreathRate) == -1.0f);
}

TEST_CASE("Godmode and death switch the breath off", "[breath]")
{
	BreathFixture f;
	f.Create();
	f.player->ApplyWaterDepth(diving);

	SECTION("Godmode")
	{
		f.player->SetGodmode(true);
		CHECK(f.Field(object_fields::MaxBreath) == 0.0f);
		f.player->SetGodmode(false);
		CHECK(f.Field(object_fields::MaxBreath) == Approx(30.0f));
	}

	SECTION("Death")
	{
		f.player->Kill(nullptr);
		CHECK(f.Field(object_fields::MaxBreath) == 0.0f);
		CHECK(f.player->GetBreath().GetNextEventTime(GetAsyncTimeMs()) == 0);
	}
}

TEST_CASE("A character without breath drowns", "[breath]")
{
	BreathFixture f;
	f.project.combatSettings.set_breath_duration_seconds(1.0f);
	f.project.combatSettings.set_drowning_interval_ms(100);
	f.project.combatSettings.set_drowning_damage_percent(40.0f);
	f.Create();
	f.AddAura(aura_type::ModMaxBreathPct, -90);
	f.player->Set<uint32>(object_fields::Health, f.player->GetMaxHealth());

	const auto runUntil = [&f](const auto& condition)
		{
			const GameTime deadline = GetAsyncTimeMs() + 10'000;
			while (!condition() && GetAsyncTimeMs() < deadline)
			{
				f.io.run_one_for(std::chrono::milliseconds(50));
			}
		};

	f.player->ApplyWaterDepth(diving);
	runUntil([&f]() { return f.player->GetHealth() < f.player->GetMaxHealth(); });
	CHECK(f.player->GetHealth() < f.player->GetMaxHealth());

	runUntil([&f]() { return !f.player->IsAlive(); });
	CHECK_FALSE(f.player->IsAlive());
}

TEST_CASE("Health does not regenerate while a character drowns", "[breath]")
{
	BreathFixture f;
	f.project.combatSettings.set_breath_duration_seconds(1.0f);
	f.project.combatSettings.set_drowning_interval_ms(60'000);
	f.Create();
	f.AddAura(aura_type::ModMaxBreathPct, -90);
	f.player->Set<uint32>(object_fields::Health, f.player->GetMaxHealth() / 2);
	f.player->SetRegeneration(regeneration_flags::Health);
	f.player->ModifyHealthRegenPercentBonus(1000.0f, true);
	f.player->StartRegeneration();
	f.player->RefreshStats();
	REQUIRE(f.player->Get<float>(object_fields::HealthRegen) > 0.0f);

	f.player->ApplyWaterDepth(diving);
	const GameTime deadline = GetAsyncTimeMs() + 10'000;
	while (f.player->Get<float>(object_fields::HealthRegen) > 0.0f && GetAsyncTimeMs() < deadline)
	{
		f.io.run_one_for(std::chrono::milliseconds(50));
	}
	CHECK(f.player->Get<float>(object_fields::HealthRegen) == 0.0f);
	CHECK(f.player->Get<float>(object_fields::Breath) == 0.0f);
}

TEST_CASE("Spells change the swim speed, and bonuses for running do not", "[swim_speed]")
{
	BreathFixture f;
	f.Create();
	const float swim = f.player->GetSpeed(movement_type::Swim);
	const float swimBack = f.player->GetSpeed(movement_type::SwimBackwards);
	const float run = f.player->GetSpeed(movement_type::Run);

	SECTION("A bonus counts forwards and backwards, only in water, and the strongest one wins")
	{
		f.AddAura(aura_type::ModSwimSpeed, 20);
		const uint32 bonus = f.AddAura(aura_type::ModSwimSpeed, 50);
		CHECK(f.player->GetSpeed(movement_type::Swim) == Approx(swim * 1.5f));
		CHECK(f.player->GetSpeed(movement_type::SwimBackwards) == Approx(swimBack * 1.5f));
		CHECK(f.player->GetSpeed(movement_type::Run) == Approx(run));
		f.player->RemoveAllAurasFromCaster(f.player->GetGuid(), bonus);
		CHECK(f.player->GetSpeed(movement_type::Swim) == Approx(swim * 1.2f));
	}

	SECTION("A malus slows down")
	{
		f.AddAura(aura_type::ModSwimSpeed, -30);
		CHECK(f.player->GetSpeed(movement_type::Swim) == Approx(swim * 0.7f));
	}

	SECTION("A slow during Sprint does not bring the sprint into the water")
	{
		const uint32 sprint = f.AddAura(aura_type::ModIncreaseSpeed, 60);
		const uint32 slow = f.AddAura(aura_type::ModDecreaseSpeed, -50);
		CHECK(f.player->GetSpeed(movement_type::Swim) == Approx(swim * 0.5f));
		f.player->RemoveAllAurasFromCaster(f.player->GetGuid(), slow);
		f.player->RemoveAllAurasFromCaster(f.player->GetGuid(), sprint);
		CHECK(f.player->GetSpeed(movement_type::Swim) == Approx(swim));
	}
}
