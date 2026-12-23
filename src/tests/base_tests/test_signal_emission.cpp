// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "base/signal.h"

using namespace mmo;

TEST_CASE("Emitting a signal without connections returns the collector's default", "[signal]")
{
	mmo::signal<bool(int), any_or<bool, true>> onByDefault;
	mmo::signal<bool(int), any_or<bool, false>> offByDefault;
	CHECK(onByDefault(1));
	CHECK_FALSE(offByDefault(1));
}

TEST_CASE("A signal calls connections made after an empty emission, until they disconnect", "[signal]")
{
	mmo::signal<bool(int), any_or<bool, true>> changed;
	CHECK(changed(1));

	int received = 0;
	{
		scoped_connection connection{ changed.connect([&received](const int value) { received = value; return false; }) };
		CHECK_FALSE(changed(7));
		CHECK(received == 7);
	}

	CHECK(changed(9));
	CHECK(received == 7);
}
