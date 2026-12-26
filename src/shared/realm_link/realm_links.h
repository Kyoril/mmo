// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "link_client.h"
#include "link_pair.h"
#include "node_report.h"
#include "worker_id.h"

#include "base/signal.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace mmo
{
	/// The side of a world node: the link to the hub, and one to every worker the hub announces. All of them outlive their
	/// connections, so what is sent arrives, or the other side is given up.
	///
	/// Main thread only. The signals are fired from Update or while a packet of the hub is handled, never while something is sent.
	class RealmLinks final : public NonCopyable
	{
	public:
		/// How long to wait before the next attempt while the node is not logged in.
		static constexpr GameTime LoginInterval = constants::OneSecond * 5;

		/// How long the workers have to confirm what they were sent when there is another hub.
		static constexpr GameTime FarewellLimit = constants::OneSecond * 5;

		using HubHandler = std::function<PacketParseResult(auth::IncomingPacket& packet)>;
		using WorkerHandler = std::function<PacketParseResult(WorkerId worker, auth::IncomingPacket& packet)>;

	public:
		/// @param now Gets the current time.
		explicit RealmLinks(asio::io_service& io, std::function<GameTime()> now);

		~RealmLinks() override;

	public:
		/// Fired when a hub has let the node in, not after an interruption.
		signal<void()> loggedIn;

		/// Fired instead of loggedIn, after hubLost, when another hub has taken this node over. The links to the workers stay as they are. The hub knows
		/// nothing about this node yet, so it has to be told.
		signal<void()> adopted;

		/// Fired once when the hub is given up. The links to the workers stay, and the node goes on trying to reach the hub.
		signal<void()> hubLost;

		/// Fired once after hubLost, when it is certain that the hub has forgotten this node, because it was restarted or said goodbye. The workers
		/// can still be told something, their links end afterwards. The node logs in anew.
		signal<void()> realmReplaced;

		/// Fired when there is a new link to a worker. What is sent arrives as soon as it is connected.
		signal<void(WorkerId worker)> workerLinked;

		/// Fired once when the link to a worker is given up. It is gone already. Not when the realm is replaced. The hub has to hear of it, see
		/// SaveKeeper::OnWorkerLost.
		signal<void(WorkerId worker, uint64 link)> workerLost;

	public:
		/// Sets who takes the packets. Each arrives once, and those of one sender in order. None arrives any more after Leave.
		void SetHandlers(HubHandler hub, WorkerHandler worker);

		/// Connects, and goes on trying until the hub lets the node in.
		/// @param name The name in capital letters.
		/// @param passwordHash SHA1 of "NAME:PASSWORD", both in capital letters.
		/// @param publicAddress,publicPort Where clients reach this node. Empty if the realm forwards their packets.
		void Login(const String& address, uint16 port, const String& name, const SHA1Hash& passwordHash, const String& publicAddress = "", uint16 publicPort = 0);

		/// Whether a hub has let the node in and is not given up.
		[[nodiscard]] bool IsLoggedIn() const { return m_hub.GetSession() != nullptr && !m_onLeft; }

		/// Whether there is a link to a worker, connected or not.
		[[nodiscard]] bool IsLinked(const WorkerId worker) const { return m_workers.contains(worker); }

		/// Gets the links to the workers.
		[[nodiscard]] std::vector<NodeReport::Link> GetWorkerLinks() const;

		/// Whether there is a connection to a worker now. What is sent without one may never arrive.
		[[nodiscard]] bool IsConnected(WorkerId worker) const;

		/// Sends the hub a packet. Dropped if the node is not logged in.
		template<class F>
		void SendToHub(F generator)
		{
			if (LinkSession* const session = m_hub.GetSession())
			{
				session->SendPacket(std::move(generator));
			}
		}

		/// Sends a worker a packet. Dropped if there is no link to it.
		/// @param flush false if more follows at once and Flush is called then.
		template<class F>
		void SendTo(const WorkerId worker, F generator, const bool flush = true)
		{
			if (const auto it = m_workers.find(worker); it != m_workers.end())
			{
				it->second->GetSession().SendPacket(std::move(generator), flush);
			}
		}

		/// Sends every worker the same packet.
		template<class F>
		void SendToWorkers(F generator)
		{
			for (const auto& [worker, pair] : m_workers)
			{
				pair->GetSession().SendPacket(generator);
			}
		}

		/// Sends what was held back by SendTo.
		void Flush(WorkerId worker);

		/// Checks the links. To be called several times a second.
		void Update();

		/// Leaves the realm as soon as everybody has confirmed what was sent, and tells them that it is on purpose. No signal is fired any more.
		/// @param limit How long to wait at most.
		/// @param done Called from Update, once.
		void Leave(GameTime limit, std::function<void()> done);

		/// Closes everything at once, without any signal.
		void Stop();

	private:
		/// A link that is not used any more, but whose last packets have to arrive.
		struct Leaving
		{
			std::unique_ptr<LinkPair> pair;
			GameTime deadline = 0;
		};

		void OnHubReady(uint64 node);
		void OnRealmReplaced();
		[[nodiscard]] PacketParseResult OnHubPacket(auth::IncomingPacket& packet);
		[[nodiscard]] PacketParseResult OnWorkers(auth::IncomingPacket& packet);
		void RemoveWorker(WorkerId worker);

		/// Nothing new is sent to the workers any more.
		void SendWorkersOff(GameTime limit);
		void UpdateLeaving();

	private:
		asio::io_service& m_io;
		std::function<GameTime()> m_now;
		LinkClient m_hub;
		HubHandler m_hubHandler;
		WorkerHandler m_workerHandler;

		String m_address;
		uint16 m_port = 0;

		/// The number the hub gave this node.
		uint64 m_number = 0;
		std::map<WorkerId, std::unique_ptr<LinkPair>> m_workers;
		std::vector<Leaving> m_leaving;

		/// Set while the node leaves the realm.
		std::function<void()> m_onLeft;
		GameTime m_leaveDeadline = 0;
	};
}
