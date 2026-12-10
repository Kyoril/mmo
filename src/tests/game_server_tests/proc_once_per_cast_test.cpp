// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game_server/spells/aura_container.h"
#include "game_server/objects/game_player_s.h"
#include "game/spell.h"
#include "base/timer_queue.h"
#include "shared/proto_data/project.h"
#include "shared/proto_data/spells.pb.h"
#include "shared/proto_data/classes.pb.h"
#include "asio/io_service.hpp"

#include "catch.hpp"
#include "persistent_pet_fixture.h"

#include <memory>

using namespace mmo;

namespace
{
	std::shared_ptr<GamePlayerS> MakeCaster(proto::Project& project, TimerQueue& timers)
	{
		auto* cls = project.classes.getById(1);
		if (!cls)
		{
			cls = project.classes.add(1);
			cls->set_powertype(proto::ClassEntry_PowerType_MANA);
			for (uint32 i = 0; i < 2; ++i)
			{
				auto* lbv = cls->add_levelbasevalues();
				lbv->set_health(100);
				lbv->set_mana(100);
				for (int a = 0; a < 5; ++a)
				{
					lbv->add_attributes(10);
				}
			}
		}
		auto unit = std::make_shared<GamePlayerS>(project, timers);
		unit->Initialize();
		unit->SetClass(*cls);
		unit->SetLevel(1);
		return unit;
	}

	/// A 100% proc aura on the given proc flag, optionally flagged ProcOncePerCast.
	proto::SpellEntry MakeProcAura(const uint32 id, const uint32 procFlags, const bool oncePerCast)
	{
		proto::SpellEntry spell;
		spell.add_attributes(0);
		spell.add_attributes(oncePerCast ? spell_attributes_b::ProcOncePerCast : 0);
		spell.set_id(id);
		spell.set_baseid(id);
		spell.set_rank(1);
		spell.set_procchance(100);
		spell.set_procflags(procFlags);
		return spell;
	}

	/// Raises one melee-ability proc event per target, like a spell hitting `targets` enemies does,
	/// and returns how many times the aura procced.
	uint32 CountProcsForHits(AuraContainer& aura, const uint32 procFlags, const uint32 hits)
	{
		uint32 procs = 0;
		for (uint32 i = 0; i < hits; ++i)
		{
			if (aura.HandleProc(procFlags, spell_proc_flags_ex::NormalHit, nullptr, 0, 0, false, 0))
			{
				++procs;
			}
		}
		return procs;
	}
}

// The test drives AuraContainer::HandleProc directly with one proc event per target hit inside a
// GameUnitS::CastSerialScope, the same scope SingleCastState::ApplyAllEffects opens; a full AoE cast
// needs a world instance and is not available to unit tests.
TEST_CASE("A ProcOncePerCast aura rolls once for a multi-target spell", "[weapon_req]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	auto caster = MakeCaster(project, timers);

	const proto::SpellEntry spell = MakeProcAura(800, spell_proc_flags::DoneSpellMeleeDmgClass, true);
	auto aura = std::make_shared<AuraContainer>(*caster, caster->GetGuid(), spell, 8000, 0);
	{ auto handle = aura; caster->ApplyAura(std::move(handle)); }

	REQUIRE(caster->GetCurrentCastSerial() == 0);
	{
		GameUnitS::CastSerialScope scope(*caster);
		CHECK(caster->GetCurrentCastSerial() != 0);
		CHECK(CountProcsForHits(*aura, spell_proc_flags::DoneSpellMeleeDmgClass, 3) == 1);
	}
	CHECK(caster->GetCurrentCastSerial() == 0);

	// A second cast gets its own attempt.
	{
		GameUnitS::CastSerialScope scope(*caster);
		CHECK(CountProcsForHits(*aura, spell_proc_flags::DoneSpellMeleeDmgClass, 3) == 1);
	}
}

TEST_CASE("Without ProcOncePerCast an aura rolls per target", "[weapon_req]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	auto caster = MakeCaster(project, timers);

	const proto::SpellEntry spell = MakeProcAura(801, spell_proc_flags::DoneSpellMeleeDmgClass, false);
	auto aura = std::make_shared<AuraContainer>(*caster, caster->GetGuid(), spell, 8000, 0);
	{ auto handle = aura; caster->ApplyAura(std::move(handle)); }

	GameUnitS::CastSerialScope scope(*caster);
	CHECK(CountProcsForHits(*aura, spell_proc_flags::DoneSpellMeleeDmgClass, 3) == 3);
}

TEST_CASE("Auto-attacks are not limited by ProcOncePerCast", "[weapon_req]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	auto caster = MakeCaster(project, timers);

	const proto::SpellEntry spell = MakeProcAura(802, spell_proc_flags::DoneMeleeAutoAttack, true);
	auto aura = std::make_shared<AuraContainer>(*caster, caster->GetGuid(), spell, 8000, 0);
	{ auto handle = aura; caster->ApplyAura(std::move(handle)); }

	// Every swing runs inside its own CastSerialScope with a single proc event, so each swing is
	// its own cast and rolls once: two swings proc twice.
	for (uint32 swing = 0; swing < 2; ++swing)
	{
		GameUnitS::CastSerialScope scope(*caster);
		CHECK(CountProcsForHits(*aura, spell_proc_flags::DoneMeleeAutoAttack, 1) == 1);
	}
}

TEST_CASE("An event that does not match is not a ProcOncePerCast attempt", "[weapon_req]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	auto caster = MakeCaster(project, timers);

	proto::SpellEntry spell = MakeProcAura(803, spell_proc_flags::DoneSpellMeleeDmgClass, true);
	auto aura = std::make_shared<AuraContainer>(*caster, caster->GetGuid(), spell, 8000, 0);
	{ auto handle = aura; caster->ApplyAura(std::move(handle)); }

	GameUnitS::CastSerialScope scope(*caster);
	// An event with other proc flags is rejected before the limiter and leaves the cast's attempt available.
	CHECK_FALSE(aura->HandleProc(spell_proc_flags::DoneMeleeAutoAttack, spell_proc_flags_ex::NormalHit, nullptr, 0, 0, false, 0));
	CHECK(CountProcsForHits(*aura, spell_proc_flags::DoneSpellMeleeDmgClass, 3) == 1);
}

namespace
{
	constexpr uint32 AoeSpellId = 810;
	constexpr uint32 ProcAuraId = 811;
	constexpr uint32 ProcBuffId = 812;

	/// A world with a player holding a 100% proc aura that grants a stackable self buff, and an
	/// instant area damage spell the player can cast at three hostile creatures standing together.
	struct OncePerCastCastFixture : pet_tests::PersistentPetFixture
	{
		void Build(const bool oncePerCast)
		{
			auto* aoe = project.spells.add(AoeSpellId);
			aoe->set_name("Cleave Test");
			aoe->set_baseid(AoeSpellId);
			aoe->add_attributes(0);
			aoe->add_attributes(0);
			auto* damage = aoe->add_effects();
			damage->set_index(0);
			damage->set_type(spell_effects::SchoolDamage);
			damage->set_basepoints(10);
			damage->set_targeta(spell_effect_targets::TargetAreaEnemy);
			damage->set_radius(10.0f);

			auto* procAura = project.spells.add(ProcAuraId);
			procAura->set_name("Proc Aura");
			procAura->set_baseid(ProcAuraId);
			procAura->add_attributes(0);
			procAura->add_attributes(oncePerCast ? spell_attributes_b::ProcOncePerCast : 0);
			procAura->set_duration(60000);
			procAura->set_procchance(100);
			procAura->set_procflags(spell_proc_flags::DoneSpellMagicDmgClassNeg);
			auto* procEffect = procAura->add_effects();
			procEffect->set_index(0);
			procEffect->set_type(spell_effects::ApplyAura);
			procEffect->set_aura(aura_type::ProcTriggerSpell);
			procEffect->set_triggerspell(ProcBuffId);
			procEffect->set_targeta(spell_effect_targets::Caster);
			procEffect->set_targetb(spell_effect_targets::Caster);

			auto* buff = project.spells.add(ProcBuffId);
			buff->set_name("Proc Buff");
			buff->set_baseid(ProcBuffId);
			buff->add_attributes(0);
			buff->add_attributes(0);
			buff->set_duration(60000);
			buff->set_stackamount(5);
			buff->set_stack_reset_policy(1);
			auto* buffEffect = buff->add_effects();
			buffEffect->set_index(0);
			buffEffect->set_type(spell_effects::ApplyAura);
			buffEffect->set_aura(aura_type::Dummy);
			buffEffect->set_targeta(spell_effect_targets::Caster);
		}

		/// Casts the area spell at three enemies and returns the buff's stack count (0 = no buff).
		uint32 CastAtThreeEnemies()
		{
			const auto player = SpawnPlayer(4);
			auto aura = std::make_shared<AuraContainer>(*player, player->GetGuid(), *project.spells.getById(ProcAuraId), 60000, 0);
			aura->AddAuraEffect(aura->GetSpell().effects(0), 0);
			player->ApplyAura(std::move(aura));
			REQUIRE(player->HasAuraSpell(ProcAuraId));

			const auto a = SpawnCreature(*rockUnit, Vector3(5.0f, 0.0f, 0.0f));
			const auto b = SpawnCreature(*rockUnit, Vector3(5.0f, 0.0f, 3.0f));
			const auto c = SpawnCreature(*rockUnit, Vector3(5.0f, 0.0f, -3.0f));
			for (const auto& enemy : { a, b, c })
			{
				enemy->Set<uint32>(object_fields::MaxHealth, 1000);
				enemy->Set<uint32>(object_fields::Health, 1000);
			}

			REQUIRE(CastAt(*player, AoeSpellId, a.get()) == spell_cast_result::CastOkay);
			RunFor(std::chrono::milliseconds(300));

			// All three were hit, so the spell raised one proc event per target
			CHECK(a->GetHealth() < 1000);
			CHECK(b->GetHealth() < 1000);
			CHECK(c->GetHealth() < 1000);

			uint32 stacks = 0;
			player->ForEachAura([&stacks](const AuraContainer& container)
				{
					if (container.GetSpellId() == ProcBuffId)
					{
						stacks = container.GetStackCount();
					}
				});
			return stacks;
		}
	};
}

TEST_CASE_METHOD(OncePerCastCastFixture, "An area spell procs a ProcOncePerCast aura once, not once per target", "[weapon_req]")
{
	Build(true);
	CHECK(CastAtThreeEnemies() == 1);
}

TEST_CASE_METHOD(OncePerCastCastFixture, "An area spell procs an aura without ProcOncePerCast once per target", "[weapon_req]")
{
	Build(false);
	CHECK(CastAtThreeEnemies() == 3);
}
