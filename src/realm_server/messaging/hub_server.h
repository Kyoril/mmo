// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "link_session.h"
#include "message_bus.h"
#include "peer_links.h"

#include "auth_protocol/auth_server.h"
#include "base/signal.h"
#include "database.h"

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
		/// Throws BindFailedException if the port is taken.
		/// @param now Gets the current time.
		HubServer(asio::io_service& io, MessageBus& bus, AsyncWorkerDatabase& database, std::function<GameTime()> now, uint16 port, const asio::ip::address& bindAddress);

		~HubServer() override;

	public:
		/// Fired when a worker process has logged in for the first time, not after an interruption.
		signal<void(WorkerId worker, const String& name)> workerJoined;

		/// Fired once when a worker is given up, after its route was removed from the bus.
		signal<void(WorkerId worker)> workerLost;

	public:
		/// Gets the port, for a server that was given port 0.
		[[nodiscard]] uint16 GetPort() const { return m_server.GetPort(); }

		/// Checks the connections. To be called several times a second.
		void Update();

		/// Closes everything, without any signal.
		void Stop();

	private:
		class Client;

		/// A worker process that has logged in.
		struct Worker
		{
			String name;

			/// Tells the processes that use this name one after the other apart.
			uint64 token = 0;

			String peerAddress;
			uint16 peerPort = 0;
			std::unique_ptr<LinkSession> session;

			/// The connection it uses now, or nullptr.
			Client* client = nullptr;
		};

		/// What a worker says about itself after the login.
		struct Greeting
		{
			uint64 token = 0;
			uint64 hubToken = 0;
			uint64 lastReceived = 0;
			String peerAddress;
			uint16 peerPort = 0;
		};

	private:
		/// @returns The number of the worker, or 0 if this process was given up before and cannot go on.
		[[nodiscard]] WorkerId Welcome(Client& client, const Greeting& greeting);
		void OnReceived(WorkerId worker, RemoteMessage message);
		void OnConnectionLost(Client& client);

		/// Tells a connected worker who the others are. Not numbered like the messages, so it is repeated with every connection.
		void SendPeers(WorkerId worker);
		void SendPeersToAll();

		/// Gets the secret of two workers.
		[[nodiscard]] const game::NodeKey& GetSecret(WorkerId a, WorkerId b);

		/// Closes a connection from this side.
		void Drop(Client& client);
		void GiveUp(WorkerId worker, const char* reason);

	private:
		MessageBus& m_bus;
		AsyncWorkerDatabase& m_database;
		std::function<GameTime()> m_now;
		uint64 m_token = 0;
		auth::Server m_server;
		std::map<Client*, std::shared_ptr<Client>> m_clients;
		std::map<WorkerId, Worker> m_workers;
		WorkerId m_nextWorker = 1;

		/// By both workers, the lower number first.
		std::map<std::pair<WorkerId, WorkerId>, game::NodeKey> m_secrets;
	};
}
