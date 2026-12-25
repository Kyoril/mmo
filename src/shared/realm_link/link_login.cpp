// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "link_login.h"

#include "game_protocol/game_protocol.h"
#include "log/default_log_levels.h"

#include <array>
#include <utility>

namespace mmo
{
	namespace
	{
		const char* GetKindName(const LinkKind kind)
		{
			return kind == LinkKind::Worker ? "worker" : "world node";
		}
	}

	LinkLoginServer::LinkLoginServer(std::shared_ptr<LinkConnection> connection, const LinkKind kind, CredentialsLookup lookup,
		std::function<void(const LinkCredentials&, const BigNumber&)> proven)
		: m_connection(std::move(connection))
		, m_kind(kind)
		, m_lookup(std::move(lookup))
		, m_proven(std::move(proven))
	{
	}

	PacketParseResult LinkLoginServer::HandlePacket(auth::IncomingPacket& packet)
	{
		if (m_state == State::Challenge && packet.GetId() == auth::realm_link_packet::LogonChallenge)
		{
			return OnChallenge(packet);
		}
		if (m_state == State::Proof && packet.GetId() == auth::realm_link_packet::LogonProof)
		{
			return OnProof(packet);
		}

		WLOG("Unexpected packet " << static_cast<uint32>(packet.GetId()) << " during the login of a " << GetKindName(m_kind));
		return PacketParseResult::Disconnect;
	}

	PacketParseResult LinkLoginServer::OnChallenge(auth::IncomingPacket& packet)
	{
		uint8 kind = 0;
		uint32 authProtocol = 0;
		uint32 gameProtocol = 0;
		if (!(packet >> io::read<uint8>(kind) >> io::read<uint32>(authProtocol) >> io::read<uint32>(gameProtocol) >> io::read_container<uint8>(m_name)) ||
			kind != static_cast<uint8>(m_kind))
		{
			return PacketParseResult::Disconnect;
		}

		if (authProtocol != auth::ProtocolVersion || gameProtocol != game::ProtocolVersion)
		{
			WLOG("The " << GetKindName(m_kind) << " " << m_name << " speaks auth protocol " << authProtocol << " and game protocol " << gameProtocol << ", this realm speaks "
				<< auth::ProtocolVersion << " and " << game::ProtocolVersion << " - rejecting");
			const bool isOlder = authProtocol != auth::ProtocolVersion ? authProtocol < auth::ProtocolVersion : gameProtocol < game::ProtocolVersion;
			SendResult(auth::realm_link_packet::LogonChallenge, isOlder ? auth::auth_result::FailVersionUpdate : auth::auth_result::FailVersionInvalid);
			return PacketParseResult::Disconnect;
		}

		m_state = State::Loading;
		m_lookup(m_kind, m_name, [this, alive = std::weak_ptr<bool>(m_alive)](const std::optional<LinkCredentials>& credentials)
		{
			if (!alive.expired())
			{
				SendChallenge(credentials);
			}
		});
		return PacketParseResult::Pass;
	}

	void LinkLoginServer::SendChallenge(const std::optional<LinkCredentials>& credentials)
	{
		if (!credentials)
		{
			WLOG("There is no " << GetKindName(m_kind) << " " << m_name);
			SendResult(auth::realm_link_packet::LogonChallenge, auth::auth_result::FailWrongCredentials);
			m_state = State::Done;
			m_connection->close();
			return;
		}

		BigNumber s;
		s.setHexStr(credentials->s);
		BigNumber v;
		v.setHexStr(credentials->v);
		m_credentials = *credentials;
		m_name = credentials->name;
		m_srp.emplace(std::move(s), std::move(v));
		m_state = State::Proof;
		m_connection->sendSinglePacket([challenge = m_srp->GenerateChallenge()](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_link_packet::LogonChallenge);
			packet
				<< io::write<uint8>(auth::auth_result::Success)
				<< io::write_range(challenge.B.asByteArray(32))
				<< io::write_range(challenge.s.asByteArray(32));
			packet.Finish();
		});
	}

	PacketParseResult LinkLoginServer::OnProof(auth::IncomingPacket& packet)
	{
		std::array<uint8, 32> A{};
		std::array<uint8, 20> M1{};
		if (!(packet >> io::read_range(A) >> io::read_range(M1)))
		{
			return PacketParseResult::Disconnect;
		}

		m_state = State::Done;
		const std::optional<SrpResult> login = m_srp->VerifyProof(A, M1, m_name);
		if (!login)
		{
			WLOG("The " << GetKindName(m_kind) << " " << m_name << " has a wrong password");
			SendResult(auth::realm_link_packet::LogonProof, auth::auth_result::FailWrongCredentials);
			return PacketParseResult::Disconnect;
		}

		m_connection->sendSinglePacket([&login](auth::OutgoingPacket& answer)
		{
			answer.Start(auth::realm_link_packet::LogonProof);
			answer << io::write<uint8>(auth::auth_result::Success) << io::write_range(login->m2);
			answer.Finish();
		});
		m_proven(m_credentials, login->K);
		return PacketParseResult::Pass;
	}

	void LinkLoginServer::SendResult(const uint8 packetId, const auth::AuthResult result) const
	{
		m_connection->sendSinglePacket([packetId, result](auth::OutgoingPacket& packet)
		{
			packet.Start(packetId);
			packet << io::write<uint8>(result);
			packet.Finish();
		});
	}

	LinkLoginClient::LinkLoginClient(std::shared_ptr<LinkConnection> connection, const LinkKind kind, String name, const SHA1Hash& passwordHash, std::function<void()> proven)
		: m_connection(std::move(connection))
		, m_kind(kind)
		, m_name(std::move(name))
		, m_srp(m_name, passwordHash)
		, m_proven(std::move(proven))
	{
	}

	void LinkLoginClient::Start() const
	{
		m_connection->sendSinglePacket([this](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_link_packet::LogonChallenge);
			packet
				<< io::write<uint8>(m_kind)
				<< io::write<uint32>(auth::ProtocolVersion)
				<< io::write<uint32>(game::ProtocolVersion)
				<< io::write_dynamic_range<uint8>(m_name);
			packet.Finish();
		});
	}

	PacketParseResult LinkLoginClient::HandlePacket(auth::IncomingPacket& packet)
	{
		if (m_state == State::Challenge && packet.GetId() == auth::realm_link_packet::LogonChallenge)
		{
			return OnChallenge(packet);
		}
		if (m_state == State::Proof && packet.GetId() == auth::realm_link_packet::LogonProof)
		{
			return OnProof(packet);
		}

		WLOG("Unexpected packet " << static_cast<uint32>(packet.GetId()) << " during the login at the realm");
		return PacketParseResult::Disconnect;
	}

	PacketParseResult LinkLoginClient::OnChallenge(auth::IncomingPacket& packet)
	{
		uint8 result = 0;
		if (!(packet >> io::read<uint8>(result)))
		{
			return PacketParseResult::Disconnect;
		}
		if (result == auth::auth_result::FailVersionUpdate || result == auth::auth_result::FailVersionInvalid)
		{
			ELOG("The realm speaks another protocol version than this " << GetKindName(m_kind) << " (auth " << auth::ProtocolVersion << ", game " << game::ProtocolVersion << ")");
			return PacketParseResult::Disconnect;
		}
		if (result != auth::auth_result::Success)
		{
			ELOG("The realm does not know a " << GetKindName(m_kind) << " " << m_name);
			return PacketParseResult::Disconnect;
		}

		std::array<uint8, 32> rawB{};
		std::array<uint8, 32> rawS{};
		if (!(packet >> io::read_range(rawB) >> io::read_range(rawS)))
		{
			return PacketParseResult::Disconnect;
		}

		BigNumber B;
		B.setBinary(rawB.data(), rawB.size());
		BigNumber s;
		s.setBinary(rawS.data(), rawS.size());
		m_srp.Calculate(B, s);

		m_state = State::Proof;
		m_connection->sendSinglePacket([this](auth::OutgoingPacket& answer)
		{
			answer.Start(auth::realm_link_packet::LogonProof);
			answer << io::write_range(m_srp.GetA().asByteArray(32)) << io::write_range(m_srp.GetProof());
			answer.Finish();
		});
		return PacketParseResult::Pass;
	}

	PacketParseResult LinkLoginClient::OnProof(auth::IncomingPacket& packet)
	{
		uint8 result = 0;
		SHA1Hash answer{};
		if (!(packet >> io::read<uint8>(result)))
		{
			return PacketParseResult::Disconnect;
		}
		if (result != auth::auth_result::Success)
		{
			ELOG("The realm refused the password of the " << GetKindName(m_kind) << " " << m_name);
			return PacketParseResult::Disconnect;
		}
		if (!(packet >> io::read_range(answer)) || answer != m_srp.GetExpectedAnswer())
		{
			ELOG("The realm does not know the password of the " << GetKindName(m_kind) << " " << m_name << ", it may be somebody else");
			return PacketParseResult::Disconnect;
		}

		m_state = State::Done;
		m_proven();
		return PacketParseResult::Pass;
	}
}
