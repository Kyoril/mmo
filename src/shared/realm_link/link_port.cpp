// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "link_port.h"

#include "log/default_log_levels.h"

#include <vector>

namespace mmo
{
	/// Somebody who has connected and said nothing yet.
	class LinkPort::Visitor final : public auth::IConnectionListener, public std::enable_shared_from_this<Visitor>
	{
	public:
		explicit Visitor(LinkPort& port, std::shared_ptr<auth::Connection> connection, const GameTime connectedAt)
			: connection(std::move(connection))
			, connectedAt(connectedAt)
			, m_port(port)
		{
		}

		void connectionLost() override
		{
			const std::shared_ptr<Visitor> keepAlive = shared_from_this();
			m_port.m_visitors.erase(this);
		}

		void connectionMalformedPacket() override
		{
			connectionLost();
		}

		PacketParseResult connectionPacketReceived(auth::IncomingPacket& packet) override
		{
			const std::shared_ptr<Visitor> keepAlive = shared_from_this();
			return m_port.OnFirstPacket(*this, packet);
		}

	public:
		const std::shared_ptr<auth::Connection> connection;
		const GameTime connectedAt;

	private:
		LinkPort& m_port;
	};

	LinkPort::LinkPort(asio::io_service& io, std::function<GameTime()> now, const uint16 port, const asio::ip::address& bindAddress)
		: m_now(std::move(now))
		, m_server(io, port, [](asio::io_service& service) { return auth::Connection::create(service, nullptr); }, bindAddress)
	{
		m_server.connected().connect([this](const std::shared_ptr<auth::Connection>& connection)
		{
			const auto visitor = std::make_shared<Visitor>(*this, connection, m_now());
			m_visitors.emplace(visitor.get(), visitor);
			connection->setListener(*visitor);
			connection->startReceiving();
		});
		m_server.startAccept();
	}

	LinkPort::~LinkPort()
	{
		Stop();
	}

	void LinkPort::OnLogin(const LinkKind kind, Taker taker)
	{
		SetTaker(auth::realm_link_packet::LogonChallenge, kind, std::move(taker));
	}

	void LinkPort::OnPeer(const LinkKind kind, Taker taker)
	{
		SetTaker(auth::realm_link_packet::PeerHello, kind, std::move(taker));
	}

	void LinkPort::SetTaker(const uint8 packetId, const LinkKind kind, Taker taker)
	{
		const std::pair key{ packetId, static_cast<uint8>(kind) };
		if (taker)
		{
			m_takers[key] = std::move(taker);
		}
		else
		{
			m_takers.erase(key);
		}
	}

	void LinkPort::Update()
	{
		std::vector<std::shared_ptr<Visitor>> silent;
		for (const auto& [key, visitor] : m_visitors)
		{
			if (m_now() >= visitor->connectedAt + LinkSession::SilenceLimit)
			{
				silent.push_back(visitor);
			}
		}
		for (const std::shared_ptr<Visitor>& visitor : silent)
		{
			visitor->connection->resetListener();
			visitor->connection->close();
			m_visitors.erase(visitor.get());
		}
	}

	void LinkPort::Stop()
	{
		m_server.Stop();
		for (const auto& [key, visitor] : m_visitors)
		{
			visitor->connection->resetListener();
			visitor->connection->close();
		}
		m_visitors.clear();
	}

	PacketParseResult LinkPort::OnFirstPacket(Visitor& visitor, auth::IncomingPacket& packet)
	{
		uint8 kind = 0;
		packet >> io::read<uint8>(kind);
		const auto taker = m_takers.find({ packet.GetId(), kind });
		if (!packet || taker == m_takers.end())
		{
			WLOG("Somebody connected with packet " << static_cast<uint32>(packet.GetId()) << " of kind " << static_cast<uint32>(kind)
				<< ", which nobody expects here. It may be a server of another version");
			return PacketParseResult::Disconnect;
		}

		packet.getSource()->seek(0);
		visitor.connection->resetListener();
		m_visitors.erase(&visitor);
		// The taker may be replaced while it runs.
		const Taker take = taker->second;
		return take(visitor.connection, packet);
	}
}
