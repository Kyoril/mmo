// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "link_pair.h"

#include "log/default_log_levels.h"

#include <utility>

namespace mmo
{
	/// A connection between the two, in either direction.
	class LinkPair::Attempt final : public auth::IConnectorListener, public std::enable_shared_from_this<Attempt>
	{
	public:
		explicit Attempt(LinkPair& pair, std::shared_ptr<LinkConnection> connection, const bool isCaller)
			: connection(std::move(connection))
			, startedAt(pair.m_now())
			, m_pair(pair)
			, m_isCaller(isCaller)
			, m_proof(isCaller)
		{
		}

		bool connectionEstablished(const bool success) override
		{
			const std::shared_ptr<Attempt> keepAlive = shared_from_this();
			if (!success || !m_proof.IsUsable())
			{
				WLOG("Could not connect to worker " << m_pair.m_settings.otherNumber << " at " << m_pair.m_address << ":" << m_pair.m_port);
				m_pair.OnClosed(*this, LinkEnd::Closed);
				return false;
			}

			SendHello();
			return true;
		}

		void connectionLost() override
		{
			const std::shared_ptr<Attempt> keepAlive = shared_from_this();
			m_pair.OnClosed(*this, LinkEnd::Closed);
		}

		void connectionMalformedPacket() override
		{
			WLOG("A malformed packet arrived on link " << m_pair.m_settings.link);
			connectionLost();
		}

		PacketParseResult connectionPacketReceived(auth::IncomingPacket& packet) override
		{
			const std::shared_ptr<Attempt> keepAlive = shared_from_this();
			if (m_state == State::Linked)
			{
				const std::shared_ptr<LinkSession> keepSession = m_pair.m_session;
				return keepSession->HandlePacket(packet);
			}
			if (m_state == State::Hello && packet.GetId() == auth::realm_link_packet::PeerHello)
			{
				LinkHello hello;
				return hello.Read(packet) ? OnHello(hello) : PacketParseResult::Disconnect;
			}
			if (m_state == State::Proof && packet.GetId() == auth::realm_link_packet::PeerProof)
			{
				return OnProof(packet);
			}

			WLOG("Unexpected packet " << static_cast<uint32>(packet.GetId()) << " on link " << m_pair.m_settings.link);
			return PacketParseResult::Disconnect;
		}

		[[nodiscard]] PacketParseResult OnHello(const LinkHello& hello)
		{
			const Settings& settings = m_pair.m_settings;
			if (!m_proof.IsUsable() || hello.kind == settings.ownKind || hello.number != settings.otherNumber || hello.link != settings.link)
			{
				WLOG("Somebody else is at the other end of link " << settings.link);
				return PacketParseResult::Disconnect;
			}

			m_proof.SetOther(hello.nonce, settings.secret);
			m_state = State::Proof;
			if (m_isCaller)
			{
				SendProof();
			}
			else
			{
				SendHello();
			}
			return PacketParseResult::Pass;
		}

	public:
		const std::shared_ptr<LinkConnection> connection;
		const GameTime startedAt;

		/// The link uses this connection.
		void SetLinked() { m_state = State::Linked; }

	private:
		/// What is expected next.
		enum class State : uint8
		{
			Hello,
			Proof,
			Linked
		};

		void SendHello() const
		{
			connection->sendSinglePacket([this](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::realm_link_packet::PeerHello);
				LinkHello{ m_pair.m_settings.ownKind, m_pair.m_settings.ownNumber, m_pair.m_settings.link, m_proof.GetNonce() }.Write(packet);
				packet.Finish();
			});
		}

		/// With the number of the last packet that has arrived.
		void SendProof() const
		{
			connection->sendSinglePacket([this](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::realm_link_packet::PeerProof);
				packet << io::write_range(m_proof.GetOwnProof()) << io::write<uint64>(m_pair.m_session->GetLastReceived());
				packet.Finish();
			});
		}

		PacketParseResult OnProof(auth::IncomingPacket& packet)
		{
			game::NodeKey proof{};
			uint64 lastReceived = 0;
			if (!(packet >> io::read_range(proof) >> io::read<uint64>(lastReceived)))
			{
				return PacketParseResult::Disconnect;
			}
			if (!m_proof.Check(proof))
			{
				WLOG("The other end of link " << m_pair.m_settings.link << " does not know the secret");
				return PacketParseResult::Disconnect;
			}

			if (!m_isCaller)
			{
				// What was received over the previous connection ends here, before the number is sent.
				if (const std::shared_ptr<Attempt> previous = m_pair.m_current)
				{
					m_pair.Drop(*previous, LinkEnd::Closed);
				}
				SendProof();
			}
			m_pair.OnProven(*this, lastReceived);
			return PacketParseResult::Pass;
		}

	private:
		LinkPair& m_pair;
		bool m_isCaller;
		State m_state = State::Hello;
		LinkProof m_proof;
	};

	LinkPair::LinkPair(std::function<GameTime()> now, const Settings& settings, LinkSession::Received received)
		: m_now(std::move(now))
		, m_settings(settings)
		, m_session(std::make_shared<LinkSession>(m_now, settings.hold, std::move(received)))
	{
		// The other side has some time to come.
		m_session->Detach(LinkEnd::Silent);
	}

	LinkPair::~LinkPair()
	{
		if (const std::shared_ptr<Attempt> attempt = m_attempt)
		{
			Drop(*attempt, LinkEnd::Closed);
		}
		if (const std::shared_ptr<Attempt> current = m_current)
		{
			Drop(*current, LinkEnd::Closed);
		}
	}

	bool LinkPair::IsConnected() const
	{
		return m_current != nullptr;
	}

	void LinkPair::Connect(asio::io_service& io, const String& address, const uint16 port)
	{
		m_io = &io;
		m_address = address;
		m_port = port;
		StartAttempt();
	}

	void LinkPair::StartAttempt()
	{
		m_lastAttempt = m_now();
		const auto connector = std::make_shared<auth::Connector>(std::make_unique<asio::ip::tcp::socket>(*m_io), nullptr);
		m_attempt = std::make_shared<Attempt>(*this, connector, true);
		connector->connect(m_address, m_port, *m_attempt, *m_io);
	}

	PacketParseResult LinkPair::Accept(std::shared_ptr<LinkConnection> connection, const LinkHello& hello)
	{
		if (const std::shared_ptr<Attempt> previous = m_attempt)
		{
			Drop(*previous, LinkEnd::Closed);
		}
		const auto attempt = std::make_shared<Attempt>(*this, std::move(connection), false);
		m_attempt = attempt;
		attempt->connection->setListener(*attempt);
		return attempt->OnHello(hello);
	}

	bool LinkPair::Update()
	{
		const GameTime now = m_now();
		if (const std::shared_ptr<Attempt> attempt = m_attempt; attempt && now >= attempt->startedAt + LinkSession::SilenceLimit)
		{
			Drop(*attempt, LinkEnd::Closed);
		}
		if (const std::shared_ptr<Attempt> current = m_current; current && !m_session->Update())
		{
			WLOG("Closing the connection of link " << m_settings.link << ": it is silent");
			Drop(*current, LinkEnd::Silent);
		}
		if (m_session->IsLost())
		{
			return false;
		}

		if (m_io && !m_current && !m_attempt && now >= m_lastAttempt + constants::OneSecond)
		{
			StartAttempt();
		}
		return true;
	}

	void LinkPair::Leave()
	{
		m_session->SayGoodbye();
		m_io = nullptr;
		if (const std::shared_ptr<Attempt> current = m_current)
		{
			Drop(*current, LinkEnd::Closed);
		}
	}

	void LinkPair::OnProven(Attempt& attempt, const uint64 lastReceived)
	{
		if (const std::shared_ptr<Attempt> previous = m_current)
		{
			Drop(*previous, LinkEnd::Closed);
		}

		m_current = attempt.shared_from_this();
		m_attempt.reset();
		attempt.SetLinked();
		if (!m_session->Attach(attempt.connection, lastReceived))
		{
			// Goes on like this until the time is up, then both sides start anew.
			ELOG("The other end of link " << m_settings.link << " has packets that were never sent");
			Drop(attempt, LinkEnd::Closed);
		}
	}

	void LinkPair::OnClosed(Attempt& attempt, const LinkEnd end)
	{
		if (m_attempt.get() == &attempt)
		{
			m_attempt.reset();
		}
		else if (m_current.get() == &attempt)
		{
			m_current.reset();
			m_session->Detach(end);
		}
	}

	void LinkPair::Drop(Attempt& attempt, const LinkEnd end)
	{
		const std::shared_ptr<LinkConnection> connection = attempt.connection;
		connection->resetListener();
		connection->close();
		OnClosed(attempt, end);
	}
}
