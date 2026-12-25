// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "link_login.h"

#include "auth_protocol/auth_server.h"

#include <functional>
#include <map>
#include <memory>
#include <utility>

namespace mmo
{
	/// A port for everything that links to this process. The first packet tells who comes, and who takes over from there.
	/// Has to outlive those who take the connections.
	///
	/// Main thread only.
	class LinkPort final : public NonCopyable
	{
	public:
		/// Takes a connection over. It has to set its own listener.
		/// @param first The first packet, not read yet.
		using Taker = std::function<PacketParseResult(const std::shared_ptr<auth::Connection>& connection, auth::IncomingPacket& first)>;

	public:
		/// Listens at once. Throws BindFailedException if the port is taken.
		/// @param now Gets the current time.
		explicit LinkPort(asio::io_service& io, std::function<GameTime()> now, uint16 port, const asio::ip::address& bindAddress);

		~LinkPort() override;

	public:
		/// Sets who takes those who log in with name and password, or nobody.
		void OnLogin(LinkKind kind, Taker taker);

		/// Sets who takes those who know a secret from the hub, or nobody.
		void OnPeer(LinkKind kind, Taker taker);

		/// Gets the port, for one that was given port 0.
		[[nodiscard]] uint16 GetPort() const { return m_server.GetPort(); }

		/// Closes connections that say nothing. To be called several times a second.
		void Update();

		/// Accepts nobody any more. Connections that were taken stay.
		void Stop();

	private:
		class Visitor;

		[[nodiscard]] PacketParseResult OnFirstPacket(Visitor& visitor, auth::IncomingPacket& packet);
		void SetTaker(uint8 packetId, LinkKind kind, Taker taker);

	private:
		std::function<GameTime()> m_now;
		auth::Server m_server;

		/// By the first packet and the kind.
		std::map<std::pair<uint8, uint8>, Taker> m_takers;

		/// Those who have said nothing yet.
		std::map<Visitor*, std::shared_ptr<Visitor>> m_visitors;
	};
}
