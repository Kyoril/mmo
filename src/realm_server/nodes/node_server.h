// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/signal.h"
#include "messaging/message_bus.h"
#include "node_id.h"
#include "realm_link/kept_saves.h"
#include "realm_link/link_proof.h"
#include "realm_link/link_server.h"
#include "realm_link/node_report.h"
#include "services/operations/operations_service.h"
#include "services/placement/shard_service.h"

#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace mmo
{
	/// The side of the hub: world nodes log in here. It passes the orders of the services on to them, tells what they
	/// report, and introduces nodes and workers to each other.
	///
	/// Main thread only.
	class NodeServer final : public IShardNodeLink, public IRealmNodes, public NonCopyable
	{
	public:
		/// What others want to know about a node.
		struct Description
		{
			NodeId id = 0;
			String name;

			/// Whether clients connect to it themselves.
			bool isDirect = false;
		};

		/// @param port Where the nodes log in. Has to outlive this object.
		/// @param now Gets the current time.
		/// @param maxNodes How many nodes may be logged in at once.
		/// @param generate Creates the secrets of nodes and workers.
		/// @param firstLink The first number of a link between a node and a worker.
		explicit NodeServer(MessageBus& bus, LinkPort& port, CredentialsLookup lookup, std::function<GameTime()> now, size_t maxNodes, NonceGenerator generate = &game::GenerateNonce,
			MemberNumbers numbers = {}, uint64 firstLink = 1);

		~NodeServer() override;

	public:
		/// Fired when a node has logged in, not after an interruption. It takes orders, and the workers know it.
		signal<void(const LinkMember& node)> loggedIn;

		/// Fired instead of loggedIn when a node of the last hub goes on here.
		signal<void(const LinkMember& node)> returned;

		/// Fired when a node that returned has told everything.
		signal<void(NodeId node)> reported;

		/// Fired for every instance on a node that returned, dungeons included.
		signal<void(NodeId node, const InstanceId& id, MapId map)> instanceReturned;

		/// Fired when a node that returned has a character for a worker, but their link does not go on: nobody confirms what the node saves for it.
		/// Not before Open.
		/// @param link The link that ends. The node reports it.
		signal<void(NodeId node, WorkerId worker, uint64 link, const KeptStay& stay)> characterLeft;

		/// Fired when a node that returned keeps something of a character. Not before Open.
		signal<void(NodeId node, const KeptStay& kept)> keptReturned;

		/// Fired when a node told what it hosts and how many players it carries.
		signal<void(NodeId node, const std::vector<MapId>& maps, uint32 capacity)> hostingChanged;

		/// Fired with the number of instances on a node, dungeons included.
		signal<void(NodeId node, uint32 instances)> instanceCountChanged;

		/// Fired when an instance exists on a node, whether it was ordered or not.
		signal<void(const InstanceId& id)> shardOpened;

		/// Fired when an instance is gone.
		signal<void(const InstanceId& id)> shardClosed;

		/// Fired when a node could not carry out RequestShard.
		signal<void(const InstanceId& id)> shardFailed;

		/// Fired when a node and a worker got a new link. The numbers of links only rise.
		signal<void(NodeId node, WorkerId worker, uint64 link)> linked;

		/// Fired when a node has given up its link to a worker, for whatever reason, and says what it keeps.
		signal<void(NodeId node, const WorkerLinkReport& report)> linkReported;

		/// Fired when what a node kept of a character is written.
		signal<void(NodeId node, const KeptStay& kept)> keptWritten;

		/// Fired once when a node is given up.
		signal<void(NodeId node)> lost;

	public:
		/// Whether nodes can log in. If not, there was no secure randomness.
		[[nodiscard]] bool IsUsable() const { return m_server.IsUsable(); }

		/// Introduces a worker to all nodes.
		/// @param address,port Where the nodes reach it. An empty address stands for the place where they reach the hub.
		void AddWorker(WorkerId worker, const String& address, uint16 port);

		/// Introduces a worker of the last hub. Which nodes it knows follows with WorkerNodes.
		void AddReturnedWorker(WorkerId worker, const String& address, uint16 port);

		/// Tells no node and no worker that somebody is gone until Open, because they may still come back.
		void Gather() { m_isGathering = true; }

		/// Everybody who is here has reported. The nodes and workers hear who is left.
		/// @param awaited Nodes that may still come back.
		void Open(const std::vector<NodeId>& awaited);

		/// A node of the last hub does not come back.
		void OnMissing(NodeId node);

		/// Tells all nodes that a worker is gone.
		void RemoveWorker(WorkerId worker);

		/// Gets a node, if it is logged in.
		[[nodiscard]] std::optional<Description> Find(NodeId node) const;

		/// Gets the node with this name, if it is logged in.
		[[nodiscard]] std::optional<NodeId> FindByName(const String& name) const;

		/// Finds a node by the id it is registered with in the database.
		[[nodiscard]] std::optional<NodeId> FindRegistered(uint64 id) const;

		/// Gives a node up at once. It has to log in again.
		void Remove(NodeId node);

		[[nodiscard]] size_t GetCount() const { return m_server.GetCount(); }

		/// Tells a node to end for good.
		void StopNode(NodeId node);

		/// Has a node have written what it keeps of a character.
		/// @param session The session number to write with.
		void WriteKept(NodeId node, const KeptStay& kept, uint64 session);

		/// Tells a node that nobody needs what it keeps of a character.
		void ForgetKept(NodeId node, const KeptStay& kept);

		/// Checks the links. To be called several times a second.
		void Update() { m_server.Update(); }

		/// Closes everything, without any signal.
		/// @param saysGoodbye Whether the nodes are told that it is for good.
		void Stop(const bool saysGoodbye = true) { m_server.Stop(saysGoodbye); }

	public:
		/// @copydoc IShardNodeLink::RequestShard
		void RequestShard(NodeId node, InstanceId id, MapId mapId) override;

		/// @copydoc IShardNodeLink::CloseShard
		void CloseShard(NodeId node, InstanceId id) override;

		/// @copydoc IShardNodeLink::EndShard
		void EndShard(NodeId node, InstanceId id) override;

		/// @copydoc IShardNodeLink::ResumeShard
		void ResumeShard(NodeId node, InstanceId id) override;

		/// @copydoc IShardNodeLink::ForceCloseShard
		void ForceCloseShard(NodeId node, InstanceId id) override;

		/// @copydoc IRealmNodes::SendTimeOfDay
		void SendTimeOfDay(GameTime timeOfDay, uint32 transitionMs) override;

		/// @copydoc IRealmNodes::SwitchSubsystem
		void SwitchSubsystem(game::Subsystem subsystem, bool isEnabled) override;

		/// @copydoc IRealmNodes::SendTimeOfDayTo
		void SendTimeOfDayTo(NodeId node, GameTime timeOfDay) override;

		/// @copydoc IRealmNodes::SwitchSubsystemOf
		void SwitchSubsystemOf(NodeId node, game::Subsystem subsystem, bool isEnabled) override;

		/// @copydoc IRealmNodes::StopAll
		void StopAll() override;

	private:
		template<class Predicate>
		[[nodiscard]] std::optional<NodeId> FindIf(Predicate isWanted) const;

		struct WorkerPlace
		{
			String address;
			uint16 port = 0;
		};

		/// The link of a node and a worker.
		struct Pair
		{
			uint64 link = 0;
			game::NodeKey secret{};
		};

		/// A node of the last hub, until everything it told is dealt with.
		struct Returned
		{
			NodeReport report;

			/// Links it has given up since the report.
			std::set<uint64> lostLinks;
		};

		void OnJoined(const LinkMember& node);
		void OnReturned(const LinkMember& node);
		[[nodiscard]] PacketParseResult OnReport(NodeId node, auth::IncomingPacket& packet);
		void OnWorkerNodes(WorkerId worker, const std::vector<std::pair<NodeId, uint64>>& nodes);

		/// Whether a node has told everything it has to.
		[[nodiscard]] bool IsReady(NodeId node) const;

		/// Goes on with the link of a node and a worker if both know it, and gives them a new one otherwise. Both have to have reported.
		void LinkAgain(const LinkMember& node, WorkerId worker);

		/// Passes on whom a node that returned has for workers it has no link to any more.
		void ReportCharacters(NodeId node);
		void ReportKept(NodeId node);
		void OnLost(NodeId node);
		[[nodiscard]] PacketParseResult OnReceived(NodeId node, auth::IncomingPacket& packet);
		[[nodiscard]] PacketParseResult OnMaps(NodeId node, auth::IncomingPacket& packet);
		[[nodiscard]] PacketParseResult OnInstance(NodeId node, auth::IncomingPacket& packet);

		/// Gives a node and a worker a new link, and tells the worker.
		void Link(const LinkMember& node, WorkerId worker);

		/// One of the two has given a link up.
		void OnLinkLost(NodeId node, WorkerId worker, uint64 link);

		/// Tells a node all workers it has a link to.
		void SendWorkers(NodeId node);

		void SendReset(NodeId node, const InstanceId& id, bool isForced);
		void SendEnd(NodeId node, const InstanceId& id, bool hasEnded);

		/// Sends a node a packet. Whoever orders something from a node that is gone hears of it by the signal lost.
		template<class F>
		void SendTo(const NodeId node, F generator)
		{
			if (LinkSession* const session = m_server.Find(node))
			{
				session->SendPacket(std::move(generator));
			}
		}

	private:
		MessageBus& m_bus;
		NonceGenerator m_generate;
		LinkServer m_server;
		std::map<WorkerId, WorkerPlace> m_workers;
		std::map<std::pair<NodeId, WorkerId>, Pair> m_pairs;
		uint64 m_nextLink;
		std::map<NodeId, std::set<InstanceId>> m_instances;
		bool m_isGathering = false;
		std::map<NodeId, Returned> m_returned;

		/// Workers of the last hub that have not told their links.
		std::set<WorkerId> m_silentWorkers;

		/// The links workers of the last hub have told, by worker and node, as long as the node has not reported.
		std::map<WorkerId, std::map<NodeId, uint64>> m_workerLinks;
	};
}
