// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "closing_fixture.h"

#include <random>

using namespace mmo;

namespace
{
	constexpr NodeId NodeC = 3;
	constexpr uint64 Party = 7;

	/// Two shards of one map and one group.
	struct GatheringFixture : ClosingFixture
	{
		explicit GatheringFixture(const uint32 softLimit = 10) : ClosingFixture(softLimit) { OpenTwoShards(); }

		void Reconcile(const uint64 leader, const std::vector<uint64>& members) { service->ReconcileGroup(Party, leader, members); }
	};

	struct SmallGatheringFixture : GatheringFixture
	{
		SmallGatheringFixture() : GatheringFixture(2) {}
	};

	/// Three nodes, two maps, 40 characters in groups, and whatever may happen to them.
	class RandomRealm final
	{
	public:
		explicit RandomRealm(const uint32 seed)
			: m_random(seed)
		{
			ShardLimits limits;
			limits.maxShardsPerMap = 3;
			limits.softLimit = 5;
			limits.hardLimit = 8;
			limits.autoMerge = seed % 2 == 0;
			limits.emptyShardTimeout = Minute;
			limits.mergeAfter = Minute;
			m_service = std::make_unique<ShardService>(limits, m_link, m_link, [](uint64, uint64) { return SocialRelation::None; }, [this]() { return m_now; });
			for (const NodeId node : { NodeA, NodeB, NodeC })
			{
				m_service->OnNodeChanged(node, { Alestia, Crypt }, Capacity);
			}
			for (uint64 group = 1; group <= Groups; ++group)
			{
				Regroup(group);
			}
		}

		/// Does something at random.
		/// @returns What it was.
		String Step()
		{
			const uint64 guid = Pick(Characters) + 1;
			String step = Do(Pick(22), guid);
			ServeLink();
			return step + " " + std::to_string(guid);
		}

		/// Lets the service work until it has nothing to do at this moment.
		void Settle()
		{
			// A place that is only held somewhere else is no order yet, but may lead to one the next time.
			size_t before = CountOrders();
			for (uint32 quiet = 0; quiet < 3; ++quiet)
			{
				m_service->Update();
				ServeLink();
				if (const size_t orders = CountOrders(); orders != before)
				{
					before = orders;
					quiet = 0;
				}
			}
		}

		/// Looks at every group once more, whatever the service believes about them.
		/// @returns The number of moves that were ordered or cancelled then.
		size_t ReconcileAll()
		{
			const size_t before = CountOrders();
			for (const auto& [group, members] : m_groups)
			{
				if (!members.empty())
				{
					m_service->ReconcileGroup(group, members.front(), members);
				}
			}
			return CountOrders() - before;
		}

		[[nodiscard]] size_t CountMoves() const { return m_link.moves.size(); }

	private:
		static constexpr uint32 Capacity = 14;
		static constexpr uint32 Characters = 40;
		static constexpr uint64 Groups = 10;

		[[nodiscard]] uint32 Pick(const uint32 count) { return std::uniform_int_distribution<uint32>(0, count - 1)(m_random); }
		[[nodiscard]] InstanceId GetShard(const uint64 guid) const { return m_service->GetDirectory().GetShardOf(guid); }
		[[nodiscard]] size_t CountOrders() const { return m_link.moves.size() + m_link.cancelled.size(); }

		[[nodiscard]] InstanceId PickShard()
		{
			const std::vector<ShardInfo> shards = m_service->GetDirectory().List();
			return shards.empty() ? InstanceId() : shards[Pick(static_cast<uint32>(shards.size()))].id;
		}

		[[nodiscard]] PlacementRequest MakeRequest(const uint64 guid)
		{
			PlacementRequest request;
			request.characterGuid = guid;
			request.mapId = Pick(3) == 0 ? Crypt : Alestia;
			for (const auto& [group, members] : m_groups)
			{
				if (std::ranges::find(members, guid) != members.end())
				{
					request.groupLeader = members.front();
					request.groupMembers = members;
				}
			}
			return request;
		}

		/// The first member is the leader.
		void Regroup(const uint64 group)
		{
			std::vector<uint64> members;
			for (uint32 i = 0; i < 5; ++i)
			{
				const uint64 guid = Pick(Characters) + 1;
				const bool isTaken = std::ranges::any_of(m_groups, [group, guid](const auto& entry) { return entry.first != group && std::ranges::find(entry.second, guid) != entry.second.end(); });
				if (!isTaken && std::ranges::find(members, guid) == members.end())
				{
					members.push_back(guid);
				}
			}

			m_groups[group] = members;
			if (members.size() < 2)
			{
				m_groups[group].clear();
				m_service->ForgetGroup(group);
				return;
			}
			m_service->ReconcileGroup(group, members.front(), members);
		}

		void Arrive(const uint64 guid)
		{
			if (GetShard(guid).is_nil())
			{
				return;
			}

			// As the group service and GroupPlacement do for somebody who comes back.
			m_service->OnEntered(guid);
			for (const auto& [group, members] : m_groups)
			{
				if (std::ranges::find(members, guid) != members.end())
				{
					m_service->ReconcileGroup(group, members.front(), members);
				}
			}
		}

		void Go(const uint64 guid)
		{
			m_service->PlaceInGame(MakeRequest(guid), [](const std::optional<Placement>&) {});
			ServeLink();
			Arrive(guid);
		}

		/// The nodes do what they are told.
		void ServeLink()
		{
			while (m_opened < m_link.requested.size() || m_closed < m_link.closed.size())
			{
				if (m_opened < m_link.requested.size())
				{
					const InstanceId id = m_link.requested[m_opened++].id;
					Pick(10) == 0 ? m_service->OnShardFailed(id) : m_service->OnShardOpened(id);
				}
				else
				{
					m_service->OnShardClosed(m_link.closed[m_closed++]);
				}
			}
		}

		String Do(const uint32 step, const uint64 guid)
		{
			switch (step)
			{
			case 0: case 1: case 2: case 3: case 4:
				Go(guid);
				return "goes";
			case 5:
				m_service->PlaceInGame(MakeRequest(guid), [](const std::optional<Placement>&) {});
				return "is on the way";
			case 6:
				Arrive(guid);
				return "arrives";
			case 7: case 8:
				m_service->OnLeft(guid, Pick(2) == 0);
				return "leaves";
			case 9:
				m_service->HoldInGame(MakeRequest(guid), [](bool) {});
				return "holds";
			case 10:
				m_service->DropHeld(guid);
				return "drops";
			case 11: case 12:
				Regroup(Pick(Groups) + 1);
				return "regroup";
			case 13:
				static_cast<void>(m_service->CloseShard(PickShard(), Minute));
				return "close";
			case 14:
				static_cast<void>(m_service->Drain(PickShard()));
				return "drain";
			case 15:
				static_cast<void>(m_service->OrderMove(guid, PickShard()));
				return "is ordered";
			case 16:
				Pick(2) == 0 ? m_service->OnMoveFailed(guid, m_link.GetAttempt(guid)) : m_service->OnMoveGivenUp(guid, m_link.GetAttempt(guid));
				return "fails to move";
			case 17: case 18:
				if (m_service->IsMoving(guid) && m_service->PlaceInto(guid, m_service->GetDirectory().GetReservation(guid), LocaleIndex::enUS))
				{
					Arrive(guid);
				}
				return "is moved";
			case 19:
			{
				const NodeId node = Pick(3) + 1;
				if (Pick(3) != 0)
				{
					Pick(2) == 0 ? static_cast<void>(m_service->RetireNode(node, Minute)) : static_cast<void>(m_service->CancelRetiring(node));
					return "retire";
				}
				m_service->OnNodeLost(node);
				m_service->OnNodeChanged(node, { Alestia, Crypt }, Capacity);
				return "node lost";
			}
			case 20:
				m_service->PlaceAtLogin(MakeRequest(guid), [](const LoginResult&) {});
				return "logs in";
			default:
				m_now += Pick(4) == 0 ? 11 * Minute : Pick(90) * Second;
				return "time passes";
			}
		}

	private:
		std::mt19937 m_random;
		GameTime m_now = 1000 * Minute;
		RecordingShardLink m_link;
		std::unique_ptr<ShardService> m_service;
		std::map<uint64, std::vector<uint64>> m_groups;
		size_t m_opened = 0;
		size_t m_closed = 0;
	};
}

TEST_CASE("Nothing is left to do for any group", "[group_gathering]")
{
	size_t moves = 0;
	for (uint32 seed = 1; seed <= 60; ++seed)
	{
		RandomRealm realm(seed);
		String history;
		for (uint32 i = 0; i < 300; ++i)
		{
			history = history.substr(history.size() > 400 ? history.size() - 400 : 0) + ", " + realm.Step();
			realm.Settle();
			const size_t left = realm.ReconcileAll();
			if (left != 0)
			{
				INFO("seed " << seed << ", step " << i << ": " << history);
				REQUIRE(left == 0);
			}
		}
		moves += realm.CountMoves();
	}

	// Otherwise the runs would say nothing.
	CHECK(moves > 600);
}

TEST_CASE_METHOD(SmallGatheringFixture, "A free place on another shard of a full node lets the group in", "[group_gathering]")
{
	// Four places on the node of the first shard. Two of them are taken by a dungeon.
	service->OnNodeChanged(NodeA, { Alestia, Crypt }, 4);
	Put({ 1, 20 }, a);
	Put({ 2 }, b);
	for (const uint64 guid : { 30, 31 })
	{
		REQUIRE(service->PlaceInDungeon(guid, Crypt, InstanceId::from_string("a0f63e46-9c4b-42d1-b1df-8bbf37e7e50c").value(), NodeA) == NodeA);
	}
	Reconcile(1, { 1, 2 });
	REQUIRE(link.moves.empty());

	service->OnLeft(30, false);
	REQUIRE(link.moves.size() == 1);
	CHECK(link.moves[0].guid == 2);
	CHECK(link.moves[0].target == a);
}

TEST_CASE_METHOD(SmallGatheringFixture, "A free place in the full shard of the group lets the next one in", "[group_gathering]")
{
	Put({ 1, 20, 21, 22 }, a);
	Put({ 2, 3 }, b);
	Reconcile(1, { 1, 2, 3 });
	REQUIRE(link.moves.empty());

	service->OnLeft(20, false);
	REQUIRE(link.moves.size() == 1);
	CHECK(link.moves[0].guid == 2);
	service->OnLeft(21, false);
	REQUIRE(link.moves.size() == 2);
	CHECK(link.moves[1].guid == 3);
}

TEST_CASE_METHOD(SmallGatheringFixture, "A node that takes more players lets the group in", "[group_gathering]")
{
	service->OnNodeChanged(NodeA, { Alestia, Crypt }, 2);
	Put({ 1, 20 }, a);
	Put({ 2 }, b);
	Reconcile(1, { 1, 2 });
	REQUIRE(link.moves.empty());

	service->OnNodeChanged(NodeA, { Alestia, Crypt }, 3);
	REQUIRE(link.moves.size() == 1);
	CHECK(link.moves[0].guid == 2);
}

TEST_CASE_METHOD(GatheringFixture, "Nobody is sent on to a shard that drains", "[group_gathering]")
{
	Put({ 1 }, a);
	Put({ 2 }, b);
	Reconcile(1, { 1, 2 });
	Wait(Second);
	REQUIRE(link.moves.size() == 1);

	REQUIRE(service->Drain(a));
	CHECK(link.cancelled == std::vector<uint64>{ 2 });
}

TEST_CASE_METHOD(GatheringFixture, "Whoever is still on the way into the world is sent after the arrival", "[group_gathering]")
{
	Put({ 1 }, a);
	REQUIRE(service->PlaceInto(2, b, LocaleIndex::enUS));
	Reconcile(1, { 1, 2 });
	REQUIRE(link.moves.empty());

	service->OnEntered(2);
	service->OnLeft(99, false);
	CHECK(link.moves.size() == 1);
}

TEST_CASE_METHOD(GatheringFixture, "A pause that is over is noticed", "[group_gathering]")
{
	Put({ 1 }, a);
	Put({ 2 }, b);

	// Three changes in a row.
	Put({ 2 }, a);
	Put({ 2 }, b);
	Put({ 2 }, a);
	Put({ 2 }, b);
	Reconcile(1, { 1, 2 });
	CHECK(link.moves.empty());

	Wait(ShardDirectory::ShardChangeWindow - Second);
	CHECK(link.moves.empty());
	Wait(Second);
	REQUIRE(link.moves.size() == 1);
	CHECK(link.moves[0].target == a);
}

TEST_CASE_METHOD(SmallGatheringFixture, "The group comes before the queue", "[group_gathering]")
{
	Put({ 1, 20, 21, 22 }, a);
	Put({ 2, 30, 31, 32 }, b);
	Login(40);
	REQUIRE(std::holds_alternative<Queued>(logins.at(40)));
	Reconcile(1, { 1, 2 });

	service->OnLeft(20, false);
	CHECK(Held(2) == a);
	CHECK(ready.empty());

	// The place the member leaves is for the queue.
	Arrive(2);
	CHECK(ready == std::vector<uint64>{ 40 });
	CHECK(Held(40) == b);
}

TEST_CASE_METHOD(GatheringFixture, "A leader who changes the map takes the target with it", "[group_gathering]")
{
	Put({ 1, 4 }, a);
	Put({ 2, 3 }, b);
	Reconcile(1, { 1, 2, 3, 4 });
	REQUIRE(link.moves.size() == 2);

	// The rest gathers where most of them are, on a tie at the smaller id.
	link.moves.clear();
	PlacementRequest request = Request(1);
	request.mapId = Crypt;
	service->PlaceInGame(request, [](const std::optional<Placement>&) {});
	CHECK(link.cancelled == std::vector<uint64>{ 2, 3 });
	REQUIRE(link.moves.size() == 1);
	CHECK(link.moves[0].guid == 4);
	CHECK(link.moves[0].target == b);
}

TEST_CASE_METHOD(GatheringFixture, "A group whose leader is offline or in a dungeon still gathers, and nobody is sent twice", "[group_gathering]")
{
	Put({ 2, 3 }, a);
	Put({ 4 }, b);
	const bool isInDungeon = GENERATE(false, true);
	if (isInDungeon)
	{
		REQUIRE(service->PlaceInDungeon(1, Crypt, InstanceId::from_string("a0f63e46-9c4b-42d1-b1df-8bbf37e7e50c").value(), NodeA));
	}
	Reconcile(1, { 1, 2, 3, 4 });
	REQUIRE(link.moves.size() == 1);
	CHECK(link.moves[0].guid == 4);
	CHECK(link.moves[0].target == a);

	Put({ 50 }, b);
	Wait(5 * Second);
	CHECK(link.moves.size() == 1);
	CHECK(link.cancelled.empty());
}
