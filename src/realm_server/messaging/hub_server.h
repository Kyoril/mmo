// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "bus_link.h"
#include "message_bus.h"

#include "base/signal.h"
#include "realm_link/link_proof.h"
#include "realm_link/link_server.h"

#include <map>
#include <memory>
#include <utility>

namespace mmo
{
	/// The side of the hub: workers log in here, and the bus reaches them as long as they are not lost.
	///
	/// Main thread only.
	class HubServer final : public NonCopyable
	{
	public:
		/// @param port Where the workers log in. Has to outlive this object.
		/// @param now Gets the current time.
		/// @param generate Creates the secrets of the workers.
		explicit HubServer(MessageBus& bus, LinkPort& port, CredentialsLookup lookup, std::function<GameTime()> now, NonceGenerator generate = &game::GenerateNonce, MemberNumbers numbers = {});

		~HubServer() override;

	public:
		/// Fired when a worker process has logged in for the first time, not after an interruption. Its public address is
		/// where nodes and other workers reach it.
		signal<void(const LinkMember& worker)> workerJoined;

		/// Fired instead of workerJoined when a worker of the last hub goes on here with its number.
		signal<void(const LinkMember& worker)> workerAdopted;

		/// Fired once when a worker is given up, after its route was removed from the bus.
		signal<void(WorkerId worker)> workerLost;

	public:
		/// Whether workers can log in. If not, there was no secure randomness.
		[[nodiscard]] bool IsUsable() const { return m_server.IsUsable(); }

		/// Gets how many workers there are.
		[[nodiscard]] size_t GetCount() const { return m_server.GetCount(); }

		/// Whether a worker has logged in and is not given up. It may be away for a moment.
		[[nodiscard]] bool Has(const WorkerId worker) const { return m_routes.contains(worker); }

		/// Whether a worker is connected right now. If not, it is either away for a moment or lost.
		[[nodiscard]] bool IsConnected(const WorkerId worker) const { return m_server.IsConnected(worker); }

		/// The services answer from now on. Before that no worker hears of the others: who is missing in the list is gone for them.
		void Open();

		/// Gives a worker up at once.
		void Remove(const WorkerId worker) { m_server.GiveUp(worker, "it was removed"); }

		/// Checks the connections. To be called several times a second.
		void Update() { m_server.Update(); }

		/// Closes everything, without any signal.
		/// @param saysGoodbye Whether the workers are told that it is for good.
		void Stop(bool saysGoodbye = true);

	private:
		/// The bus reaches a worker from now on.
		/// @returns The worker with the address where others reach it.
		LinkMember AddRoute(const LinkMember& member);
		[[nodiscard]] PacketParseResult OnReceived(WorkerId worker, auth::IncomingPacket& packet);

		void OnReady(WorkerId worker);

		/// Tells every worker who the others are.
		void SendPeers();

		/// Gets the secret of two workers, or nullptr if there is no secure randomness.
		[[nodiscard]] const game::NodeKey* GetSecret(WorkerId a, WorkerId b);

	private:
		MessageBus& m_bus;
		NonceGenerator m_generate;
		LinkServer m_server;
		std::map<WorkerId, std::unique_ptr<BusLink>> m_routes;
		bool m_isOpen = false;

		/// By both workers, the lower number first.
		std::map<std::pair<WorkerId, WorkerId>, game::NodeKey> m_secrets;
	};
}
