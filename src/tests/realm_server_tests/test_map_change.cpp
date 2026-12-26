// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// A character that leaves its world node without a place elsewhere is out of the game. And a place that is held for
// somebody who does not come keeps others out.

#include "catch.hpp"
#include "linked_bus_fixture.h"

#include "realm_server/services/placement/placement_messages.h"
#include "realm_server/services/placement/shard_directory.h"
#include "realm_server/sessions/map_change.h"

#include <functional>
#include <optional>
#include <vector>

using namespace mmo;

namespace
{
	using Notice = game::world_notice::Type;

	constexpr uint64 Character = 5;
	constexpr uint64 Session = 51;
	constexpr MapId Alestia = 0;
	constexpr MapId Crypt = 1;

	struct ChangeFixture : LinkedBusFixture
	{
		std::optional<MapChange> change{ std::in_place, first.bus };

		/// What placement was asked and told.
		std::vector<HoldPlace> asked;
		std::vector<std::function<void(PlaceHeld)>> open;
		std::vector<DropHeldPlace> dropped;

		/// What the character was told: the number of the question, and the refusal if there was one.
		std::vector<std::pair<uint32, std::optional<Notice>>> told;

		ChangeFixture()
		{
			const Endpoint placement = Endpoint::Service(ServiceId::Placement);
			hub.bus.Answer<HoldPlace>(placement, [this](Endpoint, const HoldPlace& request, const std::function<void(PlaceHeld)>& answer)
			{
				asked.push_back(request);
				open.push_back(answer);
			});
			hub.bus.Handle<DropHeldPlace>(placement, [this](Endpoint, const DropHeldPlace& message) { dropped.push_back(message); });
		}

		static MapChange::Question To(const uint32 number, const MapId map, const InstanceId& followed = {})
		{
			MapChange::Question question;
			question.number = number;
			question.map = map;
			question.position = Vector3(1.0f, 2.0f, 3.0f);
			question.facing = 1.5f;
			question.landsSafely = true;
			question.locale = 3;
			question.isGameMaster = true;
			question.followed = followed;
			return question;
		}

		void Ask(const MapChange::Question& question)
		{
			change->Ask(Character, Session, question, [this](const MapChange::Question& answered, const std::optional<Notice> refusal)
			{
				told.emplace_back(answered.number, refusal);
				CHECK(answered.position == Vector3(1.0f, 2.0f, 3.0f));
				CHECK(answered.facing == 1.5f);
				CHECK(answered.landsSafely);
			});
			DeliverAll();
		}

		void Answer(const size_t index, const bool isHeld)
		{
			REQUIRE(index < open.size());
			open[index]({ isHeld });
			DeliverAll();
		}
	};

	using Told = std::vector<std::pair<uint32, std::optional<Notice>>>;
}

TEST_CASE_METHOD(ChangeFixture, "A character goes when placement holds a place", "[map_change]")
{
	Ask(To(1, Crypt));
	REQUIRE(asked.size() == 1);
	CHECK(asked[0].character == Character);
	CHECK(asked[0].session == Session);
	CHECK(asked[0].map == Crypt);
	CHECK(asked[0].locale == 3);
	CHECK(asked[0].isGameMaster == 1);
	CHECK(asked[0].wanted.is_nil());
	CHECK(told.empty());

	Answer(0, true);
	CHECK(told == Told{ { 1, std::nullopt } });
	CHECK(dropped.empty());

	// On the way the place is no longer ours to give back.
	CHECK_FALSE(change->Finish(Crypt));
	change->Cancel();
	DeliverAll();
	CHECK(dropped.empty());
}

TEST_CASE_METHOD(ChangeFixture, "Without a place the character hears why it stays", "[map_change]")
{
	SECTION("the services are away")
	{
		firstToHub.isConnected = false;
		Ask(To(1, Crypt));
		CHECK(asked.empty());
		CHECK(told == Told{ { 1, Notice::ServicesUnavailable } });
	}
	SECTION("the services are lost before they answer")
	{
		Ask(To(1, Crypt));
		first.bus.RemoveHubRoute();
		DeliverAll();
		CHECK(told == Told{ { 1, Notice::ServicesUnavailable } });
	}
	SECTION("there is no place")
	{
		Ask(To(1, Crypt));
		Answer(0, false);
		CHECK(told == Told{ { 1, Notice::NoPlace } });
		CHECK(dropped.empty());
	}
	SECTION("there is no place, and the services are away when the answer is there")
	{
		Ask(To(1, Crypt));
		firstToHub.isConnected = false;
		Answer(0, false);
		CHECK(told == Told{ { 1, Notice::NoPlace } });
	}
	SECTION("the answer does not come in time")
	{
		Ask(To(1, Crypt));
		first.now += PlacementLimit - 1;
		first.bus.Update();
		CHECK(told.empty());
		first.now += 1;
		first.bus.Update();
		DeliverAll();
		CHECK(told == Told{ { 1, Notice::NoPlace } });
		CHECK(dropped.size() == 1);

		Answer(0, true);
		CHECK(told.size() == 1);
	}
}

TEST_CASE_METHOD(ChangeFixture, "Who does not go gives the place back", "[map_change]")
{
	Ask(To(1, Crypt));
	const bool isAnswered = GENERATE(true, false);
	if (isAnswered)
	{
		Answer(0, true);
	}
	const size_t before = told.size();

	SECTION("cancelled")
	{
		change->Cancel();
		DeliverAll();
		REQUIRE(dropped.size() == 1);
		CHECK(dropped[0].character == Character);
		CHECK(dropped[0].session == Session);

		change->Cancel();
		DeliverAll();
		CHECK(dropped.size() == 1);
	}
	SECTION("asked anew")
	{
		Ask(To(2, Alestia));
		CHECK(dropped.size() == 1);
		REQUIRE(asked.size() == 2);
		Answer(1, true);
		CHECK(told.back() == Told::value_type{ 2, std::nullopt });
		CHECK(told.size() == before + 1);
	}
	SECTION("gone")
	{
		change.reset();
	}

	if (!isAnswered)
	{
		const size_t now = told.size();
		Answer(0, true);
		CHECK(told.size() == now);
	}
}

TEST_CASE_METHOD(ChangeFixture, "An override names the instance", "[map_change]")
{
	const InstanceId wanted = GenerateInstanceId();
	const InstanceId followed = GenerateInstanceId();
	change->SetOverride({ Crypt, wanted });

	SECTION("for its map, before the followed player")
	{
		Ask(To(1, Crypt, followed));
		CHECK(asked[0].wanted == wanted);
		Answer(0, true);
		CHECK(change->Finish(Crypt) == wanted);
		CHECK_FALSE(change->Finish(Crypt));
	}
	SECTION("a refusal forgets it")
	{
		Ask(To(1, Crypt));
		Answer(0, false);
		Ask(To(2, Crypt, followed));
		CHECK(asked[1].wanted == followed);
		Answer(1, true);
		CHECK_FALSE(change->Finish(Crypt));
	}
	SECTION("the refusal of another map does not")
	{
		Ask(To(1, Alestia, followed));
		CHECK(asked[0].wanted == followed);
		Answer(0, false);
		Ask(To(2, Crypt));
		CHECK(asked[1].wanted == wanted);
	}
	SECTION("it goes with the character that leaves")
	{
		change->Cancel();
		Ask(To(1, Crypt));
		CHECK(asked[0].wanted.is_nil());
	}
	SECTION("another map uses it up")
	{
		CHECK_FALSE(change->Finish(Alestia));
		CHECK_FALSE(change->Finish(Crypt));
	}
}
