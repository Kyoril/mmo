// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "link_client.h"

#include "log/default_log_levels.h"
#include "version.h"

#include <utility>

namespace mmo
{
	LinkClient::LinkClient(asio::io_service& io, std::function<GameTime()> now, const LinkKind kind, const LinkHoldTimes hold, const GameTime loginInterval, LinkSession::Received received,
		TokenGenerator generate)
		: m_io(io)
		, m_now(std::move(now))
		, m_kind(kind)
		, m_hold(hold)
		, m_loginInterval(loginInterval)
		, m_received(std::move(received))
		, m_generate(std::move(generate))
	{
	}

	LinkClient::~LinkClient()
	{
		Stop();
	}

	void LinkClient::Login(const String& address, const uint16 port, const String& name, const SHA1Hash& passwordHash, const String& publicAddress, const uint16 publicPort)
	{
		Stop();
		m_address = address;
		m_port = port;
		m_name = name;
		m_passwordHash = passwordHash;
		m_publicAddress = publicAddress;
		m_publicPort = publicPort;
		m_token = 0;
		m_hubToken = 0;
		m_number = 0;
		m_wasIn = false;
		m_isFailureLogged = false;
		Connect();
	}

	void LinkClient::Update()
	{
		if (m_state == State::Idle)
		{
			return;
		}

		const GameTime now = m_now();
		if (m_connector)
		{
			const bool isAlive = m_state == State::Linked ? m_session->Update() : now < m_connectingSince + LinkSession::SilenceLimit;
			if (!isAlive)
			{
				WLOG("The realm is silent, connecting again");
				Drop(LinkEnd::Silent);
			}
		}

		if (m_session && m_session->IsLost())
		{
			const bool hasLeft = m_session->HasLeft();
			GiveUp(hasLeft ? "it said goodbye" : "it was away for too long", hasLeft);
		}
		else if (!m_connector && now >= m_nextAttempt)
		{
			Connect();
		}
	}

	void LinkClient::Stop()
	{
		if (m_session)
		{
			m_session->SayGoodbye();
		}
		m_state = State::Idle;
		Drop(LinkEnd::Closed);
		m_session.reset();
	}

	void LinkClient::Connect()
	{
		m_connectingSince = m_now();
		m_nextAttempt = m_connectingSince + (m_wasIn ? ReconnectInterval : m_loginInterval);
		m_state = State::Connecting;
		if (m_token == 0 && !m_generate(m_token))
		{
			ELOG("There is no secure randomness, cannot log in at the realm");
			m_token = 0;
			return;
		}

		m_connector = std::make_shared<auth::Connector>(std::make_unique<asio::ip::tcp::socket>(m_io), nullptr);
		m_connector->connect(m_address, m_port, *this, m_io);
	}

	void LinkClient::Drop(const LinkEnd end)
	{
		if (const std::shared_ptr<auth::Connector> connector = m_connector)
		{
			connector->resetListener();
			connector->close();
			OnDisconnected(end);
		}
	}

	void LinkClient::OnDisconnected(const LinkEnd end)
	{
		if (m_state == State::Linked)
		{
			m_session->Detach(end);
		}
		m_connector.reset();
		if (m_state != State::Idle)
		{
			m_state = State::Connecting;
		}
	}

	void LinkClient::GiveUp(const char* const reason, const bool isForgotten)
	{
		WLOG("The link to the realm is given up: " << reason);
		Drop(LinkEnd::Closed);
		m_session.reset();
		if (isForgotten)
		{
			StartAnew(m_now() + ReconnectInterval);
		}

		// Whoever hears of it may stop or begin another login.
		const uint64 token = m_token;
		lost();
		if (isForgotten && m_state != State::Idle && m_token == token)
		{
			replaced();
		}
	}

	void LinkClient::StartAnew(const GameTime nextAttempt)
	{
		m_token = 0;
		m_hubToken = 0;
		m_number = 0;
		m_nextAttempt = nextAttempt;
	}

	bool LinkClient::connectionEstablished(const bool success)
	{
		if (!success)
		{
			if (!std::exchange(m_isFailureLogged, true))
			{
				WLOG("Could not connect to the realm at " << m_address << ":" << m_port << ", trying again");
			}
			OnDisconnected(LinkEnd::Closed);
			return false;
		}

		m_state = State::Login;
		m_login = std::make_unique<LinkLoginClient>(m_connector, m_kind, m_name, m_passwordHash, [this]()
		{
			m_state = State::Resume;
			SendGreeting();
		});
		m_login->Start();
		return true;
	}

	void LinkClient::connectionLost()
	{
		WLOG("The connection to the realm is interrupted");
		OnDisconnected(LinkEnd::Closed);
	}

	void LinkClient::connectionMalformedPacket()
	{
		WLOG("The realm sent a malformed packet");
		OnDisconnected(LinkEnd::Closed);
	}

	PacketParseResult LinkClient::connectionPacketReceived(auth::IncomingPacket& packet)
	{
		switch (m_state)
		{
		case State::Login:
			return m_login->HandlePacket(packet);
		case State::Resume:
			if (packet.GetId() == auth::realm_link_packet::Resume)
			{
				return OnResume(packet);
			}
			break;
		case State::Linked:
		{
			const std::shared_ptr<LinkSession> keepSession = m_session;
			return keepSession->HandlePacket(packet);
		}
		default:
			break;
		}

		WLOG("Unexpected packet " << static_cast<uint32>(packet.GetId()) << " after the login at the realm");
		return PacketParseResult::Disconnect;
	}

	void LinkClient::SendGreeting() const
	{
		m_connector->sendSinglePacket([this](auth::OutgoingPacket& greeting)
		{
			greeting.Start(auth::realm_link_packet::Resume);
			greeting
				<< io::write<uint64>(m_token)
				<< io::write<uint64>(m_hubToken)
				<< io::write<uint64>(m_number)
				<< io::write<uint64>(m_session ? m_session->GetLastReceived() : 0)
				<< io::write_dynamic_range<uint8>(m_publicAddress)
				<< io::write<uint16>(m_publicPort)
				<< io::write_dynamic_range<uint8>(String(MMO_VERSION_STR));
			greeting.Finish();
		});
	}

	bool LinkClient::LeaveLastHub()
	{
		if (!m_session)
		{
			return true;
		}

		WLOG("The link to the realm is given up: another hub has taken its place");
		m_session.reset();

		// Whoever hears of it may stop or begin another login.
		const std::shared_ptr<auth::Connector> connector = m_connector;
		lost();
		return m_connector == connector;
	}

	PacketParseResult LinkClient::OnResume(auth::IncomingPacket& packet)
	{
		uint64 hubToken = 0;
		uint64 number = 0;
		uint64 lastReceived = 0;
		if (!(packet >> io::read<uint64>(hubToken) >> io::read<uint64>(number) >> io::read<uint64>(lastReceived)))
		{
			return PacketParseResult::Disconnect;
		}

		const bool isAdopted = m_hubToken != 0 && hubToken != m_hubToken && number != 0 && number == m_number;
		if (isAdopted && !LeaveLastHub())
		{
			return PacketParseResult::Pass;
		}

		if (m_session && (hubToken != m_hubToken || number != m_number))
		{
			GiveUp("it does not know this process any more", true);
			return PacketParseResult::Pass;
		}
		if (!m_session && m_hubToken != 0 && !isAdopted)
		{
			// Lost before. Even if this hub still has its side of the link, this process does not: both begin anew.
			ILOG("The realm is there again, logging in anew");
			Drop(LinkEnd::Closed);
			StartAnew(m_now());
			replaced();
			return PacketParseResult::Pass;
		}
		if (number == 0)
		{
			WLOG("The realm does not let this process in now");
			return PacketParseResult::Disconnect;
		}

		const bool isFirst = !m_session;
		if (isFirst)
		{
			m_hubToken = hubToken;
			m_number = number;
			m_session = std::make_shared<LinkSession>(m_now, m_hold, m_received);
		}

		if (!m_session->Attach(m_connector, lastReceived))
		{
			GiveUp("it has packets this process never sent", true);
			return PacketParseResult::Pass;
		}
		m_state = State::Linked;
		m_wasIn = true;
		// The interval of the first login is longer than the hub waits for somebody whose connection broke.
		m_nextAttempt = m_connectingSince + ReconnectInterval;
		m_isFailureLogged = false;

		if (isFirst)
		{
			ILOG((isAdopted ? "Another hub goes on with this process as number " : "Logged in at the realm with number ") << number);
			(isAdopted ? adopted : ready)(number);
		}
		else
		{
			ILOG("Connected to the realm again");
		}
		return PacketParseResult::Pass;
	}
}
