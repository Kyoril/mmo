// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "login_connector.h"

#include "sessions/player_manager.h"
#include "services/directory/directory_messages.h"
#include "version.h"

#include "base/constants.h"
#include "base/timer_queue.h"
#include "base/clock.h"
#include "game_protocol/game_protocol.h"
#include "log/default_log_levels.h"

namespace mmo
{
	LoginConnector::LoginConnector(asio::io_service & io, TimerQueue& queue, PlayerManager& playerManager, MessageBus& messageBus)
		: auth::Connector(std::make_unique<asio::ip::tcp::socket>(io), nullptr)
		, m_ioService(io)
		, m_timerQueue(queue)
		, m_playerManager(playerManager)
		, m_messageBus(messageBus)
		, m_willTerminate(false)
		, m_pingCountdown(queue)
	{
		m_pingConnection = m_pingCountdown.ended.connect([this]() {
			// Send a ping packet to the server, including the current connected player count so the
			// login server can track concurrency for the admin dashboard.
			const uint32 playerCount = static_cast<uint32>(m_playerManager.GetPlayerCount());
			sendSinglePacket([playerCount](auth::OutgoingPacket& packet)
				{
					packet.Start(auth::realm_login_packet::Ping);
					packet << io::write<uint32>(playerCount);
					packet.Finish();
				});
			// Queue next ping
			QueueNextPing();
			});
	}

	bool LoginConnector::connectionEstablished(bool success)
	{
		if (success)
		{
			// Register default packet handlers
			RegisterPacketHandler(mmo::auth::login_realm_packet::LogonChallenge, *this, &LoginConnector::OnLogonChallenge);

			// Send the auth packet
			sendSinglePacket([&](auth::OutgoingPacket &packet)
			{
				// Initialize packet using the op code
				packet.Start(auth::realm_login_packet::LogonChallenge);

				// Write the actual packet content
				packet
					<< io::write<uint8>(mmo::Major)	// Version
					<< io::write<uint8>(mmo::Minor)
					<< io::write<uint8>(mmo::Build)
					<< io::write<uint16>(mmo::Revision)
					<< io::write<uint32>(auth::ProtocolVersion)
					<< io::write<uint32>(game::ProtocolVersion)
					<< io::write_dynamic_range<uint8>(m_realmName);

				// Finish packet and send it
				packet.Finish();
			});
		}
		else
		{
			// Connection error!
			ELOG("Could not connect to the login server at " << m_loginAddress << ":" << m_loginPort << 
				"! Will try to reconnect in a few seconds...");
			QueueReconnect();
		}

		return true;
	}

	void LoginConnector::connectionLost()
	{
		// Notify the user
		ELOG("Connection to the login server has been lost!");
		m_pingCountdown.Cancel();

		// Cancel all pending client auth session requests
		{
			std::scoped_lock lock{ m_authSessionReqMutex };

			const BigNumber emptyKey = { 0 };
			const std::vector<std::string> emptyFeatures;

			// Execute all callbacks with "false" result
			for (const auto& pair : m_pendingClientAuthSessionReqs)
			{
				pair.second.callback(false, 0, 0, emptyKey, emptyFeatures);
			}

			// Finally clear pending requests
			m_pendingClientAuthSessionReqs.clear();
		}

		// Reset authentication status
		Reset();

		// Queue reconnect timer
		QueueReconnect();
	}

	void LoginConnector::connectionMalformedPacket()
	{
		ELOG("Received a malformed packet from login server!");

		// Reset authentication status
		Reset();

		QueueReconnect();
	}

	PacketParseResult LoginConnector::connectionPacketReceived(auth::IncomingPacket & packet)
	{
		return HandleIncomingPacket(packet);
	}

	bool LoginConnector::QueueClientAuthSession(const std::string& accountName, uint32 clientSeed, uint32 serverSeed, const SHA1Hash& clientHash, ClientAuthSessionCallback callback)
	{
		// TODO: If we are currently not connected or not yet authenticated, it might be a good idea
		// to put the request into a queue that is executed on successful reconnect authentication?
		// For now, the plan is to let all pending auth sessions fail on disconnect and return false
		// for new queue requests.

		// Check for active connection
		if (!IsConnected())
		{
			// Not yet supported, so just fail in this case
			return false;
		}

		// Check for valid session key
		if (m_sessionKey.isZero())
		{
			// Not yet supported, so just fail in this case
			return false;
		}

		// Create a pending request entry
		{
			std::scoped_lock lock{ m_authSessionReqMutex };

			// Generate request id
			const uint64 requestId = m_clientAuthSessionReqIdGen.GenerateId();

			// Setup request entry
			ClientAuthSessionRequest req
			{
				accountName,
				clientSeed,
				serverSeed,
				clientHash,
				std::move(callback)
			};

			// Assign pending request with new id
			m_pendingClientAuthSessionReqs[requestId] = std::move(req);

			// Send packet to the login server
			sendSinglePacket([&accountName, clientSeed, serverSeed, &clientHash, requestId](auth::OutgoingPacket& packet) {
				packet.Start(auth::realm_login_packet::ClientAuthSession);
				packet
					<< io::write<uint64>(requestId)
					<< io::write_dynamic_range<uint8>(accountName)
					<< io::write<uint32>(serverSeed)
					<< io::write<uint32>(clientSeed)
					<< io::write_range(clientHash);
				packet.Finish();
			});
		}

		// Successfully queued client auth session request
		return true;
	}

	void LoginConnector::DoSRP6ACalculation()
	{
		// Generate a
		m_a.setRand(19 * 8);
		assert(m_a.asUInt32() > 0);

		// Hash generator
		HashGeneratorSha1 gen;

		// Calculate x
		gen.update((const char*)m_s.asByteArray().data(), m_s.getNumBytes());
		gen.update((const char*)m_authHash.data(), m_authHash.size());
		SHA1Hash xHash = gen.finalize();
		m_x.setBinary(xHash.data(), xHash.size());

		// Calculate v
		m_v = constants::srp::g.modExp(m_x, constants::srp::N);

		// Calculate A
		m_A = constants::srp::g.modExp(m_a, constants::srp::N);

		// Calculate u
		SHA1Hash uHash = Sha1_BigNumbers({ m_A, m_B });
		m_u.setBinary(uHash.data(), uHash.size());

		// Calcualte S
		BigNumber k{ 3 };
		m_S = (m_B - k * constants::srp::g.modExp(m_x, constants::srp::N)).modExp((m_a + m_u * m_x), constants::srp::N);
		assert(m_S.asUInt32() > 0);

		// Calculate proof hashes M1 (client) and M2 (server)
		
		// Split it into 2 seperate strings, interleaved
		// Leave space for terminating 0
		char S1[16 + 1], S2[16 + 1];
		auto arrS = m_S.asByteArray(32);
		for (uint32 i = 0; i < 16; i++) 
		{
			S1[i] = arrS[i * 2];
			S2[i] = arrS[i * 2 + 1];
		}

		// Calculate the hash for each string
		gen.update((const char*)S1, 16);
		SHA1Hash S1hash = gen.finalize();
		gen.update((const char*)S2, 16);
		SHA1Hash S2hash = gen.finalize();

		// Re-combine them to form the session key
		uint8 S_hash[40];
		for (uint32 i = 0; i < 20; i++) 
		{
			S_hash[i * 2] = S1hash[i];
			S_hash[i * 2 + 1] = S2hash[i];
		}

		// Store the session key as BigNumber so that we can use it for 
		// calculations later on.
		m_sessionKey.setBinary((uint8*)S_hash, 40);
		
		// Generate hash of plain username
		gen.update((const char*)m_realmName.c_str(), m_realmName.size());
		SHA1Hash userhash2 = gen.finalize();

		// Generate N and g hashes
		SHA1Hash Nhash = Sha1_BigNumbers({ constants::srp::N });
		SHA1Hash ghash = Sha1_BigNumbers({ constants::srp::g });

		// Combine N and g hash like this: (N ^ g)
		uint8 Ng_hash[20];
		for (uint32 i = 0; i < 20; i++) Ng_hash[i] = Nhash[i] ^ ghash[i];

		// Convert hashes into bignumbers so we can calculate easier
		BigNumber t_acc{ userhash2.data(), userhash2.size() };
		BigNumber t_Ng_hash{ Ng_hash, 20 };

		// Caluclate M1 hash sent to the server
		Sha1_Add_BigNumbers(gen, { t_Ng_hash, t_acc, m_s, m_A, m_B});
		gen.update((const char*)S_hash, 40);
		M1hash = gen.finalize();

		// Calculate M2 hash to store for later comparison on server answer
		Sha1_Add_BigNumbers(gen, { m_A });
		gen.update((const char*)M1hash.data(), M1hash.size());
		gen.update((const char*)S_hash, 40);
		M2hash = gen.finalize();
	}

	PacketParseResult LoginConnector::OnLogonChallenge(auth::Protocol::IncomingPacket & packet)
	{
		// No longer accept LogonChallenge packets from the login server during this session
		ClearPacketHandler(auth::login_realm_packet::LogonChallenge);

		// Read the response code
		uint8 result = 0;
		packet >> io::read<uint8>(result);

		// If it was successful, read additional server data
		if (result == auth::auth_result::Success)
		{
			// Read B number
			std::array<uint8, 32> B;
			packet >> io::read_range(B);
			m_B.setBinary(B.data(), B.size());

			// Read and verify g
			uint8 g = 0;
			packet >> io::read<uint8>(g);
			assert(g == constants::srp::g.asUInt32());

			// Read and verify N
			std::array<uint8, 32> N;
			packet >> io::read_range(N);
			BigNumber numN{ N.data(), N.size() };
			assert(numN == constants::srp::N);

			// Read s (salt)
			std::array<uint8, 32> s;
			packet >> io::read_range(s);
			m_s.setBinary(s.data(), s.size());

			// Do srp6a calculations
			DoSRP6ACalculation();

			// Accept LogonProof packets from the login server from here on
			RegisterPacketHandler(auth::login_realm_packet::LogonProof, *this, &LoginConnector::OnLogonProof);

			// Send response packet
			sendSinglePacket([&](auth::OutgoingPacket &packet)
			{
				// Proof packet contains only A and M1 hash value
				packet.Start(auth::realm_login_packet::LogonProof);
				// A must be sent as a fixed 32-byte value. asByteArray() without a minimum
				// size strips leading zero bytes (~1/256 logins), which would shorten the
				// payload and misalign the login server's fixed-size read of A and M1.
				packet << io::write_range(m_A.asByteArray(32));
				packet << io::write_range(M1hash);
				packet.Finish();
			});
		}
		else
		{
			OnLoginError(static_cast<auth::AuthResult>(result));
			return PacketParseResult::Disconnect;
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult LoginConnector::OnLogonProof(auth::IncomingPacket & packet)
	{
		// No longer accept LogonProof packets from the login server during this session
		ClearPacketHandler(auth::login_realm_packet::LogonProof);

		// Read the response code
		uint8 result = 0;
		packet >> io::read<uint8>(result);

		// If the response is "Success"...
		if (result == auth::auth_result::Success)
		{
			// Read server-calculated M2 hash for comparison
			SHA1Hash serverM2;
			packet >> io::read_range(serverM2);

			// Check that both match
			if (std::equal(M2hash.begin(), M2hash.end(), serverM2.begin()))
			{
				ILOG("Successfully authenticated at the login server! Players should now be ready to play on this realm!");

				// Register required packet handlers
				RegisterPacketHandler(auth::login_realm_packet::ClientAuthSessionResponse, *this, &LoginConnector::OnClientAuthSessionResponse);
				RegisterPacketHandler(auth::login_realm_packet::KickAccount, *this, &LoginConnector::OnKickAccount);
				RegisterPacketHandler(auth::login_realm_packet::Pong, *this, &LoginConnector::OnPong);
				RegisterPacketHandler(auth::login_realm_packet::AccountDeletions, *this, &LoginConnector::OnAccountDeletions);
				RegisterPacketHandler(auth::login_realm_packet::AccountDeletionsAvailable, [this](auth::IncomingPacket&)
				{
					deletionsAvailable();
					return PacketParseResult::Pass;
				});

				QueueNextPing();
				m_isLoggedIn = true;
				deletionsAvailable();
			}
			else
			{
				// Output error code in chat before terminating the application
				ELOG("[Login Server] Could not authenticate realm at login server, hash mismatch detected!");
				QueueReconnect();

				return PacketParseResult::Disconnect;
			}
		}
		else
		{
			OnLoginError(static_cast<auth::AuthResult>(result));
			return PacketParseResult::Disconnect;
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult LoginConnector::OnClientAuthSessionResponse(auth::IncomingPacket & packet)
	{
		// Read response
		uint64 requestId = 0;
		uint8 result = 0;
		uint64 accountId = 0;
		uint8 gmLevel = 0;
		
		if (!(packet
			>> io::read<uint64>(requestId)
			>> io::read<uint8>(result)))
		{
			ELOG("Failed to read ClientAuthSessionResponse packet from login server!");
			return PacketParseResult::Disconnect;
		}

		// Read account id on success
		if (result == auth::auth_result::Success)
		{
			if (!(packet 
				>> io::read<uint64>(accountId)
				>> io::read<uint8>(gmLevel)))
			{
				ELOG("Failed to read ClientAuthSessionResponse packet from login server!");
				return PacketParseResult::Disconnect;
			}
		}

		// Check for valid result code
		if (result >= auth::auth_result::Count_)
		{
			WLOG("Received unknown or invalid client auth session result code from login server!");
			return PacketParseResult::Disconnect;
		}

		// The callback for the request if there is any
		ClientAuthSessionCallback callback = nullptr;

		// Will store the session key on success packet
		BigNumber sessionKey;

		// Will store the active account feature keys on success packet
		std::vector<std::string> features;

		// This scope exists to minimize the time of the lock
		{
			// Find the respective pending request
			std::scoped_lock lock{ m_authSessionReqMutex };

			// Find pending auth request
			auto it = m_pendingClientAuthSessionReqs.find(requestId);
			if (it == m_pendingClientAuthSessionReqs.end())
			{
				ELOG("Received unknown request id from login server!");
				return PacketParseResult::Pass;
			}

			// Try to read the session key and feature list
			if (result == auth::auth_result::Success)
			{
				std::vector<uint8> sessionKeyData;
				if (!(packet >> io::read_container<uint16>(sessionKeyData)))
				{
					ELOG("Failed to read ClientAuthSessionResponse packet from login server!");
					return PacketParseResult::Disconnect;
				}

				// Generate SessionKey BigNumber from binary data
				sessionKey.setBinary(sessionKeyData);

				// Read the active account feature keys
				uint8 featureCount = 0;
				if (!(packet >> io::read<uint8>(featureCount)))
				{
					ELOG("Failed to read ClientAuthSessionResponse packet from login server!");
					return PacketParseResult::Disconnect;
				}

				features.reserve(featureCount);
				for (uint8 i = 0; i < featureCount; ++i)
				{
					std::string key;
					if (!(packet >> io::read_container<uint8>(key)))
					{
						ELOG("Failed to read ClientAuthSessionResponse packet from login server!");
						return PacketParseResult::Disconnect;
					}
					features.push_back(std::move(key));
				}
			}

			// Execute the callback
			callback = std::move(it->second.callback);
			m_pendingClientAuthSessionReqs.erase(it);
		}

		// Execute the callback
		if (callback)
		{
			callback(result == auth::auth_result::Success, accountId, gmLevel, sessionKey, features);
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult LoginConnector::OnKickAccount(auth::IncomingPacket& packet)
	{
		uint64 accountId = 0;
		uint8 reason = 0;
		if (!(packet >> io::read<uint64>(accountId) >> io::read<uint8>(reason)))
		{
			ELOG("Failed to read KickAccount packet from login server!");
			return PacketParseResult::Disconnect;
		}

		if (reason >= auth::session_kick_reason::Count_)
		{
			// A newer login server may know reasons this build does not. Kicking on an unknown
			// reason is still correct -- the login server has decided the session must go -- so
			// only the explanation is dropped, and the client falls back to its generic message.
			WLOG("Login server sent unknown session kick reason " << static_cast<uint16>(reason)
				<< " for account " << accountId << "; kicking without a reason");
			m_messageBus.Send(m_messageBus.GetWorker(), Endpoint::Service(ServiceId::Directory), KickAccount{ accountId });
			return PacketParseResult::Pass;
		}

		m_messageBus.Send(m_messageBus.GetWorker(), Endpoint::Service(ServiceId::Directory), KickAccount{ accountId, true, reason });

		return PacketParseResult::Pass;
	}

	PacketParseResult LoginConnector::OnAccountDeletions(auth::IncomingPacket& packet)
	{
		auth::AccountDeletionBatch batch;
		if (!(packet >> batch))
		{
			ELOG("Failed to read AccountDeletions packet from login server!");
			return PacketParseResult::Disconnect;
		}

		deletionsReceived(batch);
		return PacketParseResult::Pass;
	}

	bool LoginConnector::RequestAccountDeletions(const auth::AccountDeletionPosition& last)
	{
		if (!m_isLoggedIn || m_shuttingDown)
		{
			return false;
		}

		sendSinglePacket([&last](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_login_packet::AccountDeletionsRequest);
			packet << last;
			packet.Finish();
		});
		return true;
	}

	PacketParseResult LoginConnector::OnPong(auth::IncomingPacket& packet)
	{
		// Nothing to do here, login server connection seems to be still alive

		return PacketParseResult::Pass;
	}

	void LoginConnector::OnLoginError(auth::AuthResult result)
	{
		// Output error code in chat before terminating the application
		ELOG("[Login Server] Could not authenticate realm at login server. Error code 0x" << std::hex << static_cast<uint16>(result));
		QueueReconnect();
	}

	void LoginConnector::Reset()
	{
		m_isLoggedIn = false;

		// Reset srp6a values
		m_B = 0;
		m_s = 0;
		m_unk = 0;
		m_a = 0;
		m_x = 0;
		m_v = 0;
		m_u = 0;
		m_A = 0;
		m_S = 0;

		// Reset session key
		m_sessionKey = 0;

		// Reset calculated hash values
		M1hash.fill(0);
		M2hash.fill(0);
	}

	void LoginConnector::Shutdown()
	{
		// Called when the shutdown sequence starts and again by the final stop; once is enough.
		if (m_shuttingDown)
		{
			return;
		}
		m_shuttingDown = true;

		m_pingCountdown.Cancel();

		resetListener();
		close();
	}

	void LoginConnector::QueueReconnect()
	{
		// Nothing to reconnect to during shutdown -- see Shutdown().
		if (m_shuttingDown)
		{
			return;
		}

		if (!m_willTerminate)
		{
			ILOG("Server will reconnect in 5 seconds...");

			// Reconnect in 5 seconds from now on
			m_timerQueue.AddEvent(std::bind(&LoginConnector::OnReconnectTimer, this), m_timerQueue.GetNow() + constants::OneSecond * 5);
		}
	}

	void LoginConnector::OnReconnectTimer()
	{
		// The timer event cannot be cancelled once queued, so shutdown between queueing and
		// firing has to be caught at the point of use.
		if (m_shuttingDown)
		{
			return;
		}

		if (!m_willTerminate)
		{
			ILOG("Reconnecting to the login server...");

			// Try to connect, everything in terms of authentication is handled in the connectionEstablished event
			connect(m_loginAddress, m_loginPort, *this, m_ioService);
		}
	}

	void LoginConnector::QueueTermination()
	{
		// Prevent double timer
		if (m_willTerminate)
		{
			return;
		}

		// Termination callback
		const auto termination = [this]() {
			// TODO: might need to change this to a global event to trigger instead in case we have more than one major io service object
			m_ioService.stop();
		};

		// Notify the user
		WLOG("Server will terminate in 5 seconds...");
		m_timerQueue.AddEvent(std::move(termination), m_timerQueue.GetNow() + constants::OneSecond * 5);
	}

	void LoginConnector::QueueNextPing()
	{
		m_pingCountdown.SetEnd(GetAsyncTimeMs() + constants::OneSecond * 30);
	}

	bool LoginConnector::Login(const std::string& serverAddress, const uint16 port, const std::string & realmName, std::string password)
	{
		// Reset authentication status
		Reset();

		// Copy data for later use in reconnect timer
		m_loginAddress = serverAddress;
		m_loginPort = port;

		// Apply username and convert it to uppercase letters
		m_realmName = std::move(realmName);
		std::transform(m_realmName.begin(), m_realmName.end(), m_realmName.begin(), ::toupper);

		// Calculate auth hash
		bool hexParseError = false;
		m_authHash = sha1ParseHex(password, &hexParseError);

		// Check for errors
		if (hexParseError)
		{
			ELOG("Invalid realm password hash string provided! SHA1 hashes are represented by a 20-character hex string!");
			return false;
		}

		// Connect to the server at localhost
		connect(serverAddress, port, *this, m_ioService);
		return true;
	}
}
