// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "scene_graph/occlusion_culling.h"

#include <algorithm>
#include <memory>

using namespace mmo;

namespace
{
	const AABB s_house(Vector3(50.0f, 0.0f, -5.0f), Vector3(60.0f, 10.0f, 5.0f));

	/// A query whose answer the test gives
	class FakeQuery final : public OcclusionQuery
	{
	public:
		void Begin() override {}
		void End() override {}
		bool TryGetResult(uint64& pixelCount) override
		{
			++asked;
			pixelCount = pixels;
			return done;
		}
		[[nodiscard]] bool HasPendingResult() const override { return !done; }

		bool done { false };
		uint64 pixels { 0 };
		uint32 asked { 0 };
	};

	/// A frame in which the given volumes are in view. Returns whether the first of them is tested.
	bool RenderFrame(OcclusionCuller& culler, const Vector3& camera, const std::vector<std::shared_ptr<OcclusionVolume>>& inView, const AABB& bounds = s_house)
	{
		culler.BeginView(camera);
		for (const auto& volume : inView)
		{
			volume->Include(bounds);
		}

		const auto& tests = culler.SelectTests(camera, 100);
		return !inView.empty() && std::find(tests.begin(), tests.end(), inView.front()) != tests.end();
	}
}

TEST_CASE("A hidden house is left out until its box is seen again", "[occlusion_culling]")
{
	OcclusionCuller culler;
	const auto house = culler.CreateVolume();
	CHECK_FALSE(house->IsHidden());

	REQUIRE(RenderFrame(culler, Vector3::Zero, { house }));
	house->StartTest();
	house->FinishTest(false);
	CHECK(house->IsHidden());

	// Tested often from now on, so that it comes back soon
	const auto isTestedSoon = [&]()
	{
		for (uint32 frame = 1; frame < OcclusionCuller::HiddenTestInterval; ++frame)
		{
			CHECK_FALSE(RenderFrame(culler, Vector3::Zero, { house }));
		}
		return RenderFrame(culler, Vector3::Zero, { house });
	};
	for (int test = 0; test < 3; ++test)
	{
		REQUIRE(isTestedSoon());
		house->StartTest();
		house->FinishTest(false);
	}
	CHECK(house->IsHidden());

	REQUIRE(isTestedSoon());
	house->StartTest();
	house->FinishTest(true);
	CHECK_FALSE(house->IsHidden());

	// A visible one is only tested now and then
	uint32 tests = 0;
	for (uint32 frame = 0; frame < 2 * OcclusionCuller::VisibleTestInterval; ++frame)
	{
		if (RenderFrame(culler, Vector3::Zero, { house }))
		{
			house->StartTest();
			house->FinishTest(true);
			++tests;
		}
	}
	CHECK(tests == 2);
}

TEST_CASE("A house that comes into the view is drawn whatever was known of it", "[occlusion_culling]")
{
	OcclusionCuller culler;
	const auto house = culler.CreateVolume();
	RenderFrame(culler, Vector3::Zero, { house });
	house->StartTest();
	house->FinishTest(false);
	REQUIRE(house->IsHidden());

	SECTION("out of the view and back")
	{
		RenderFrame(culler, Vector3::Zero, {});
		CHECK_FALSE(house->IsHidden());
	}

	SECTION("an answer for the time before does not count")
	{
		house->StartTest();
		RenderFrame(culler, Vector3::Zero, {});
		house->FinishTest(false);
		CHECK_FALSE(house->IsHidden());
	}

	SECTION("the camera jumps")
	{
		culler.BeginView(Vector3(0.0f, 0.0f, OcclusionCuller::CutDistance + 1.0f));
		CHECK_FALSE(house->IsHidden());
	}

	SECTION("the camera is in front of its wall")
	{
		// The near plane would cut the box open
		CHECK_FALSE(RenderFrame(culler, Vector3(49.5f, 2.0f, 0.0f), { house }));
		CHECK_FALSE(house->IsHidden());
	}
}

TEST_CASE("The graphics card is not asked again for tests after one that is not done", "[occlusion_culling]")
{
	OcclusionCuller culler;
	const auto first = culler.CreateVolume();
	const auto second = culler.CreateVolume();

	const auto startTest = [&culler](OcclusionVolume& volume)
	{
		auto query = std::make_unique<FakeQuery>();
		FakeQuery* const result = query.get();
		culler.StartTest(volume).query = std::move(query);
		return result;
	};

	culler.BeginView(Vector3::Zero);
	const auto firstOld = startTest(*first);
	const auto secondOld = startTest(*second);
	culler.BeginView(Vector3::Zero);
	const auto firstNew = startTest(*first);
	const auto secondNew = startTest(*second);

	const uint32 asked = firstOld->asked + secondOld->asked;
	firstOld->done = true;
	secondOld->done = true;
	culler.BeginView(Vector3::Zero);
	CHECK(first->IsHidden());
	CHECK(second->IsHidden());
	CHECK(firstOld->asked + secondOld->asked == asked + 2);
	CHECK(firstNew->asked + secondNew->asked == 1);

	firstNew->pixels = 1;
	firstNew->done = true;
	secondNew->done = true;
	culler.BeginView(Vector3::Zero);
	CHECK_FALSE(first->IsHidden());
	CHECK(second->IsHidden());
}

TEST_CASE("Boxes grow with the speed of the camera", "[occlusion_culling]")
{
	OcclusionCuller culler;
	culler.BeginView(Vector3::Zero);
	const float standing = culler.GetMargin();
	CHECK(standing > 0.0f);

	// The answers are some frames old, so it has to be more than the way of one frame
	culler.BeginView(Vector3(1.0f, 0.0f, 0.0f));
	CHECK(culler.GetMargin() > standing + 2.0f);

	culler.BeginView(Vector3(1.0f, 0.0f, 0.0f));
	CHECK(culler.GetMargin() == Approx(standing));
}

TEST_CASE("A volume is as large as what belongs to it in this frame", "[occlusion_culling]")
{
	OcclusionCuller culler;
	const auto house = culler.CreateVolume();

	culler.BeginView(Vector3::Zero);
	house->Include(s_house);
	house->Include(AABB(Vector3(55.0f, 10.0f, 0.0f), Vector3(56.0f, 14.0f, 1.0f)));
	CHECK(house->GetBounds().min.IsNearlyEqual(s_house.min));
	CHECK(house->GetBounds().max.IsNearlyEqual(Vector3(60.0f, 14.0f, 5.0f)));

	// The chimney is gone
	culler.BeginView(Vector3::Zero);
	house->Include(s_house);
	CHECK(house->GetBounds().max.IsNearlyEqual(s_house.max));
}

TEST_CASE("Volumes that nobody needs any more are forgotten", "[occlusion_culling]")
{
	OcclusionCuller culler;
	auto house = culler.CreateVolume();
	const auto other = culler.CreateVolume();
	RenderFrame(culler, Vector3::Zero, { other, house });

	house.reset();
	culler.BeginView(Vector3::Zero);
	other->Include(s_house);
	for (const auto& volume : culler.SelectTests(Vector3::Zero, 100))
	{
		CHECK(volume == other);
	}
}
