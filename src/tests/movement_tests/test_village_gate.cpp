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
#include <cmath>
#include <memory>

namespace mmo
{
	namespace
	{
		const String gateMesh = "Models/FalwynPlains/Buildings/Rough/Village_Gate_01.hmsh";

		constexpr float bodyHeight = 2.17f;
		constexpr float bodyRadius = 0.25f;
		constexpr float runSpeed = 7.0f;
		constexpr float frame = 1.0f / 60.0f;

		/// @brief The gate of Briarwatch on level ground, in the space of its mesh. The way leads along Z.
		class GateYard final
		{
		public:
			/// @param region Only what touches this box stands in the yard.
			explicit GateYard(const AABB& region)
			{
				m_terrain.AddTriangle(Vector3(-50.0f, 0.0f, -50.0f), Vector3(-50.0f, 0.0f, 50.0f), Vector3(50.0f, 0.0f, 50.0f));
				m_terrain.AddTriangle(Vector3(-50.0f, 0.0f, -50.0f), Vector3(50.0f, 0.0f, 50.0f), Vector3(50.0f, 0.0f, -50.0f));
				m_loaded = AddShippedCollision(gateMesh, region, m_gate);
				m_scene.SetCollidables({ &m_terrain, &m_gate });
			}

			bool IsLoaded() const
			{
				return m_loaded;
			}

			std::shared_ptr<TestGameUnit> Place(const Vector3& position)
			{
				auto unit = std::make_shared<TestGameUnit>(m_scene, m_net, m_project, 0);
				unit->SetSpeed(movement_type::Run, runSpeed);
				unit->SetSpeed(movement_type::Walk, runSpeed);
				unit->SetColliderForTest(Capsule(position + Vector3(0.0f, bodyRadius, 0.0f), position + Vector3(0.0f, bodyHeight - bodyRadius, 0.0f), bodyRadius));
				unit->GetSceneNode()->SetPosition(position);
				return unit;
			}

		private:
			proto_client::Project m_project;
			TestScene m_scene;
			TestNetClient m_net;
			TriangleCollidable m_terrain;
			TriangleCollidable m_gate;
			bool m_loaded { false };
		};

		Vector3 DirectionOf(const float degrees)
		{
			const float radians = degrees * 3.14159265f / 180.0f;
			return Vector3(std::cos(radians), 0.0f, std::sin(radians));
		}
	}

	/// The gate collided with every log of its render mesh. Between the two posts, their cross rails and the palisade a
	/// jumping character came to stand on the lower rail, and no direction led out again.
	TEST_CASE("nobody gets stuck between the beams of the village gate", "[movement][village_gate][content]")
	{
		for (const float side : { -1.0f, 1.0f })
		{
			GateYard yard(AABB(Vector3(side * 3.4f - 1.2f, -0.1f, -2.0f), Vector3(side * 3.4f + 1.2f, 4.2f, 2.0f)));
			if (!yard.IsLoaded())
			{
				WARN("data/client is not checked out, skipping");
				return;
			}

			// Towards the gap between the posts and the palisade, from the front, the way and the back
			for (const float degrees : { 15.0f, 45.0f, 75.0f, 180.0f, 270.0f })
			{
				Vector3 direction = DirectionOf(degrees);
				direction.x *= -side;

				const Vector3 gap(side * 3.08f, 0.02f, 0.1f);
				const auto unit = yard.Place(gap - direction * 3.5f);
				for (int i = 0; i < 90; ++i)
				{
					if (i % 20 == 5)
					{
						unit->Jump();
					}
					SimulateMovement(*unit, direction, 1, frame);
				}
				SimulateMovement(*unit, Vector3::Zero, 40, frame);

				const Vector3 held = unit->GetPosition();
				float farthest = 0.0f;
				for (float away = 0.0f; away < 360.0f; away += 45.0f)
				{
					const auto leaving = yard.Place(held);
					SimulateMovement(*leaving, DirectionOf(away), 30, frame);
					const Vector3 moved = leaving->GetPosition() - held;
					farthest = std::max(farthest, std::sqrt(moved.x * moved.x + moved.z * moved.z));
				}

				INFO("side " << side << ", jumping at " << degrees << " degrees: stands at (" << held.x << ", " << held.y << ", " << held.z << "), gets " << farthest << " m away");
				CHECK(farthest > 1.0f);
				CHECK(held.y < 0.5f);
			}
		}
	}

	/// The simple shapes must leave the way free over its whole width and close the palisade beside it.
	TEST_CASE("the village gate lets people through and its palisade does not", "[movement][village_gate][content]")
	{
		struct Lane
		{
			float x;
			bool open;
		};

		for (const Lane& lane : { Lane{ -2.1f, true }, Lane{ 0.0f, true }, Lane{ 2.1f, true }, Lane{ -4.3f, false }, Lane{ -3.3f, false }, Lane{ 3.3f, false }, Lane{ 4.3f, false } })
		{
			GateYard yard(AABB(Vector3(lane.x - 1.5f, -0.1f, -2.0f), Vector3(lane.x + 1.5f, 4.2f, 2.0f)));
			if (!yard.IsLoaded())
			{
				WARN("data/client is not checked out, skipping");
				return;
			}

			for (const float direction : { -1.0f, 1.0f })
			{
				const auto unit = yard.Place(Vector3(lane.x, 0.02f, -3.0f * direction));

				// An undisturbed run needs about 55 frames
				SimulateMovement(*unit, Vector3(0.0f, 0.0f, direction), 75, frame);

				const Vector3 reached = unit->GetPosition();
				INFO("lane " << lane.x << ", direction " << direction << ": reached (" << reached.x << ", " << reached.y << ", " << reached.z << ")");
				CHECK((reached.z * direction > 3.0f) == lane.open);
				if (lane.open)
				{
					CHECK(reached.x == Approx(lane.x).margin(0.1f));
				}
			}
		}
	}
}
