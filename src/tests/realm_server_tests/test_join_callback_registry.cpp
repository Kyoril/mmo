// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/sessions/join_callback_registry.h"

using namespace mmo;

namespace
{
	constexpr uint64 characterGuid = 0x1234;
}

TEST_CASE("A join answer without a pending request is ignored", "[join_callback]")
{
	JoinCallbackRegistry registry;

	CHECK_FALSE(registry.Answer(characterGuid, InstanceId(), JoinAnswer::Joined));
	CHECK_FALSE(registry.Answer(characterGuid, InstanceId(), JoinAnswer::Failed));
}

TEST_CASE("A join answer reaches the pending request once", "[join_callback]")
{
	JoinCallbackRegistry registry;
	int calls = 0;
	bool lastSuccess = false;

	registry.Register(characterGuid, [&](InstanceId, const JoinAnswer answer)
	{
		++calls;
		lastSuccess = answer == JoinAnswer::Joined;
	});

	CHECK(registry.Answer(characterGuid, InstanceId(), JoinAnswer::Joined));
	CHECK(calls == 1);
	CHECK(lastSuccess);

	// A second answer for the same request (the world node answered a duplicate join) finds nothing.
	CHECK_FALSE(registry.Answer(characterGuid, InstanceId(), JoinAnswer::Joined));
	CHECK(calls == 1);
}

TEST_CASE("A repeated join request replaces the stale one", "[join_callback]")
{
	JoinCallbackRegistry registry;
	int staleCalls = 0;
	int currentCalls = 0;

	registry.Register(characterGuid, [&](InstanceId, JoinAnswer) { ++staleCalls; });
	registry.Register(characterGuid, [&](InstanceId, JoinAnswer) { ++currentCalls; });

	CHECK(registry.Answer(characterGuid, InstanceId(), JoinAnswer::Joined));
	CHECK_FALSE(registry.Answer(characterGuid, InstanceId(), JoinAnswer::Joined));

	CHECK(staleCalls == 0);
	CHECK(currentCalls == 1);
}

TEST_CASE("Join requests of different characters do not interfere", "[join_callback]")
{
	JoinCallbackRegistry registry;
	int firstCalls = 0;
	int secondCalls = 0;

	registry.Register(1, [&](InstanceId, JoinAnswer) { ++firstCalls; });
	registry.Register(2, [&](InstanceId, JoinAnswer) { ++secondCalls; });

	CHECK(registry.Answer(2, InstanceId(), JoinAnswer::Failed));
	CHECK(firstCalls == 0);
	CHECK(secondCalls == 1);
	CHECK(registry.Answer(1, InstanceId(), JoinAnswer::Joined));
	CHECK(firstCalls == 1);
}

TEST_CASE("An empty callback is not registered", "[join_callback]")
{
	JoinCallbackRegistry registry;
	registry.Register(characterGuid, nullptr);

	CHECK_FALSE(registry.Answer(characterGuid, InstanceId(), JoinAnswer::Joined));
}

TEST_CASE("FailAll answers every pending join once", "[join_callback]")
{
	// The world node is gone: nobody else will ever answer these requests.
	JoinCallbackRegistry registry;
	int failures = 0;
	const auto countFailure = [&](InstanceId, const JoinAnswer answer)
	{
		if (answer == JoinAnswer::Failed)
		{
			++failures;
		}
	};
	registry.Register(1, countFailure);
	registry.Register(2, countFailure);

	CHECK(registry.FailAll() == 2);
	CHECK(failures == 2);
	CHECK(registry.FailAll() == 0);
	CHECK(failures == 2);
}

TEST_CASE("A callback may register a new join during FailAll", "[join_callback]")
{
	JoinCallbackRegistry registry;
	int retryAnswers = 0;
	registry.Register(characterGuid, [&](InstanceId, JoinAnswer)
	{
		registry.Register(characterGuid, [&](InstanceId, JoinAnswer) { ++retryAnswers; });
	});

	CHECK(registry.FailAll() == 1);
	CHECK(retryAnswers == 0);
	CHECK(registry.Answer(characterGuid, InstanceId(), JoinAnswer::Joined));
	CHECK(retryAnswers == 1);
}

TEST_CASE("A prepared character is answered a second time", "[join_callback]")
{
	JoinCallbackRegistry registry;
	std::vector<JoinAnswer> answers;
	registry.Register(characterGuid, [&](InstanceId, const JoinAnswer answer) { answers.push_back(answer); });
	CHECK(registry.Answer(characterGuid, InstanceId(), JoinAnswer::Prepared));

	SECTION("it arrives")
	{
		CHECK(registry.Answer(characterGuid, InstanceId(), JoinAnswer::Joined));
		CHECK(answers == std::vector<JoinAnswer>{ JoinAnswer::Prepared, JoinAnswer::Joined });
	}

	SECTION("the world node is gone")
	{
		CHECK(registry.FailAll() == 1);
		CHECK(answers == std::vector<JoinAnswer>{ JoinAnswer::Prepared, JoinAnswer::Failed });
	}

	SECTION("the world node gives it back")
	{
		registry.Forget(characterGuid);
		CHECK(registry.FailAll() == 0);
		CHECK(answers == std::vector<JoinAnswer>{ JoinAnswer::Prepared });
	}
}
