// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game_client/shard_crossfade.h"

using namespace mmo;

namespace
{
	/// What the test sees of a unit, also after the crossfade has let go of it.
	struct State
	{
		ShardStandIn standIn;
		bool isShown { true };
		bool isRemoved { false };
		bool isDetached { false };
		bool isFading { false };
		float opacity { 1.0f };
		int updates { 0 };
	};

	class FakeTarget final : public ShardFadeTarget
	{
	public:
		explicit FakeTarget(State& state) : m_state(state) { }

		ShardStandIn Describe() const override { return m_state.standIn; }
		bool IsShown() const override { return m_state.isShown; }
		bool IsRemoved() const override { return m_state.isRemoved; }
		float GetOpacity() const override { return m_state.opacity; }
		void SetOpacity(const float opacity) override { m_state.opacity = opacity; }
		void LeaveWorld() override { m_state.isDetached = true; }
		void BeginFadeOut() override { m_state.isFading = true; }
		void Update(float) override { ++m_state.updates; }

	private:
		State& m_state;
	};

	std::shared_ptr<FakeTarget> Make(State& state)
	{
		return std::make_shared<FakeTarget>(state);
	}

	State Creature(const uint32 entry, const float x)
	{
		State state;
		state.standIn = { entry, ObjectTypeId::Unit, Vector3(x, 0.0f, 0.0f), false };
		return state;
	}
}

TEST_CASE("A stand-in is exchanged without a fade", "[shard_crossfade]")
{
	State old = Creature(5, 0.0f), next = Creature(5, 0.1f);
	next.isShown = false;
	ShardCrossfade crossfade;
	const std::shared_ptr<FakeTarget> oldTarget = Make(old);
	crossfade.Begin({ oldTarget });
	CHECK(old.isDetached);
	crossfade.Add(Make(next));
	crossfade.SetArrived();

	// The old one stays until the model of the new one is there.
	crossfade.Update(0.4f);
	CHECK(old.opacity == 1.0f);
	CHECK(old.updates == 1);
	CHECK_FALSE(old.isFading);
	CHECK(oldTarget.use_count() == 2);

	next.isShown = true;
	crossfade.Update(0.016f);
	CHECK(oldTarget.use_count() == 1);
	CHECK(next.opacity == 1.0f);
	CHECK_FALSE(crossfade.IsActive());
}

TEST_CASE("Each stand-in replaces one unit only", "[shard_crossfade]")
{
	State old = Creature(5, 0.0f), first = Creature(5, 0.0f), second = Creature(5, 0.0f);
	ShardCrossfade crossfade;
	crossfade.Begin({ Make(old) });
	crossfade.Add(Make(first));
	crossfade.Add(Make(second));
	CHECK(first.opacity == 1.0f);
	CHECK(second.opacity == 0.0f);
}

TEST_CASE("Whatever has no stand-in fades within half a second", "[shard_crossfade]")
{
	State old = Creature(5, 0.0f), next = Creature(6, 0.0f);
	ShardCrossfade crossfade;
	const std::shared_ptr<FakeTarget> oldTarget = Make(old);
	crossfade.Begin({ oldTarget });

	// Until everything has arrived a stand-in may still come.
	crossfade.Update(1.0f);
	CHECK(old.opacity == 1.0f);

	crossfade.Add(Make(next));
	CHECK(next.opacity == 0.0f);
	crossfade.SetArrived();
	crossfade.Update(0.25f);
	CHECK(old.isFading);
	CHECK(old.opacity == Approx(0.5f));
	CHECK(next.opacity == Approx(0.5f));

	crossfade.Update(0.25f);
	CHECK(oldTarget.use_count() == 1);
	CHECK(next.opacity == 1.0f);
	CHECK_FALSE(crossfade.IsActive());
}

TEST_CASE("A model that loads late fades in from the start", "[shard_crossfade]")
{
	State next = Creature(6, 0.0f);
	next.isShown = false;
	ShardCrossfade crossfade;
	crossfade.Begin({});
	crossfade.Add(Make(next));
	crossfade.SetArrived();
	crossfade.Update(3.0f);
	CHECK(next.opacity == 0.0f);

	next.isShown = true;
	crossfade.Update(0.1f);
	CHECK(next.opacity == Approx(0.2f));
}

TEST_CASE("An old unit whose stand-in never shows fades out", "[shard_crossfade]")
{
	State old = Creature(5, 0.0f), next = Creature(5, 0.0f);
	next.isShown = false;
	ShardCrossfade crossfade;
	crossfade.Begin({ Make(old) });
	crossfade.Add(Make(next));
	crossfade.SetArrived();

	SECTION("because it is gone again")
	{
		next.isRemoved = true;
		crossfade.Update(0.1f);
		CHECK(old.isFading);
	}

	SECTION("because its model takes too long")
	{
		crossfade.Update(1.9f);
		CHECK_FALSE(old.isFading);
		crossfade.Update(0.2f);
		CHECK(old.isFading);
	}
}

TEST_CASE("A new unit that is removed while it fades in is let go", "[shard_crossfade]")
{
	State next = Creature(6, 0.0f);
	ShardCrossfade crossfade;
	crossfade.Begin({});
	crossfade.Add(Make(next));
	crossfade.SetArrived();
	next.isRemoved = true;
	crossfade.Update(0.1f);
	CHECK_FALSE(crossfade.IsActive());
}

TEST_CASE("A second change continues from where the first one got to", "[shard_crossfade]")
{
	State first = Creature(1, 0.0f), second = Creature(2, 0.0f), third = Creature(3, 0.0f);
	ShardCrossfade crossfade;
	const std::shared_ptr<FakeTarget> firstTarget = Make(first), secondTarget = Make(second);
	crossfade.Begin({ firstTarget });
	crossfade.Add(secondTarget);
	crossfade.SetArrived();
	crossfade.Update(0.2f);
	CHECK(second.opacity == Approx(0.4f));

	// The first shard's unit goes on fading, the second one's stays as it is until the arrival.
	const std::shared_ptr<FakeTarget> again = Make(second);
	crossfade.Begin({ again });
	crossfade.Update(0.1f);
	CHECK(first.opacity == Approx(0.4f));
	CHECK(second.opacity == Approx(0.4f));
	CHECK(secondTarget.use_count() == 1);

	crossfade.Add(Make(third));
	crossfade.SetArrived();
	crossfade.Update(0.1f);
	CHECK(second.opacity == Approx(0.2f));
	crossfade.Update(0.5f);
	CHECK(firstTarget.use_count() == 1);
	CHECK(again.use_count() == 1);
	CHECK(third.opacity == 1.0f);
	CHECK_FALSE(crossfade.IsActive());
}

TEST_CASE("Clearing shows the new units at once", "[shard_crossfade]")
{
	State old = Creature(1, 0.0f), next = Creature(2, 0.0f);
	ShardCrossfade crossfade;
	const std::shared_ptr<FakeTarget> oldTarget = Make(old);
	crossfade.Begin({ oldTarget });
	crossfade.Add(Make(next));
	crossfade.Clear();
	CHECK(oldTarget.use_count() == 1);
	CHECK(next.opacity == 1.0f);
	CHECK_FALSE(crossfade.IsActive());
}
