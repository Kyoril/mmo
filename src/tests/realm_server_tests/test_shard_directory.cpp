// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/services/placement/shard_directory.h"

#include <algorithm>
#include <map>
#include <random>
#include <set>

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

	void Strangers(uint64, const RelationVisitor&)
	{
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
	directory.MarkOpen(dungeon);
	directory.Leave(1, 0);
	REQUIRE(directory.Describe().dungeons.size() == 1);
	CHECK(directory.Describe().dungeons[0].mapId == Crypt);
}

TEST_CASE_METHOD(DirectoryFixture, "A dungeon instance is found as soon as somebody is on the way", "[shard_directory]")
{
	const InstanceId dungeon = GenerateInstanceId();
	CHECK_FALSE(directory.LocateDungeon(dungeon));
	directory.EnterDungeon(1, NodeA, Crypt, dungeon, 0);
	directory.EnterDungeon(2, NodeA, Crypt, GenerateInstanceId(), 0);
	directory.Enter(3, a, German, 0);
	REQUIRE(directory.LocateDungeon(dungeon));
	CHECK(directory.LocateDungeon(dungeon)->node == NodeA);
	CHECK(directory.LocateDungeon(dungeon)->mapId == Crypt);
	CHECK(directory.LocateDungeon(dungeon)->state == ShardState::Creating);
	CHECK(directory.GetDungeonOf(1) == dungeon);
	CHECK(directory.GetDungeonOf(3).is_nil());
	CHECK(directory.GetPlayersInDungeon(dungeon) == std::vector<uint64>{ 1 });

	directory.MarkOpen(dungeon);
	CHECK(directory.LocateDungeon(dungeon)->state == ShardState::Open);

	SECTION("until it closes")
	{
		directory.RemoveDungeon(dungeon);
		CHECK_FALSE(directory.LocateDungeon(dungeon));
	}
	SECTION("until its node is lost")
	{
		directory.RemoveNode(NodeA);
		CHECK_FALSE(directory.LocateDungeon(dungeon));
		CHECK(directory.GetDungeonOf(1).is_nil());
	}
}

TEST_CASE_METHOD(DirectoryFixture, "A node may report a dungeon instance after its last player left", "[shard_directory]")
{
	const InstanceId dungeon = GenerateInstanceId();
	directory.EnterDungeon(1, NodeA, Crypt, dungeon, 0);
	directory.Leave(1, 0);
	CHECK_FALSE(directory.LocateDungeon(dungeon));

	SECTION("")
	{
		directory.MarkOpen(dungeon);
		REQUIRE(directory.LocateDungeon(dungeon));
		CHECK(directory.LocateDungeon(dungeon)->node == NodeA);
		CHECK(directory.LocateDungeon(dungeon)->mapId == Crypt);
	}
	SECTION("unless it closed it at once or is lost")
	{
		GENERATE(true, false) ? directory.RemoveDungeon(dungeon) : static_cast<void>(directory.RemoveNode(NodeA));
		directory.MarkOpen(dungeon);
		CHECK_FALSE(directory.LocateDungeon(dungeon));
	}
	SECTION("but not forever")
	{
		directory.EnterDungeon(1, NodeA, Crypt, GenerateInstanceId(), 0);
		directory.Leave(1, ShardDirectory::AbandonedDungeonTime);
		directory.MarkOpen(dungeon);
		CHECK_FALSE(directory.LocateDungeon(dungeon));
	}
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
	const auto relation = [](const uint64 character, const RelationVisitor& visit)
	{
		CHECK(character == 9);
		visit(1, SocialRelation::Friend);
		visit(3, SocialRelation::GuildMate);
		visit(77, SocialRelation::Friend);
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

TEST_CASE_METHOD(DirectoryFixture, "A lookup asks once for the relations of the character, however many strangers there are", "[shard_directory]")
{
	for (uint64 guid = 1000; guid < 2000; ++guid)
	{
		directory.Enter(guid, guid % 2 == 0 ? a : b, German, 0);
	}

	uint32 asked = 0;
	const AssignmentInput input = InputFor(1, [&asked](const uint64 character, const RelationVisitor&)
	{
		CHECK(character == 1);
		++asked;
	});
	CHECK(asked == 1);
	CHECK(FindView(input, a)->sameLanguage == 500);
	CHECK(FindView(input, a)->friends == 0);
}

TEST_CASE_METHOD(DirectoryFixture, "Changes that no longer count are forgotten", "[shard_directory]")
{
	for (const InstanceId& shard : { a, b, a, b })
	{
		directory.Enter(1, shard, German, 0);
		directory.ConfirmArrival(1, 0);
	}
	REQUIRE(directory.IsGroupRulePaused(1, Alestia, Minute));

	directory.ForgetOldChanges(ShardDirectory::ShardChangeWindow - 1);
	CHECK(directory.IsGroupRulePaused(1, Alestia, Minute));
	directory.ForgetOldChanges(ShardDirectory::ShardChangeWindow);
	CHECK_FALSE(directory.IsGroupRulePaused(1, Alestia, Minute));
}

TEST_CASE("Places are counted right whatever happens to them", "[shard_directory]")
{
	// Plays a random life of a realm next to a plain model that counts everything anew each time.
	struct Model
	{
		std::map<uint64, std::pair<InstanceId, NodeId>> places;
		std::map<uint64, InstanceId> reservations;
	};

	std::mt19937 random(20261223);
	const auto roll = [&random](const uint32 count) { return static_cast<uint32>(random() % count); };

	constexpr uint32 Characters = 30;

	// Some nodes are full at times.
	constexpr uint32 Capacity = 8;
	ShardDirectory directory;
	Model model;
	std::map<InstanceId, NodeId> shards;
	std::map<InstanceId, MapId> maps;
	std::map<NodeId, InstanceId> dungeons;
	bool seenFull = false;
	bool seenFree = false;
	const auto getLocale = [](const uint64 guid) { return guid % 3 == 0 ? English : German; };

	// Some of them are friends or in the same guild.
	const auto getRelation = [](const uint64 character, const uint64 other)
	{
		return character == other ? SocialRelation::None : (character + other) % 7 == 0 ? SocialRelation::Friend :
			character % 5 == other % 5 ? SocialRelation::GuildMate : SocialRelation::None;
	};
	const RelationLookup relations = [&getRelation](const uint64 character, const RelationVisitor& visit)
	{
		for (uint64 other = 1; other <= Characters + 5; ++other)
		{
			if (const SocialRelation relation = getRelation(character, other); relation != SocialRelation::None)
			{
				visit(other, relation);
			}
		}
	};
	for (NodeId node = 1; node <= 3; ++node)
	{
		dungeons[node] = GenerateInstanceId();
		directory.SetNode(node, { 0 }, Capacity);
	}

	const auto forgetShard = [&](const InstanceId& id)
	{
		std::erase_if(model.places, [&id](const auto& entry) { return entry.second.first == id; });
		std::erase_if(model.reservations, [&id](const auto& entry) { return entry.second == id; });
		shards.erase(id);
	};

	for (int step = 0; step < 3000; ++step)
	{
		const uint64 character = 1 + roll(Characters);
		const InstanceId shard = shards.empty() ? InstanceId{} : std::next(shards.begin(), roll(static_cast<uint32>(shards.size())))->first;
		switch (const uint32 action = roll(100))
		{
		default:
			if (action < 45 && !shard.is_nil())
			{
				directory.Enter(character, shard, getLocale(character), step);
				model.places[character] = { shard, shards[shard] };
				model.reservations.erase(character);
			}
			else if (action < 65 && !shard.is_nil())
			{
				directory.Reserve(character, shard);
				model.reservations[character] = shard;
			}
			else if (action < 75)
			{
				directory.Leave(character, step);
				model.places.erase(character);
			}
			else if (action < 82)
			{
				directory.ClearReservation(character);
				model.reservations.erase(character);
			}
			else if (action < 90)
			{
				const NodeId node = 1 + roll(3);
				directory.EnterDungeon(character, node, Crypt, dungeons[node], step);
				model.places[character] = { InstanceId{}, node };
				model.reservations.erase(character);
			}
			else if (action < 96 && shards.size() < 6)
			{
				const NodeId node = 1 + roll(3);
				const MapId mapId = roll(2);
				const InstanceId id = directory.AddShard(mapId, node, step);
				shards[id] = node;
				maps[id] = mapId;
			}
			break;

		case 97:
			if (!shard.is_nil())
			{
				directory.RemoveShard(shard);
				forgetShard(shard);
			}
			break;

		case 98:
		{
			const NodeId node = 1 + roll(3);
			for (const InstanceId& id : directory.RemoveNode(node))
			{
				forgetShard(id);
			}
			std::erase_if(model.places, [node](const auto& entry) { return entry.second.second == node; });
			directory.SetNode(node, { 0 }, Capacity);
			break;
		}
		}

		for (const auto& [id, node] : shards)
		{
			std::set<uint64> occupants;
			std::vector<uint64> inside;
			std::vector<uint64> reserved;
			for (const auto& [guid, place] : model.places)
			{
				if (place.first == id)
				{
					occupants.insert(guid);
					inside.push_back(guid);
				}
			}
			for (const auto& [guid, target] : model.reservations)
			{
				if (target == id)
				{
					occupants.insert(guid);
					reserved.push_back(guid);
				}
			}
			REQUIRE(directory.Find(id)->players == occupants.size());
			REQUIRE(directory.GetPlayersIn(id) == inside);
			REQUIRE(directory.GetReservedIn(id) == reserved);

			// The same as somebody sees it who asks for a place there, inside or not.
			// The language may have changed since the last time.
			const uint64 viewer = 1 + roll(Characters);
			const LocaleIndex locale = roll(2) == 0 ? German : English;
			const AssignmentInput input = directory.BuildInput(viewer, maps[id], locale, ShardLimits{}, relations);
			REQUIRE(input.shards.size() == static_cast<size_t>(std::ranges::count_if(shards, [&](const auto& entry) { return maps[entry.first] == maps[id]; })));
			const ShardView* const view = FindView(input, id);
			REQUIRE(view);
			REQUIRE(view->players == occupants.size() - occupants.count(viewer));
			REQUIRE(view->sameLanguage == static_cast<uint32>(std::ranges::count_if(inside, [&](const uint64 guid) { return guid != viewer && getLocale(guid) == locale; })));
			REQUIRE(view->friends == static_cast<uint32>(std::ranges::count_if(occupants, [&](const uint64 guid) { return getRelation(viewer, guid) == SocialRelation::Friend; })));
			REQUIRE(view->guildMates == static_cast<uint32>(std::ranges::count_if(occupants, [&](const uint64 guid) { return getRelation(viewer, guid) == SocialRelation::GuildMate; })));

			std::set<uint64> othersOnNode;
			for (const auto& [guid, place] : model.places)
			{
				if (place.second == node && guid != viewer)
				{
					othersOnNode.insert(guid);
				}
			}
			for (const auto& [guid, target] : model.reservations)
			{
				if (shards[target] == node && guid != viewer)
				{
					othersOnNode.insert(guid);
				}
			}
			REQUIRE(view->nodeFull == (othersOnNode.size() >= Capacity));
			(view->nodeFull ? seenFull : seenFree) = true;

			// The same view on its own.
			const ShardView room = *directory.GetRoom(id, viewer);
			REQUIRE(room.state == view->state);
			REQUIRE(room.players == view->players);
			REQUIRE(room.nodeFull == view->nodeFull);
			for (const NodeView& host : input.nodes)
			{
				const auto isOnNode = [&](const auto& entry) { return entry.second == host.id; };
				REQUIRE(host.instances == static_cast<uint32>(std::ranges::count_if(shards, isOnNode)));
				REQUIRE(host.hasShardOfMap == std::ranges::any_of(shards, [&](const auto& entry) { return isOnNode(entry) && maps[entry.first] == maps[id]; }));
			}
		}

		const std::vector<ShardInfo> list = directory.List();
		const std::vector<ShardInfo> described = directory.Describe().shards;
		REQUIRE(list.size() == shards.size());
		REQUIRE(std::ranges::equal(list, described, [](const ShardInfo& left, const ShardInfo& right)
		{
			return left.id == right.id && left.mapId == right.mapId && left.node == right.node && left.state == right.state && left.players == right.players && left.languages == right.languages;
		}));

		for (const NodeInfo& info : directory.ListNodes())
		{
			std::set<uint64> players;
			std::vector<uint64> inDungeon;
			for (const auto& [guid, place] : model.places)
			{
				if (place.second == info.id)
				{
					players.insert(guid);
					if (place.first.is_nil())
					{
						inDungeon.push_back(guid);
					}
				}
			}
			for (const auto& [guid, target] : model.reservations)
			{
				if (shards[target] == info.id)
				{
					players.insert(guid);
				}
			}
			REQUIRE(info.players == players.size());
			REQUIRE(info.dungeonPlayers == inDungeon);

			// No node reports its dungeon here, so it is listed only while somebody has a place in it.
			const std::vector<DungeonInfo> listed = directory.Describe().dungeons;
			const auto dungeon = std::find_if(listed.begin(), listed.end(), [&](const DungeonInfo& entry) { return entry.id == dungeons[info.id]; });
			REQUIRE((dungeon != listed.end() ? dungeon->players : 0) == inDungeon.size());
			REQUIRE((dungeon != listed.end()) == !inDungeon.empty());
		}
	}
	CHECK(seenFull);
	CHECK(seenFree);
}

TEST_CASE_METHOD(DirectoryFixture, "A shard that is reported again keeps its players", "[shard_directory]")
{
	const InstanceId id = GenerateInstanceId();
	directory.AddReturned(id, Alestia, NodeA, false, 0);
	directory.Enter(1, id, German, 0);
	directory.Enter(2, id, English, 0);
	directory.AddReturned(id, Alestia, NodeA, false, 10);

	const AssignmentInput input = InputFor(3);
	const ShardView* const view = FindView(input, id);
	REQUIRE(view);
	CHECK(view->players == 2);
	CHECK(view->sameLanguage == 1);
	CHECK(FindView(input, NodeA)->instances == 2);
	CHECK(Players(id) == 2);

	directory.Leave(1, 20);
	directory.Leave(2, 20);
	CHECK(Players(id) == 0);
}
