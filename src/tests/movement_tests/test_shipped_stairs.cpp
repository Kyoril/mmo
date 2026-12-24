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

#include <cmath>
#include <vector>

namespace mmo
{
	namespace
	{
		/// @brief An entrance with stairs that rise towards -X (mesh space).
		struct Entrance
		{
			const char* name;
			std::vector<String> meshes;
			/// Where the visible steps begin.
			float stairFoot;
			/// The walk counts as done once the character is this far inside, at this height.
			float insideX;
			float insideHeight;
			/// Positions across the stairs the character walks up at.
			std::vector<float> lanes;
			/// Height of the ground in front of the stairs, relative to the building.
			std::vector<float> groundHeights;
		};
	}

	/// Holding W must be enough to enter a house. The Oakenshire houses stand on falling ground, which left
	/// their first step up to 0.7 m high; a character steps up 0.45 m at most.
	TEST_CASE("walking straight ahead leads up the entrance stairs of the Oakenshire buildings", "[movement][stairs][content]")
	{
		const std::vector<Entrance> entrances = {
			{ "house", { "Models/FalwynPlains/Buildings/Human_House_01_Outer.hmsh", "Models/FalwynPlains/Buildings/Human_House_01_Inner.hmsh" },
				7.8f, 3.2f, 1.04f, { -0.9f, 0.0f, 0.6f }, { 0.1f, -0.2f, -0.55f } },
			{ "town hall", { "Models/FalwynPlains/Buildings/SM_hc_TownHall.hmsh" },
				23.1f, 14.5f, 2.46f, { -9.4f, -8.8f }, { 0.4f, 0.0f } },
			{ "inn", { "Models/FalwynPlains/Buildings/SM_hc_Inn.hmsh" },
				24.7f, 14.0f, 2.15f, { -1.0f, 0.0f }, { 0.0f, -0.15f } },
		};

		for (const Entrance& entrance : entrances)
		{
			TriangleCollidable building;
			const AABB region(Vector3(entrance.insideX - 3.0f, -5.0f, entrance.lanes.front() - 2.0f), Vector3(entrance.stairFoot + 6.0f, 6.0f, entrance.lanes.back() + 2.0f));
			for (const String& mesh : entrance.meshes)
			{
				if (!AddShippedCollision(mesh, region, building))
				{
					WARN("data/client is not checked out, skipping");
					return;
				}
			}

			for (const float ground : entrance.groundHeights)
			{
				for (const float lane : entrance.lanes)
				{
					TriangleCollidable terrain;
					terrain.AddTriangle(Vector3(-50.0f, ground, -50.0f), Vector3(-50.0f, ground, 50.0f), Vector3(50.0f, ground, 50.0f));
					terrain.AddTriangle(Vector3(-50.0f, ground, -50.0f), Vector3(50.0f, ground, 50.0f), Vector3(50.0f, ground, -50.0f));

					proto_client::Project project;
					TestScene scene;
					TestNetClient net;
					scene.SetCollidables({ &terrain, &building });

					const Vector3 start(entrance.stairFoot + 3.0f, ground + 0.02f, lane);
					auto unit = std::make_shared<TestGameUnit>(scene, net, project, 0);
					unit->SetSpeed(movement_type::Run, 7.0f);
					unit->SetSpeed(movement_type::Walk, 7.0f);
					unit->SetColliderForTest(Capsule(start + Vector3(0.0f, 0.25f, 0.0f), start + Vector3(0.0f, 1.75f, 0.0f), 0.25f));
					unit->GetSceneNode()->SetPosition(start);

					// Twice the time an undisturbed run takes
					const float seconds = 2.0f * (start.x - entrance.insideX) / 7.0f;
					float reachedHeight = start.y;
					float reachedX = start.x;
					SimulateMovement(*unit, Vector3(-1.0f, 0.0f, 0.0f), static_cast<int>(seconds * 60.0f), 1.0f / 60.0f,
						[&](int, const Vector3& position, const Vector3&)
						{
							if (reachedX > entrance.insideX)
							{
								reachedX = position.x;
								reachedHeight = position.y;
							}
						});

					INFO(entrance.name << ", ground " << ground << ", lane " << lane << ": reached x " << reachedX << ", height " << reachedHeight);
					CHECK(reachedX <= entrance.insideX);
					CHECK(reachedHeight == Approx(entrance.insideHeight).margin(0.15f));
				}
			}
		}
	}
}
