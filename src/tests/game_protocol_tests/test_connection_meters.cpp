// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game_protocol/connection_meters.h"

using namespace mmo;
using namespace mmo::game;

namespace
{
	using Milliseconds = std::chrono::milliseconds;

	constexpr Milliseconds interval { 2000 };
	const LatencyMeter::TimePoint start { std::chrono::hours(1) };
}

TEST_CASE("The latency is the average of the last answers", "[latency]")
{
	LatencyMeter meter;
	auto now = start;
	uint32 sequence = 0;
	CHECK_FALSE(meter.GetLatency(now));

	// The first one drops out of the average.
	for (const int latency : { 900, 10, 20, 30, 40, 50 })
	{
		REQUIRE(meter.IsPingDue(now, interval));
		meter.OnPing(++sequence, now);
		meter.OnPong(sequence, now + Milliseconds(latency));
		CHECK_FALSE(meter.IsPingDue(now + Milliseconds(1999), interval));
		now += interval;
	}
	CHECK(*meter.GetLatency(now) == Approx(30.0f));

	meter.Reset();
	CHECK_FALSE(meter.GetLatency(now));
	CHECK(meter.IsPingDue(now, interval));
}

TEST_CASE("A server that does not answer shows a growing latency", "[latency]")
{
	LatencyMeter meter;
	meter.OnPing(1, start);
	meter.OnPong(1, start + Milliseconds(20));
	meter.OnPing(2, start + interval);
	CHECK(*meter.GetLatency(start + interval + Milliseconds(900)) == Approx(20.0f));
	CHECK(*meter.GetLatency(start + interval + Milliseconds(3000)) == Approx(3000.0f));

	// One ping at a time, until it is given up. The server still owes an answer then.
	CHECK_FALSE(meter.IsPingDue(start + interval + Milliseconds(9999), interval));
	const auto later = start + interval + LatencyMeter::GiveUpTime;
	REQUIRE(meter.IsPingDue(later, interval));
	meter.OnPing(3, later);
	CHECK(*meter.GetLatency(later + Milliseconds(500)) == Approx(10500.0f));

	// Only the answer to the last ping counts.
	meter.OnPong(2, later + Milliseconds(10));
	CHECK(*meter.GetLatency(later + Milliseconds(500)) == Approx(10500.0f));
	meter.OnPong(3, later + Milliseconds(40));
	CHECK(*meter.GetLatency(later + Milliseconds(500)) == Approx(30.0f));
}

TEST_CASE("A client that stood still does not blame the server", "[latency]")
{
	LatencyMeter meter;
	meter.OnPing(1, start);
	meter.OnPong(1, start + Milliseconds(20));
	meter.OnPing(2, start + interval);
	const auto awake = start + interval + Milliseconds(5000);
	meter.OnStall(awake);
	CHECK(*meter.GetLatency(awake) == Approx(20.0f));
	meter.OnPong(2, awake + Milliseconds(1));
	CHECK(*meter.GetLatency(awake + Milliseconds(5000)) == Approx(20.0f));
	CHECK(meter.IsPingDue(awake, interval));
}

TEST_CASE("Traffic is averaged over the last seconds", "[latency]")
{
	TrafficMeter meter;
	TrafficCounter counter;
	counter.received = 1000000;
	meter.Update(counter, start);
	CHECK(meter.GetReceivedPerSecond() == 0.0f);

	// A burst, then a steady stream. After the window only the stream is left.
	counter.received += 50000;
	for (int second = 1; second <= 5; ++second)
	{
		counter.received += 200;
		counter.sent += 100;
		meter.Update(counter, start + std::chrono::seconds(second));
	}
	CHECK(meter.GetReceivedPerSecond() == Approx(10200.0f));
	CHECK(meter.GetSentPerSecond() == Approx(100.0f));

	counter.received += 200;
	counter.sent += 100;
	meter.Update(counter, start + std::chrono::seconds(6));
	CHECK(meter.GetReceivedPerSecond() == Approx(200.0f));

	// Calls in between change nothing.
	counter.received += 99999;
	meter.Update(counter, start + Milliseconds(6500));
	CHECK(meter.GetReceivedPerSecond() == Approx(200.0f));
}
