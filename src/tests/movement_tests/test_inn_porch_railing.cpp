// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "test_helpers/shipped_collision.h"
#include "test_helpers/simulate_movement.h"
#include "test_helpers/test_game_unit.h"
#include "test_helpers/test_net_client.h"
#include "test_helpers/test_scene.h"
#include "test_helpers/triangle_collidable.h"

#include "client_data/project.h"
#include "game/movement_type.h"

#include <algorithm>
#include <memory>

namespace mmo
{
	/// The railings on both sides of the porch stairs are drawn without a gap, but the simple shapes of the collision left
	/// one out between two posts near the top of the stairs, and people walked through the railing there.
	TEST_CASE("the railings of the inn's porch stairs are closed", "[movement][inn_railing][content]")
	{
		constexpr float bodyHeight = 2.17f;
		constexpr float bodyRadius = 0.25f;
		constexpr float frame = 1.0f / 60.0f;

		// In the space of the mesh the stairs lead up along -X, between railings at Z -2.9 and 2.0
		constexpr float middle = -0.45f;
		constexpr float railing = 2.45f;

		TriangleCollidable inn;
		if (!AddShippedCollision("Models/FalwynPlains/Buildings/SM_hc_Inn.hmsh", AABB(Vector3(16.5f, -1.0f, -5.5f), Vector3(23.0f, 5.0f, 4.5f)), inn))
		{
			WARN("data/client is not checked out, skipping");
			return;
		}

		TestScene scene;
		scene.SetCollidables({ &inn });
		TestNetClient net;
		proto_client::Project project;

		for (const float lane : { 17.9f, 18.3f, 18.6f, 18.9f, 19.2f, 19.5f, 20.0f, 21.0f })
		{
			for (const float side : { -1.0f, 1.0f })
			{
				// The stairs rise by 2.6 m over 8 m and end at the porch, 2.15 m above the ground
				const float ground = 2.15f - std::max(0.0f, lane - 17.58f) * 0.325f;
				const Vector3 start(lane, ground + 0.05f, middle);

				const auto unit = std::make_shared<TestGameUnit>(scene, net, project, 0);
				unit->SetSpeed(movement_type::Run, 7.0f);
				unit->SetSpeed(movement_type::Walk, 7.0f);
				unit->SetColliderForTest(Capsule(start + Vector3(0.0f, bodyRadius, 0.0f), start + Vector3(0.0f, bodyHeight - bodyRadius, 0.0f), bodyRadius));
				unit->GetSceneNode()->SetPosition(start);

				SimulateMovement(*unit, Vector3(0.0f, 0.0f, side), 60, frame);

				const Vector3 reached = unit->GetPosition();
				INFO("lane " << lane << ", side " << side << ": reached (" << reached.x << ", " << reached.y << ", " << reached.z << ")");
				CHECK((reached.z - middle) * side > 1.0f);
				CHECK((reached.z - middle) * side < railing);
			}
		}
	}
}
