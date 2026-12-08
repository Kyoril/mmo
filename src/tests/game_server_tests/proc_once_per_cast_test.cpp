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

	// Auto-attacks happen outside spell effect execution: serial 0, no limit.
	REQUIRE(caster->GetCurrentCastSerial() == 0);
	CHECK(CountProcsForHits(*aura, spell_proc_flags::DoneMeleeAutoAttack, 2) == 2);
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
