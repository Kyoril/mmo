// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "test_helpers/test_scene.h"
#include "test_helpers/test_net_client.h"
#include "test_helpers/test_game_unit.h"
#include "test_helpers/triangle_collidable.h"
#include "test_helpers/simulate_movement.h"
#include "client_data/project.h"
#include "game/movement_type.h"
#include "math/capsule.h"

#include <algorithm>
#include <cmath>
#include <functional>

// ---------------------------------------------------------------------------
// A swimmer who touches the ground glides along it. The seams between the triangles of the terrain used
// to stop the character for a frame, and swimming with the view tilted down lost most of the speed.
// ---------------------------------------------------------------------------

namespace mmo
{
	namespace
	{
		constexpr float swimSpeed = 4.75f;

		/// @brief Ground like the terrain: square cells of four triangles around a centre vertex.
		void AddGround(TriangleCollidable& ground, const std::function<float(float, float)>& height)
		{
			constexpr float cell = 4.1667f;
			const auto vertex = [&height](const float x, const float z) { return Vector3(x, height(x, z), z); };
			for (int i = -3; i < 12; ++i)
			{
				for (int j = -4; j < 4; ++j)
				{
					const float x = static_cast<float>(i) * cell;
					const float z = static_cast<float>(j) * cell;
					const Vector3 center = vertex(x + cell * 0.5f, z + cell * 0.5f);
					const Vector3 a = vertex(x, z);
					const Vector3 b = vertex(x + cell, z);
					const Vector3 c = vertex(x + cell, z + cell);
					const Vector3 d = vertex(x, z + cell);
					ground.AddTriangle(center, a, b);
					ground.AddTriangle(center, b, c);
					ground.AddTriangle(center, c, d);
					ground.AddTriangle(center, d, a);
				}
			}
		}

		struct Glide
		{
			float slowest { 100.0f };
			float fastest { 0.0f };
			Vector3 end;
		};

		/// @brief Swims towards +X from just above the ground for some seconds and watches the speed after the
		///        first one, in which the swimmer gets going.
		Glide SwimAlong(const std::function<float(float, float)>& height, const float pitchDegrees, const float frame, const float startZ)
		{
			proto_client::Project project;
			TestScene scene;
			TestNetClient net;
			net.SetWaterSurface(100.0f);

			TriangleCollidable ground;
			AddGround(ground, height);
			scene.SetCollidables({ &ground });

			auto unit = std::make_shared<TestGameUnit>(scene, net, project, 0);
			unit->SetReportsAsPlayerForTest(true);
			unit->SetSpeed(movement_type::Run, 7.0f);
			unit->SetSpeed(movement_type::Swim, swimSpeed);
			unit->SetColliderForTest(Capsule(Vector3(0.0f, 0.35f, 0.0f), Vector3(0.0f, 1.65f, 0.0f), 0.35f));
			scene.GetRootSceneNode().AddChild(*unit->GetSceneNode());
			unit->GetSceneNode()->SetPosition(Vector3(0.0f, height(0.0f, startZ) + 1.0f, startZ));
			unit->GetUnitMovement()->SetMovementMode(MovementMode::Falling);
			unit->StartMove(true);
			unit->SetMovementPitch(Radian(Degree(pitchDegrees)));

			Glide result;
			Vector3 last = unit->GetPosition();
			SimulateMovement(*unit, Vector3::UnitX, static_cast<int>(5.0f / frame), frame, [&](const int step, const Vector3& position, const Vector3&)
				{
					const float speed = (position - last).GetLength() / frame;
					last = position;
					if (static_cast<float>(step) * frame > 1.0f)
					{
						result.slowest = std::min(result.slowest, speed);
						result.fastest = std::max(result.fastest, speed);
					}
				});
			result.end = unit->GetPosition();
			return result;
		}

		float UnevenGround(const float x, const float z)
		{
			return x * 0.12f + 0.7f * std::sin(x * 0.45f) + 0.5f * std::sin(z * 0.6f + 1.0f) + 0.3f * std::sin(x * 1.3f + z);
		}
	}

	TEST_CASE("A swimmer glides over uneven ground without being slowed down", "[swim_along_ground]")
	{
		const float pitch = GENERATE(0.0f, -15.0f, -30.0f, -45.0f);
		const float frame = GENERATE(1.0f / 30.0f, 1.0f / 60.0f, 1.0f / 144.0f);
		const float startZ = GENERATE(0.0f, 1.3f);
		const Glide glide = SwimAlong(UnevenGround, pitch, frame, startZ);
		CAPTURE(pitch, frame, startZ, glide.slowest, glide.fastest, glide.end.x, glide.end.y, glide.end.z);

		CHECK(glide.slowest > swimSpeed * 0.85f);
		CHECK(glide.fastest < swimSpeed * 1.05f);
		CHECK(glide.end.y > UnevenGround(glide.end.x, glide.end.z) - 0.5f);
	}

	TEST_CASE("Swimming into a cliff under water still stops the swimmer", "[swim_along_ground]")
	{
		// Rises ten metres within one cell
		const auto cliff = [](const float x, float) { return x > 8.5f ? 12.0f : 0.0f; };
		const Glide glide = SwimAlong(cliff, 0.0f, 1.0f / 60.0f, 0.0f);
		CAPTURE(glide.slowest, glide.end.x, glide.end.y);
		CHECK(glide.fastest < swimSpeed * 1.05f);
		CHECK(glide.slowest < swimSpeed * 0.7f);
	}

	TEST_CASE("Looking almost straight down at the ground does not carry the swimmer away", "[swim_along_ground]")
	{
		const auto flat = [](float, float) { return 0.0f; };
		const Glide glide = SwimAlong(flat, -80.0f, 1.0f / 60.0f, 0.0f);
		CHECK(glide.fastest < swimSpeed * 0.5f);
	}
}
