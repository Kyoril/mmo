// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "test_helpers/shipped_collision.h"
#include "test_helpers/test_scene.h"
#include "test_helpers/triangle_collidable.h"

#include "game_client/camera_collision.h"
#include "math/radian.h"

#include <cmath>
#include <vector>

namespace mmo
{
	namespace
	{
		constexpr float maxZoom = 8.0f;

		void AddQuad(TriangleCollidable& target, const Vector3& a, const Vector3& b, const Vector3& c, const Vector3& d)
		{
			target.AddTriangle(a, b, c);
			target.AddTriangle(a, c, d);
		}

		/// @brief A vertical wall in the plane x = `x`, open between the two z values.
		void AddWall(TriangleCollidable& target, const float x, const float zMin, const float zMax)
		{
			AddQuad(target, Vector3(x, -5.0f, zMin), Vector3(x, 5.0f, zMin), Vector3(x, 5.0f, zMax), Vector3(x, -5.0f, zMax));
		}

		/// @brief The probe radius of the client's camera on a 16:9 screen.
		float ClientProbeRadius()
		{
			return GetCameraProbeRadius(0.2f, Radian(Pi / 4.0f), 16.0f / 9.0f);
		}

		float Zoom(TestScene& scene, const Vector3& anchor, Vector3 direction)
		{
			direction.Normalize();
			return FindCameraDistance(scene, anchor, direction, maxZoom, ClientProbeRadius(), 1 << 6);
		}
	}

	TEST_CASE("the camera probe covers the near plane but not a character's radius", "[camera_collision]")
	{
		const float halfHeight = 0.2f * std::tan(Pi / 8.0f);
		CHECK(ClientProbeRadius() > halfHeight * std::sqrt(1.0f + (16.0f / 9.0f) * (16.0f / 9.0f)));
		CHECK(GetCameraProbeRadius(0.2f, Radian(Pi / 4.0f), 32.0f / 9.0f) < 0.25f);
	}

	TEST_CASE("the camera keeps its distance from walls it backs into or looks along", "[camera_collision]")
	{
		TestScene scene;
		TriangleCollidable wall;
		AddWall(wall, 4.0f, -20.0f, 20.0f);
		scene.SetCollidables({ &wall });
		const float radius = ClientProbeRadius();

		SECTION("straight back")
		{
			CHECK(Zoom(scene, Vector3::Zero, Vector3::UnitX) == Approx(4.0f - radius).margin(0.01f));
		}

		SECTION("at a flat angle, where a ray would leave the camera inside its near plane's width")
		{
			const float angle = 35.0f * Pi / 180.0f;
			const float zoom = Zoom(scene, Vector3::Zero, Vector3(std::sin(angle), 0.0f, std::cos(angle)));
			CHECK(zoom < maxZoom);
			CHECK(4.0f - std::sin(angle) * zoom == Approx(radius).margin(0.01f));
		}

		SECTION("nothing in the way")
		{
			CHECK(Zoom(scene, Vector3::Zero, -Vector3::UnitX) == Approx(maxZoom));
		}

		SECTION("a character walking right along the wall keeps its zoom")
		{
			CHECK(Zoom(scene, Vector3(3.75f, 0.0f, 0.0f), Vector3::UnitZ) == Approx(maxZoom));
		}
	}

	TEST_CASE("the camera does not slip through a gap that is narrower than its view", "[camera_collision]")
	{
		TestScene scene;
		TriangleCollidable wall;
		AddWall(wall, 4.0f, -20.0f, -0.05f);
		AddWall(wall, 4.0f, 0.05f, 20.0f);
		scene.SetCollidables({ &wall });

		CHECK(Zoom(scene, Vector3::Zero, Vector3::UnitX) < 4.0f);
	}

	TEST_CASE("the walls and ceilings of the Oakenshire inn keep the camera inside", "[camera_collision][content]")
	{
		// A room as the player sees it: view points inside it and the visible box around them (mesh space).
		// The guest rooms lie under the roof, their ceilings rise to 13.1.
		struct Room
		{
			const char* name;
			AABB walls;
			std::vector<Vector3> viewPoints;
		};

		const std::vector<Room> rooms = {
			{ "cellar", AABB(Vector3(-8.7f, -1.7f, -9.7f), Vector3(10.8f, 1.5f, 5.0f)),
				{ Vector3(8.0f, 0.03f, 0.0f), Vector3(6.0f, 0.03f, 3.0f), Vector3(4.0f, 0.03f, -7.5f) } },
			{ "hall", AABB(Vector3(-12.6f, 2.0f, -10.0f), Vector3(17.0f, 6.4f, 9.0f)),
				{ Vector3(6.0f, 3.8f, -8.5f), Vector3(6.0f, 3.8f, 7.0f), Vector3(9.0f, 3.8f, 5.0f), Vector3(-6.0f, 3.8f, 7.0f) } },
			{ "eastern guest room", AABB(Vector3(2.1f, 6.4f, 0.0f), Vector3(11.6f, 13.2f, 8.8f)),
				{ Vector3(7.0f, 8.2f, 4.5f), Vector3(10.0f, 8.2f, 7.5f) } },
			{ "western guest room", AABB(Vector3(-12.6f, 6.4f, 0.3f), Vector3(-3.6f, 13.2f, 8.8f)),
				{ Vector3(-8.0f, 8.2f, 4.5f), Vector3(-11.0f, 8.2f, 7.5f) } },
		};

		const String mesh = "Models/FalwynPlains/Buildings/SM_hc_Inn.hmsh";
		for (const Room& room : rooms)
		{
			for (const Vector3& viewPoint : room.viewPoints)
			{
				TestScene scene;
				TriangleCollidable inn;
				const Vector3 reach(maxZoom, maxZoom, maxZoom);
				if (!AddShippedCollision(mesh, AABB(viewPoint - reach, viewPoint + reach), inn))
				{
					WARN("data/client is not checked out, skipping");
					return;
				}
				scene.SetCollidables({ &inn });

				for (int yaw = 0; yaw < 360; yaw += 20)
				{
					for (const int pitch : { 0, 20, 45 })
					{
						const float yawRad = static_cast<float>(yaw) * Pi / 180.0f;
						const float pitchRad = static_cast<float>(pitch) * Pi / 180.0f;
						const Vector3 direction(std::cos(pitchRad) * std::cos(yawRad), std::sin(pitchRad), std::cos(pitchRad) * std::sin(yawRad));
						const Vector3 camera = viewPoint + direction * Zoom(scene, viewPoint, direction);
						if (room.walls.Intersects(camera))
						{
							continue;
						}

						// The guest rooms have open doors, the camera may pass those at head height
						const bool throughDoor = pitch == 0 && viewPoint.y > 7.0f;
						INFO(room.name << ": from (" << viewPoint.x << ", " << viewPoint.y << ", " << viewPoint.z << ") yaw " << yaw << " pitch " << pitch
							<< " the camera ends at (" << camera.x << ", " << camera.y << ", " << camera.z << ")");
						CHECK(throughDoor);
					}
				}
			}
		}
	}
}
