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
		/// Fired when a hub has let this process in, not after an interruption.
		signal<void(uint64 number)> ready;

		/// Fired instead of ready, after lost, when another hub has taken this process over with the number it had. What was on the way to the last
		/// one is gone.
		signal<void(uint64 number)> adopted;

		/// Fired once when the hub is given up. The link is gone already. The attempts to reach it go on.
		signal<void()> lost;

		/// Fired once after lost, when it is certain that the hub has forgotten this process: it said goodbye, or whoever answers now does
		/// not know the link. This process logs in anew afterwards, unless it is stopped here.
		signal<void()> replaced;

	public:
		/// Connects, and goes on trying until the hub lets this process in, also when the hub is lost later.
		/// @param name The name in capital letters.
		/// @param passwordHash SHA1 of "NAME:PASSWORD", both in capital letters.
		/// @param publicAddress,publicPort Where others reach this process.
		void Login(const String& address, uint16 port, const String& name, const SHA1Hash& passwordHash, const String& publicAddress = "", uint16 publicPort = 0);

		/// Gets the link, or nullptr while this process is not logged in. It stays during an interruption.
		[[nodiscard]] LinkSession* GetSession() const { return m_session.get(); }

		/// Whether there is a connection to the hub now.
		[[nodiscard]] bool IsConnected() const { return m_state == State::Linked; }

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

		/// @param isForgotten Whether it is certain already that the hub does not know this process any more.
		void GiveUp(const char* reason, bool isForgotten);

		/// The next login is one of a new process.
		void StartAnew(GameTime nextAttempt);
		void SendGreeting() const;
		[[nodiscard]] PacketParseResult OnResume(auth::IncomingPacket& packet);

		/// Ends the link to the last hub, but not the connection to the new one.
		/// @returns false if whoever heard of it does not want to go on.
		[[nodiscard]] bool LeaveLastHub();

	private:
		enum class State : uint8
		{
			/// Not told to log in, or stopped.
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

		/// Of the hub that let this process in, 0 before. Kept when the hub is lost: its answer tells whether it is still the same.
		uint64 m_hubToken = 0;
		uint64 m_number = 0;

		/// nullptr while there is no attempt.
		std::shared_ptr<auth::Connector> m_connector;
		GameTime m_nextAttempt = 0;

		/// When the current connection was begun.
		GameTime m_connectingSince = 0;

		/// Whether some hub has let this process in since Login.
		bool m_wasIn = false;

		/// Failed attempts are logged once until one succeeds, they may go on for hours.
		bool m_isFailureLogged = false;

		/// Of the current connection.
		std::unique_ptr<LinkLoginClient> m_login;

		/// Exists from the first login on. Kept by whoever handles a packet of it as well.
		std::shared_ptr<LinkSession> m_session;
	};
}
