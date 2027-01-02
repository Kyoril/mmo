// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "base/spare_time_budget.h"

using namespace mmo;

// Finishing streamed content took 4 ms of every frame. A laptop needed 14 ms for the rest, so it dropped below 60 fps
// for seconds at every border of a terrain page.
TEST_CASE("Work that can wait gets the time a frame has left", "[spare_time_budget]")
{
	SpareTimeBudget budget;
	const auto run = [&budget](const double seconds, const double otherMs, const bool isWorkLeft)
	{
		for (double t = 0.0; t < seconds; t += 0.016)
		{
			const double work = isWorkLeft ? budget.GetMilliseconds(4.0) : 0.0;
			budget.EndFrame(0.016, otherMs + work, work, isWorkLeft);
		}
	};

	SECTION("All of it on a fast machine")
	{
		run(2.0, 5.0, true);
		CHECK(budget.GetMilliseconds(4.0) == Approx(4.0));
	}

	SECTION("What is left on a slower one")
	{
		run(2.0, 12.0, true);
		CHECK(budget.GetMilliseconds(4.0) == Approx(3.0).margin(0.1));
	}

	SECTION("A little in any case")
	{
		run(2.0, 30.0, true);
		CHECK(budget.GetMilliseconds(4.0) == Approx(SpareTimeBudget::MinMilliseconds));
		CHECK(budget.GetMilliseconds(1.0) == Approx(1.0));
	}

	SECTION("All of it after waiting for long, until it is done")
	{
		run(SpareTimeBudget::MaxWaitSeconds + 1.0, 30.0, true);
		CHECK(budget.GetMilliseconds(4.0) == Approx(4.0));

		run(0.1, 30.0, false);
		CHECK(budget.GetMilliseconds(4.0) == Approx(SpareTimeBudget::MinMilliseconds));
	}
}
