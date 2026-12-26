// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "link_port.h"

#include "base/signal.h"
#include "game_protocol/node_ticket.h"

#include <functional>
#include <limits>
#include <map>
#include <memory>

namespace mmo
{
	/// Creates a random number other than 0, false if there is no secure randomness.
	using TokenGenerator = std::function<bool(uint64& out)>;

	/// Somebody who has logged in at the hub.
	struct LinkMember
	{
		/// Never used again while the hub runs.
		uint64 number = 0;
		LinkCredentials credentials;
		BigNumber sessionKey;

		/// Where the connection of the login came from.
		String remoteAddress;

		/// Where it says that others reach it.
		String publicAddress;
		uint16 publicPort = 0;

		/// The version of its program.
		String build;
	};

	/// The address of the other side for logs and lists. Empty if its connection has broken off already.
	[[nodiscard]] String GetRemoteAddressText(const auth::Connection& connection);

	/// Which numbers a hub gives out, and whom it takes over from the one before.
	struct MemberNumbers
	{
		/// The first number to give out.
		uint64 first = 1;

		/// Whether somebody with this name had this number at the last hub, and may go on with it. Empty: nobody.
		std::function<bool(const String& name, uint64 number)> isKnown;
	};

	/// The side of the hub: everybody of one kind who has logged in, and the links to them. A link outlives its connection.
	///
	/// Main thread only.
	class LinkServer final : public NonCopyable
	{
	public:
		struct Settings
		{
			LinkKind kind = LinkKind::Worker;
			LinkHoldTimes hold;

			MemberNumbers numbers;

			/// The last number to give out.
			uint64 lastNumber = std::numeric_limits<uint64>::max() - 1;

			/// How many may be logged in at once.
			size_t maxMembers = std::numeric_limits<size_t>::max();
		};

		/// Takes a packet of a member, each one once and in order. Whoever did not send a sensible one gets another result than Pass.
		using Received = std::function<PacketParseResult(uint64 number, auth::IncomingPacket& packet)>;

	public:
		/// @param port Has to outlive this object.
		/// @param now Gets the current time.
		explicit LinkServer(LinkPort& port, CredentialsLookup lookup, std::function<GameTime()> now, const Settings& settings, Received received, const TokenGenerator& generate = &game::GenerateTicketId);

		~LinkServer() override;

	public:
		/// Fired when a process has logged in for the first time, not after an interruption.
		signal<void(const LinkMember& member)> joined;

		/// Fired instead of joined when a process of the last hub goes on here. It keeps its number, but not what was on the way to the last hub.
		signal<void(const LinkMember& member)> adopted;

		/// Fired once when a member is given up. Its link is gone already.
		signal<void(uint64 number)> lost;

	public:
		/// Whether somebody can log in. If not, there was no secure randomness.
		[[nodiscard]] bool IsUsable() const { return m_token != 0; }

		/// Gets the link to a member, or nullptr if there is none with this number.
		[[nodiscard]] LinkSession* Find(uint64 number) const;

		/// Gets a member, or nullptr if there is none with this number.
		[[nodiscard]] const LinkMember* FindMember(uint64 number) const;

		/// Whether a member is connected right now. If not, it is either away for a moment or there is none with this number.
		[[nodiscard]] bool IsConnected(uint64 number) const;

		/// Calls a function for every member, by number.
		void ForEach(const std::function<void(const LinkMember& member, LinkSession& session)>& callback) const;

		[[nodiscard]] size_t GetCount() const { return m_members.size(); }

		/// Ends the link to a member.
		void GiveUp(uint64 number, const char* reason);

		/// Checks the links. To be called several times a second.
		void Update();

		/// Closes everything, without any signal.
		/// @param saysGoodbye Whether the members are told that it is for good. If not, they wait for the next hub.
		void Stop(bool saysGoodbye = true);

	private:
		class Client;

		struct Entry
		{
			LinkMember member;

			/// Tells the processes that use this name one after the other apart.
			uint64 token = 0;

			/// Kept by whoever handles a packet of it as well.
			std::shared_ptr<LinkSession> session;

			/// The connection it uses now, or nullptr.
			Client* client = nullptr;
		};

		/// What somebody says about itself after the login.
		struct Greeting
		{
			uint64 token = 0;
			uint64 hubToken = 0;

			/// The number it had there, 0 without one.
			uint64 number = 0;
			uint64 lastReceived = 0;
			String publicAddress;
			uint16 publicPort = 0;
			String build;
		};

	private:
		/// @returns The number of the member, or 0 if it cannot be let in or go on.
		[[nodiscard]] uint64 Welcome(Client& client, const Greeting& greeting);

		/// Whether somebody comes from the last hub and may go on with its number.
		[[nodiscard]] bool MayAdopt(const Client& client, const Greeting& greeting) const;
		void OnConnectionLost(Client& client, LinkEnd end);

		/// Closes a connection from this side.
		void Drop(Client& client, LinkEnd end);

	private:
		LinkPort& m_port;
		CredentialsLookup m_lookup;
		std::function<GameTime()> m_now;
		Settings m_settings;
		Received m_received;
		uint64 m_token = 0;
		uint64 m_nextNumber;
		std::map<Client*, std::shared_ptr<Client>> m_clients;
		std::map<uint64, Entry> m_members;
	};
}
