// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "link_session.h"
#include "worker_id.h"

#include "auth_protocol/srp_client.h"
#include "auth_protocol/srp_server.h"
#include "base/big_number.h"
#include "base/non_copyable.h"
#include "base/sha1.h"

#include <functional>
#include <memory>
#include <optional>

namespace mmo
{
	/// Who is at the other end of a link.
	enum class LinkKind : uint8
	{
		// Not 0: that is what a world server from before the links sends first.
		Worker = 1,
		Node = 2
	};

	/// What the hub knows about somebody who may log in.
	struct LinkCredentials
	{
		uint64 id = 0;
		String name;

		/// Salt and verifier of the password, as hexadecimal numbers.
		String s;
		String v;
	};

	/// Looks for somebody who may log in. Calls the function at once or later, with nothing if there is nobody with
	/// this name.
	using CredentialsLookup = std::function<void(LinkKind kind, const String& name, std::function<void(std::optional<LinkCredentials> credentials)> found)>;

	/// The side of the hub of one login, until name and password are proven.
	class LinkLoginServer final : public NonCopyable
	{
	public:
		/// @param proven Called once if the login succeeds, after the last packet of it was sent.
		explicit LinkLoginServer(std::shared_ptr<LinkConnection> connection, LinkKind kind, CredentialsLookup lookup,
			std::function<void(const LinkCredentials& credentials, const BigNumber& sessionKey)> proven);

		/// Handles a packet of the login.
		[[nodiscard]] PacketParseResult HandlePacket(auth::IncomingPacket& packet);

		/// Gets the name, as soon as the other side has said it.
		[[nodiscard]] const String& GetName() const { return m_name; }

	private:
		/// What is expected next.
		enum class State : uint8
		{
			Challenge,

			/// Nothing, the credentials are being looked for.
			Loading,
			Proof,
			Done
		};

		[[nodiscard]] PacketParseResult OnChallenge(auth::IncomingPacket& packet);
		[[nodiscard]] PacketParseResult OnProof(auth::IncomingPacket& packet);
		void SendChallenge(const std::optional<LinkCredentials>& credentials);
		void SendResult(uint8 packetId, auth::AuthResult result) const;

	private:
		std::shared_ptr<LinkConnection> m_connection;
		LinkKind m_kind;
		CredentialsLookup m_lookup;
		std::function<void(const LinkCredentials&, const BigNumber&)> m_proven;
		State m_state = State::Challenge;
		String m_name;
		LinkCredentials m_credentials;
		std::optional<SrpServer> m_srp;

		/// Is gone when the login is, for credentials that arrive late.
		std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
	};

	/// The side of the one who logs in at the hub.
	class LinkLoginClient final : public NonCopyable
	{
	public:
		/// @param name The name in capital letters.
		/// @param passwordHash SHA1 of "NAME:PASSWORD", both in capital letters.
		/// @param proven Called once if both sides know the password.
		explicit LinkLoginClient(std::shared_ptr<LinkConnection> connection, LinkKind kind, String name, const SHA1Hash& passwordHash, std::function<void()> proven);

		/// Sends the first packet.
		void Start() const;

		/// Handles a packet of the login.
		[[nodiscard]] PacketParseResult HandlePacket(auth::IncomingPacket& packet);

	private:
		/// What is expected next.
		enum class State : uint8
		{
			Challenge,
			Proof,
			Done
		};

		[[nodiscard]] PacketParseResult OnChallenge(auth::IncomingPacket& packet);
		[[nodiscard]] PacketParseResult OnProof(auth::IncomingPacket& packet);

	private:
		std::shared_ptr<LinkConnection> m_connection;
		LinkKind m_kind;
		String m_name;
		auth::SrpClient m_srp;
		std::function<void()> m_proven;
		State m_state = State::Challenge;
	};
}
