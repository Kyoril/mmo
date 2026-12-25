// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "peer_links.h"

#include "auth_protocol/auth_connector.h"
#include "auth_protocol/auth_protocol.h"
#include "realm_link/link_session.h"
#include "log/default_log_levels.h"

#include <algorithm>
#include <utility>

namespace mmo
{
	/// A connection to another worker, in either direction.
	class PeerLinks::Link final : public auth::IConnectorListener, public IBusRoute, public std::enable_shared_from_this<Link>
	{
	public:
		/// @param peer The worker to connect to, 0 if somebody connected to this one.
		explicit Link(PeerLinks& links, std::shared_ptr<LinkConnection> connection, const WorkerId peer)
			: m_links(links)
			, m_connection(std::move(connection))
			, m_peer(peer)
			, m_isCaller(peer != 0)
			, m_lastHeard(links.m_now())
			, m_lastSent(m_lastHeard)
		{
		}

	public:
		[[nodiscard]] WorkerId GetPeer() const { return m_peer; }
		[[nodiscard]] bool IsLinked() const { return m_state == State::Linked; }

		/// Keeps the connection alive.
		/// @returns false if it is dead and has to be closed.
		[[nodiscard]] bool Update()
		{
			const GameTime now = m_links.m_now();
			if (now >= m_lastHeard + LinkSession::SilenceLimit)
			{
				return false;
			}

			if (IsLinked() && now >= m_lastSent + LinkSession::SignOfLifeInterval)
			{
				m_lastSent = now;
				m_connection->sendSinglePacket([](auth::OutgoingPacket& packet)
				{
					packet.Start(auth::realm_link_packet::Confirm);
					packet.Finish();
				});
			}
			return true;
		}

		void Close() const
		{
			m_connection->resetListener();
			m_connection->close();
		}

		void Send(const RemoteMessage& message) override
		{
			if (message.payload.size() > RemoteMessage::MaxPayloadSize)
			{
				ELOG("Message " << static_cast<uint16>(message.id) << " from " << message.sender << " was dropped: " << message.payload.size() << " bytes are too much");
				return;
			}

			m_lastSent = m_links.m_now();
			m_connection->sendSinglePacket([&message](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::realm_link_packet::Message);
				message.Write(packet);
				packet.Finish();
			});
		}

		bool connectionEstablished(const bool success) override
		{
			const std::shared_ptr<Link> keepAlive = shared_from_this();
			if (!success || !game::GenerateNonce(m_ownNonce))
			{
				WLOG("Could not connect to worker " << m_peer);
				m_links.Remove(keepAlive);
				return false;
			}

			SendHello();
			return true;
		}

		void connectionLost() override
		{
			const std::shared_ptr<Link> keepAlive = shared_from_this();
			m_links.Remove(keepAlive);
		}

		void connectionMalformedPacket() override
		{
			WLOG("Another worker sent a malformed packet");
			connectionLost();
		}

		PacketParseResult connectionPacketReceived(auth::IncomingPacket& packet) override
		{
			const std::shared_ptr<Link> keepAlive = shared_from_this();
			switch (packet.GetId())
			{
			case auth::realm_link_packet::PeerHello:
				return m_state == State::Hello ? OnHello(packet) : PacketParseResult::Disconnect;
			case auth::realm_link_packet::PeerProof:
				return m_state == State::Proof ? OnProof(packet) : PacketParseResult::Disconnect;
			case auth::realm_link_packet::Message:
				return IsLinked() ? OnMessage(packet) : PacketParseResult::Disconnect;
			case auth::realm_link_packet::Confirm:
				m_lastHeard = m_links.m_now();
				return IsLinked() ? PacketParseResult::Pass : PacketParseResult::Disconnect;
			default:
				WLOG("Unexpected packet " << static_cast<uint32>(packet.GetId()) << " on a link between workers");
				return PacketParseResult::Disconnect;
			}
		}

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
			m_connection->sendSinglePacket([this](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::realm_link_packet::PeerHello);
				packet << io::write<uint16>(m_links.m_bus.GetWorker().GetWorker()) << io::write_range(m_ownNonce);
				packet.Finish();
			});
		}

		void SendProof(const game::NodeKey& proof) const
		{
			m_connection->sendSinglePacket([&proof](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::realm_link_packet::PeerProof);
				packet << io::write_range(proof);
				packet.Finish();
			});
		}

		/// What the caller proves, or the one who is called.
		[[nodiscard]] game::NodeKey MakeProof(const game::NodeKey& secret, const bool ofCaller) const
		{
			const game::NodeNonce& callerNonce = m_isCaller ? m_ownNonce : m_peerNonce;
			const game::NodeNonce& calledNonce = m_isCaller ? m_peerNonce : m_ownNonce;
			return ofCaller ? game::ComputeClientProof(secret, calledNonce, callerNonce) : game::ComputeNodeProof(secret, calledNonce, callerNonce);
		}

		PacketParseResult OnHello(auth::IncomingPacket& packet)
		{
			WorkerId worker = 0;
			if (!(packet >> io::read<uint16>(worker) >> io::read_range(m_peerNonce)))
			{
				return PacketParseResult::Disconnect;
			}

			const Peer* const peer = m_links.FindPeer(worker);
			if (!peer || (m_isCaller && worker != m_peer) || (!m_isCaller && !game::GenerateNonce(m_ownNonce)))
			{
				// The hub may not have announced it here yet. It tries again.
				WLOG("Worker " << worker << " is not known yet");
				return PacketParseResult::Disconnect;
			}

			m_state = State::Proof;
			if (m_isCaller)
			{
				SendProof(MakeProof(peer->known.secret, true));
			}
			else
			{
				m_peer = worker;
				SendHello();
			}
			return PacketParseResult::Pass;
		}

		PacketParseResult OnProof(auth::IncomingPacket& packet)
		{
			game::NodeKey proof{};
			const Peer* const peer = m_links.FindPeer(m_peer);
			if (!peer || !(packet >> io::read_range(proof)))
			{
				return PacketParseResult::Disconnect;
			}

			if (!game::ConstantTimeEquals(proof, MakeProof(peer->known.secret, !m_isCaller)))
			{
				WLOG("Worker " << m_peer << " does not know the secret of the link");
				return PacketParseResult::Disconnect;
			}

			if (!m_isCaller)
			{
				SendProof(MakeProof(peer->known.secret, false));
			}
			m_state = State::Linked;
			m_lastHeard = m_links.m_now();
			m_links.OnLinked(shared_from_this());
			return PacketParseResult::Pass;
		}

		PacketParseResult OnMessage(auth::IncomingPacket& packet)
		{
			m_lastHeard = m_links.m_now();
			RemoteMessage message;
			if (!message.Read(packet))
			{
				ELOG("A message of worker " << m_peer << " was dropped: it could not be read");
			}
			else if (message.sender != Endpoint::Worker(m_peer) || message.receiver != m_links.m_bus.GetWorker())
			{
				ELOG("A message of worker " << m_peer << " was dropped: it is from " << message.sender << " to " << message.receiver);
			}
			else
			{
				m_links.m_bus.Receive(std::move(message));
			}
			return PacketParseResult::Pass;
		}

	private:
		PeerLinks& m_links;
		std::shared_ptr<LinkConnection> m_connection;
		WorkerId m_peer;
		bool m_isCaller;
		State m_state = State::Hello;
		game::NodeNonce m_ownNonce{};
		game::NodeNonce m_peerNonce{};
		GameTime m_lastHeard;
		GameTime m_lastSent;
	};

	PeerLinks::PeerLinks(asio::io_service& io, MessageBus& bus, std::function<GameTime()> now, const uint16 port, const asio::ip::address& bindAddress)
		: m_io(io)
		, m_bus(bus)
		, m_now(std::move(now))
		, m_server(io, port, [](asio::io_service& service) { return auth::Connection::create(service, nullptr); }, bindAddress)
	{
		m_server.connected().connect([this](const std::shared_ptr<auth::Connection>& connection)
		{
			const auto link = std::make_shared<Link>(*this, connection, 0);
			m_links.emplace(link.get(), link);
			connection->setListener(*link);
			connection->startReceiving();
		});
		m_server.startAccept();
	}

	PeerLinks::~PeerLinks()
	{
		Stop();
	}

	void PeerLinks::SetPeers(const std::vector<KnownPeer>& peers)
	{
		std::vector<std::shared_ptr<Link>> outdated;
		for (const auto& [key, link] : m_links)
		{
			const Peer* const peer = FindPeer(link->GetPeer());
			if (peer && std::ranges::find(peers, peer->known) == peers.end())
			{
				outdated.push_back(link);
			}
		}
		for (const std::shared_ptr<Link>& link : outdated)
		{
			Remove(link);
		}

		std::map<WorkerId, Peer> known;
		for (const KnownPeer& peer : peers)
		{
			if (Peer* const before = FindPeer(peer.worker))
			{
				known[peer.worker] = std::move(*before);
			}
			known[peer.worker].known = peer;
		}
		m_peers = std::move(known);
		Update();
	}

	void PeerLinks::Update()
	{
		std::vector<std::shared_ptr<Link>> dead;
		for (const auto& [key, link] : m_links)
		{
			if (!link->Update())
			{
				dead.push_back(link);
			}
		}
		for (const std::shared_ptr<Link>& link : dead)
		{
			WLOG("Closing the connection to worker " << link->GetPeer() << ": it is silent");
			Remove(link);
		}

		const GameTime now = m_now();
		for (auto& [worker, peer] : m_peers)
		{
			if (worker < m_bus.GetWorker().GetWorker() && !peer.link && !peer.attempt && now >= peer.lastAttempt + constants::OneSecond)
			{
				Connect(peer);
			}
		}
	}

	void PeerLinks::Stop()
	{
		m_server.Stop();
		while (!m_links.empty())
		{
			// Not a reference to the entry, which is removed.
			const std::shared_ptr<Link> link = m_links.begin()->second;
			Remove(link);
		}
		m_peers.clear();
	}

	void PeerLinks::Connect(Peer& peer)
	{
		peer.lastAttempt = m_now();
		const auto connector = std::make_shared<auth::Connector>(std::make_unique<asio::ip::tcp::socket>(m_io), nullptr);
		peer.attempt = std::make_shared<Link>(*this, connector, peer.known.worker);
		m_links.emplace(peer.attempt.get(), peer.attempt);
		connector->connect(peer.known.address, peer.known.port, *peer.attempt, m_io);
	}

	void PeerLinks::OnLinked(const std::shared_ptr<Link>& link)
	{
		Peer& peer = *FindPeer(link->GetPeer());
		if (const std::shared_ptr<Link> before = peer.link)
		{
			// The other side noticed first that it is broken.
			Remove(before);
		}

		peer.attempt.reset();
		peer.link = link;
		m_bus.AddWorkerRoute(link->GetPeer(), *link);
		ILOG("Linked with worker " << link->GetPeer());
	}

	void PeerLinks::Remove(const std::shared_ptr<Link>& link)
	{
		link->Close();
		m_links.erase(link.get());
		if (Peer* const peer = FindPeer(link->GetPeer()))
		{
			if (peer->attempt == link)
			{
				peer->attempt.reset();
			}
			if (peer->link == link)
			{
				WLOG("The link with worker " << link->GetPeer() << " is broken");
				peer->link.reset();
				m_bus.RemoveWorkerRoute(link->GetPeer());
			}
		}
	}

	PeerLinks::Peer* PeerLinks::FindPeer(const WorkerId worker)
	{
		const auto it = m_peers.find(worker);
		return it != m_peers.end() ? &it->second : nullptr;
	}
}
