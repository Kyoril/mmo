// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The action layer plays one-shots (attack swings) at a per-play rate, so attack speed effects can
// speed a swing up without changing the clip for whoever plays it next.

#include "catch.hpp"

#include "game_client/animation/animation_layers.h"
#include "scene_graph/animation_state.h"

using namespace mmo;

namespace
{
	struct ActionLayerFixture
	{
		AnimationStateSet stateSet;
		AnimationState* swing{ nullptr };
		AnimationState* other{ nullptr };
		ActionLayer layer;

		ActionLayerFixture()
		{
			swing = stateSet.CreateAnimationState("Attack", 0.0f, 1.0f, 1.0f, false);
			other = stateSet.CreateAnimationState("Emote", 0.0f, 1.0f, 1.0f, false);
			swing->SetLoop(false);
			other->SetLoop(false);
		}
	};
}

TEST_CASE_METHOD(ActionLayerFixture, "A one-shot advances at the rate it was started with", "[action_layer]")
{
	layer.Start(*swing, false, 2.0f);
	layer.AdvanceTime(0.25f);
	CHECK(swing->GetTimePosition() == Approx(0.5f));

	// Plays without a rate, including the same clip again, are back at normal speed.
	layer.Start(*swing, false);
	layer.AdvanceTime(0.25f);
	CHECK(swing->GetTimePosition() == Approx(0.25f));

	layer.Start(*swing, false, 2.0f);
	layer.Start(*other, false);
	layer.AdvanceTime(0.25f);
	CHECK(other->GetTimePosition() == Approx(0.25f));
}

TEST_CASE_METHOD(ActionLayerFixture, "The rate comes on top of the clip's own play rate", "[action_layer]")
{
	swing->SetPlayRate(1.5f);
	layer.Start(*swing, false, 2.0f);
	layer.AdvanceTime(0.1f);
	CHECK(swing->GetTimePosition() == Approx(0.3f));
	CHECK(swing->GetPlayRate() == Approx(1.5f));
}

TEST_CASE_METHOD(ActionLayerFixture, "A queued swing keeps the rate it was requested at", "[action_layer]")
{
	layer.Start(*other, false);
	layer.SetPending(*swing, 2.0f);
	CHECK(layer.Update(0.1f, 0.1f).state == nullptr);

	layer.AdvanceTime(1.0f);
	const ActionLayer::PendingAction pending = layer.Update(1.0f, 0.1f);
	CHECK(pending.state == swing);
	CHECK(pending.rate == Approx(2.0f));
	CHECK(layer.Update(1.0f, 0.1f).state == nullptr);
}
