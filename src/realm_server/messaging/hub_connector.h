// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "link_session.h"
#include "message_bus.h"
#include "peer_links.h"

#include "auth_protocol/auth_connector.h"
#include "auth_protocol/srp_client.h"
#include "base/signal.h"

#include <memory>
#include <optional>

namespace mmo
{
	/// The side of a worker: logs in at the hub and keeps the link to it.
	///
	/// Main thread only.
	class HubConnector final : private auth::IConnectorListener, public NonCopyable
	{
	public:
		/// @param now Gets the current time.
		explicit HubConnector(asio::io_service& io, MessageBus& bus, std::function<GameTime()> now);

		~HubConnector() override;

	public:
		/// Fired once when the hub has let this worker in. The bus has the number of the worker and the way to the
		/// services, so whoever needs them can be created now.
		signal<void(WorkerId self)> ready;

		/// Fired once when the hub is given up, or does not know this worker any more. There is no new attempt.
		signal<void()> hubLost;

		/// Fired with all the other workers whenever one came or was lost, and after every interruption. Not before ready.
		signal<void(const std::vector<KnownPeer>& peers)> peersChanged;

	public:
		/// Connects, and goes on trying until the hub lets the worker in.
		/// @param name The name in capital letters.
		/// @param passwordHash SHA1 of "NAME:PASSWORD", both in capital letters.
		/// @param publicPeerAddress,peerPort Where other workers reach this one.
		void Login(const String& address, uint16 port, const String& name, const SHA1Hash& passwordHash, const String& publicPeerAddress, uint16 peerPort);

		/// Checks the connection and builds it again. To be called several times a second.
		void Update();

		/// Closes the connection, without any signal.
		void Stop();

	private:
		bool connectionEstablished(bool success) override;
		void connectionLost() override;
		void connectionMalformedPacket() override;
		PacketParseResult connectionPacketReceived(auth::IncomingPacket& packet) override;

		void Connect();

		/// Closes the connection from this side.
		void Drop();
		void OnDisconnected();
		void GiveUp(const char* reason);

		[[nodiscard]] PacketParseResult OnLogonChallenge(auth::IncomingPacket& packet);
		[[nodiscard]] PacketParseResult OnLogonProof(auth::IncomingPacket& packet);
		[[nodiscard]] PacketParseResult OnResume(auth::IncomingPacket& packet);
		[[nodiscard]] PacketParseResult OnPeers(auth::IncomingPacket& packet) const;

	private:
		static constexpr GameTime ReconnectInterval = constants::OneSecond;

		/// What is expected next.
		enum class State : uint8
		{
			/// Not told to log in yet, or done with the hub.
			Idle,
			Connecting,
			LogonChallenge,
			LogonProof,
			Resume,
			Linked
		};

		asio::io_service& m_io;
		MessageBus& m_bus;
		std::function<GameTime()> m_now;

		String m_address;
		uint16 m_port = 0;
		String m_name;
		SHA1Hash m_passwordHash{};
		String m_publicPeerAddress;
		uint16 m_peerPort = 0;

		State m_state = State::Idle;
		uint64 m_token = 0;

		/// Of the hub that let this worker in, 0 before.
		uint64 m_hubToken = 0;
		WorkerId m_worker = 0;

		/// nullptr while there is no attempt.
		std::shared_ptr<auth::Connector> m_connector;
		GameTime m_lastAttempt = 0;
		std::optional<auth::SrpClient> m_srp;

		/// Exists from the first login on.
		std::unique_ptr<LinkSession> m_session;
	};
}
