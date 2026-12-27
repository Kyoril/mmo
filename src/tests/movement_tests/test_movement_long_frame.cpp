// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "test_helpers/test_scene.h"
#include "test_helpers/test_net_client.h"
#include "test_helpers/test_game_unit.h"
#include "test_helpers/triangle_collidable.h"
#include "test_helpers/simulate_movement.h"
#include "client_data/project.h"
#include "math/capsule.h"
#include "math/vector3.h"

// ---------------------------------------------------------------------------
// Loading the world happens within one frame, behind the loading screen. The first movement tick
// after it is told that all those seconds have passed. A character who logged in above the ground
// used to fall for that long in a single step, right through the terrain, and died.
// ---------------------------------------------------------------------------

namespace mmo
{
	TEST_CASE("A unit in the air lands on the ground when the first frame took as long as loading the world",
		"[movement_long_frame]")
	{
		proto_client::Project project;
		TestScene scene;
		TestNetClient net;

		TriangleCollidable ground;
		ground.AddTriangle(
			Vector3(-50.0f, 0.0f, -50.0f),
			Vector3(-50.0f, 0.0f, 50.0f),
			Vector3(50.0f, 0.0f, -50.0f));
		ground.AddTriangle(
			Vector3(50.0f, 0.0f, -50.0f),
			Vector3(-50.0f, 0.0f, 50.0f),
			Vector3(50.0f, 0.0f, 50.0f));
		scene.SetCollidables({ &ground });

		const Vector3 storedPosition(3.0f, 12.0f, 0.0f);
		constexpr float capsuleRadius = 0.35f;
		TestGameUnit unit(scene, net, project, 0);
		unit.SetColliderForTest(Capsule(
			storedPosition + Vector3(0.0f, capsuleRadius, 0.0f),
			storedPosition + Vector3(0.0f, capsuleRadius + 1.3f, 0.0f),
			capsuleRadius));
		unit.GetSceneNode()->SetPosition(storedPosition);

		constexpr float loadingSeconds = 9.0f;
		unit.GetUnitMovement()->Tick(loadingSeconds);
		CHECK(unit.GetPosition().y >= 0.0f);

		// Falling twelve units takes little more than a second.
		SimulateMovement(unit, Vector3::Zero, 180, 1.0f / 60.0f);
		CHECK(unit.GetPosition().y == Approx(0.0f).margin(0.1f));
		CHECK_FALSE(unit.GetUnitMovement()->IsFalling());
	}
}
