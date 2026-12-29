// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// A patrol waypoint can hold a facing and a stand state: guests of an inn sit down on their bench, stay a
// while, get up and walk on.

#include "catch.hpp"

#include "game/emote_defs.h"
#include "game_server/ai/creature_ai.h"
#include "game_server/condition_mgr.h"
#include "game_server/objects/game_creature_s.h"
#include "game_server/trigger_handler.h"
#include "game_server/world/creature_spawner.h"
#include "game_server/world/universe.h"
#include "game_server/world/world_instance.h"
#include "game_server/world/world_instance_manager.h"
#include "base/clock.h"
#include "base/id_generator.h"
#include "base/timer_queue.h"
#include "shared/proto_data/project.h"
#include "asio/io_service.hpp"

#include <functional>
#include <memory>

using namespace mmo;

namespace
{
	constexpr float SeatFacing = 1.2f;
	constexpr uint32 ChairSitEmote = 13;

	struct NullTriggerHandler final : ITriggerHandler
	{
		void ExecuteTrigger(const proto::TriggerEntry&, TriggerContext, uint32, bool) override {}
	};

	struct PatrolPoseFixture
	{
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		Universe universe{ io, timers };
		IdGenerator<uint64> objectIds{ 1 };
		NullTriggerHandler triggerHandler;
		std::unique_ptr<ConditionMgr> conditionMgr;
		std::unique_ptr<WorldInstanceManager> manager;
		WorldInstance* world = nullptr;
		proto::UnitEntry* guestEntry = nullptr;

		PatrolPoseFixture()
		{
			auto* factionTemplate = project.factionTemplates.add(1);
			factionTemplate->set_name("Test");
			factionTemplate->set_flags(0);
			factionTemplate->set_faction(1);

			guestEntry = project.units.add(1);
			guestEntry->set_name("Guest");
			guestEntry->set_minlevel(10);
			guestEntry->set_maxlevel(10);
			guestEntry->set_factiontemplate(1);
			guestEntry->set_malemodel(0);
			guestEntry->set_femalemodel(0);
			guestEntry->set_type(0);
			guestEntry->set_family(0);
			guestEntry->set_minlevelhealth(100);
			guestEntry->set_maxlevelhealth(100);

			auto* map = project.maps.add(0);
			map->set_name("Patrol Pose Test");
			map->set_directory("Worlds/__patrol_pose_test__/__patrol_pose_test__");

			auto* chairSit = project.emotes.add(ChairSitEmote);
			chairSit->set_name("Chair Sit");
			chairSit->set_emotetype(emote_type::PoseVariant);
			chairSit->set_standstate(unit_stand_state::Sit);

			auto* spawn = map->add_unitspawns();
			spawn->set_name("Seated Guest");
			spawn->set_unitentry(1);
			spawn->set_positionx(0.0f);
			spawn->set_positiony(0.0f);
			spawn->set_positionz(0.0f);
			spawn->set_standstate(unit_stand_state::Sit);
			spawn->set_defaultemote(ChairSitEmote);

			conditionMgr = std::make_unique<ConditionMgr>(project.conditions);
			manager = std::make_unique<WorldInstanceManager>(io, universe, project, objectIds, triggerHandler, *conditionMgr);
			world = &manager->CreateInstance(0);
		}

		~PatrolPoseFixture()
		{
			io.stop();
		}

		/// A guest that already stands at its first waypoint, a seat, and waits there for the given time.
		std::shared_ptr<GameCreatureS> SpawnGuestAtSeat(const uint32 waitTime)
		{
			auto guest = world->CreateCreature(*guestEntry, Vector3::Zero, 0.0f, 0.0f);
			guest->SetPatrolWaypoints({
				{ Vector3::Zero, waitTime, SeatFacing, unit_stand_state::Sit },
				{ Vector3(10.0f, 0.0f, 0.0f), 60000 } });
			guest->SetMovementType(creature_movement::Patrol);
			world->AddGameObject(*guest);
			guest->GetAI()->Idle();
			return guest;
		}

		/// Runs the server until the condition holds, with a generous limit.
		bool RunUntil(const std::function<bool()>& condition)
		{
			const GameTime end = GetAsyncTimeMs() + 10000;
			while (!condition() && GetAsyncTimeMs() < end)
			{
				io.restart();
				io.poll();
			}

			return condition();
		}
	};
}

TEST_CASE_METHOD(PatrolPoseFixture, "A creature sits down at a waypoint and gets up again", "[creature_ai][patrol_pose]")
{
	auto guest = SpawnGuestAtSeat(200);

	REQUIRE(RunUntil([&guest] { return guest->GetStandState() == unit_stand_state::Sit; }));
	CHECK(guest->GetFacing().GetValueRadians() == Approx(SeatFacing));

	CHECK(RunUntil([&guest] { return guest->GetStandState() == unit_stand_state::Stand; }));
}

TEST_CASE_METHOD(PatrolPoseFixture, "A creature steps onto its seat from the floor beside it and back", "[creature_ai][patrol_pose]")
{
	// The map of this test has no navigation, so a creature that tried to walk would never sit down.
	const Vector3 seat(0.8f, 0.0f, 0.0f);
	const Vector3 floor(0.0f, 0.0f, 0.8f);
	auto guest = world->CreateCreature(*guestEntry, Vector3::Zero, 0.0f, 0.0f);
	guest->SetPatrolWaypoints({
		{ Vector3::Zero, 0 },
		{ seat, 200, SeatFacing, unit_stand_state::Sit },
		{ floor, 0 },
		{ Vector3(10.0f, 0.0f, 0.0f), 60000 } });
	guest->SetMovementType(creature_movement::Patrol);
	world->AddGameObject(*guest);
	guest->GetAI()->Idle();

	REQUIRE(RunUntil([&guest] { return guest->GetStandState() == unit_stand_state::Sit; }));
	CHECK((guest->GetPosition() - seat).GetLength() < 0.01f);

	REQUIRE(RunUntil([&guest] { return guest->GetStandState() == unit_stand_state::Stand; }));
	CHECK((guest->GetPosition() - floor).GetLength() < 0.01f);
}

TEST_CASE_METHOD(PatrolPoseFixture, "A creature that leaves its idle state gets up", "[creature_ai][patrol_pose]")
{
	auto guest = SpawnGuestAtSeat(60000);
	REQUIRE(RunUntil([&guest] { return guest->GetStandState() == unit_stand_state::Sit; }));

	guest->GetAI()->Reset();
	CHECK(RunUntil([&guest] { return guest->GetStandState() == unit_stand_state::Stand; }));
}

TEST_CASE_METHOD(PatrolPoseFixture, "A spawn point decides how its creature sits", "[spawner][patrol_pose]")
{
	const auto* spawner = world->FindCreatureSpawner("Seated Guest");
	REQUIRE(spawner != nullptr);
	REQUIRE(spawner->GetCreatures().size() == 1);

	const auto& guest = spawner->GetCreatures().front();
	CHECK(guest->GetStandState() == unit_stand_state::Sit);
	CHECK(guest->Get<uint32>(object_fields::SitPoseEmote) == ChairSitEmote);
}
