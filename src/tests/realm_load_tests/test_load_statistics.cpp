// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_load/load_statistics.h"

using namespace mmo;

namespace
{
	LoadReport GoodReport()
	{
		LoadReport report;
		report.clients = 1000;
		report.fewestInWorld = 990;
		report.lostClients = 10;
		report.withoutGroup = 10;
		report.duration = 60000;
		report.scheduleDelay.Add(100);
		return report;
	}
}

TEST_CASE("Percentiles of 1 to 100", "[load_statistics]")
{
	LatencyStatistics latency;
	CHECK(latency.GetPercentile(99.0) == 0);
	CHECK(latency.GetMaximum() == 0);

	for (GameTime i = 100; i >= 1; --i)
	{
		latency.Add(i);
	}
	CHECK(latency.GetCount() == 100);
	CHECK(latency.GetPercentile(50.0) == 50);
	CHECK(latency.GetPercentile(99.0) == 99);
	CHECK(latency.GetMaximum() == 100);

	latency.Add(500);
	CHECK(latency.GetMaximum() == 500);
}

TEST_CASE("A run counts only if realm and tool kept up", "[load_statistics]")
{
	LoadReport report = GoodReport();
	String reason;
	CHECK(IsValid(report, reason));
	CHECK(reason.empty());

	SECTION("clients got lost")
	{
		report.fewestInWorld = 989;
	}
	SECTION("different clients were dropped one after the other and came back")
	{
		report.lostClients = 11;
	}
	SECTION("groups are missing")
	{
		report.withoutGroup = 11;
	}
	SECTION("nothing was measured")
	{
		report.duration = 0;
	}
	SECTION("the realm could not save")
	{
		report.failedSaves = 1;
	}
	SECTION("whispers got lost")
	{
		report.lostWhispers = 1;
	}
	SECTION("saves got lost")
	{
		report.lostSaves = 1;
	}
	SECTION("the tool was too slow")
	{
		for (int i = 0; i < 10; ++i)
		{
			report.scheduleDelay.Add(101);
		}
	}
	SECTION("nobody played")
	{
		report.clients = 0;
	}

	CHECK_FALSE(IsValid(report, reason));
	CHECK_FALSE(reason.empty());
	CHECK(ToJson(report).find("\"valid\": false") != String::npos);
}

TEST_CASE("A run against a hub counts only if every request was answered", "[load_statistics]")
{
	LoadReport report = GoodReport();
	report.requests[static_cast<size_t>(HubRequest::Place)].Add(7);
	String reason;

	// The answers have to come within 50 ms, so the tool has to be faster than usual.
	report.maxScheduleDelay = 50;
	CHECK_FALSE(IsValid(report, reason));
	report.maxScheduleDelay = 100;
	CHECK(IsValid(report, reason));
	CHECK(ToJson(report).find("\"place\": { \"count\": 1, \"p50\": 7") != String::npos);

	report.unansweredRequests = 1;
	CHECK_FALSE(IsValid(report, reason));
	CHECK(reason == "1 requests were not answered");
}
