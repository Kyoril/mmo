// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game_client/animation/idle_pose_timer.h"

using namespace mmo;

TEST_CASE("A selected idle pose shows at once", "[idle_pose]")
{
	IdlePoseTimer timer;
	CHECK_FALSE(timer.IsReady());

	timer.Skip();
	CHECK(timer.IsReady());

	timer.Advance(1.0f);
	CHECK(timer.IsReady());
}

TEST_CASE("A unit that moved takes up its idle pose again after standing still for a while", "[idle_pose]")
{
	IdlePoseTimer timer;
	timer.Skip();
	timer.Restart();

	timer.Advance(IdlePoseTimer::DelaySeconds * 0.5f);
	CHECK_FALSE(timer.IsReady());

	timer.Advance(IdlePoseTimer::DelaySeconds * 0.5f);
	CHECK(timer.IsReady());
}
