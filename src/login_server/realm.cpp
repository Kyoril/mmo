// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "realm.h"
#include "base/crash_context.h"
#include "database.h"
#include "session_check.h"
#include "strand_bound_database.h"

#include "base/constants.h"
#include "base/sha1.h"
#include "base/clock.h"
#include "base/weak_ptr_function.h"
#include "log/default_log_levels.h"

// For game::ProtocolVersion only -- see the equivalent include in player.cpp.
#include "game_protocol/game_protocol.h"

#include <algorithm>
#include <iomanip>
#include <functional>
#include <set>

namespace mmo
{
	Realm::Realm(
		RealmManager& realmManager, 
		AsyncDatabase& database, 
		std::shared_ptr<Client> connection, 
		const String & address,
		TimerQueue& timerQueue)
		: m_manager(realmManager)
		, m_connection(std::move(connection))
		, m_database(MakeStrandBoundDatabase(database, m_connection))
		, m_address(address)
		, m_authenticated(false)
		, m_pingTimeoutCountdown(timerQueue)
	{
		// Reminder: constructor might be called by multiple threads

		m_pingTimeoutConnection = m_pingTimeoutCountdown.ended.connect([this]() {
			// Check if the last ping is older than 1 minute
			if (GetAsyncTimeMs() - m_lastPing > constants::OneMinute)
			{
				// Connection timed out
				ILOG("Realm server " << m_address << " timed out");
				Destroy();
			}
			else
			{
				// Queue next ping check
				QueueNextPingTimeoutCheck();
			}
			});

		m_connection->setListener(*this);

		// Listen for connect packets
		RegisterPacketHandler(auth::realm_login_packet::LogonChallenge, *this, &Realm::HandleLogonChallenge);
	}

	void Realm::PostDestroy()
	{
		// m_connection is assigned once in the constructor and never reassigned -- Destroy()
		// closes it rather than releasing it -- which is what makes reading it from another
		// thread safe.
		auto self = shared_from_this();
		m_connection->Post([self]() { self->Destroy(); });
	}

	void Realm::Destroy()
	{
		// Tearing the same link down twice would erase it from the manager twice, and that erase
		// is guarded only by an assert -- in a release build it runs off the end of the list. Two
		// teardowns are reachable here: PostDestroy() (the shutdown handler) can already have
		// posted this call by the time the connection itself notices it was lost and calls
		// connectionLost() -> Destroy() directly, or vice versa.
		//
		// Safe as a plain bool: Destroy() only ever runs on the connection's strand.
		if (m_destroyed)
		{
			return;
		}
		m_destroyed = true;

		m_pingTimeoutCountdown.Cancel();
		m_authenticated = false;

		m_connection->resetListener();

		// close(), not reset(). Dropping the shared_ptr leaves the connection alive -- the
		// outstanding async_read holds its own reference -- so the socket stayed open with a null
		// listener and the realm never saw a disconnect. Keeping the pointer for the object's
		// lifetime is also what lets NotifyAccountKicked read it from another thread.
		m_connection->close();

		m_manager.RealmDisconnected(*this);
	}

	void Realm::connectionLost()
	{
		ILOG("Realm server " << m_address << " disconnected");
		Destroy();
	}

	void Realm::connectionMalformedPacket()
	{
		ILOG("Realm server " << m_address << " sent malformed packet");
		Destroy();
	}

	PacketParseResult Realm::connectionPacketReceived(auth::IncomingPacket & packet)
	{
		const CrashContextScope crashContext("realm packet 0x%02x from %s, realm '%s'",
			static_cast<uint32>(packet.GetId()), m_address.c_str(), m_realmName.c_str());
		const auto packetId = packet.GetId();
		bool isValid = true;

		PacketHandler handler = nullptr;

		{
			// Lock packet handler access
			std::scoped_lock lock{ m_packetHandlerMutex };

			// Check for packet handlers
			auto handlerIt = m_packetHandlers.find(packetId);
			if (handlerIt == m_packetHandlers.end())
			{
				WLOG("Packet 0x" << std::hex << (uint16)packetId << " is either unhandled or simply currently not handled");
				return PacketParseResult::Disconnect;
			}

			handler = handlerIt->second;
		}

		// Execute the packet handler and return the result
		return handler(packet);
	}

	void Realm::SendAuthProof(auth::AuthResult result)
	{
		// Send proof packet to the client
		m_connection->sendSinglePacket([result, this](auth::OutgoingPacket& packet) {
			packet.Start(auth::login_realm_packet::LogonProof);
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

	void Realm::SendAuthSessionResult(uint64 requestId, auth::AuthResult result, uint64 accountId, uint8 gmLevel, BigNumber sessionKey, const std::vector<std::string>& features)
	{
		if (result == auth::auth_result::Success)
		{
			// Hash matched, client has a valid session key and thus is able to sign in on the realm
			ILOG("Client successfully signed in on realm " << m_realmName << "...");
		}
		else
		{
			// Warn about this, as this might mean that someone is trying to log in on a realm without
			// having a valid session key.
			WLOG("Auth session hash mismatch, client could not sign in on realm " << m_realmName << "!");
		}

		// Send response packet to the realm server
		m_connection->sendSinglePacket([requestId, result, accountId, gmLevel, &sessionKey, &features](auth::OutgoingPacket& packet) {
			packet.Start(auth::login_realm_packet::ClientAuthSessionResponse);
			packet
				<< io::write<uint64>(requestId)
				<< io::write<uint8>(result);

			if (result == auth::auth_result::Success)
			{
				packet
					<< io::write<uint64>(accountId)
					<< io::write<uint8>(gmLevel)  // Add GM level to the packet
					<< io::write_dynamic_range<uint16>(sessionKey.asByteArray());

				// Append the account's active feature keys so the realm/world can query them.
				packet << io::write<uint8>(static_cast<uint8>(std::min<size_t>(features.size(), 0xFF)));
				size_t written = 0;
				for (const auto& feature : features)
				{
					if (written++ >= 0xFF)
					{
						break;
					}
					packet << io::write_dynamic_range<uint8>(feature);
				}
			}

			packet.Finish();
		});
	}

	void Realm::ReloadRequirements()
	{
		std::weak_ptr<Realm> weakThis{ shared_from_this() };
		auto handler = [weakThis](std::vector<RealmFeatureRequirement> requirements)
		{
			if (auto strongThis = weakThis.lock())
			{
				std::scoped_lock lock{ strongThis->m_requirementsMutex };
				strongThis->m_requirements = std::move(requirements);
			}
		};

		m_database.asyncRequestKeyed(m_realmId, std::move(handler), &IDatabase::GetRealmFeatureRequirements, m_realmId);
	}

	bool Realm::IsVisibleTo(const std::set<uint32>& accountFeatures) const
	{
		// Locked because ReloadRequirements replaces this vector from the database result
		// dispatcher, which runs on whichever io thread picks it up, while this is read from a
		// player's strand while building the realm list.
		std::scoped_lock lock{ m_requirementsMutex };

		for (const auto& requirement : m_requirements)
		{
			if (requirement.requireVisibility && accountFeatures.find(requirement.featureId) == accountFeatures.end())
			{
				return false;
			}
		}

		return true;
	}

	bool Realm::CanLoginWith(const std::set<uint32>& accountFeatures) const
	{
		// See IsVisibleTo.
		std::scoped_lock lock{ m_requirementsMutex };

		for (const auto& requirement : m_requirements)
		{
			// Logging in requires both login- and visibility-gated features.
			if ((requirement.requireLogin || requirement.requireVisibility) &&
				accountFeatures.find(requirement.featureId) == accountFeatures.end())
			{
				return false;
			}
		}

		return true;
	}

	void Realm::QueueNextPingTimeoutCheck()
	{
		// Once per minute we check that the last ping is not older than 1 minute, otherwise we consider the connection as lost
		m_pingTimeoutCountdown.SetEnd(GetAsyncTimeMs() + constants::OneMinute);
	}

	void Realm::NotifyAccountKicked(uint64 accountId, const auth::SessionKickReason reason)
	{
		if (!IsAuthentificated())
		{
			return;
		}

		// Posted, not sent directly. This is reached from RealmManager::NotifyAccountKicked, which
		// the REST ban handler and the duplicate-login displacement call on whichever io thread
		// served the request, while this connection's own handlers run on its strand -- and
		// sendSinglePacket touches the send buffer that flush() and the write completion handler
		// also touch.
		//
		// Posting to this strand is also what keeps a displaced account from taking its
		// replacement down with it. This packet and the ClientAuthSessionResponse that later
		// admits the new session travel the same connection in the order they were queued, so a
		// realm can never admit the new session first and then apply a kick meant for the old
		// ones. Splitting the broadcast onto its own channel would quietly break that.
		auto self = shared_from_this();
		m_connection->Post([self, accountId, reason]()
		{
			// A verification that is under way may have read the account before the ban, and its answer would follow this kick.
			// Not for a login elsewhere: it may be the very one that is verified.
			if (reason == auth::session_kick_reason::AccountBanned || reason == auth::session_kick_reason::AccountDeleted)
			{
				self->m_refusedUpTo[accountId] = self->m_lastVerification;
			}

			self->m_connection->sendSinglePacket([accountId, reason](auth::OutgoingPacket& packet) {
				packet.Start(auth::login_realm_packet::KickAccount);
				packet << io::write<uint64>(accountId) << io::write<uint8>(reason);
				packet.Finish();
				});
		});
	}

	void Realm::RegisterPacketHandler(uint8 opCode, PacketHandler && handler)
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

	void Realm::ClearPacketHandler(uint8 opCode)
	{
		std::scoped_lock lock{ m_packetHandlerMutex };

		auto it = m_packetHandlers.find(opCode);
		if (it != m_packetHandlers.end())
		{
			m_packetHandlers.erase(it);
		}
	}

	PacketParseResult Realm::HandleLogonChallenge(auth::IncomingPacket & packet)
	{
		// No longer handle these packets!
		ClearPacketHandler(auth::realm_login_packet::LogonChallenge);

		// Read the packet data
		if (!(packet
			>> io::read<uint8>(m_version1)
			>> io::read<uint8>(m_version2)
			>> io::read<uint8>(m_version3)
			>> io::read<uint16>(m_build)
			>> io::read<uint32>(m_authProtocol)
			>> io::read<uint32>(m_gameProtocol)
			>> io::read_container<uint8>(m_realmName)))
		{
			// Same reasoning as the world node's challenge in realm_server/sessions/world.cpp: a peer
			// that is short of the fields this read expects fails here rather than reaching
			// the version comparison below, and a bare Disconnect would tell nobody why.
			WLOG("Malformed logon challenge from a realm at " << m_address
				<< " - it may have been built against an older auth protocol than "
				<< auth::ProtocolVersion);
			return PacketParseResult::Disconnect;
		}

		// Write the login attempt to the logs
		ILOG("Received logon challenge for realm " << m_realmName << "...");

		// The realm reports its protocol versions and until now nothing looked at either, so a
		// realm built against a different revision of the login<->realm packets would authenticate
		// and then silently misread them -- KickAccount, for one, grew a reason byte. Refusing the
		// handshake turns that into one clear line in the log instead.
		//
		// The game protocol version is checked here too, even though this link never carries a
		// game packet. The login server is what hands clients a realm to connect to, and it is the
		// only party that sees both sides' game protocol version -- so it is the only one that can
		// tell that a realm is about to be given sessions it cannot actually serve.
		if (m_authProtocol != auth::ProtocolVersion || m_gameProtocol != game::ProtocolVersion)
		{
			const bool authMismatch = m_authProtocol != auth::ProtocolVersion;

			// Both are reported when both differ. Reporting only the first would have the
			// operator rebuild, reconnect, and meet the second one on the next attempt.
			if (authMismatch)
			{
				WLOG("Realm " << m_realmName << " uses auth protocol version " << m_authProtocol
					<< ", this login server speaks " << auth::ProtocolVersion << " - rejecting");
			}
			if (m_gameProtocol != game::ProtocolVersion)
			{
				WLOG("Realm " << m_realmName << " uses game protocol version " << m_gameProtocol
					<< ", this login server speaks " << game::ProtocolVersion << " - rejecting");
			}

			const uint32 reported = authMismatch ? m_authProtocol : m_gameProtocol;
			const uint32 expected = authMismatch ? auth::ProtocolVersion : game::ProtocolVersion;

			// Answers the challenge it asked for, not a proof: the realm is still waiting for a
			// LogonChallenge response and would not recognise anything else.
			const auth::AuthResult versionResult = reported < expected ?
				auth::auth_result::FailVersionUpdate : auth::auth_result::FailVersionInvalid;
			m_connection->sendSinglePacket([versionResult](auth::OutgoingPacket& outPacket) {
				outPacket.Start(auth::login_realm_packet::LogonChallenge);
				outPacket << io::write<uint8>(versionResult);
				outPacket.Finish();
			});

			return PacketParseResult::Disconnect;
		}

		// RequestHandler
		std::weak_ptr<Realm> weakThis{ shared_from_this() };
		auto handler = [weakThis](std::optional<RealmAuthData> result) {
			if (auto strongThis = weakThis.lock())
			{
				// The temporary result
				auth::AuthResult authResult = auth::auth_result::FailWrongCredentials;
				SrpChallenge challenge;
				if (result)
				{
					BigNumber s;
					s.setHexStr(result->s);
					BigNumber v;
					v.setHexStr(result->v);

					// Store realm infos
					strongThis->m_realmId = result->id;
					strongThis->m_realmName = result->name;
					strongThis->m_realmListAddress = result->ipAddress;
					strongThis->m_realmListPort = result->port;
					strongThis->SetCapacity(result->capacity);

					// We are NOT banned so continue
					authResult = auth::auth_result::Success;

					strongThis->m_srp.emplace(std::move(s), std::move(v));
					challenge = strongThis->m_srp->GenerateChallenge();

					// Allow handling the logon proof packet now
					strongThis->RegisterPacketHandler(auth::realm_login_packet::LogonProof, *strongThis.get(), &Realm::HandleLogonProof);
				}
				else
				{
					// Invalid account name display
					WLOG("Invalid realm name " << strongThis->GetRealmName());
				}

				// Send packet with result
				strongThis->m_connection->sendSinglePacket([authResult, &challenge](auth::OutgoingPacket& outPacket) {
					outPacket.Start(auth::login_realm_packet::LogonChallenge);
					outPacket << io::write<uint8>(authResult);

					// On success, there are more data values to write
					if (authResult == auth::auth_result::Success)
					{
						// Write B with 32 byte length and g
						std::vector<uint8> B_ = challenge.B.asByteArray(32);
						outPacket
							<< io::write_range(B_.begin(), B_.end())
							<< io::write<uint8>(constants::srp::g.asUInt32());

						// Write N with 32 byte length
						const std::vector<uint8> N_ = constants::srp::N.asByteArray(32);
						outPacket << io::write_range(N_.begin(), N_.end());

						// Write s as a fixed 32-byte value. The realm reads the salt into a
						// fixed 32-byte buffer, so a variable-length salt (asByteArray()
						// strips leading zero bytes) would break authentication for any
						// realm whose salt happens to have a high zero byte.
						const std::vector<uint8> s_ = challenge.s.asByteArray(32);
						outPacket << io::write_range(s_.begin(), s_.end());
					}

					outPacket.Finish();
				});
			}
		};

		// Execute. By value: the request runs on the database thread and may outlive this connection.
		m_database.asyncRequest(std::move(handler), &IDatabase::GetRealmAuthData, m_realmName);
		return PacketParseResult::Pass;
	}

	PacketParseResult Realm::HandleLogonProof(auth::IncomingPacket & packet)
	{
		// No longer handle proof packets from the realm server
		ClearPacketHandler(auth::realm_login_packet::LogonProof);

		// Read packet data
		std::array<uint8, 32> rec_A;
		std::array<uint8, 20> rec_M1;
		if (!(packet
			>> io::read_range(rec_A.begin(), rec_A.end())
			>> io::read_range(rec_M1.begin(), rec_M1.end())
			))
		{
			return PacketParseResult::Disconnect;
		}

		const std::optional<SrpResult> login = m_srp ? m_srp->VerifyProof(rec_A, rec_M1, m_realmName) : std::nullopt;

		// Proof result which will be sent to the client
		auth::AuthResult proofResult = auth::auth_result::FailWrongCredentials;

		if (login)
		{
			const BigNumber& K = login->K;
			m_m2 = login->m2;

			// Store the caluclated session key value internally for later use, also store it in the 
			// database maybe.
			m_sessionKey = K;

			// Handler method
			std::weak_ptr<Realm> weakThis{ shared_from_this() };
			auto handler = [weakThis](bool success)
			{
				if (auto strongThis = weakThis.lock())
				{
					if (success)
					{
						// Add log entry about successful login as the hashes do indeed mach (and thus, so
						// do the passwords)
						ILOG("Realm server " << strongThis->m_realmName << " successfully authenticated");
						strongThis->AcceptRealmPackets();
						strongThis->m_lastPing = GetAsyncTimeMs();
						strongThis->QueueNextPingTimeoutCheck();

						// Load this realm's feature requirements so we can gate visibility and login.
						strongThis->ReloadRequirements();

						// If the login attempt succeeded, then we will accept RealmList request packets from now
						// on to send the realm list to the client on manual request
						//strongThis->RegisterPacketHandler(auth::client_packet::RealmList, std::bind(&Realm::HandleRealmList, strongThis.get(), std::placeholders::_1));
						strongThis->SendAuthProof(auth::AuthResult::Success);
					}
					else
					{
						strongThis->SendAuthProof(auth::AuthResult::FailDbBusy);
					}
				}
			};

			// Build version string for database (cast to uint16 as ostringstream would otherwise treat uint8
			// numbers as ascii character letters!)
			std::ostringstream versionBuilder;
			versionBuilder 
				<< static_cast<uint16>(m_version1) 
				<< "." 
				<< static_cast<uint16>(m_version2)
				<< "." 
				<< static_cast<uint16>(m_version3)
				<< "." 
				<< m_build;

			// Store session key in account database
			m_database.asyncRequestKeyed<void>(m_realmId, 
				std::bind(&IDatabase::RealmLogin, std::placeholders::_1, m_realmId, K.asHexStr(), m_address, versionBuilder.str()),
				std::move(handler));

			// Stop here since we wait for the database callback
			return PacketParseResult::Pass;
		}
		else
		{
			// Log error
			WLOG("Invalid password for realm " << m_realmName);
		}

		// Send proof result
		SendAuthProof(proofResult);

		return PacketParseResult::Pass;
	}

	PacketParseResult Realm::OnClientAuthSession(auth::IncomingPacket & packet)
	{
		// Read the packet data
		uint64 requestId;
		std::string accountName;
		uint32 clientSeed;
		uint32 serverSeed;
		SHA1Hash clientHash;

		if (!(packet
			>> io::read<uint64>(requestId)
			>> io::read_container<uint8>(accountName)
			>> io::read<uint32>(clientSeed)
			>> io::read<uint32>(serverSeed)
			>> io::read_range(clientHash)))
		{
			// Failed to read packet correctly, disconnect
			return PacketParseResult::Disconnect;
		}

		// Database handler method will validate the client hash
		std::weak_ptr<Realm> weakThis{ shared_from_this() };
		auto handler = [weakThis, requestId, accountName, clientSeed, serverSeed, clientHash, verification = ++m_lastVerification](std::optional<AccountAuthData> result)
		{
			if (auto strongThis = weakThis.lock())
			{
				// This will store the session key
				BigNumber sessionKey;
				uint64 accountId = 0;
				uint8 gmLevel = 0;
				std::vector<std::string> featureKeys;

				// The result that will be sent
				auth::AuthResult authResult = auth::auth_result::Success;
				if (result.has_value())
				{
					accountId = result->id;
					gmLevel = result->gmLevel;

					// Reconstruct the client hash to verify that the data sent is valid
					HashGeneratorSha1 gen;
					gen.update(accountName.data(), accountName.length());
					gen.update(serverSeed);
					gen.update(clientSeed);
					Sha1_Add_BigNumbers(gen, { BigNumber(result->sessionKey) });
					SHA1Hash checkHash = gen.finalize();

					if (const SessionCheck check = CheckSession(*result, checkHash, clientHash); check != SessionCheck::Valid)
					{
						if (check != SessionCheck::WrongProof)
						{
							WLOG("Account " << accountName << (check == SessionCheck::Banned ? " is banned" : " has no session")
								<< " and can not sign in on realm " << strongThis->m_realmName);
						}
						authResult = auth::auth_result::FailNoAccess;
					}
					else if (const auto refused = strongThis->m_refusedUpTo.find(accountId); refused != strongThis->m_refusedUpTo.end() && verification <= refused->second)
					{
						WLOG("Account " << accountName << " was banned or deleted while it signed in on realm " << strongThis->m_realmName);
						authResult = auth::auth_result::FailNoAccess;
					}
					else
					{
						// Build the set of active feature ids and the key list to forward.
						std::set<uint32> featureIds;
						for (const auto& feature : result->features)
						{
							featureIds.insert(feature.id);
							featureKeys.push_back(feature.key);
						}

						// Gate login on this realm's feature requirements.
						if (!strongThis->CanLoginWith(featureIds))
						{
							WLOG("Account " << accountName << " is missing a required feature to log in to realm " << strongThis->m_realmName);
							authResult = auth::auth_result::FailNoAccess;
							featureKeys.clear();
						}
						else
						{
							// Store the session key on match
							sessionKey.setHexStr(result->sessionKey);
						}
					}
				}
				else
				{
					authResult = auth::auth_result::FailWrongCredentials;
				}

				// Send the response
				strongThis->SendAuthSessionResult(requestId, authResult, accountId, gmLevel, sessionKey, featureKeys);
			}
		};

		// Now do a database request by account name to retrieve the session key and feature data
		m_database.asyncRequest(std::move(handler), &IDatabase::GetAccountAuthData, std::move(accountName));

		return PacketParseResult::Pass;
	}

	void Realm::AcceptRealmPackets()
	{
		m_authenticated = true;
		RegisterPacketHandler(auth::realm_login_packet::ClientAuthSession, *this, &Realm::OnClientAuthSession);
		RegisterPacketHandler(auth::realm_login_packet::Ping, *this, &Realm::OnPing);
		RegisterPacketHandler(auth::realm_login_packet::AccountDeletionsRequest, *this, &Realm::OnAccountDeletionsRequest);
		RegisterPacketHandler(auth::realm_login_packet::Workers, *this, &Realm::OnWorkers);
	}

	void Realm::SetAuthenticatedForTest(const uint32 realmId, const std::string& address, const uint16 port)
	{
		m_realmId = realmId;
		m_realmListAddress = address;
		m_realmListPort = port;
		AcceptRealmPackets();
	}

	void Realm::NotifyAccountDeletionsAvailable()
	{
		if (!IsAuthentificated())
		{
			return;
		}

		// Posted for the same reason as NotifyAccountKicked.
		m_connection->Post([self = shared_from_this()]()
		{
			self->m_connection->sendSinglePacket([](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::login_realm_packet::AccountDeletionsAvailable);
				packet.Finish();
			});
		});
	}

	PacketParseResult Realm::OnAccountDeletionsRequest(auth::IncomingPacket& packet)
	{
		auth::AccountDeletionPosition last;
		if (!(packet >> last))
		{
			return PacketParseResult::Disconnect;
		}

		// If the database fails, nothing is sent. The realm asks again after a while.
		m_database.asyncRequest([weakThis = weak_from_this()](const auth::AccountDeletionBatch& batch)
		{
			if (const auto strongThis = weakThis.lock())
			{
				strongThis->m_connection->sendSinglePacket([&batch](auth::OutgoingPacket& outPacket)
				{
					outPacket.Start(auth::login_realm_packet::AccountDeletions);
					outPacket << batch;
					outPacket.Finish();
				});
			}
		}, &IDatabase::GetAccountDeletions, last, auth::AccountDeletionBatchSize);
		return PacketParseResult::Pass;
	}

	std::optional<RealmAddress> Realm::ChooseAddress(const uint64 accountId)
	{
		return m_workers.IsDistributed() ? m_workers.Choose(accountId) : RealmAddress{ m_realmListAddress, m_realmListPort };
	}

	PacketParseResult Realm::OnWorkers(auth::IncomingPacket& packet)
	{
		auth::RealmWorkerList list;
		if (!(packet >> list))
		{
			ELOG("Realm " << m_realmName << " sent a list of workers that cannot be read");
			return PacketParseResult::Disconnect;
		}

		m_workers.Set(std::move(list.workers));
		return PacketParseResult::Pass;
	}

	PacketParseResult Realm::OnPing(auth::IncomingPacket& packet)
	{
		m_lastPing = GetAsyncTimeMs();

		// Newer realm servers append their current connected player count to the ping. Tolerate
		// older realms (or a body-less ping) by simply keeping the previous value on read failure.
		uint32 playerCount = 0;
		if (packet >> io::read<uint32>(playerCount))
		{
			m_playerCount = playerCount;
		}

		return PacketParseResult::Pass;
	}
}
