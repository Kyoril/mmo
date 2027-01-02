// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game_client/remote_movement_playback.h"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace mmo;

// ---------------------------------------------------------------------------
// The timing and the way of a remote player without a world around it. What it looks like on
// real ground is in movement_tests/test_remote_sync_playback.cpp.
// ---------------------------------------------------------------------------

namespace
{
	constexpr float kFrame = 1.0f / 60.0f;

	RemoteMovementSpeeds speeds()
	{
		return { 7.0f, 4.5f, 2.5f, 4.0f, 2.0f, 3.14f };
	}

	MovementInfo report(const GameTime timestamp, const Vector3& position, const uint32 flags)
	{
		MovementInfo info;
		info.timestamp = timestamp;
		info.position = position;
		info.movementFlags = flags;
		return info;
	}

	RemoteMovementState step(RemoteMovementPlayback& playback, const float seconds)
	{
		RemoteMovementState state;
		REQUIRE(playback.Sample(seconds, speeds(), state));
		playback.SetShownPosition(state.position);
		return state;
	}

	/// How far a player gets in a second of which nothing but its start is known.
	float guessedDistance(const uint32 flags)
	{
		RemoteMovementPlayback playback;
		playback.Start(report(0, Vector3::Zero, flags));
		RemoteMovementState state;
		for (int i = 0; i < 60; ++i)
		{
			state = step(playback, kFrame);
		}
		CHECK(state.isGuess);
		return state.position.GetLength();
	}
}

TEST_CASE("Remote player without news goes on at the speed of its movement flags", "[remote_movement]")
{
	CHECK(guessedDistance(movement_flags::Forward) == Approx(7.0f).margin(0.05f));
	CHECK(guessedDistance(movement_flags::Forward | movement_flags::StrafeLeft) == Approx(7.0f).margin(0.05f));
	CHECK(guessedDistance(movement_flags::Forward | movement_flags::WalkMode) == Approx(2.5f).margin(0.05f));
	CHECK(guessedDistance(movement_flags::Backward | movement_flags::WalkMode) == Approx(4.5f).margin(0.05f));
	CHECK(guessedDistance(movement_flags::Forward | movement_flags::Swimming) == Approx(4.0f).margin(0.05f));
}

TEST_CASE("Remote player stops when nothing is heard of it for long", "[remote_movement]")
{
	RemoteMovementPlayback playback;
	playback.Start(report(0, Vector3::Zero, movement_flags::Forward));
	RemoteMovementState state;
	for (int i = 0; i < 600; ++i)
	{
		state = step(playback, kFrame);
	}
	CHECK(state.position.x == Approx(7.0f * 1.5f).margin(0.05f));
	CHECK((state.movementFlags & movement_flags::PositionChanging) == 0);
}

TEST_CASE("Remote player standing for long is exactly where it was reported", "[remote_movement]")
{
	RemoteMovementPlayback playback;
	playback.Start(report(0, Vector3(1.0f, 2.0f, 3.0f), 0));
	playback.Add(report(50000, Vector3(4.0f, 2.5f, 3.0f), 0));
	RemoteMovementState state;
	for (int i = 0; i < 180; ++i)
	{
		state = step(playback, kFrame);
	}
	CHECK_FALSE(state.isGuess);
	CHECK((state.position - Vector3(4.0f, 2.5f, 3.0f)).GetLength() < 0.001f);
}

TEST_CASE("Remote player is shown later the more irregularly its packets come in", "[remote_movement]")
{
	const auto delayFor = [](const std::vector<int>& lateness)
		{
			RemoteMovementPlayback playback;
			playback.Start(report(0, Vector3::Zero, 0));
			constexpr int interval = 500;
			constexpr int count = 20;
			constexpr int tick = 10;
			for (int now = 0; now < interval * count; now += tick)
			{
				const int index = now / interval;
				if (now % interval == lateness[index % lateness.size()])
				{
					playback.Add(report(90000 + index * interval, Vector3(index * 3.5f, 0.0f, 0.0f), movement_flags::Forward));
				}
				step(playback, tick / 1000.0f);
			}
			return playback.GetDelay();
		};

	// The same latency for every packet, however long it is, does not need any more delay.
	CHECK(delayFor({ 0 }) == Approx(200.0f));
	CHECK(delayFor({ 400 }) == Approx(200.0f));
	CHECK(delayFor({ 0, 300, 100, 300 }) == Approx(420.0f).margin(1.0f));
}

TEST_CASE("Remote player goes on evenly when the clocks are adjusted", "[remote_movement]")
{
	// The server measures the clock of each client every two minutes. The timestamps of the packets jump then.
	for (const int jump : { -80, 80, -60000, 60000 })
	{
		RemoteMovementPlayback playback;
		playback.Start(report(0, Vector3::Zero, 0));
		float previous = 0.0f;
		float fastest = 0.0f;
		float slowest = 100.0f;
		for (int now = 0; now < 10000; now += 20)
		{
			if (now % 500 == 0)
			{
				const int shift = now >= 5000 ? jump : 0;
				playback.Add(report(200000 + now + shift, Vector3(now * 0.007f, 0.0f, 0.0f), movement_flags::Forward));
			}
			const float x = step(playback, 0.02f).position.x;
			if (now > 2000)
			{
				fastest = std::max(fastest, (x - previous) / 0.02f);
				slowest = std::min(slowest, (x - previous) / 0.02f);
			}
			previous = x;
		}
		INFO("jump " << jump << ", speed " << slowest << " to " << fastest);
		CHECK(fastest < 11.0f);
		CHECK(slowest > 3.0f);
	}
}

TEST_CASE("Remote player that teleports is never shown on the way", "[remote_movement]")
{
	RemoteMovementPlayback playback;
	playback.Start(report(0, Vector3::Zero, 0));
	playback.Add(report(50000, Vector3::Zero, 0));
	step(playback, kFrame);
	playback.Add(report(50100, Vector3(100.0f, 0.0f, 0.0f), 0));
	RemoteMovementState state;
	for (int i = 0; i < 60; ++i)
	{
		state = step(playback, kFrame);
		CHECK((state.position.x < 0.01f || state.position.x > 99.99f));
	}
	CHECK(state.position.x == Approx(100.0f));
}

TEST_CASE("Remote player turns the short way round", "[remote_movement]")
{
	RemoteMovementPlayback playback;
	MovementInfo first = report(50000, Vector3::Zero, 0);
	first.facing = Radian(0.1f);
	playback.Add(first);
	MovementInfo second = report(50100, Vector3::Zero, 0);
	second.facing = Radian(6.2f);
	playback.Add(second);
	RemoteMovementState state;
	for (int i = 0; i < 60; ++i)
	{
		state = step(playback, kFrame);
		CHECK(std::cos(state.facing.GetValueRadians()) > 0.99f);
	}
	CHECK(std::sin(state.facing.GetValueRadians()) == Approx(std::sin(6.2f)).margin(0.001f));
}
