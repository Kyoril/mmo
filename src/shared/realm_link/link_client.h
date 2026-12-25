// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "link_server.h"

#include "auth_protocol/auth_connector.h"

namespace mmo
{
	/// The side of the one who logs in at the hub, and keeps the link to it.
	///
	/// Main thread only.
	class LinkClient final : private auth::IConnectorListener, public NonCopyable
	{
	public:
		/// How long to wait before the next attempt to continue a link.
		static constexpr GameTime ReconnectInterval = constants::OneSecond;

		/// @param now Gets the current time.
		/// @param loginInterval How long to wait before the next attempt while there is no link yet.
		/// @param received Takes the packets of the hub, each one once and in order.
		explicit LinkClient(asio::io_service& io, std::function<GameTime()> now, LinkKind kind, LinkHoldTimes hold, GameTime loginInterval, LinkSession::Received received,
			TokenGenerator generate = &game::GenerateTicketId);

		~LinkClient() override;

	public:
		/// Fired when the hub has let this process in, not after an interruption.
		signal<void(uint64 number)> ready;

		/// Fired once when the hub is given up, or does not know this process any more. The link is gone already. There is
		/// no new attempt without another Login.
		signal<void()> lost;

	public:
		/// Connects, and goes on trying until the hub lets this process in.
		/// @param name The name in capital letters.
		/// @param passwordHash SHA1 of "NAME:PASSWORD", both in capital letters.
		/// @param publicAddress,publicPort Where others reach this process.
		void Login(const String& address, uint16 port, const String& name, const SHA1Hash& passwordHash, const String& publicAddress = "", uint16 publicPort = 0);

		/// Gets the link, or nullptr while this process is not logged in. It stays during an interruption.
		[[nodiscard]] LinkSession* GetSession() const { return m_session.get(); }

		/// Checks the connection and builds it again. To be called several times a second.
		void Update();

		/// Closes the connection, without any signal. The hub is told that it is on purpose.
		void Stop();

	private:
		bool connectionEstablished(bool success) override;
		void connectionLost() override;
		void connectionMalformedPacket() override;
		PacketParseResult connectionPacketReceived(auth::IncomingPacket& packet) override;

		void Connect();

		/// Closes the connection from this side.
		void Drop(LinkEnd end);
		void OnDisconnected(LinkEnd end);
		void GiveUp(const char* reason);
		void SendGreeting() const;
		[[nodiscard]] PacketParseResult OnResume(auth::IncomingPacket& packet);

	private:
		enum class State : uint8
		{
			/// Not told to log in yet, or done with the hub.
			Idle,
			Connecting,
			Login,

			/// Waiting for the answer of the hub to the greeting.
			Resume,
			Linked
		};

		asio::io_service& m_io;
		std::function<GameTime()> m_now;
		LinkKind m_kind;
		LinkHoldTimes m_hold;
		GameTime m_loginInterval;
		LinkSession::Received m_received;
		TokenGenerator m_generate;

		String m_address;
		uint16 m_port = 0;
		String m_name;
		SHA1Hash m_passwordHash{};
		String m_publicAddress;
		uint16 m_publicPort = 0;

		State m_state = State::Idle;

		/// Identifies this link, a new one for each.
		uint64 m_token = 0;

		/// Of the hub that let this process in, 0 before.
		uint64 m_hubToken = 0;
		uint64 m_number = 0;

		/// nullptr while there is no attempt.
		std::shared_ptr<auth::Connector> m_connector;
		GameTime m_lastAttempt = 0;

		/// Of the current connection.
		std::unique_ptr<LinkLoginClient> m_login;

		/// Exists from the first login on. Kept by whoever handles a packet of it as well.
		std::shared_ptr<LinkSession> m_session;
	};
}
