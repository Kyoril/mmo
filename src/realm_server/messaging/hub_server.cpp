// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "hub_server.h"

#include "auth_protocol/auth_protocol.h"
#include "auth_protocol/srp_server.h"
#include "game_protocol/game_protocol.h"
#include "game_protocol/node_ticket.h"
#include "log/default_log_levels.h"

#include <algorithm>
#include <array>
#include <limits>
#include <utility>
#include <vector>

namespace mmo
{
	/// A connection of somebody who wants to be a worker, or is one.
	class HubServer::Client final : public auth::IConnectionListener, public std::enable_shared_from_this<Client>
	{
	public:
		explicit Client(HubServer& hub, std::shared_ptr<auth::Connection> connection)
			: m_hub(hub)
			, m_connection(std::move(connection))
			, m_connectedAt(hub.m_now())
		{
		}

		void connectionLost() override
		{
			const std::shared_ptr<Client> keepAlive = shared_from_this();
			m_hub.OnConnectionLost(*this);
		}

		void connectionMalformedPacket() override
		{
			WLOG("A worker sent a malformed packet");
			const std::shared_ptr<Client> keepAlive = shared_from_this();
			m_hub.OnConnectionLost(*this);
		}

		PacketParseResult connectionPacketReceived(auth::IncomingPacket& packet) override
		{
			switch (m_state)
			{
			case State::Connected:
				return packet.GetId() == auth::realm_link_packet::LogonChallenge ? OnLogonChallenge(packet) : Refuse(packet);
			case State::Challenged:
				return packet.GetId() == auth::realm_link_packet::LogonProof ? OnLogonProof(packet) : Refuse(packet);
			case State::LoggedIn:
				return packet.GetId() == auth::realm_link_packet::Resume ? OnResume(packet) : Refuse(packet);
			case State::Linked:
				return session->HandlePacket(packet);
			default:
				return Refuse(packet);
			}
		}

	public:
		[[nodiscard]] const std::shared_ptr<auth::Connection>& GetConnection() const { return m_connection; }
		[[nodiscard]] const String& GetName() const { return m_name; }

		[[nodiscard]] bool IsLinked() const { return m_state == State::Linked; }

		/// Whether the login takes too long.
		[[nodiscard]] bool IsOverdue(const GameTime now) const
		{
			return m_state != State::Linked && now >= m_connectedAt + LinkSession::SilenceLimit;
		}

		/// The worker that uses this connection, 0 before it is linked.
		WorkerId worker = 0;
		LinkSession* session = nullptr;

	private:
		enum class State : uint8
		{
			Connected,

			/// Waiting for the database.
			LoadingLogin,
			Challenged,
			LoggedIn,
			Linked
		};

		[[nodiscard]] static PacketParseResult Refuse(const auth::IncomingPacket& packet)
		{
			WLOG("Unexpected packet " << static_cast<uint32>(packet.GetId()) << " during the login of a worker");
			return PacketParseResult::Disconnect;
		}

		void SendResult(const uint8 packetId, const auth::AuthResult result) const
		{
			m_connection->sendSinglePacket([packetId, result](auth::OutgoingPacket& packet)
			{
				packet.Start(packetId);
				packet << io::write<uint8>(result);
				packet.Finish();
			});
		}

		PacketParseResult OnLogonChallenge(auth::IncomingPacket& packet)
		{
			uint32 authProtocol = 0;
			uint32 gameProtocol = 0;
			if (!(packet >> io::read<uint32>(authProtocol) >> io::read<uint32>(gameProtocol) >> io::read_container<uint8>(m_name)))
			{
				return PacketParseResult::Disconnect;
			}

			if (authProtocol != auth::ProtocolVersion || gameProtocol != game::ProtocolVersion)
			{
				WLOG("Worker " << m_name << " speaks auth protocol " << authProtocol << " and game protocol " << gameProtocol << ", this hub speaks "
					<< auth::ProtocolVersion << " and " << game::ProtocolVersion << " - rejecting");
				const bool isOlder = authProtocol != auth::ProtocolVersion ? authProtocol < auth::ProtocolVersion : gameProtocol < game::ProtocolVersion;
				SendResult(auth::realm_link_packet::LogonChallenge, isOlder ? auth::auth_result::FailVersionUpdate : auth::auth_result::FailVersionInvalid);
				return PacketParseResult::Disconnect;
			}

			m_state = State::LoadingLogin;
			m_hub.m_database.asyncRequest([weakThis = weak_from_this()](const std::optional<WorkerAuthData>& data)
			{
				if (const std::shared_ptr<Client> strongThis = weakThis.lock())
				{
					strongThis->Challenge(data);
				}
			}, &IWorkerDatabase::GetWorkerAuthData, m_name);
			return PacketParseResult::Pass;
		}

		void Challenge(const std::optional<WorkerAuthData>& data)
		{
			if (!data)
			{
				WLOG("There is no worker " << m_name);
				SendResult(auth::realm_link_packet::LogonChallenge, auth::auth_result::FailWrongCredentials);
				m_connection->close();
				return;
			}

			BigNumber s;
			s.setHexStr(data->s);
			BigNumber v;
			v.setHexStr(data->v);
			m_name = data->name;
			m_srp.emplace(std::move(s), std::move(v));
			m_state = State::Challenged;
			m_connection->sendSinglePacket([challenge = m_srp->GenerateChallenge()](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::realm_link_packet::LogonChallenge);
				packet
					<< io::write<uint8>(auth::auth_result::Success)
					<< io::write_range(challenge.B.asByteArray(32))
					<< io::write_range(challenge.s.asByteArray(32));
				packet.Finish();
			});
		}

		PacketParseResult OnLogonProof(auth::IncomingPacket& packet)
		{
			std::array<uint8, 32> A{};
			std::array<uint8, 20> M1{};
			if (!(packet >> io::read_range(A) >> io::read_range(M1)))
			{
				return PacketParseResult::Disconnect;
			}

			const std::optional<SrpResult> login = m_srp->VerifyProof(A, M1, m_name);
			if (!login)
			{
				WLOG("Worker " << m_name << " has a wrong password");
				SendResult(auth::realm_link_packet::LogonProof, auth::auth_result::FailWrongCredentials);
				return PacketParseResult::Disconnect;
			}

			m_state = State::LoggedIn;
			m_connection->sendSinglePacket([&login](auth::OutgoingPacket& answer)
			{
				answer.Start(auth::realm_link_packet::LogonProof);
				answer << io::write<uint8>(auth::auth_result::Success) << io::write_range(login->m2);
				answer.Finish();
			});
			return PacketParseResult::Pass;
		}

		PacketParseResult OnResume(auth::IncomingPacket& packet)
		{
			Greeting greeting;
			if (!(packet
				>> io::read<uint64>(greeting.token)
				>> io::read<uint64>(greeting.hubToken)
				>> io::read<uint64>(greeting.lastReceived)
				>> io::read_container<uint8>(greeting.peerAddress)
				>> io::read<uint16>(greeting.peerPort)) || greeting.token == 0)
			{
				return PacketParseResult::Disconnect;
			}

			const WorkerId number = m_hub.Welcome(*this, greeting);
			m_connection->sendSinglePacket([this, number](auth::OutgoingPacket& answer)
			{
				answer.Start(auth::realm_link_packet::Resume);
				answer << io::write<uint64>(m_hub.m_token) << io::write<uint16>(number) << io::write<uint64>(session ? session->GetLastReceived() : 0);
				answer.Finish();
			});
			if (number == 0)
			{
				return PacketParseResult::Disconnect;
			}

			// After the answer, because it repeats what the worker does not have.
			m_state = State::Linked;
			if (!session->Attach(m_connection, greeting.lastReceived))
			{
				ELOG("Worker " << m_name << " has messages this hub never sent");
				return PacketParseResult::Disconnect;
			}
			m_hub.SendPeersToAll();
			return PacketParseResult::Pass;
		}

	private:
		HubServer& m_hub;
		std::shared_ptr<auth::Connection> m_connection;
		GameTime m_connectedAt;
		State m_state = State::Connected;
		String m_name;
		std::optional<SrpServer> m_srp;
	};

	HubServer::HubServer(asio::io_service& io, MessageBus& bus, AsyncWorkerDatabase& database, std::function<GameTime()> now, const uint16 port,
		const asio::ip::address& bindAddress)
		: m_bus(bus)
		, m_database(database)
		, m_now(std::move(now))
		, m_server(io, port, [](asio::io_service& service) { return auth::Connection::create(service, nullptr); }, bindAddress)
	{
		const bool hasToken = game::GenerateTicketId(m_token);
		VERIFY(hasToken);

		m_server.connected().connect([this](const std::shared_ptr<auth::Connection>& connection)
		{
			const auto client = std::make_shared<Client>(*this, connection);
			m_clients.emplace(client.get(), client);
			connection->setListener(*client);
			connection->startReceiving();
		});
		m_server.startAccept();
	}

	HubServer::~HubServer()
	{
		Stop();
	}

	void HubServer::Update()
	{
		std::vector<std::shared_ptr<Client>> dead;
		const GameTime now = m_now();
		for (const auto& [key, client] : m_clients)
		{
			if (client->IsOverdue(now) || (client->session && !client->session->Update()))
			{
				dead.push_back(client);
			}
		}
		for (const std::shared_ptr<Client>& client : dead)
		{
			WLOG("Closing the connection of worker " << client->GetName() << ": it is silent");
			Drop(*client);
		}

		std::vector<WorkerId> lost;
		for (const auto& [number, worker] : m_workers)
		{
			if (worker.link->GetSession().IsLost())
			{
				lost.push_back(number);
			}
		}
		for (const WorkerId worker : lost)
		{
			GiveUp(worker, "it was away for too long");
		}
	}

	void HubServer::Stop()
	{
		m_server.Stop();
		while (!m_clients.empty())
		{
			Drop(*m_clients.begin()->second);
		}
		for (const auto& [number, worker] : m_workers)
		{
			m_bus.RemoveWorkerRoute(number);
		}
		m_workers.clear();
	}

	WorkerId HubServer::Welcome(Client& client, const Greeting& greeting)
	{
		const auto known = std::ranges::find_if(m_workers, [&client](const auto& entry) { return entry.second.name == client.GetName(); });
		if (known != m_workers.end() && known->second.token == greeting.token && (greeting.hubToken == 0 || greeting.hubToken == m_token))
		{
			Worker& worker = known->second;
			if (worker.client)
			{
				Drop(*worker.client);
			}
			ILOG("Worker " << known->first << " (" << worker.name << ") is connected again");
			worker.client = &client;
			client.worker = known->first;
			client.session = &worker.link->GetSession();
			return known->first;
		}

		if (greeting.hubToken != 0)
		{
			// Was given up here, or logged in at another hub. Its players and messages are gone, it has to start anew.
			WLOG("Worker " << client.GetName() << " wants to continue a link this hub does not have");
			return 0;
		}

		if (known != m_workers.end())
		{
			GiveUp(known->first, "a new process has its name");
		}

		ASSERT(m_nextWorker < std::numeric_limits<WorkerId>::max());
		const WorkerId number = m_nextWorker++;
		Worker& worker = m_workers[number];
		worker.name = client.GetName();
		worker.token = greeting.token;
		worker.peerAddress = greeting.peerAddress;
		worker.peerPort = greeting.peerPort;
		worker.link = std::make_unique<BusLink>(m_now, [this, number](RemoteMessage message) { OnReceived(number, std::move(message)); });
		worker.client = &client;
		client.worker = number;
		client.session = &worker.link->GetSession();
		m_bus.AddWorkerRoute(number, *worker.link);
		ILOG("Worker " << number << " (" << worker.name << ") has logged in");
		workerJoined(number, worker.name);
		return number;
	}

	void HubServer::OnReceived(const WorkerId worker, RemoteMessage message)
	{
		if (message.sender != Endpoint::Worker(worker))
		{
			ELOG("Worker " << worker << " sent a message in the name of " << message.sender << ", it was dropped");
			return;
		}
		m_bus.Receive(std::move(message));
	}

	void HubServer::OnConnectionLost(Client& client)
	{
		if (const auto it = m_workers.find(client.worker); it != m_workers.end() && it->second.client == &client)
		{
			WLOG("The connection to worker " << client.worker << " is interrupted");
			it->second.client = nullptr;
			it->second.link->GetSession().Detach(LinkEnd::Closed);
		}
		m_clients.erase(&client);
	}

	void HubServer::Drop(Client& client)
	{
		const std::shared_ptr<auth::Connection> connection = client.GetConnection();
		connection->resetListener();
		connection->close();
		OnConnectionLost(client);
	}

	void HubServer::GiveUp(const WorkerId worker, const char* const reason)
	{
		const auto it = m_workers.find(worker);
		ELOG("Worker " << worker << " (" << it->second.name << ") is given up: " << reason);
		if (it->second.client)
		{
			Drop(*it->second.client);
		}
		m_bus.RemoveWorkerRoute(worker);
		m_workers.erase(it);
		std::erase_if(m_secrets, [worker](const auto& entry) { return entry.first.first == worker || entry.first.second == worker; });
		SendPeersToAll();
		workerLost(worker);
	}

	void HubServer::SendPeersToAll()
	{
		for (const auto& [number, worker] : m_workers)
		{
			if (worker.client && worker.client->IsLinked())
			{
				SendPeers(number);
			}
		}
	}

	void HubServer::SendPeers(const WorkerId worker)
	{
		m_workers.at(worker).client->GetConnection()->sendSinglePacket([this, worker](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_link_packet::Peers);
			packet << io::write<uint16>(static_cast<uint16>(m_workers.size() - 1));
			for (const auto& [number, other] : m_workers)
			{
				if (number != worker)
				{
					packet
						<< io::write<uint16>(number)
						<< io::write_dynamic_range<uint8>(other.peerAddress)
						<< io::write<uint16>(other.peerPort)
						<< io::write_range(GetSecret(worker, number));
				}
			}
			packet.Finish();
		});
	}

	const game::NodeKey& HubServer::GetSecret(const WorkerId a, const WorkerId b)
	{
		const auto [it, isNew] = m_secrets.try_emplace(std::minmax(a, b));
		if (isNew)
		{
			const bool isRandom = game::GenerateNonce(it->second);
			VERIFY(isRandom);
		}
		return it->second;
	}
}
