// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The auto-attack swing countdown has exactly one owner. That is not obvious from reading the code,
// because Countdown clears m_running *before* raising `ended`: every guard of the form "re-arm if
// the timer is not running" passes when called from inside a swing, and Countdown::Cancel does
// nothing there for the same reason. That combination produced two bugs -- a swing arming the
// countdown twice, and a killing blow's StopAttack being undone by an unconditional re-arm.
//
// What is covered here is GameUnitS::OnSpellCastEnded, which is where a finished cast decides
// whether to touch the swing timer at all.
//
// Most cases drive the hook directly, with the swing countdown put into the state each kind of cast
// leaves behind. The last one casts real spells in a world, which covers the wiring in between. The
// primitive underneath is pinned by src/tests/base_tests/test_countdown.cpp.

#include "catch.hpp"
#include "persistent_pet_fixture.h"

#include "game_server/objects/game_unit_s.h"
#include "base/timer_queue.h"
#include "shared/proto_data/project.h"

#include "asio/io_service.hpp"

#include <memory>

using namespace mmo;

namespace
{
	/// A minimal concrete unit. GameUnitS leaves GetName() pure and GamePlayerS is final, so the
	/// suite brings its own subclass -- which is also what makes the protected cast-end hook
	/// reachable.
	class TestUnit final : public GameUnitS
	{
	public:
		TestUnit(const proto::Project& project, TimerQueue& timers)
			: GameUnitS(project, timers)
		{
		}

		const String& GetName() const override { return m_name; }

		/// Drives OnSpellCastEnded the way SpellCast's `ended` signal does in production.
		void RaiseCastEnded(const bool succeeded) { OnSpellCastEnded(succeeded); }

		/// Puts the swing countdown into the state CastSpell leaves it in for a cast with a cast time.
		using GameUnitS::StopSwingForCast;

		/// Stands in for StartAttack, which cannot run here: it routes through SetTarget, and that
		/// resolves the target guid through the WorldInstance this suite has none of.
		void BeginAttacking(const std::shared_ptr<GameUnitS>& victim)
		{
			SetVictim(victim);
			TriggerNextAutoAttack();
		}

	private:
		String m_name = "TestUnit";
	};

	struct SwingTimerFixture
	{
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;

		/// @param guid Units are given distinct guids so attacker and victim stay tellable apart.
		std::shared_ptr<TestUnit> MakeUnit(const uint64 guid)
		{
			auto unit = std::make_shared<TestUnit>(project, timers);
			unit->Initialize();
			unit->Set<uint64>(object_fields::Guid, guid);
			return unit;
		}
	};
}

TEST_CASE_METHOD(SwingTimerFixture, "An instant cast leaves the scheduled melee swing where it is", "[swing_timer]")
{
	// An instant ability must not push the melee swing back. It reaches OnSpellCastEnded with the
	// swing countdown still running -- CastSpell stops that countdown only for a cast that has a
	// cast time -- and a running countdown is exactly what tells the two cases apart. Resetting on
	// the instant path meant a rotation firing instants faster than the swing interval never landed
	// an auto-attack at all, and creature rotations do fire instants on cooldown.
	const auto attacker = MakeUnit(1);
	const auto victim = MakeUnit(2);

	attacker->BeginAttacking(victim);
	REQUIRE(attacker->IsAttackSwingArmed());
	const GameTime scheduled = attacker->GetNextAttackSwingTime();

	attacker->RaiseCastEnded(true);

	CHECK(attacker->IsAttackSwingArmed());
	CHECK(attacker->GetNextAttackSwingTime() == scheduled);
}

TEST_CASE_METHOD(SwingTimerFixture, "A cast that stopped the swing resumes it a full interval out", "[swing_timer]")
{
	// The other half of the same rule: a cast with a cast time occupies the attacker, so the next
	// swing lands a full swing interval after the cast ends rather than part-way through the
	// interval it was in. CastSpell signals that by cancelling the countdown for the cast's
	// duration, so a stopped countdown here means "this cast held the attacker up".
	const auto attacker = MakeUnit(1);
	const auto victim = MakeUnit(2);

	attacker->BeginAttacking(victim);
	REQUIRE(attacker->IsAttackSwingArmed());
	const GameTime scheduled = attacker->GetNextAttackSwingTime();

	attacker->StopSwingForCast();
	REQUIRE_FALSE(attacker->IsAttackSwingArmed());

	attacker->RaiseCastEnded(true);

	CHECK(attacker->IsAttackSwingArmed());
	CHECK(attacker->GetNextAttackSwingTime() >= scheduled + attacker->GetAutoAttackTime(weapon_attack::BaseAttack));
}

TEST_CASE_METHOD(SwingTimerFixture, "A finished cast does not arm a swing when there is no victim", "[swing_timer]")
{
	// The re-arm is guarded on still having a victim. Without the guard a cast finishing after the
	// target died -- StopAttack having just cancelled the countdown and cleared the victim -- would
	// resurrect a swing timer on a unit that has left combat, and it would then keep swinging at
	// nothing.
	const auto attacker = MakeUnit(1);
	const auto victim = MakeUnit(2);

	attacker->BeginAttacking(victim);
	attacker->StopAttack();
	REQUIRE_FALSE(attacker->IsAttackSwingArmed());
	REQUIRE(attacker->GetVictim() == nullptr);

	attacker->RaiseCastEnded(true);

	CHECK_FALSE(attacker->IsAttackSwingArmed());
	CHECK(attacker->GetVictim() == nullptr);
}

TEST_CASE_METHOD(SwingTimerFixture, "A unit with no victim reports no scheduled swing", "[swing_timer]")
{
	// Baseline for the accessor the tests above lean on: it must report "nothing scheduled" for a
	// unit that has never attacked, or those assertions would pass for the wrong reason.
	const auto attacker = MakeUnit(1);

	CHECK_FALSE(attacker->IsAttackSwingArmed());
	CHECK_FALSE(attacker->IsAttacking());
}

// The two branches below are about a different invariant than the timer ownership above: a swing
// that cannot connect must clear *both* halves of the attack state. The victim pointer is the
// server's half; unit_flags::Attacking is the replicated half, and the client mirrors it as
// IsWeaponDrawn(). Clearing one and leaving the other stranded the flag with nothing behind it,
// and no AttackStop went out to tell the client otherwise.
//
// The flag is set by hand here because StartAttack, which is what sets it in production, routes
// through SetTarget and needs the WorldInstance this suite has none of -- BeginAttacking stands in
// for the rest of it. Everything the swing then touches is safe without one:
// ForEachSubscriberInSight returns early, and OnAttackSwingEvent no-ops without a net watcher.

TEST_CASE_METHOD(SwingTimerFixture, "A swing at a dead victim clears both halves of the attack state", "[swing_timer][attack_state]")
{
	// Reachable in production by attacking something already dead: a victim that dies *under* you
	// raises `killed`, and every attacker's VictimKilled runs StopAttack, but StartAttack checks
	// visibility and friendliness and never aliveness.
	const auto attacker = MakeUnit(1);
	const auto victim = MakeUnit(2);
	attacker->Set<uint32>(object_fields::Health, 100);
	victim->Set<uint32>(object_fields::Health, 0);
	REQUIRE(attacker->IsAlive());
	REQUIRE_FALSE(victim->IsAlive());

	attacker->BeginAttacking(victim);
	attacker->AddFlag<uint32>(object_fields::Flags, unit_flags::Attacking);

	attacker->OnAttackSwing();

	CHECK(attacker->GetVictim() == nullptr);
	CHECK((attacker->Get<uint32>(object_fields::Flags) & unit_flags::Attacking) == 0);
}

TEST_CASE_METHOD(SwingTimerFixture, "A swing by a dead attacker clears both halves of the attack state", "[swing_timer][attack_state]")
{
	// The same rule for the other participant. This branch is defensive -- a unit that dies runs
	// StopAttack through OnKilled, so a swing should not reach it with the flag still set -- but it
	// is the last place in the function that could clear one half without the other, and a guard in
	// Player::OnAttackStop reasons about there being no such place.
	const auto attacker = MakeUnit(1);
	const auto victim = MakeUnit(2);
	attacker->Set<uint32>(object_fields::Health, 0);
	victim->Set<uint32>(object_fields::Health, 100);
	REQUIRE_FALSE(attacker->IsAlive());
	REQUIRE(victim->IsAlive());

	attacker->BeginAttacking(victim);
	attacker->AddFlag<uint32>(object_fields::Flags, unit_flags::Attacking);

	attacker->OnAttackSwing();

	CHECK(attacker->GetVictim() == nullptr);
	CHECK((attacker->Get<uint32>(object_fields::Flags) & unit_flags::Attacking) == 0);
}

TEST_CASE_METHOD(pet_tests::PersistentPetFixture, "Casting an instant spell in a fight leaves the next swing alone, a cast with a cast time delays it", "[swing_timer]")
{
	const auto player = SpawnPlayer(4);
	const auto creature = SpawnCreature(*rockUnit, Vector3(1.0f, 0.0f, 0.0f));
	player->StartAttack(creature);
	REQUIRE(player->IsAttackSwingArmed());

	// Past the opening swing, so that a whole interval lies ahead
	const GameTime opening = player->GetNextAttackSwingTime();
	REQUIRE(RunUntil([&] { return player->IsAttackSwingArmed() && player->GetNextAttackSwingTime() > opening; }));

	const GameTime scheduled = player->GetNextAttackSwingTime();
	// A swing armed again now would be later than the scheduled one
	RunFor(std::chrono::milliseconds(50));
	REQUIRE(CastAt(*player, pet_tests::BiteSpellId, creature.get()) == spell_cast_result::CastOkay);
	CHECK(player->IsAttackSwingArmed());
	CHECK(player->GetNextAttackSwingTime() == scheduled);

	REQUIRE(CastAt(*player, pet_tests::BiteSpellId, creature.get(), 50) == spell_cast_result::CastOkay);
	CHECK_FALSE(player->IsAttackSwingArmed());
	REQUIRE(RunUntil([&] { return player->IsAttackSwingArmed(); }));
	CHECK(player->GetNextAttackSwingTime() > scheduled);
}
