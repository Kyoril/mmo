// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "hub_connector.h"

#include "auth_protocol/auth_protocol.h"
#include "game_protocol/game_protocol.h"
#include "game_protocol/node_ticket.h"
#include "log/default_log_levels.h"

#include <array>
#include <utility>

namespace mmo
{
	HubConnector::HubConnector(asio::io_service& io, MessageBus& bus, std::function<GameTime()> now)
		: m_io(io)
		, m_bus(bus)
		, m_now(std::move(now))
	{
		const bool hasToken = game::GenerateTicketId(m_token);
		VERIFY(hasToken);
	}

	HubConnector::~HubConnector()
	{
		Stop();
	}

	void HubConnector::Login(const String& address, const uint16 port, const String& name, const SHA1Hash& passwordHash, const String& publicPeerAddress, const uint16 peerPort)
	{
		m_address = address;
		m_port = port;
		m_name = name;
		m_passwordHash = passwordHash;
		m_publicPeerAddress = publicPeerAddress;
		m_peerPort = peerPort;
		Connect();
	}

	void HubConnector::Update()
	{
		if (m_state == State::Idle)
		{
			return;
		}

		const GameTime now = m_now();
		if (m_connector)
		{
			const bool isAlive = m_state == State::Linked ? m_link->GetSession().Update() : now < m_lastAttempt + LinkSession::SilenceLimit;
			if (!isAlive)
			{
				WLOG("The hub is silent, connecting again");
				Drop();
			}
		}

		if (m_link && m_link->GetSession().IsLost())
		{
			GiveUp("it was away for too long");
		}
		else if (!m_connector && now >= m_lastAttempt + ReconnectInterval)
		{
			Connect();
		}
	}

	void HubConnector::Stop()
	{
		m_state = State::Idle;
		Drop();
		if (m_link)
		{
			m_bus.RemoveHubRoute();
			m_link.reset();
		}
	}

	void HubConnector::Connect()
	{
		m_lastAttempt = m_now();
		m_state = State::Connecting;
		m_connector = std::make_shared<auth::Connector>(std::make_unique<asio::ip::tcp::socket>(m_io), nullptr);
		m_connector->connect(m_address, m_port, *this, m_io);
	}

	void HubConnector::Drop()
	{
		if (const std::shared_ptr<auth::Connector> connector = m_connector)
		{
			connector->resetListener();
			connector->close();
			OnDisconnected();
		}
	}

	void HubConnector::OnDisconnected()
	{
		if (m_state == State::Linked)
		{
			m_link->GetSession().Detach(LinkEnd::Closed);
		}
		m_connector.reset();
		if (m_state != State::Idle)
		{
			m_state = State::Connecting;
		}
	}

	void HubConnector::GiveUp(const char* const reason)
	{
		ELOG("The hub is given up: " << reason);
		Drop();
		m_state = State::Idle;
		m_bus.RemoveHubRoute();
		hubLost();
	}

	bool HubConnector::connectionEstablished(const bool success)
	{
		if (!success)
		{
			WLOG("Could not connect to the hub at " << m_address << ":" << m_port);
			OnDisconnected();
			return false;
		}

		m_state = State::LogonChallenge;
		m_connector->sendSinglePacket([this](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_link_packet::LogonChallenge);
			packet << io::write<uint32>(auth::ProtocolVersion) << io::write<uint32>(game::ProtocolVersion) << io::write_dynamic_range<uint8>(m_name);
			packet.Finish();
		});
		return true;
	}

	void HubConnector::connectionLost()
	{
		WLOG("The connection to the hub is interrupted");
		OnDisconnected();
	}

	void HubConnector::connectionMalformedPacket()
	{
		WLOG("The hub sent a malformed packet");
		OnDisconnected();
	}

	PacketParseResult HubConnector::connectionPacketReceived(auth::IncomingPacket& packet)
	{
		switch (m_state)
		{
		case State::LogonChallenge:
			if (packet.GetId() == auth::realm_link_packet::LogonChallenge)
			{
				return OnLogonChallenge(packet);
			}
			break;
		case State::LogonProof:
			if (packet.GetId() == auth::realm_link_packet::LogonProof)
			{
				return OnLogonProof(packet);
			}
			break;
		case State::Resume:
			if (packet.GetId() == auth::realm_link_packet::Resume)
			{
				return OnResume(packet);
			}
			break;
		case State::Linked:
			return packet.GetId() == auth::realm_link_packet::Peers ? OnPeers(packet) : m_link->GetSession().HandlePacket(packet);
		default:
			break;
		}

		WLOG("Unexpected packet " << static_cast<uint32>(packet.GetId()) << " during the login at the hub");
		return PacketParseResult::Disconnect;
	}

	PacketParseResult HubConnector::OnLogonChallenge(auth::IncomingPacket& packet)
	{
		uint8 result = 0;
		if (!(packet >> io::read<uint8>(result)))
		{
			return PacketParseResult::Disconnect;
		}
		if (result == auth::auth_result::FailVersionUpdate || result == auth::auth_result::FailVersionInvalid)
		{
			ELOG("The hub speaks another protocol version than this worker (auth " << auth::ProtocolVersion << ", game " << game::ProtocolVersion << ")");
			return PacketParseResult::Disconnect;
		}
		if (result != auth::auth_result::Success)
		{
			ELOG("The hub does not know a worker " << m_name);
			return PacketParseResult::Disconnect;
		}

		std::array<uint8, 32> rawB{};
		std::array<uint8, 32> rawS{};
		if (!(packet >> io::read_range(rawB) >> io::read_range(rawS)))
		{
			return PacketParseResult::Disconnect;
		}

		BigNumber B;
		B.setBinary(rawB.data(), rawB.size());
		BigNumber s;
		s.setBinary(rawS.data(), rawS.size());
		m_srp.emplace(m_name, m_passwordHash);
		m_srp->Calculate(B, s);

		m_state = State::LogonProof;
		m_connector->sendSinglePacket([this](auth::OutgoingPacket& answer)
		{
			answer.Start(auth::realm_link_packet::LogonProof);
			answer << io::write_range(m_srp->GetA().asByteArray(32)) << io::write_range(m_srp->GetProof());
			answer.Finish();
		});
		return PacketParseResult::Pass;
	}

	PacketParseResult HubConnector::OnPeers(auth::IncomingPacket& packet) const
	{
		uint16 count = 0;
		if (!(packet >> io::read<uint16>(count)))
		{
			return PacketParseResult::Disconnect;
		}

		std::vector<KnownPeer> peers(count);
		for (KnownPeer& peer : peers)
		{
			if (!(packet
				>> io::read<uint16>(peer.worker)
				>> io::read_container<uint8>(peer.address)
				>> io::read<uint16>(peer.port)
				>> io::read_range(peer.secret)))
			{
				return PacketParseResult::Disconnect;
			}
		}
		peersChanged(peers);
		return PacketParseResult::Pass;
	}

	PacketParseResult HubConnector::OnLogonProof(auth::IncomingPacket& packet)
	{
		uint8 result = 0;
		SHA1Hash answer{};
		if (!(packet >> io::read<uint8>(result)))
		{
			return PacketParseResult::Disconnect;
		}
		if (result != auth::auth_result::Success)
		{
			ELOG("The hub refused the password of worker " << m_name);
			return PacketParseResult::Disconnect;
		}
		if (!(packet >> io::read_range(answer)) || answer != m_srp->GetExpectedAnswer())
		{
			ELOG("The hub does not know the password of worker " << m_name << ", it may be somebody else");
			return PacketParseResult::Disconnect;
		}

		m_state = State::Resume;
		m_connector->sendSinglePacket([this](auth::OutgoingPacket& greeting)
		{
			greeting.Start(auth::realm_link_packet::Resume);
			greeting
				<< io::write<uint64>(m_token)
				<< io::write<uint64>(m_hubToken)
				<< io::write<uint64>(m_link ? m_link->GetSession().GetLastReceived() : 0)
				<< io::write_dynamic_range<uint8>(m_publicPeerAddress)
				<< io::write<uint16>(m_peerPort);
			greeting.Finish();
		});
		return PacketParseResult::Pass;
	}

	PacketParseResult HubConnector::OnResume(auth::IncomingPacket& packet)
	{
		uint64 hubToken = 0;
		WorkerId worker = 0;
		uint64 lastReceived = 0;
		if (!(packet >> io::read<uint64>(hubToken) >> io::read<uint16>(worker) >> io::read<uint64>(lastReceived)))
		{
			return PacketParseResult::Disconnect;
		}

		if (m_link && (hubToken != m_hubToken || worker != m_worker))
		{
			GiveUp("it does not know this worker any more");
			return PacketParseResult::Pass;
		}
		if (worker == 0)
		{
			return PacketParseResult::Disconnect;
		}

		const bool isFirst = !m_link;
		if (isFirst)
		{
			m_hubToken = hubToken;
			m_worker = worker;
			m_link = std::make_unique<BusLink>(m_now, [this](RemoteMessage message)
			{
				if (message.sender.IsWorker())
				{
					ELOG("The hub sent a message in the name of " << message.sender << ", it was dropped");
					return;
				}
				m_bus.Receive(std::move(message));
			});
		}

		if (!m_link->GetSession().Attach(m_connector, lastReceived))
		{
			GiveUp("it has messages this worker never sent");
			return PacketParseResult::Pass;
		}
		m_state = State::Linked;

		if (isFirst)
		{
			ILOG("Logged in at the hub as worker " << worker);
			m_bus.SetWorker(worker);
			m_bus.SetHubRoute(*m_link);
			ready(worker);
		}
		else
		{
			ILOG("Connected to the hub again");
		}
		return PacketParseResult::Pass;
	}
}
