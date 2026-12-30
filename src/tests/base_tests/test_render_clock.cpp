// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "base/render_clock.h"

using namespace mmo;

TEST_CASE("The render clock only moves by hand while it is fixed", "[render_clock]")
{
	const auto before = std::chrono::steady_clock::now();
	CHECK(RenderClock::Now() >= before);
	RenderClock::Advance(1000.0f);
	CHECK(RenderClock::Now() < before + std::chrono::seconds(900));

	RenderClock::Fix();
	const auto start = RenderClock::Now();
	CHECK(RenderClock::Now() == start);
	RenderClock::Advance(0.5f);
	RenderClock::Advance(0.25f);
	CHECK(RenderClock::GetFixedSeconds() == Approx(0.75f));
	CHECK(std::chrono::duration<float>(RenderClock::Now() - start).count() == Approx(0.75f));

	// Fixing again starts over, so every picture sees the same times.
	RenderClock::Fix();
	CHECK(RenderClock::GetFixedSeconds() == 0.0f);

	RenderClock::Release();
	CHECK_FALSE(RenderClock::IsFixed());
	CHECK(RenderClock::Now() >= before);
}
