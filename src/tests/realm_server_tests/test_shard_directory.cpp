// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/shard_directory.h"

#include <algorithm>

using namespace mmo;

namespace
{
	constexpr MapId Alestia = 0;
	constexpr MapId Crypt = 1;
	constexpr MapId Korash = 5;
	constexpr NodeId NodeA = 1;
	constexpr NodeId NodeB = 2;
	constexpr LocaleIndex German = LocaleIndex::deDE;
	constexpr LocaleIndex English = LocaleIndex::enUS;
	constexpr GameTime Minute = constants::OneMinute;

	SocialRelation Strangers(uint64, uint64)
	{
		return SocialRelation::None;
	}

	const ShardView* FindView(const AssignmentInput& input, const InstanceId& id)
	{
		const auto it = std::find_if(input.shards.begin(), input.shards.end(), [&](const ShardView& shard) { return shard.id == id; });
		return it != input.shards.end() ? &*it : nullptr;
	}

	const NodeView* FindView(const AssignmentInput& input, const NodeId id)
	{
		const auto it = std::find_if(input.nodes.begin(), input.nodes.end(), [&](const NodeView& node) { return node.id == id; });
		return it != input.nodes.end() ? &*it : nullptr;
	}

	/// Two nodes with one open shard of Alestia each.
	struct DirectoryFixture
	{
		ShardDirectory directory;
		ShardLimits limits;
		InstanceId a;
		InstanceId b;

		DirectoryFixture()
		{
			limits.maxShardsPerMap = 3;
			directory.SetNode(NodeA, { Alestia, Korash }, 400);
			directory.SetNode(NodeB, { Alestia }, 400);
			a = directory.AddShard(Alestia, NodeA, 0);
			b = directory.AddShard(Alestia, NodeB, 0);
			directory.MarkOpen(a);
			directory.MarkOpen(b);
		}

		uint32 Players(const InstanceId& id) const
		{
			return directory.Find(id)->players;
		}

		AssignmentInput InputFor(const uint64 character, const RelationLookup& relation = Strangers) const
		{
			return directory.BuildInput(character, Alestia, German, limits, relation);
		}
	};
}

TEST_CASE_METHOD(DirectoryFixture, "A place counts from the assignment on", "[shard_directory]")
{
	directory.Enter(1, a, German, 0);
	CHECK(Players(a) == 1);
	CHECK(directory.GetShardOf(1) == a);

	directory.Enter(1, b, German, 0);
	CHECK(Players(a) == 0);
	CHECK(Players(b) == 1);

	directory.Leave(1, 0);
	CHECK(Players(b) == 0);
	CHECK(directory.GetShardOf(1).is_nil());
}

TEST_CASE_METHOD(DirectoryFixture, "A reservation takes a place and is used up by entering", "[shard_directory]")
{
	directory.Enter(1, a, German, 0);
	directory.Reserve(1, b);
	CHECK(directory.GetReservation(1) == b);
	CHECK(Players(a) == 1);
	CHECK(Players(b) == 1);

	directory.Enter(1, b, German, 0);
	CHECK(directory.GetReservation(1).is_nil());
	CHECK(Players(a) == 0);
	CHECK(Players(b) == 1);

	directory.Reserve(2, a);
	directory.ClearReservation(2);
	CHECK(Players(a) == 0);
}

TEST_CASE_METHOD(DirectoryFixture, "The player's own place does not count against them", "[shard_directory]")
{
	directory.Enter(1, a, German, 0);
	directory.Reserve(1, b);
	directory.Enter(2, a, German, 0);

	const AssignmentInput input = InputFor(1);
	CHECK(FindView(input, a)->players == 1);
	CHECK(FindView(input, b)->players == 0);
	CHECK(FindView(input, NodeA)->players == 1);
	CHECK(FindView(input, NodeB)->players == 0);
}

TEST_CASE_METHOD(DirectoryFixture, "The last shard is remembered until it is gone", "[shard_directory]")
{
	directory.Enter(1, a, German, 0);
	directory.ConfirmArrival(1, 0);
	directory.Leave(1, 0);
	CHECK(directory.GetLastShard(1, Alestia) == a);
	CHECK(directory.GetLastShard(1, Korash).is_nil());
	CHECK(InputFor(1).lastShard == a);

	// A dungeon in between changes nothing.
	directory.EnterDungeon(1, NodeB, Crypt, GenerateInstanceId(), 0);
	CHECK(directory.GetLastShard(1, Alestia) == a);

	directory.RemoveShard(a);
	CHECK(directory.GetLastShard(1, Alestia).is_nil());
}

TEST_CASE_METHOD(DirectoryFixture, "Losing a node loses its shards and everybody on it", "[shard_directory]")
{
	directory.Enter(1, a, German, 0);
	directory.Enter(2, b, German, 0);
	directory.EnterDungeon(3, NodeA, Crypt, GenerateInstanceId(), 0);
	directory.Reserve(4, a);

	CHECK(directory.RemoveNode(NodeA) == std::vector<InstanceId>{ a });
	CHECK_FALSE(directory.Find(a).has_value());
	CHECK(directory.GetShardOf(1).is_nil());
	CHECK(directory.GetReservation(4).is_nil());
	CHECK(directory.GetShardOf(2) == b);

	const AssignmentInput input = InputFor(9);
	CHECK(FindView(input, NodeA) == nullptr);
	CHECK(FindView(input, NodeB)->players == 1);
}

TEST_CASE_METHOD(DirectoryFixture, "Dungeon players load the node but no shard", "[shard_directory]")
{
	directory.EnterDungeon(1, NodeA, Crypt, GenerateInstanceId(), 0);
	CHECK(Players(a) == 0);
	CHECK(FindView(InputFor(9), NodeA)->players == 1);
}

TEST_CASE_METHOD(DirectoryFixture, "A dungeon instance is listed with its players until the node closes it", "[shard_directory]")
{
	const InstanceId dungeon = GenerateInstanceId();
	directory.EnterDungeon(1, NodeA, Crypt, dungeon, 0);
	directory.EnterDungeon(2, NodeA, Crypt, dungeon, 0);
	directory.Enter(3, a, German, 0);
	directory.MarkOpen(dungeon);

	const ClusterInfo cluster = directory.Describe();
	REQUIRE(cluster.dungeons.size() == 1);
	CHECK(cluster.dungeons[0].id == dungeon);
	CHECK(cluster.dungeons[0].mapId == Crypt);
	CHECK(cluster.dungeons[0].node == NodeA);
	CHECK(cluster.dungeons[0].players == 2);
	CHECK(cluster.nodes[0].players == 3);
	CHECK(cluster.nodes[0].dungeonPlayers == std::vector<uint64>{ 1, 2 });

	directory.Leave(1, 0);
	directory.Leave(2, 0);
	REQUIRE(directory.Describe().dungeons.size() == 1);
	CHECK(directory.Describe().dungeons[0].players == 0);

	directory.RemoveDungeon(dungeon);
	CHECK(directory.Describe().dungeons.empty());
}

TEST_CASE_METHOD(DirectoryFixture, "A dungeon instance that was never created is forgotten with its last player", "[shard_directory]")
{
	const InstanceId dungeon = GenerateInstanceId();
	directory.EnterDungeon(1, NodeA, Crypt, dungeon, 0);
	directory.EnterDungeon(2, NodeA, Crypt, dungeon, 0);
	directory.Leave(1, 0);
	CHECK(directory.Describe().dungeons.size() == 1);
	directory.Enter(2, b, German, 0);
	CHECK(directory.Describe().dungeons.empty());

	directory.EnterDungeon(1, NodeA, Crypt, dungeon, 0);
	directory.MarkOpen(dungeon);
	directory.RemoveNode(NodeA);
	CHECK(directory.Describe().dungeons.empty());
}

TEST_CASE_METHOD(DirectoryFixture, "A dungeon instance follows its group to another node", "[shard_directory]")
{
	const InstanceId dungeon = GenerateInstanceId();
	directory.EnterDungeon(1, NodeA, Crypt, dungeon, 0);
	directory.EnterDungeon(2, NodeA, Crypt, dungeon, 0);
	directory.Leave(1, 0);
	directory.EnterDungeon(1, NodeB, Crypt, dungeon, 0);
	directory.MarkOpen(dungeon);
	REQUIRE(directory.Describe().dungeons.size() == 1);
	CHECK(directory.Describe().dungeons[0].node == NodeB);

	directory.RemoveNode(NodeB);
	CHECK(directory.Describe().dungeons.empty());
}

TEST_CASE_METHOD(DirectoryFixture, "A dungeon instance that runs already stays when its last player leaves", "[shard_directory]")
{
	const InstanceId dungeon = GenerateInstanceId();
	directory.EnterDungeon(1, NodeA, Crypt, dungeon, 0);
	directory.Leave(1, 0);
	directory.MarkOpen(dungeon);

	directory.EnterDungeon(1, NodeA, Crypt, dungeon, 0, true);
	directory.Leave(1, 0);
	REQUIRE(directory.Describe().dungeons.size() == 1);
	CHECK(directory.Describe().dungeons[0].mapId == Crypt);
}

TEST_CASE_METHOD(DirectoryFixture, "A held place counts once for the node and once for each shard", "[shard_directory]")
{
	const InstanceId second = directory.AddShard(Alestia, NodeA, 0);
	directory.Enter(1, a, German, 0);
	directory.Reserve(1, second);
	directory.Enter(2, a, English, 0);
	directory.Reserve(2, b);
	directory.Reserve(3, a);

	const ClusterInfo cluster = directory.Describe();
	REQUIRE(cluster.nodes.size() == 2);
	CHECK(cluster.nodes[0].players == 3);
	CHECK(cluster.nodes[0].shards == 2);
	CHECK(cluster.nodes[1].players == 1);
	REQUIRE(cluster.shards.size() == 3);
	for (const ShardInfo& shard : cluster.shards)
	{
		const std::optional<ShardInfo> single = directory.Find(shard.id);
		CHECK(shard.players == (shard.id == a ? 3 : 1));
		CHECK(shard.players == single->players);
		CHECK(shard.languages == single->languages);
	}
}

TEST_CASE_METHOD(DirectoryFixture, "A node at its capacity makes its shards full", "[shard_directory]")
{
	directory.SetNode(NodeA, { Alestia }, 2);
	directory.EnterDungeon(1, NodeA, Crypt, GenerateInstanceId(), 0);
	CHECK_FALSE(FindView(InputFor(9), a)->nodeFull);
	directory.EnterDungeon(2, NodeA, Crypt, GenerateInstanceId(), 0);
	CHECK(FindView(InputFor(9), a)->nodeFull);
	CHECK_FALSE(FindView(InputFor(9), b)->nodeFull);
}

TEST_CASE_METHOD(DirectoryFixture, "The pool shows what each node hosts", "[shard_directory]")
{
	directory.SetInstanceCount(NodeB, 4);
	const auto nodes = directory.BuildNodes(Korash, 0);
	REQUIRE(nodes.size() == 2);
	CHECK(nodes[0].id == NodeA);
	CHECK(nodes[0].hostsMap);
	CHECK_FALSE(nodes[0].hasShardOfMap);
	CHECK(nodes[0].capacity == 400);
	CHECK(nodes[0].instances == 1);
	CHECK_FALSE(nodes[1].hostsMap);
	CHECK(nodes[1].instances == 4);
	CHECK(directory.BuildNodes(Alestia, 0)[0].hasShardOfMap);
}

TEST_CASE_METHOD(DirectoryFixture, "Friends, guild mates and languages count per shard", "[shard_directory]")
{
	directory.Enter(1, a, German, 0);
	directory.Enter(2, a, English, 0);
	directory.Enter(3, b, German, 0);
	directory.Enter(4, b, German, 0);
	const auto relation = [](const uint64 character, const uint64 other)
	{
		CHECK(character == 9);
		return other == 1 ? SocialRelation::Friend : other == 3 ? SocialRelation::GuildMate : SocialRelation::None;
	};

	const AssignmentInput input = InputFor(9, relation);
	CHECK(FindView(input, a)->friends == 1);
	CHECK(FindView(input, a)->guildMates == 0);
	CHECK(FindView(input, a)->sameLanguage == 1);
	CHECK(FindView(input, b)->friends == 0);
	CHECK(FindView(input, b)->guildMates == 1);
	CHECK(FindView(input, b)->sameLanguage == 2);
	CHECK(directory.Find(a)->languages == std::map<LocaleIndex, uint32>{ { German, 1 }, { English, 1 } });
}

TEST_CASE_METHOD(DirectoryFixture, "Three shard changes within half an hour pause the group rule", "[shard_directory]")
{
	const auto arrive = [this](const InstanceId shard, const GameTime time)
	{
		directory.Enter(1, shard, German, time);
		directory.ConfirmArrival(1, time);
	};

	arrive(a, 0);
	arrive(b, Minute);								// 1
	arrive(b, 2 * Minute);							// the same shard again
	directory.Leave(1, 3 * Minute);
	arrive(a, 10 * Minute);							// 2
	CHECK_FALSE(directory.IsGroupRulePaused(1, Alestia, 10 * Minute));

	directory.EnterDungeon(1, NodeA, Crypt, GenerateInstanceId(), 15 * Minute);
	directory.Enter(1, b, German, 20 * Minute);		// never got there
	CHECK_FALSE(directory.IsGroupRulePaused(1, Alestia, 20 * Minute));
	arrive(b, 20 * Minute);							// 3
	CHECK(directory.IsGroupRulePaused(1, Alestia, 20 * Minute));
	CHECK_FALSE(directory.IsGroupRulePaused(1, Korash, 20 * Minute));
	CHECK_FALSE(directory.IsGroupRulePaused(2, Alestia, 20 * Minute));

	CHECK(directory.IsGroupRulePaused(1, Alestia, 31 * Minute - 1));
	CHECK_FALSE(directory.IsGroupRulePaused(1, Alestia, 31 * Minute));
}

TEST_CASE_METHOD(DirectoryFixture, "An additional empty shard closes after the timeout", "[shard_directory]")
{
	directory.Enter(1, a, German, 0);
	directory.Enter(2, b, German, 0);
	directory.Leave(2, Minute);

	CHECK(directory.CollectClosable(11 * Minute - 1, limits).empty());
	CHECK(directory.CollectClosable(11 * Minute, limits) == std::vector<InstanceId>{ b });

	directory.Reserve(3, b);
	CHECK(directory.CollectClosable(11 * Minute, limits).empty());
}

TEST_CASE_METHOD(DirectoryFixture, "A draining shard closes as soon as it is empty", "[shard_directory]")
{
	directory.Enter(2, b, German, 0);
	CHECK(directory.SetDraining(b));
	CHECK(directory.CollectClosable(0, limits).empty());
	directory.Leave(2, 0);
	CHECK(directory.CollectClosable(0, limits) == std::vector<InstanceId>{ b });
	CHECK_FALSE(directory.SetDraining(InstanceId{}));
}

TEST_CASE_METHOD(DirectoryFixture, "The last shard of a map never closes", "[shard_directory]")
{
	// Both are empty for hours: one of them stays.
	CHECK(directory.CollectClosable(500 * Minute, limits).size() == 1);

	directory.RemoveShard(b);
	CHECK(directory.CollectClosable(500 * Minute, limits).empty());
	directory.SetDraining(a);
	CHECK(directory.CollectClosable(500 * Minute, limits).empty());
}

TEST_CASE_METHOD(DirectoryFixture, "A shard that is not confirmed yet does not close", "[shard_directory]")
{
	const InstanceId c = directory.AddShard(Alestia, NodeA, 0);
	directory.Enter(1, a, German, 0);
	directory.Enter(2, b, German, 0);
	CHECK(directory.Find(c)->state == ShardState::Creating);
	CHECK(directory.CollectClosable(500 * Minute, limits).empty());
}

TEST_CASE_METHOD(DirectoryFixture, "A shard is found by the start of its id if only one matches", "[shard_directory]")
{
	const std::string idA = a.to_string();
	const std::string idB = b.to_string();
	size_t common = 0;
	while (idA[common] == idB[common])
	{
		++common;
	}

	CHECK(directory.FindByPrefix(idA) == a);
	CHECK(directory.FindByPrefix(idB.substr(0, common + 1)) == b);
	CHECK(directory.FindByPrefix(idA.substr(0, common)).is_nil());
	CHECK(directory.FindByPrefix("").is_nil());
	CHECK(directory.FindByPrefix("no such id").is_nil());

	std::string upper = idA;
	std::transform(upper.begin(), upper.end(), upper.begin(), [](const unsigned char c) { return static_cast<char>(std::toupper(c)); });
	CHECK(directory.FindByPrefix(upper) == a);
}
