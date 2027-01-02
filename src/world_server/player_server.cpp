// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "player_server.h"
#include "base/packet_budget.h"

#include "base/clock.h"
#include "game_protocol/ping.h"
#include "game_protocol/client_opcodes.h"
#include "base/utilities.h"
#include "log/default_log_levels.h"

#include <algorithm>
#include <utility>

namespace mmo
{
	/// The connection of one client.
	class PlayerServer::Session final
		: public game::IConnectionListener
		, public std::enable_shared_from_this<Session>
	{
	public:
		explicit Session(PlayerServer& server, std::shared_ptr<game::Connection> connection, asio::ip::address address)
			: m_server(&server)
			, m_connection(std::move(connection))
			, m_address(std::move(address))
			, m_budget(server.m_limits.packetsPerSecond, server.m_limits.packetBurst, GetAsyncTimeMs())
		{
		}

		/// Starts the handshake.
		/// @returns false if there is no secure randomness.
		bool Start()
		{
			if (!game::GenerateNonce(m_nodeNonce))
			{
				ELOG("No secure random numbers available, refusing a client");
				return false;
			}

			m_connection->setListener(*this);
			m_connection->SetMaxPacketSize(m_server->m_limits.maxHandshakePacketSize);
			m_connection->startReceiving();
			m_connection->sendSinglePacket([this](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::NodeChallenge);
				packet << io::write_range(m_nodeNonce);
				packet.Finish();
			});
			return true;
		}

		/// Closes the connection at once. The server hears nothing about it any more.
		void Drop()
		{
			m_server = nullptr;
			m_connection->resetListener();
			m_connection->Abort();
		}

		void Farewell()
		{
			m_ticks = 0;
			m_isLeaving = true;
			m_connection->sendSinglePacket([](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::NodeFarewell);
				packet.Finish();
			});

			// Closed from within the handler of a packet, the connection would not wait for what is being sent.
			m_connection->Post([connection = m_connection]() { connection->close(); });
		}

		/// Adds a packet to those that go out with the next Flush, and makes sure there is one.
		void Send(const std::vector<char>& packet)
		{
			if (packet.size() < game::Crypt::CryptedSendLength)
			{
				return;
			}

			Buffer& buffer = m_connection->getSendBuffer();
			const size_t begin = buffer.size();
			buffer.append(packet.data(), packet.size());
			m_connection->GetCrypt().EncryptSend(reinterpret_cast<uint8*>(&buffer[begin]), game::Crypt::CryptedSendLength);
			if (!m_isFlushPending)
			{
				m_isFlushPending = true;
				m_server->QueueFlush(shared_from_this());
			}

			if (!m_hasViolated && m_connection->GetPendingSendSize() > m_server->m_limits.maxPendingSendSize)
			{
				WLOG("The client of character " << log_hex_digit(m_characterGuid) << " does not read fast enough, disconnecting it");
				m_hasViolated = true;
				m_connection->Abort();
			}
		}

		/// Sends what was collected.
		void Flush()
		{
			m_isFlushPending = false;
			m_connection->flush();
		}

		/// Lets time pass.
		/// @returns false if the connection has to be given up.
		bool Tick(const PlayerServerLimits& limits)
		{
			++m_ticks;
			if (m_isLeaving)
			{
				return m_ticks < limits.farewellTicks;
			}
			return m_ticks < (IsProven() ? limits.silenceTicks : limits.handshakeTicks);
		}

		[[nodiscard]] bool IsProven() const { return m_characterGuid != 0; }
		[[nodiscard]] bool IsLeaving() const { return m_isLeaving; }
		[[nodiscard]] bool IsWaiting() const { return m_isWaiting; }
		[[nodiscard]] uint64 GetTicketId() const { return m_ticketId; }

		/// The character is on this node now.
		void Activate() { m_isWaiting = false; }
		[[nodiscard]] uint64 GetCharacterGuid() const { return m_characterGuid; }
		[[nodiscard]] const asio::ip::address& GetAddress() const { return m_address; }

	public:
		void connectionLost() override
		{
			End(m_hasViolated ? ClientLossReason::Violation : ClientLossReason::ConnectionLost);
		}

		void connectionMalformedPacket() override
		{
			End(ClientLossReason::Violation);
		}

		PacketParseResult connectionPacketReceived(game::IncomingPacket& packet) override
		{
			// Handling the packet may end this session.
			const std::shared_ptr<Session> strongThis = shared_from_this();
			if (!m_server || m_isLeaving)
			{
				return PacketParseResult::Pass;
			}

			if (!IsProven())
			{
				return OnProof(packet);
			}

			m_ticks = 0;
			if (!m_budget.Spend(GetAsyncTimeMs()))
			{
				WLOG("The client of character " << log_hex_digit(m_characterGuid) << " sends too many packets, disconnecting it");
				return PacketParseResult::Disconnect;
			}

			const uint16 opCode = packet.GetId();
			if (opCode == game::client_realm_packet::KeepAlive)
			{
				return PacketParseResult::Pass;
			}

			if (opCode == game::client_realm_packet::Ping)
			{
				// Does not wait for the next flush, which would be part of what is measured.
				return m_connection->GetPendingSendSize() > m_server->m_limits.maxPendingSendSize
					? PacketParseResult::Pass : game::AnswerPing(*m_connection, packet);
			}

			if (m_isWaiting)
			{
				WLOG("The client of character " << log_hex_digit(m_characterGuid) << " sends packets before its character is here, disconnecting it");
				return PacketParseResult::Disconnect;
			}

			if (!game::IsAllowedOnNode(opCode, m_gmLevel))
			{
				const game::ClientOpcodeInfo* info = game::GetClientOpcodeInfo(opCode);
				WLOG("The client of character " << log_hex_digit(m_characterGuid) << " may not send "
					<< (info ? info->name : "an unknown packet") << " (" << opCode << ") to this node");
				return PacketParseResult::Pass;
			}

			std::vector<uint8> body(packet.GetSize());
			if (!body.empty())
			{
				packet.getSource()->read(reinterpret_cast<char*>(body.data()), body.size());
			}
			m_server->m_host.OnClientPacket(m_characterGuid, opCode, body);
			return PacketParseResult::Pass;
		}

	private:
		PacketParseResult OnProof(game::IncomingPacket& packet)
		{
			uint64 ticketId = 0;
			game::NodeNonce clientNonce;
			game::NodeKey proof;
			if (packet.GetId() != game::client_realm_packet::NodeProof ||
				!(packet >> io::read<uint64>(ticketId) >> io::read_range(clientNonce) >> io::read_range(proof)))
			{
				return PacketParseResult::Disconnect;
			}

			const std::optional<IPlayerServerHost::TicketInfo> ticket = m_server->m_host.FindTicket(ticketId);
			if (!ticket || m_server->m_waiting.contains(ticketId) || !game::ConstantTimeEquals(proof, game::ComputeClientProof(ticket->key, m_nodeNonce, clientNonce)))
			{
				WLOG("A client from " << m_address << " could not prove that it holds a valid ticket");
				return PacketParseResult::Disconnect;
			}

			const game::NodeKey answer = game::ComputeNodeProof(ticket->key, m_nodeNonce, clientNonce);
			m_connection->sendSinglePacket([&answer](game::OutgoingPacket& outPacket)
			{
				outPacket.Start(game::realm_client_packet::NodeProof);
				outPacket << io::write_range(answer);
				outPacket.Finish();
			});

			game::NodeKey cipherKey = game::DeriveCipherKey(ticket->key, m_nodeNonce, clientNonce);
			m_connection->GetCrypt().SetKey(cipherKey.data(), cipherKey.size());
			m_connection->GetCrypt().Init();
			m_connection->SetMaxPacketSize(m_server->m_limits.maxPacketSize);

			m_ticks = 0;
			m_gmLevel = ticket->gmLevel;
			m_characterGuid = ticket->characterGuid;
			m_ticketId = ticketId;
			if (ticket->isReservation)
			{
				m_isWaiting = true;
				m_server->m_waiting[ticketId] = shared_from_this();
				m_server->m_host.OnWaitingClientReady(m_characterGuid, ticketId);
				return PacketParseResult::Pass;
			}

			m_server->m_byCharacter[m_characterGuid] = shared_from_this();
			m_server->m_host.OnClientReady(m_characterGuid);
			return PacketParseResult::Pass;
		}

		void End(const ClientLossReason reason)
		{
			const std::shared_ptr<Session> strongThis = shared_from_this();
			PlayerServer* const server = std::exchange(m_server, nullptr);
			if (!server)
			{
				return;
			}

			server->Forget(strongThis);
			if (m_isWaiting)
			{
				server->m_host.OnWaitingClientLost(m_characterGuid, m_ticketId);
			}
			else if (IsProven() && !m_isLeaving)
			{
				server->m_host.OnClientLost(m_characterGuid, reason);
			}
		}

	private:
		PlayerServer* m_server;
		std::shared_ptr<game::Connection> m_connection;
		asio::ip::address m_address;
		PacketBudget m_budget;
		game::NodeNonce m_nodeNonce {};
		uint64 m_characterGuid { 0 };
		uint64 m_ticketId { 0 };
		uint8 m_gmLevel { 0 };

		/// The character is not on this node yet.
		bool m_isWaiting { false };

		/// Ticks since the connection began, the last packet arrived or the farewell was sent.
		uint32 m_ticks { 0 };
		bool m_isLeaving { false };
		bool m_isFlushPending { false };
		bool m_hasViolated { false };
	};

	PlayerServer::PlayerServer(asio::io_service& ioService, IPlayerServerHost& host, PlayerServerLimits limits)
		: m_ioService(ioService)
		, m_host(host)
		, m_limits(limits)
		, m_tickTimer(ioService)
		, m_flushTimer(ioService)
	{
	}

	PlayerServer::~PlayerServer()
	{
		Stop();
	}

	bool PlayerServer::Start(const uint16 port, const asio::ip::address& bindAddress)
	{
		try
		{
			m_server = std::make_unique<game::Server>(m_ioService, port, [](asio::io_service& ioService)
			{
				return game::Connection::Create(ioService, nullptr);
			}, bindAddress);
		}
		catch (const BindFailedException&)
		{
			ELOG("Could not listen for players on port " << port);
			return false;
		}

		m_server->connected().connect(*this, &PlayerServer::OnAccepted);
		m_server->startAccept();
		m_isStopped = false;
		ScheduleTick();
		return true;
	}

	void PlayerServer::Stop()
	{
		m_isStopped = true;

		if (m_server)
		{
			m_server->Stop();
		}

		asio::error_code error;
		m_tickTimer.cancel(error);
		m_flushTimer.cancel(error);

		m_unflushed.clear();
		m_byCharacter.clear();
		m_waiting.clear();
		for (const std::shared_ptr<Session>& session : std::exchange(m_sessions, {}))
		{
			session->Drop();
		}
	}

	bool PlayerServer::IsConnected(const uint64 characterGuid) const
	{
		return m_byCharacter.contains(characterGuid);
	}

	void PlayerServer::Send(const uint64 characterGuid, const std::vector<char>& packet)
	{
		if (const auto it = m_byCharacter.find(characterGuid); it != m_byCharacter.end())
		{
			it->second->Send(packet);
		}
	}

	void PlayerServer::Farewell(const uint64 characterGuid)
	{
		if (const auto node = m_byCharacter.extract(characterGuid))
		{
			node.mapped()->Farewell();
		}
	}

	bool PlayerServer::Activate(const uint64 characterGuid, const uint64 ticketId)
	{
		const auto it = m_waiting.find(ticketId);
		if (it == m_waiting.end() || it->second->GetCharacterGuid() != characterGuid)
		{
			return false;
		}

		const std::shared_ptr<Session> session = it->second;
		m_waiting.erase(it);
		session->Activate();
		m_byCharacter[characterGuid] = session;
		return true;
	}

	void PlayerServer::DropWaiting(const uint64 ticketId)
	{
		if (const auto it = m_waiting.find(ticketId); it != m_waiting.end())
		{
			const std::shared_ptr<Session> session = it->second;
			Forget(session);
			session->Drop();
		}
	}

	void PlayerServer::OnAccepted(const std::shared_ptr<game::Connection>& connection)
	{
		// The client may be gone again already.
		asio::error_code error;
		const asio::ip::tcp::endpoint endpoint = connection->getSocket().remote_endpoint(error);
		if (error)
		{
			return;
		}

		const asio::ip::address address = endpoint.address();
		size_t unproven = 0;
		size_t unprovenFromAddress = 0;
		for (const std::shared_ptr<Session>& session : m_sessions)
		{
			if (!session->IsProven())
			{
				++unproven;
				unprovenFromAddress += session->GetAddress() == address ? 1 : 0;
			}
		}

		if (unproven >= m_limits.maxUnproven || unprovenFromAddress >= m_limits.maxUnprovenPerAddress)
		{
			WLOG("Too many unfinished connections, refusing a client from " << address);
			connection->Abort();
			return;
		}

		const auto session = std::make_shared<Session>(*this, connection, address);
		m_sessions.insert(session);
		if (!session->Start())
		{
			session->Drop();
			Forget(session);
		}
	}

	void PlayerServer::ScheduleTick()
	{
		if (m_isStopped)
		{
			return;
		}

		m_tickTimer.expires_after(m_limits.tickInterval);
		m_tickTimer.async_wait([this](const asio::error_code& error)
		{
			if (!error)
			{
				OnTick();
			}
		});
	}

	void PlayerServer::OnTick()
	{
		// Reporting a loss changes the list.
		const std::vector<std::shared_ptr<Session>> sessions(m_sessions.begin(), m_sessions.end());
		for (const std::shared_ptr<Session>& session : sessions)
		{
			if (m_sessions.contains(session) && !session->Tick(m_limits))
			{
				const bool isPlaying = session->IsProven() && !session->IsLeaving();
				Forget(session);
				session->Drop();
				if (session->IsWaiting())
				{
					m_host.OnWaitingClientLost(session->GetCharacterGuid(), session->GetTicketId());
				}
				else if (isPlaying)
				{
					WLOG("Heard nothing from the client of character " << log_hex_digit(session->GetCharacterGuid()) << " for too long");
					m_host.OnClientLost(session->GetCharacterGuid(), ClientLossReason::ConnectionLost);
				}
			}
		}
		ScheduleTick();
	}

	void PlayerServer::QueueFlush(const std::shared_ptr<Session>& session)
	{
		m_unflushed.push_back(session);
		if (m_unflushed.size() > 1)
		{
			// The timer runs already. One for all: a timer per client would cost what collecting saves.
			return;
		}

		m_flushTimer.expires_after(m_limits.sendInterval);
		m_flushTimer.async_wait([this](const asio::error_code& error)
		{
			if (error)
			{
				return;
			}

			for (const std::shared_ptr<Session>& unflushed : std::exchange(m_unflushed, {}))
			{
				unflushed->Flush();
			}
		});
	}

	void PlayerServer::Forget(const std::shared_ptr<Session>& session)
	{
		m_sessions.erase(session);
		if (const auto it = m_byCharacter.find(session->GetCharacterGuid()); it != m_byCharacter.end() && it->second == session)
		{
			m_byCharacter.erase(it);
		}
		if (const auto it = m_waiting.find(session->GetTicketId()); it != m_waiting.end() && it->second == session)
		{
			m_waiting.erase(it);
		}
	}
}
