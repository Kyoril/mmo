// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// Which shard of a persistent map a player goes to, and which world node a new shard runs on.
// The rules in order: group, last shard, friends/guild/language/fill level, new shard, overflow.

#include "catch.hpp"

#include "realm_server/services/placement/shard_assignment.h"

using namespace mmo;

namespace
{
	const InstanceId A = uuids::uuid::from_string("00000000-0000-0000-0000-00000000000a").value();
	const InstanceId B = uuids::uuid::from_string("00000000-0000-0000-0000-00000000000b").value();
	const InstanceId C = uuids::uuid::from_string("00000000-0000-0000-0000-00000000000c").value();

	ShardView Shard(const InstanceId& id, const uint32 players, const ShardState state = ShardState::Open)
	{
		ShardView shard;
		shard.id = id;
		shard.state = state;
		shard.players = players;
		return shard;
	}

	NodeView Node(const NodeId id, const uint32 players, const uint32 capacity = 400)
	{
		NodeView node;
		node.id = id;
		node.players = players;
		node.capacity = capacity;
		node.hostsMap = true;
		return node;
	}

	AssignmentInput Input(std::vector<ShardView> shards, std::vector<NodeView> nodes = { Node(1, 0) })
	{
		AssignmentInput input;
		input.shards = std::move(shards);
		input.nodes = std::move(nodes);
		input.limits.maxShardsPerMap = 3;
		return input;
	}

	/// Expects both plans to join the shard by the rule.
	void CheckJoins(const AssignmentInput& input, const InstanceId& shard, const AssignmentRule rule)
	{
		const InGamePlan inGame = PlanInGame(input);
		REQUIRE(std::holds_alternative<JoinShard>(inGame));
		CHECK(std::get<JoinShard>(inGame).id == shard);
		CHECK(std::get<JoinShard>(inGame).rule == rule);

		const LoginPlan login = PlanLogin(input);
		REQUIRE(std::holds_alternative<JoinShard>(login));
		CHECK(std::get<JoinShard>(login).id == shard);
		CHECK(std::get<JoinShard>(login).rule == rule);
	}

	/// Expects both plans to open a new shard on the node.
	void CheckOpens(const AssignmentInput& input, const NodeId node)
	{
		const InGamePlan inGame = PlanInGame(input);
		REQUIRE(std::holds_alternative<OpenShard>(inGame));
		CHECK(std::get<OpenShard>(inGame).node == node);

		const LoginPlan login = PlanLogin(input);
		REQUIRE(std::holds_alternative<OpenShard>(login));
		CHECK(std::get<OpenShard>(login).node == node);
	}
}

TEST_CASE("The first shard of a map opens even on a full node", "[shard_assignment]")
{
	CheckOpens(Input({}, { Node(1, 400) }), 1);
}

TEST_CASE("Without a node for the map there is no place", "[shard_assignment]")
{
	NodeView other = Node(1, 0);
	other.hostsMap = false;
	const AssignmentInput input = Input({}, { other });
	CHECK(std::holds_alternative<NoNode>(PlanInGame(input)));
	CHECK(std::holds_alternative<NoNode>(PlanLogin(input)));
}

TEST_CASE("A single allowed shard has no limits", "[shard_assignment]")
{
	ShardView shard = Shard(A, 500);
	shard.nodeFull = true;
	AssignmentInput input = Input({ shard }, { Node(1, 500) });
	input.limits.maxShardsPerMap = 1;
	CheckJoins(input, A, AssignmentRule::Single);
}

TEST_CASE("Group members meet in the group's shard up to the hard limit", "[shard_assignment]")
{
	AssignmentInput input = Input({ Shard(A, 199), Shard(B, 10) });
	input.groupShard = A;
	CheckJoins(input, A, AssignmentRule::Group);

	input.shards[0].players = 200;
	CheckJoins(input, B, AssignmentRule::Score);
}

TEST_CASE("A group stays together in a shard that is closing", "[shard_assignment]")
{
	AssignmentInput input = Input({ Shard(A, 20, ShardState::Draining), Shard(B, 10) });
	input.groupShard = A;
	CheckJoins(input, A, AssignmentRule::Group);
}

TEST_CASE("Players return to their last shard before anything but the group", "[shard_assignment]")
{
	AssignmentInput input = Input({ Shard(A, 199), Shard(B, 10) });
	input.lastShard = A;
	input.shards[1].friends = 5;
	CheckJoins(input, A, AssignmentRule::Return);

	SECTION("the group comes first")
	{
		input.groupShard = B;
		CheckJoins(input, B, AssignmentRule::Group);
	}
	SECTION("a closing shard takes nobody back")
	{
		input.shards[0].state = ShardState::Draining;
		CheckJoins(input, B, AssignmentRule::Score);
	}
	SECTION("a full shard takes nobody back")
	{
		input.shards[0].players = 200;
		CheckJoins(input, B, AssignmentRule::Score);
	}
}

TEST_CASE("Friends weigh more than guild mates", "[shard_assignment]")
{
	AssignmentInput input = Input({ Shard(A, 20), Shard(B, 20) });
	input.shards[0].friends = 1;
	input.shards[1].guildMates = 1;
	CheckJoins(input, A, AssignmentRule::Score);
	std::swap(input.shards[0], input.shards[1]);
	CheckJoins(input, A, AssignmentRule::Score);

	// Two guild mates weigh as much as one friend; the fuller shard decides then.
	input = Input({ Shard(A, 20), Shard(B, 40) });
	input.shards[0].guildMates = 2;
	input.shards[1].friends = 1;
	CheckJoins(input, B, AssignmentRule::Score);
}

TEST_CASE("The share of a language counts, not the number of its speakers", "[shard_assignment]")
{
	AssignmentInput input = Input({ Shard(A, 20), Shard(B, 100) });
	input.shards[0].sameLanguage = 10;
	input.shards[1].sameLanguage = 10;
	CheckJoins(input, A, AssignmentRule::Score);
}

TEST_CASE("Otherwise the fuller shard fills up first", "[shard_assignment]")
{
	CheckJoins(Input({ Shard(A, 40), Shard(B, 90) }), B, AssignmentRule::Score);
}

TEST_CASE("Language is a preference and never opens a shard", "[shard_assignment]")
{
	// Thirty English players, none of them speaking the player's language.
	CheckJoins(Input({ Shard(A, 30) }), A, AssignmentRule::Score);
}

TEST_CASE("A new shard opens when all others reached the soft limit", "[shard_assignment]")
{
	const AssignmentInput input = Input({ Shard(A, 150), Shard(B, 150) });
	CheckOpens(input, 1);
	CHECK(std::get<OpenShard>(PlanInGame(input)).rule == AssignmentRule::NewShard);
}

TEST_CASE("With all shards open the least full one takes the overflow", "[shard_assignment]")
{
	CheckJoins(Input({ Shard(A, 180), Shard(B, 160), Shard(C, 170) }), B, AssignmentRule::Overflow);
}

TEST_CASE("A full world stops logins but nobody who is in the game", "[shard_assignment]")
{
	const AssignmentInput input = Input({ Shard(A, 202), Shard(B, 201), Shard(C, 203) });
	CHECK(std::holds_alternative<WorldFull>(PlanLogin(input)));

	const InGamePlan plan = PlanInGame(input);
	REQUIRE(std::holds_alternative<JoinShard>(plan));
	CHECK(std::get<JoinShard>(plan).id == B);
	CHECK(std::get<JoinShard>(plan).rule == AssignmentRule::Overflow);
}

TEST_CASE("A shard on a full node is full", "[shard_assignment]")
{
	AssignmentInput input = Input({ Shard(A, 10) }, { Node(1, 400) });
	input.shards[0].nodeFull = true;
	CHECK(std::holds_alternative<WorldFull>(PlanLogin(input)));

	const InGamePlan plan = PlanInGame(input);
	REQUIRE(std::holds_alternative<JoinShard>(plan));
	CHECK(std::get<JoinShard>(plan).id == A);
}

TEST_CASE("A shard that is still being created takes players", "[shard_assignment]")
{
	CheckJoins(Input({ Shard(A, 5, ShardState::Creating) }), A, AssignmentRule::Score);
}

TEST_CASE("Closing shards do not count towards the maximum", "[shard_assignment]")
{
	CheckOpens(Input({ Shard(A, 5, ShardState::Draining), Shard(B, 5, ShardState::Draining), Shard(C, 5, ShardState::Draining) }), 1);
}

TEST_CASE("Somebody in the game rather enters a closing shard than none", "[shard_assignment]")
{
	// No node has room for another shard.
	AssignmentInput input = Input({ Shard(A, 5, ShardState::Draining) }, { Node(1, 400) });
	const InGamePlan plan = PlanInGame(input);
	REQUIRE(std::holds_alternative<JoinShard>(plan));
	CHECK(std::get<JoinShard>(plan).id == A);
	CHECK(std::holds_alternative<WorldFull>(PlanLogin(input)));
}

TEST_CASE("The group shard is the leader's, else the one with most members", "[shard_assignment]")
{
	CHECK(FindGroupShard(1, {}).is_nil());
	CHECK(FindGroupShard(1, { { 1, A }, { 2, B }, { 3, B } }) == A);
	CHECK(FindGroupShard(1, { { 2, A }, { 3, B }, { 4, B } }) == B);
	CHECK(FindGroupShard(1, { { 2, B }, { 3, A } }) == A);
}

TEST_CASE("The least loaded node gets the shard", "[shard_placement]")
{
	CHECK(ChooseNode({ Node(1, 50, 100), Node(2, 100, 400) }, 0) == NodeId(2));
}

TEST_CASE("Similarly loaded nodes spread the shards of a map", "[shard_placement]")
{
	NodeView first = Node(1, 100);
	NodeView second = Node(2, 120);
	first.hasShardOfMap = true;
	CHECK(ChooseNode({ first, second }, 0) == NodeId(2));

	// Ten percentage points are still similar, more is not.
	second.players = 140;
	CHECK(ChooseNode({ first, second }, 0) == NodeId(2));
	second.players = 144;
	CHECK(ChooseNode({ first, second }, 0) == NodeId(1));
}

TEST_CASE("Otherwise the node with fewer instances gets the shard", "[shard_placement]")
{
	NodeView first = Node(1, 100);
	NodeView second = Node(2, 120);
	first.instances = 5;
	second.instances = 2;
	CHECK(ChooseNode({ first, second }, 0) == NodeId(2));
}

TEST_CASE("Nodes without room or without the map are skipped", "[shard_placement]")
{
	CHECK_FALSE(ChooseNode({ Node(1, 326) }, 75).has_value());
	CHECK(ChooseNode({ Node(1, 325) }, 75) == NodeId(1));
	CHECK_FALSE(ChooseNode({ Node(1, 450) }, 75).has_value());

	NodeView other = Node(1, 0);
	other.hostsMap = false;
	CHECK_FALSE(ChooseNode({ other }, 0).has_value());
}
