// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/services/placement/shard_closing.h"
#include "realm_server/services/placement/shard_directory.h"

#include <algorithm>

using namespace mmo;

namespace
{
	constexpr NodeId NodeA = 1;
	constexpr NodeId NodeB = 2;

	/// Two targets on two nodes, the first one with the smaller id.
	struct PlanFixture
	{
		InstanceId a = GenerateInstanceId();
		InstanceId b = GenerateInstanceId();
		ClosingInput input;
		std::vector<ClosingParty> parties;

		PlanFixture()
		{
			if (b < a)
			{
				std::swap(a, b);
			}
			input.limit = 10;
			input.targets = { { a, NodeA, 5 }, { b, NodeB, 5 } };
		}

		ClosingParty& Add(std::vector<uint64> members)
		{
			ClosingParty party;
			party.members = std::move(members);
			for (const ClosingTarget& target : input.targets)
			{
				ShardView view;
				view.id = target.id;
				party.views.push_back(view);
			}
			parties.push_back(std::move(party));
			return parties.back();
		}
	};
}

TEST_CASE("a player of a closing shard goes to friends, then to the same language", "[shard_closing]")
{
	PlanFixture f;
	f.Add({ 1 }).views[1].friends = 1;
	f.parties[0].views[0].sameLanguage = 5;
	f.Add({ 2 }).views[1].sameLanguage = 3;

	const ClosingPlan plan = PlanClosing(f.input, f.parties);

	CHECK(plan.missingPlaces == 0);
	CHECK(plan.targets.at(1) == f.b);
	CHECK(plan.targets.at(2) == f.b);
}

TEST_CASE("a group in a closing shard stays together", "[shard_closing]")
{
	PlanFixture f;
	f.input.targets[0].players = 8;
	f.Add({ 1, 2, 3 }).views[0].friends = 10;

	ClosingPlan plan = PlanClosing(f.input, f.parties);
	CHECK(plan.targets == std::map<uint64, InstanceId>{ { 1, f.b }, { 2, f.b }, { 3, f.b } });

	// Four places are free, but not in one shard.
	f.input.targets[1].players = 8;
	plan = PlanClosing(f.input, f.parties);
	CHECK(plan.targets.empty());
	CHECK(plan.missingPlaces == 3);
}

TEST_CASE("the rest of a group is preferred to friends as long as there is room", "[shard_closing]")
{
	PlanFixture f;
	ClosingParty& party = f.Add({ 1, 2 });
	party.preferred = f.a;
	party.views[1].friends = 3;

	CHECK(PlanClosing(f.input, f.parties).targets.at(1) == f.a);

	f.input.targets[0].players = 9;
	CHECK(PlanClosing(f.input, f.parties).targets.at(1) == f.b);
	CHECK(PlanClosing(f.input, f.parties).targets.at(2) == f.b);
}

TEST_CASE("big groups get their places before single players", "[shard_closing]")
{
	PlanFixture f;
	f.input.targets[0].players = 10;
	f.input.targets[1].players = 6;
	f.Add({ 1 });
	f.Add({ 2, 3, 4, 5 });

	const ClosingPlan plan = PlanClosing(f.input, f.parties);
	CHECK(plan.targets.size() == 4);
	CHECK_FALSE(plan.targets.contains(1));
	CHECK(plan.missingPlaces == 1);
}

TEST_CASE("nobody is planned above the limit of a shard", "[shard_closing]")
{
	PlanFixture f;
	for (uint64 guid = 1; guid <= 12; ++guid)
	{
		f.Add({ guid }).views[0].friends = 1;
	}

	const ClosingPlan plan = PlanClosing(f.input, f.parties);
	CHECK(plan.targets.size() == 10);
	CHECK(plan.missingPlaces == 2);
	CHECK(std::count_if(plan.targets.begin(), plan.targets.end(), [&f](const auto& entry) { return entry.second == f.a; }) == 5);
}

TEST_CASE("the shards of a node share its room", "[shard_closing]")
{
	PlanFixture f;
	f.input.targets[1].node = NodeA;
	f.input.nodeRoom[NodeA] = 3;
	for (uint64 guid = 1; guid <= 4; ++guid)
	{
		f.Add({ guid }).views[guid % 2].friends = 1;
	}

	const ClosingPlan plan = PlanClosing(f.input, f.parties);
	CHECK(plan.targets.size() == 3);
	CHECK(plan.missingPlaces == 1);
}

TEST_CASE("a shard can be opened again", "[shard_directory]")
{
	ShardDirectory directory;
	directory.SetNode(NodeA, { 0 }, 100);
	const InstanceId shard = directory.AddShard(0, NodeA, 0);
	CHECK_FALSE(directory.Reopen(shard));

	directory.MarkOpen(shard);
	directory.SetDraining(shard);
	CHECK(directory.Reopen(shard));
	CHECK(directory.Locate(shard)->state == ShardState::Open);
}

TEST_CASE("an arrival that does not count changes only the last shard", "[shard_directory]")
{
	ShardDirectory directory;
	directory.SetNode(NodeA, { 0 }, 100);
	const InstanceId shards[] = { directory.AddShard(0, NodeA, 0), directory.AddShard(0, NodeA, 0) };

	for (int i = 0; i < 6; ++i)
	{
		directory.Enter(1, shards[i % 2], LocaleIndex::enUS, 10);
		directory.ConfirmArrival(1, 10, false);
		CHECK(directory.GetLastShard(1, 0) == shards[i % 2]);
	}
	CHECK_FALSE(directory.IsGroupRulePaused(1, 0, 10));
}

TEST_CASE("the directory tells players inside from those with a held place", "[shard_directory]")
{
	ShardDirectory directory;
	directory.SetNode(NodeA, { 0 }, 100);
	const InstanceId shard = directory.AddShard(0, NodeA, 0);
	directory.Enter(1, shard, LocaleIndex::enUS, 0);
	directory.Reserve(2, shard);

	CHECK(directory.GetPlayersIn(shard) == std::vector<uint64>{ 1 });
	CHECK(directory.GetReservedIn(shard) == std::vector<uint64>{ 2 });
}
