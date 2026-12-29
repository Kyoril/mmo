// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "test_helpers/test_scene.h"
#include "test_helpers/triangle_collidable.h"

#include "game_client/nameplate_occlusion.h"

namespace mmo
{
	namespace
	{
		constexpr uint32 blockerMask = 1 << 6;

		/// @brief The camera and a person ten metres in front of it, standing on y = -1.
		const Vector3 viewPoint(0.0f, 0.8f, 0.0f);
		const AABB person(Vector3(9.6f, -1.0f, -0.4f), Vector3(10.4f, 0.8f, 0.4f));

		/// @brief A wall across the way at x = 5.
		void AddWall(TriangleCollidable& target, const float bottom, const float top, const float zMin, const float zMax, const float x = 5.0f)
		{
			const Vector3 a(x, bottom, zMin);
			const Vector3 b(x, top, zMin);
			const Vector3 c(x, top, zMax);
			const Vector3 d(x, bottom, zMax);
			target.AddTriangle(a, b, c);
			target.AddTriangle(a, c, d);
		}

		bool IsHiddenBehind(TriangleCollidable& wall)
		{
			TestScene scene;
			scene.SetCollidables({ &wall });
			return IsOccludedByScene(scene, viewPoint, person, blockerMask);
		}

		/// @brief Runs the fade in frames of 60 fps.
		void Run(NameplateOcclusion& occlusion, const float seconds, const bool alwaysShow = false)
		{
			const int32 frames = static_cast<int32>(seconds * 60.0f + 0.5f);
			for (int32 i = 0; i < frames; ++i)
			{
				occlusion.Update(1.0f / 60.0f, alwaysShow);
			}
		}
	}

	TEST_CASE("a unit is hidden once geometry covers nearly all of it", "[nameplate_occlusion]")
	{
		TriangleCollidable wall;

		SECTION("nothing in the way")
		{
			CHECK_FALSE(IsHiddenBehind(wall));
		}

		SECTION("a wall in front of it")
		{
			AddWall(wall, -5.0f, 5.0f, -5.0f, 5.0f);
			CHECK(IsHiddenBehind(wall));
		}

		SECTION("a wall behind it")
		{
			AddWall(wall, -5.0f, 5.0f, -5.0f, 5.0f, 11.0f);
			CHECK_FALSE(IsHiddenBehind(wall));
		}

		SECTION("a counter that leaves head and shoulders free")
		{
			AddWall(wall, -5.0f, 0.4f, -5.0f, 5.0f);
			CHECK_FALSE(IsHiddenBehind(wall));
		}

		SECTION("a post in the middle")
		{
			AddWall(wall, -5.0f, 5.0f, -0.05f, 0.05f);
			CHECK_FALSE(IsHiddenBehind(wall));
		}

		SECTION("a corner that leaves only one shoulder free")
		{
			AddWall(wall, -5.0f, 5.0f, -5.0f, 0.05f);
			CHECK(IsHiddenBehind(wall));
		}
	}

	TEST_CASE("the nameplate outlives the sight of its unit for one to two seconds", "[nameplate_occlusion]")
	{
		NameplateOcclusion occlusion;
		occlusion.SetOccluded(false);
		Run(occlusion, 0.5f);
		REQUIRE(occlusion.GetOpacity() == Approx(1.0f));

		occlusion.SetOccluded(true);
		Run(occlusion, 0.9f);
		CHECK(occlusion.GetOpacity() == Approx(1.0f));

		Run(occlusion, 0.4f);
		CHECK(occlusion.GetOpacity() > 0.0f);
		CHECK(occlusion.GetOpacity() < 1.0f);

		SECTION("and is gone after that")
		{
			Run(occlusion, 0.7f);
			CHECK(occlusion.GetOpacity() == 0.0f);
		}

		SECTION("unless the unit comes back into sight")
		{
			occlusion.SetOccluded(false);
			Run(occlusion, 0.3f);
			CHECK(occlusion.GetOpacity() == Approx(1.0f));
		}
	}

	TEST_CASE("a unit that was never in sight shows no nameplate unless it is selected", "[nameplate_occlusion]")
	{
		NameplateOcclusion occlusion;
		occlusion.SetOccluded(true);
		Run(occlusion, 0.1f);
		CHECK(occlusion.GetOpacity() == 0.0f);

		Run(occlusion, 1.0f / 60.0f, true);
		CHECK(occlusion.GetOpacity() == 1.0f);

		// Dropping the selection does not cut it off either
		Run(occlusion, 0.5f);
		CHECK(occlusion.GetOpacity() == Approx(1.0f));
		Run(occlusion, 1.5f);
		CHECK(occlusion.GetOpacity() == 0.0f);
	}
}
