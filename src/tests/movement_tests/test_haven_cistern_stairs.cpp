// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "test_helpers/shipped_collision.h"
#include "test_helpers/simulate_movement.h"
#include "test_helpers/test_game_unit.h"
#include "test_helpers/test_net_client.h"
#include "test_helpers/test_scene.h"
#include "test_helpers/triangle_collidable.h"

#include "binary_io/memory_source.h"
#include "binary_io/reader.h"
#include "client_data/project.h"
#include "game/movement_type.h"
#include "scene_graph/world_model.h"
#include "scene_graph/world_model_serializer.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <memory>
#include <vector>

namespace mmo
{
	namespace
	{
		/// The collision body of a player is as tall as the model (GameUnitC::UpdateCollider), the male human is the tallest.
		constexpr float bodyHeight = 2.17f;
		constexpr float bodyRadius = 0.25f;
		constexpr float runSpeed = 7.0f;

		/// @brief Adds everything that stands in a region of a room of a shipped world model, in the space of the model.
		/// @return Number of lanterns in the region.
		size_t AddShippedRoom(const WorldModel& model, const String& room, const AABB& region, TriangleCollidable& target)
		{
			size_t lanterns = 0;
			for (size_t i = 0; i < model.GetGroupCount(); ++i)
			{
				if (model.GetGroup(i)->GetName() != room)
				{
					continue;
				}

				for (const WorldModelMeshRef& ref : model.GetGroup(i)->GetMeshRefs())
				{
					Matrix4 transform;
					transform.MakeTransform(ref.position, ref.scale, ref.rotation);

					// Some props have no collision
					const bool solid = ref.visible && AddShippedCollision(ref.meshPath, region, target, transform);
					if (solid && ref.meshPath == "Models/FalwynPlains/Props/Village/Lantern.hmsh" && region.Intersects(ref.position))
					{
						++lanterns;
					}
				}
			}
			return lanterns;
		}

		/// @brief Runs straight from one place to another and checks that nothing holds the character up or pushes it aside.
		void CheckRunIsFree(TriangleCollidable& room, const Vector3& from, const Vector3& to)
		{
			proto_client::Project project;
			TestScene scene;
			TestNetClient net;
			scene.SetCollidables({ &room });

			const Vector3 start = from + Vector3(0.0f, 0.02f, 0.0f);
			auto unit = std::make_shared<TestGameUnit>(scene, net, project, 0);
			unit->SetSpeed(movement_type::Run, runSpeed);
			unit->SetSpeed(movement_type::Walk, runSpeed);
			unit->SetColliderForTest(Capsule(start + Vector3(0.0f, bodyRadius, 0.0f), start + Vector3(0.0f, bodyHeight - bodyRadius, 0.0f), bodyRadius));
			unit->GetSceneNode()->SetPosition(start);

			Vector3 direction = to - from;
			direction.y = 0.0f;
			const float length = direction.Normalize();

			// An undisturbed run takes about 1.05 times the length over the speed
			const int limit = static_cast<int>(1.25f * 60.0f * length / runSpeed) + 10;
			float covered = 0.0f;
			float aside = 0.0f;
			int steps = 0;
			while (covered < length - 0.1f && steps < limit)
			{
				SimulateMovement(*unit, direction, 1, 1.0f / 60.0f);
				const Vector3 moved = unit->GetPosition() - from;
				covered = moved.x * direction.x + moved.z * direction.z;
				aside = std::max(aside, std::abs(moved.x * direction.z - moved.z * direction.x));
				++steps;
			}

			const Vector3 reached = unit->GetPosition();
			INFO("from (" << from.x << ", " << from.y << ", " << from.z << ") to (" << to.x << ", " << to.y << ", " << to.z << "): reached ("
				<< reached.x << ", " << reached.y << ", " << reached.z << ") after " << steps << " of at most " << limit << " steps, pushed aside by " << aside);
			CHECK(covered >= length - 0.1f);
			CHECK(aside < 0.1f);
			CHECK(reached.y == Approx(to.y).margin(0.3f));
		}
	}

	/// The lanterns hang 0.6 m in front of the wall, above the outer half of the stairs. They hung so low that
	/// players ran into them and got stuck.
	TEST_CASE("the lanterns in the stair shaft of Haven's old cistern hang above a player's head", "[movement][stairs][haven_cistern][content]")
	{
		std::ifstream file(MMO_SOURCE_DIR "/data/client/Models/Haven/Study/S2_Kg.hwmo", std::ios::binary);
		if (!file)
		{
			WARN("data/client is not checked out, skipping");
			return;
		}
		const std::vector<char> buffer{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };

		WorldModel model;
		io::MemorySource source{ buffer.data(), buffer.data() + buffer.size() };
		io::Reader reader{ source };
		WorldModelDeserializer deserializer{ model };
		REQUIRE(deserializer.Read(reader));

		// Along the outer wall, straight below the lanterns. Each way passes one or two of them.
		struct Way
		{
			const char* name;
			Vector3 foot;
			Vector3 top;
			size_t lanterns;
		};

		const std::vector<Way> ways = {
			{ "floor of the shaft", Vector3(17.58f, -6.4f, 54.0f), Vector3(17.58f, -6.4f, 48.0f), 1 },
			{ "first flight", Vector3(32.42f, -6.4f, 47.2f), Vector3(32.42f, -2.3f, 56.42f), 1 },
			{ "second flight", Vector3(32.42f, -2.3f, 56.42f), Vector3(17.58f, 4.6f, 56.42f), 2 },
			{ "third flight", Vector3(17.58f, 4.6f, 56.42f), Vector3(17.58f, 8.7f, 46.5f), 1 },
			{ "fourth flight", Vector3(17.58f, 8.7f, 46.5f), Vector3(32.42f, 12.0f, 46.5f), 2 },
		};

		for (const Way& way : ways)
		{
			INFO(way.name);
			// The body, a step and what hangs just above
			const AABB region(TakeMinimum(way.foot, way.top) - Vector3(0.5f, 0.5f, 0.5f), TakeMaximum(way.foot, way.top) + Vector3(0.5f, 3.5f, 0.5f));
			TriangleCollidable shaft;
			CHECK(AddShippedRoom(model, "Schacht", region, shaft) == way.lanterns);
			CheckRunIsFree(shaft, way.foot, way.top);
			CheckRunIsFree(shaft, way.top, way.foot);
		}
	}
}
