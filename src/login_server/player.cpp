// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "player.h"
#include "base/crash_context.h"
#include "database.h"
#include "realm_manager.h"
#include "player_manager.h"
#include "realm.h"
#include "strand_bound_database.h"

#include "base/clock.h"
#include "base/constants.h"
#include "base/sha1.h"
#include "base/weak_ptr_function.h"
#include "log/default_log_levels.h"

// For game::ProtocolVersion only. The login server never speaks the game protocol itself, but
// it is the one place a client presents its game protocol version, so it is the only place the
// mismatch can be caught before the client is handed a realm to talk to.
#include "game_protocol/game_protocol.h"

#include <algorithm>
#include <functional>

namespace mmo
{
	Player::Player(
		PlayerManager& playerManager,
		RealmManager& realmManager,
		AsyncDatabase& database, 
		std::shared_ptr<Client> connection, 
		const String & address)
		: m_manager(playerManager)
		, m_realmManager(realmManager)
		, m_connection(std::move(connection))
		, m_database(MakeStrandBoundDatabase(database, m_connection))
		, m_address(address)
		, m_connectedAt(GetAsyncTimeMs())
	{
		m_connection->setListener(*this);

		// Listen for connect packets
		RegisterPacketHandler(auth::client_login_packet::LogonChallenge, *this, &Player::HandleLogonChallenge);
		RegisterPacketHandler(auth::client_login_packet::ReconnectChallenge, *this, &Player::HandleLogonChallenge);
	}

	void Player::Kick(const std::optional<auth::SessionKickReason> reason)
	{
		// Logged here rather than by whoever asked for the kick: the account name is a std::string
		// owned by this session, and this is the strand that owns it.
		DLOG("Kicking player with account " << m_accountName << " (" << GetAccountId() << ")");

		// Sent before destroy(): the connection defers its shutdown while a write is in flight,
		// so this reaches the client ahead of the disconnect rather than racing it.
		if (reason)
		{
			SendKickNotice(*reason);
		}

		destroy();
	}

	void Player::PostKick(const std::optional<auth::SessionKickReason> reason)
	{
		// m_connection is assigned once in the constructor and never reassigned -- destroy()
		// closes it rather than releasing it -- which is what makes reading it from another
		// thread safe.
		auto self = shared_from_this();
		m_connection->Post([self, reason]() { self->Kick(reason); });
	}

	void Player::destroy()
	{
		// Tearing the same session down twice would erase it from the manager twice, and that
		// erase is guarded only by an assert -- in a release build it runs off the end of the
		// list. Two teardowns are ordinary now rather than exotic: displacement posts a kick to
		// every older session of an account, so two logins landing close together can each post
		// one at the same victim, and the victim's own connection may drop in between.
		//
		// Safe as a plain bool: destroy() only ever runs on the connection's strand.
		if (m_destroyed)
		{
			return;
		}
		m_destroyed = true;

		// Must run on the connection's strand: it tears down state that the connection's own
		// handlers touch. PlayerManager::KickPlayerByAccountId posts here rather than calling
		// directly for exactly that reason.
		m_connection->resetListener();

		// close(), not reset(). Dropping the shared_ptr leaves the connection alive -- the
		// outstanding async_read holds its own reference -- so the socket stayed open with a
		// null listener and the peer never saw a disconnect. Keeping the pointer for the
		// object's lifetime is also what lets PostKick read it from another thread.
		m_connection->close();

		m_manager.PlayerDisconnected(*this);
	}

	void Player::connectionLost()
	{
		ILOG("Client " << m_address << " disconnected");
		destroy();
	}

	void Player::connectionMalformedPacket()
	{
		ILOG("Client " << m_address << " sent malformed packet");
		destroy();
	}

	PacketParseResult Player::connectionPacketReceived(auth::IncomingPacket & packet)
	{
		const auto packetId = packet.GetId();
		const CrashContextScope crashContext("client packet 0x%02x from %s, account '%s'",
			static_cast<uint32>(packetId), m_address.c_str(), m_accountName.c_str());
		bool isValid = true;

		PacketHandler handler = nullptr;

		{
			// Lock packet handler access
			std::scoped_lock lock{ m_packetHandlerMutex };

			// Check for packet handlers
			const auto handlerIt = m_packetHandlers.find(packetId);
			if (handlerIt == m_packetHandlers.end())
			{
				WLOG("Packet 0x" << std::hex << static_cast<uint16>(packetId) << " is either unhandled or simply currently not handled");
				return PacketParseResult::Disconnect;
			}

			handler = handlerIt->second;
		}

		// Execute the packet handler and return the result
		return handler(packet);
	}

	void Player::SendAuthProof(auth::AuthResult result)
	{
		// Send proof packet to the client
		m_connection->sendSinglePacket([result, this](auth::OutgoingPacket& packet) {
			packet.Start(auth::login_client_packet::LogonProof);
			packet << io::write<uint8>(result);

			// If the login attempt succeeded, we also send the calculated M2 hash value to the
			// client, which will compare it against it's own calculated M2 hash just in case.
			if (result == auth::auth_result::Success)
			{
				// Send server-calculated M2 hash value so that the client can verify this as well
				packet << io::write_range(this->m_m2.begin(), this->m_m2.end());
			}

			packet.Finish();
		});
	}

	void Player::SendKickNotice(const auth::SessionKickReason reason)
	{
		m_connection->sendSinglePacket([reason](auth::OutgoingPacket& packet) {
			packet.Start(auth::login_client_packet::AccountKicked);
			packet << io::write<uint8>(reason);
			packet.Finish();
		});
	}

	void Player::SendRealmList()
	{
		m_connection->sendSinglePacket([this](auth::OutgoingPacket& packet) {
			packet.Start(mmo::auth::login_client_packet::RealmList);

			// Remember realm count position and write placeholder value
			const size_t realmCountPos = packet.Sink().Position();
			packet << io::write<uint16>(0);

			// The realm counter
			uint16 realmCount = 0;

			// Iterate through every realm and write it's data to the outgoing packet
			m_realmManager.ForEachRealm([&realmCount, &packet, this](Realm& realm) {
				// Skip this realm if it is not authenticated
				if (!realm.IsAuthentificated())
				{
					return;
				}

				// Skip realms the account is not allowed to see based on its feature requirements.
				if (!realm.IsVisibleTo(m_accountFeatureIds))
				{
					return;
				}

				// Skip a realm of several processes that has none for players right now.
				const std::optional<RealmAddress> address = realm.ChooseAddress(GetAccountId());
				if (!address)
				{
					return;
				}

				// Everyone sees the coarse population band; only game masters see the exact count,
				// since a low number on display keeps players from logging in at all.
				const uint32 playerCount = realm.GetPlayerCount();

				// Write realm data
				packet 
					<< io::write<uint32>(realm.GetRealmId())
					<< io::write_dynamic_range<uint8>(realm.GetRealmName())
					<< io::write_dynamic_range<uint8>(address->address)
					<< io::write<uint16>(address->port)
					<< io::write<uint8>(auth::GetRealmPopulation(playerCount, realm.GetCapacity()))
					<< io::write<uint32>(m_gmLevel > 0 ? playerCount : auth::HiddenRealmPlayerCount)
					;

				// Increase counter
				realmCount++;
			});

			// Now overwrite realm count with the actual realm count
			packet.Sink().Overwrite(realmCountPos, reinterpret_cast<const char*>(&realmCount), sizeof(realmCount));

			// Finish the packet
			packet.Finish();
		});
	}

	void Player::SendAccountFeatures(const std::vector<std::string>& featureKeys)
	{
		m_connection->sendSinglePacket([&featureKeys](auth::OutgoingPacket& packet) {
			packet.Start(auth::login_client_packet::AccountFeatures);

			packet << io::write<uint8>(static_cast<uint8>(std::min<size_t>(featureKeys.size(), 0xFF)));
			size_t written = 0;
			for (const auto& key : featureKeys)
			{
				if (written++ >= 0xFF)
				{
					break;
				}
				packet << io::write_dynamic_range<uint8>(key);
			}

			packet.Finish();
		});
	}

	void Player::RegisterPacketHandler(uint8 opCode, PacketHandler && handler)
	{
		std::scoped_lock lock{ m_packetHandlerMutex };

		auto it = m_packetHandlers.find(opCode);
		if (it == m_packetHandlers.end())
		{
			m_packetHandlers.emplace(std::make_pair(opCode, std::forward<PacketHandler>(handler)));
		}
		else
		{
			it->second = std::forward<PacketHandler>(handler);
		}
	}

	void Player::ClearPacketHandler(const uint8 opCode)
	{
		std::scoped_lock lock{ m_packetHandlerMutex };

		auto it = m_packetHandlers.find(opCode);
		if (it != m_packetHandlers.end())
		{
			m_packetHandlers.erase(it);
		}
	}

	PacketParseResult Player::HandleLogonChallenge(auth::IncomingPacket & packet)
	{
		// No longer handle these packets!
		ClearPacketHandler(auth::client_login_packet::LogonChallenge);
		ClearPacketHandler(auth::client_login_packet::ReconnectChallenge);

		// Read the packet data
		if (!(packet
			>> io::read<uint8>(m_version1)
			>> io::read<uint8>(m_version2)
			>> io::read<uint8>(m_version3)
			>> io::read<uint16>(m_build)
			>> io::read<uint32>(m_authProtocol)
			>> io::read<uint32>(m_gameProtocol)
			>> m_locale
			>> io::read_container<uint8>(m_accountName)))
		{
			WLOG("Client " << m_address << " sent a malformed logon challenge packet");
			return PacketParseResult::Disconnect;
		}

		// The client reports both protocol versions. The auth one guards this connection; the
		// game one is for the link it will have with a realm, which never sees this handshake
		// and cannot check it. That value used to be read and then ignored -- and nothing
		// downstream looked at it either, since the realm's AuthSession packet does not carry
		// it -- so a client with stale game packets logged in fine and came apart later, at a
		// character list or a movement update, with nothing in any log connecting the two.
		// This is the only point on the client's path where the mismatch is visible.
		if (m_authProtocol != auth::ProtocolVersion || m_gameProtocol != game::ProtocolVersion)
		{
			const bool authMismatch = m_authProtocol != auth::ProtocolVersion;

			// Both are reported when both differ, rather than sending the player away to
			// update once and meet the second complaint on the next attempt.
			if (authMismatch)
			{
				WLOG("Client " << m_address << " uses auth protocol version " << m_authProtocol
					<< ", this login server speaks " << auth::ProtocolVersion << " - rejecting");
			}
			if (m_gameProtocol != game::ProtocolVersion)
			{
				WLOG("Client " << m_address << " uses game protocol version " << m_gameProtocol
					<< ", this login server speaks " << game::ProtocolVersion << " - rejecting");
			}

			const uint32 reported = authMismatch ? m_authProtocol : m_gameProtocol;
			const uint32 expected = authMismatch ? auth::ProtocolVersion : game::ProtocolVersion;

			const auth::AuthResult versionResult = reported < expected ?
				auth::auth_result::FailVersionUpdate : auth::auth_result::FailVersionInvalid;
			m_connection->sendSinglePacket([versionResult](auth::OutgoingPacket& packet) {
				packet.Start(auth::login_client_packet::LogonChallenge);
				packet << io::write<uint8>(versionResult);
				packet.Finish();
				});

			return PacketParseResult::Pass;
		}

		// Write the login attempt to the logs
		ILOG("Received logon challenge for account " << m_accountName << "...");

		if (!m_manager.GetLoginAttempts().IsAllowed(m_address, m_accountName, GetAsyncTimeMs()))
		{
			WLOG("Too many failed logins for account " << m_accountName << " from " << m_address);
			m_connection->sendSinglePacket([](auth::OutgoingPacket& packet) {
				packet.Start(auth::login_client_packet::LogonChallenge);
				packet << io::write<uint8>(auth::auth_result::FailDbBusy);
				packet.Finish();
				});
			return PacketParseResult::Pass;
		}
		
		// RequestHandler
		std::weak_ptr<Player> weakThis{ shared_from_this() };
		auto handler = [weakThis](std::optional<AccountData> result) {
			if (auto strongThis = weakThis.lock())
			{
				// The temporary result
				auth::AuthResult authResult = auth::auth_result::FailWrongCredentials;
				SrpChallenge challenge;
				if (result)
				{
					if (result->banned == BanState::Temporarily)
					{
						WLOG("Account " << result->name << " is temporarily suspended!");
						authResult = auth::auth_result::FailSuspended;
					}
					else if(result->banned == BanState::Permanent)
					{
						WLOG("Account " << result->name << " is permanently banned!");
						authResult = auth::auth_result::FailBanned;
					}
					else
					{
						// Generate s and v bignumber values to calculate with
						BigNumber s, v;
						s.setHexStr(result->s);
						v.setHexStr(result->v);

						// Store account id
						strongThis->m_accountId.store(result->id, std::memory_order_relaxed);
						strongThis->m_gmLevel = result->gmLevel;

						// We are NOT banned so continue
						authResult = auth::auth_result::Success;

						strongThis->m_srp.emplace(std::move(s), std::move(v));
						challenge = strongThis->m_srp->GenerateChallenge();

						// Allow handling the logon proof packet now
						strongThis->RegisterPacketHandler(auth::client_login_packet::LogonProof, *strongThis.get(), &Player::HandleLogonProof);
					}
				}
				else
				{
					// Invalid account name display
					WLOG("Invalid account name " << strongThis->GetAccountName());
					strongThis->m_manager.GetLoginAttempts().OnFailed(strongThis->m_address, strongThis->m_accountName, GetAsyncTimeMs());
				}

				// Send packet with result
				strongThis->m_connection->sendSinglePacket([authResult, &strongThis, challenge = std::move(challenge)](auth::OutgoingPacket& packet) mutable {
					packet.Start(auth::login_client_packet::LogonChallenge);
					packet << io::write<uint8>(authResult);

					// On success, there are more data values to write
					if (authResult == auth::auth_result::Success)
					{
						// Write B with 32 byte length and g
						std::vector<uint8> B_ = challenge.B.asByteArray(32);
						packet
							<< io::write_range(B_.begin(), B_.end())
							<< io::write<uint8>(constants::srp::g.asUInt32());

						// Write N with 32 byte length
						const std::vector<uint8> N_ = constants::srp::N.asByteArray(32);
						packet << io::write_range(N_.begin(), N_.end());

						// Write s as a fixed 32-byte value. The client reads the salt into a
						// fixed 32-byte buffer, so a variable-length salt (asByteArray() strips
						// leading zero bytes) would misalign the read for any account whose salt
						// happens to have a high zero byte.
						const std::vector<uint8> s_ = challenge.s.asByteArray(32);
						packet << io::write_range(s_.begin(), s_.end());
					}

					packet.Finish();
				});
			}
		};

		// Execute. The name is passed by value: the request runs on the database thread, and a
		// client that disconnects right after the challenge destroys this Player before it does.
		m_database.asyncRequest(std::move(handler), &IDatabase::GetAccountDataByName, m_accountName);
		return PacketParseResult::Pass;
	}

	PacketParseResult Player::HandleLogonProof(auth::IncomingPacket & packet)
	{
		// No longer handle proof packet
		ClearPacketHandler(auth::client_login_packet::LogonProof);

		// Read packet data
		std::array<uint8, 32> rec_A;
		std::array<uint8, 20> rec_M1;
		if (!(packet
			>> io::read_range(rec_A.begin(), rec_A.end())
			>> io::read_range(rec_M1.begin(), rec_M1.end())
			))
		{
			WLOG("Account " << m_accountName << " sent a malformed logon proof packet (expected "
				<< rec_A.size() + rec_M1.size() << " payload bytes, got " << packet.GetSize() << ")");
			return PacketParseResult::Disconnect;
		}

		// Continue the SRP6 calculation based on data received from the client
		BigNumber A{ rec_A.data(), rec_A.size() };

		// SRP safeguard: abort if A % N == 0
		if ((A % constants::srp::N).isZero())
		{
			ELOG("[Logon Proof] SRP safeguard failed");
			return PacketParseResult::Disconnect;
		}

		// Guard: m_srp must have been initialised during challenge phase
		if (!m_srp)
		{
			ELOG("[Logon Proof] SRP state missing — no challenge was generated");
			return PacketParseResult::Disconnect;
		}

		// Asked again: many connections may have been given a challenge before the first of them failed.
		if (!m_manager.GetLoginAttempts().IsAllowed(m_address, m_accountName, GetAsyncTimeMs()))
		{
			WLOG("Too many failed logins for account " << m_accountName << " from " << m_address);
			SendAuthProof(auth::AuthResult::FailDbBusy);
			return PacketParseResult::Pass;
		}

		// Delegate all SRP6-A math to SrpServer
		auto srpResult = m_srp->VerifyProof(rec_A, rec_M1, m_accountName);

		// Proof result which will be sent to the client
		auth::AuthResult proofResult = auth::auth_result::FailWrongCredentials;

		if (srpResult)
		{
			m_m2 = srpResult->m2;
			m_sessionKey = srpResult->K;
			m_manager.GetLoginAttempts().OnSucceeded(m_address, m_accountName);

			// Published after the key is in place, so that another io thread scanning the session
			// list never sees this session as authenticated while the BigNumber is mid-assignment.
			m_authenticated.store(true, std::memory_order_release);

			// Handler method
			std::weak_ptr<Player> weakThis{ shared_from_this() };
			auto handler = [weakThis](const bool success)
			{
				if (const auto strongThis = weakThis.lock())
				{
					if (success)
					{
						// Add log entry about successful login as the hashes do indeed mach (and thus, so
						// do the passwords)
						ILOG("User " << strongThis->m_accountName << " successfully authenticated");

						// An account may hold only one live session. This runs here, after
						// PlayerLogin has rotated the account's session key, because that is the
						// point at which this session is unambiguously the winner: any older
						// session's key is now stale, so it could not enter a realm even if the
						// kick below were somehow missed.
						strongThis->m_manager.KickOtherSessionsForAccount(strongThis->GetAccountId(), *strongThis,
							auth::session_kick_reason::LoggedInElsewhere);
						strongThis->m_realmManager.NotifyAccountKicked(strongThis->GetAccountId(),
							auth::session_kick_reason::LoggedInElsewhere);

						// If the login attempt succeeded, then we will accept RealmList request packets from now
						// on to send the realm list to the client on manual request
						strongThis->RegisterPacketHandler(auth::client_login_packet::RealmList, *strongThis.get(), &Player::OnRealmList);
						strongThis->SendAuthProof(auth::AuthResult::Success);

						// Load the account's active features before sending the realm list, so realm
						// visibility can be filtered and the features can be pushed to the client.
						std::weak_ptr<Player> weakInner{ strongThis };
						auto featureHandler = [weakInner](std::vector<AccountFeature> features)
						{
							if (const auto inner = weakInner.lock())
							{
								inner->m_accountFeatureIds.clear();
								std::vector<std::string> featureKeys;
								featureKeys.reserve(features.size());
								for (const auto& feature : features)
								{
									inner->m_accountFeatureIds.insert(feature.id);
									featureKeys.push_back(feature.key);
								}

								// Push the active feature keys to the client...
								inner->SendAccountFeatures(featureKeys);

								// ...then send the (now filtered) realm list.
								inner->SendRealmList();
							}
						};

						strongThis->m_database.asyncRequestKeyed(strongThis->GetAccountId(), std::move(featureHandler), &IDatabase::GetActiveAccountFeatures, strongThis->GetAccountId());
					}
					else
					{
						strongThis->SendAuthProof(auth::AuthResult::FailDbBusy);
					}
				}
			};

			// Store session key in account database
			m_database.asyncRequestKeyed<void>(GetAccountId(), 
				std::bind(&IDatabase::PlayerLogin, std::placeholders::_1, GetAccountId(), srpResult->K.asHexStr(), m_address),
				std::move(handler));

			// Stop here since we wait for the database callback
			return PacketParseResult::Pass;
		}

		// Log error
		WLOG("Invalid password for account " << m_accountName);
		m_manager.GetLoginAttempts().OnFailed(m_address, m_accountName, GetAsyncTimeMs());

		std::weak_ptr<Player> weakThis2{ shared_from_this() };
		auto loginFailedDbHandler = [weakThis2, proofResult](const bool)
		{
			if (const auto strongThis = weakThis2.lock())
			{
				strongThis->SendAuthProof(proofResult);
			}
		};

		// Record the failed attempt. Everything is captured by value: the request runs on the
		// database thread and must not touch this Player, which is gone if the client disconnected.
		m_database.asyncRequestKeyed<void>(GetAccountId(),
			[accountId = GetAccountId(), address = m_address](auto&& database) { database->PlayerLoginFailed(accountId, address); },
			std::move(loginFailedDbHandler));

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::HandleReconnectChallenge(auth::IncomingPacket & packet)
	{
		// No longer handle proof packet
		ClearPacketHandler(auth::client_login_packet::LogonChallenge);
		ClearPacketHandler(auth::client_login_packet::ReconnectChallenge);

		// TODO: Handle this packet properly

		// Handle reconnect proof packet now
		RegisterPacketHandler(auth::client_login_packet::ReconnectProof, *this, &Player::HandleLogonProof);

		return PacketParseResult::Disconnect;
	}

	PacketParseResult Player::HandleReconnectProof(auth::IncomingPacket & packet)
	{
		// TODO: Handle this packet properly

		// Handle realm list packet now
		RegisterPacketHandler(auth::client_login_packet::RealmList, *this, &Player::OnRealmList);

		return PacketParseResult::Disconnect;
	}

	PacketParseResult Player::OnRealmList(auth::IncomingPacket & packet)
	{
		// TODO: apply a rate limiter so the client cannot spam this packet (DDOS attack)

		// Send the realm list with all currently connected realms in there
		SendRealmList();

		return PacketParseResult::Pass;
	}
}
