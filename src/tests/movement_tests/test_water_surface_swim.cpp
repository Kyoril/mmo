// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "test_helpers/test_scene.h"
#include "test_helpers/test_net_client.h"
#include "test_helpers/test_game_unit.h"
#include "test_helpers/triangle_collidable.h"
#include "test_helpers/simulate_movement.h"
#include "client_data/project.h"
#include "game/movement_ability.h"
#include "game/movement_info.h"
#include "game/movement_type.h"
#include "game_client/movement_event.h"
#include "math/capsule.h"
#include "math/vector3.h"

#include <algorithm>

// ---------------------------------------------------------------------------
// The server paths creatures on a navigation mesh baked on the ground and lifts the paths of
// creatures which can swim into the water surface band. The observing client has to keep them
// there: snapping them onto the ground below the water, as it does on dry land, made NPCs walk
// along the bottom of lakes fully submerged instead of swimming.
// ---------------------------------------------------------------------------

namespace mmo
{
	namespace
	{
		constexpr float kCapsuleRadius = 0.35f;
		constexpr float kCapsuleLineHalfHeight = 0.65f;

		/// @brief Adds flat ground at y = 0, facing upwards so a downward ray accepts it.
		void AddFlatGround(TriangleCollidable& target)
		{
			target.AddTriangle(
				Vector3(-5.0f, 0.0f, -5.0f),
				Vector3(-5.0f, 0.0f, 5.0f),
				Vector3(5.0f, 0.0f, -5.0f));
			target.AddTriangle(
				Vector3(5.0f, 0.0f, -5.0f),
				Vector3(-5.0f, 0.0f, 5.0f),
				Vector3(5.0f, 0.0f, 5.0f));
		}

		/// @brief Creates a remotely simulated unit (an NPC) at the given position.
		std::shared_ptr<TestGameUnit> CreateRemoteUnit(TestScene& scene, TestNetClient& net,
			const proto_client::Project& project, const Vector3& feetPosition)
		{
			auto unit = std::make_shared<TestGameUnit>(scene, net, project, 0);
			unit->SetLocallyControlledForTest(false);
			unit->SetColliderForTest(Capsule(
				feetPosition + Vector3(0.0f, kCapsuleRadius, 0.0f),
				feetPosition + Vector3(0.0f, kCapsuleRadius + kCapsuleLineHalfHeight * 2.0f, 0.0f),
				kCapsuleRadius));
			unit->GetSceneNode()->SetPosition(feetPosition);
			return unit;
		}
	}

	TEST_CASE("A remote unit in deep water floats at the surface instead of standing on the bottom",
		"[water_surface_swim]")
	{
		proto_client::Project project;
		TestScene scene;
		TestNetClient net;

		TriangleCollidable ground;
		AddFlatGround(ground);
		scene.SetCollidables({ &ground });

		// Five units of water above the ground the unit was snapped onto.
		constexpr float waterSurfaceY = 5.0f;
		net.SetWaterSurface(waterSurfaceY);

		const auto remote = CreateRemoteUnit(scene, net, project, Vector3(0.0f, 0.0f, 0.0f));

		CHECK(remote->GetUnitMovement()->CorrectGroundHeight(5.0f, 0.0f));

		CHECK(remote->GetSceneNode()->GetPosition().y == Approx(waterSurfaceY - swim::SurfaceMargin));
		CHECK(remote->GetMovementInfo().IsSwimming());
	}

	TEST_CASE("A remote unit wades through water too shallow to swim in", "[water_surface_swim]")
	{
		proto_client::Project project;
		TestScene scene;
		TestNetClient net;

		TriangleCollidable ground;
		AddFlatGround(ground);
		scene.SetCollidables({ &ground });

		// Knee-deep water: the unit keeps standing on the ground below it.
		net.SetWaterSurface(0.5f);

		const auto remote = CreateRemoteUnit(scene, net, project, Vector3(0.0f, 0.0f, 0.0f));

		CHECK(remote->GetUnitMovement()->CorrectGroundHeight(5.0f, 0.0f));

		CHECK(remote->GetSceneNode()->GetPosition().y == Approx(0.0f).margin(0.05f));
		CHECK_FALSE(remote->GetMovementInfo().IsSwimming());
	}

	TEST_CASE("A remote unit above the water surface is not pulled into the water", "[water_surface_swim]")
	{
		proto_client::Project project;
		TestScene scene;
		TestNetClient net;

		TriangleCollidable ground;
		AddFlatGround(ground);
		scene.SetCollidables({ &ground });

		// A deep water body whose surface lies below the unit: it stands on a bridge over it.
		net.SetWaterSurface(-10.0f);

		const auto remote = CreateRemoteUnit(scene, net, project, Vector3(0.0f, 0.0f, 0.0f));

		CHECK(remote->GetUnitMovement()->CorrectGroundHeight(5.0f, 0.0f));

		CHECK(remote->GetSceneNode()->GetPosition().y == Approx(0.0f).margin(0.05f));
		CHECK_FALSE(remote->GetMovementInfo().IsSwimming());
	}

	TEST_CASE("A remote unit leaving the water stops swimming", "[water_surface_swim]")
	{
		proto_client::Project project;
		TestScene scene;
		TestNetClient net;

		TriangleCollidable ground;
		AddFlatGround(ground);
		scene.SetCollidables({ &ground });

		net.SetWaterSurface(5.0f);

		const auto remote = CreateRemoteUnit(scene, net, project, Vector3(0.0f, 0.0f, 0.0f));
		CHECK(remote->GetUnitMovement()->CorrectGroundHeight(5.0f, 0.0f));
		REQUIRE(remote->GetMovementInfo().IsSwimming());

		// Out of the water body entirely.
		net.SetWaterSurface(std::nullopt);
		CHECK(remote->GetUnitMovement()->CorrectGroundHeight(5.0f, 0.0f));

		CHECK_FALSE(remote->GetMovementInfo().IsSwimming());
		CHECK(remote->GetSceneNode()->GetPosition().y == Approx(0.0f).margin(0.05f));
	}

	// The server lets a teleported character arrive falling and never swimming (MakeTeleportArrival). The
	// client has to find out by itself whether there is water at the new place, and to tell the server.
	TEST_CASE("The own character swims after a teleport only where it arrives in water", "[water_surface_swim]")
	{
		proto_client::Project project;
		TestScene scene;
		TestNetClient net;

		TriangleCollidable ground;
		AddFlatGround(ground);
		scene.SetCollidables({ &ground });
		net.SetWaterSurface(5.0f);

		const auto unit = CreateRemoteUnit(scene, net, project, Vector3(0.0f, 3.0f, 0.0f));
		unit->SetLocallyControlledForTest(true);
		unit->SetReportsAsPlayerForTest(true);
		unit->SetSpeed(movement_type::Swim, 4.7f);
		scene.GetRootSceneNode().AddChild(*unit->GetSceneNode());

		constexpr float frame = 1.0f / 60.0f;
		UnitMovement& movement = *unit->GetUnitMovement();
		movement.SetMovementMode(MovementMode::Falling);
		SimulateMovement(*unit, Vector3::Zero, 10, frame);
		REQUIRE(movement.IsSwimming());
		REQUIRE(unit->GetMovementInfo().IsSwimming());

		MovementInfo arrival;
		arrival.movementFlags = movement_flags::Falling;
		arrival.position = Vector3(1.0f, 3.0f, 1.0f);

		const auto countSwimStarts = [&net]()
			{
				const auto& events = net.GetMoveEvents();
				return std::count(events.begin(), events.end(), movement_event_type::StartSwim);
			};
		REQUIRE(countSwimStarts() == 1);

		SECTION("Onto dry land")
		{
			net.SetWaterSurface(std::nullopt);
			unit->ApplyMovementInfo(arrival);
			SimulateMovement(*unit, Vector3::Zero, 120, frame);

			CHECK(movement.IsMovingOnGround());
			CHECK_FALSE(unit->GetMovementInfo().IsSwimming());
			CHECK(net.HasMoveEvent(movement_event_type::Land));
			CHECK(countSwimStarts() == 1);
		}

		SECTION("Into water")
		{
			unit->ApplyMovementInfo(arrival);
			CHECK_FALSE(unit->GetMovementInfo().IsSwimming());
			SimulateMovement(*unit, Vector3::Zero, 10, frame);

			CHECK(movement.IsSwimming());
			CHECK(unit->GetMovementInfo().IsSwimming());
			CHECK(countSwimStarts() == 2);
		}
	}
}
