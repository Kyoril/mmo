// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "world.h"
#include "base/crash_context.h"
#include "database.h"

#include "base/random.h"
#include "base/weak_ptr_function.h"
#include "log/default_log_levels.h"
#include "auth_protocol/auth_protocol.h"

#include <algorithm>
#include <functional>
#include <ctime>

#include "player.h"
#include "player_manager.h"
#include "modules/bug_report_module.h"
#include "modules/pet_module.h"
#include "vector_sink.h"
#include "base/big_number.h"
#include "base/constants.h"
#include "base/utilities.h"
#include "game/game.h"
#include "game_protocol/game_protocol.h"
#include "game_protocol/game_outgoing_packet.h"
#include "game_server/objects/game_player_s.h"
#include "proto_data/project.h"
#include "time_of_day_manager.h"


namespace mmo
{
	World::World(
		TimerQueue& timerQueue,
		WorldManager& worldManager,
		PlayerManager& playerManager,
		AsyncDatabase& database, 
		std::shared_ptr<Client> connection, 
		const String & address,
		const proto::Project& project,
		const TimeOfDayManager& timeOfDayManager,
		PetModule& petModule)
		: m_timerQueue(timerQueue)
		, m_manager(worldManager)
		, m_playerManager(playerManager)
		, m_database(database)
		, m_connection(std::move(connection))
		, m_address(address)
		, m_project(project)
		, m_timeOfDayManager(timeOfDayManager)
		, m_petModule(petModule)
		, m_nodeId(worldManager.GenerateNodeId())
	{
		m_connection->setListener(*this);

		RegisterPacketHandler(auth::world_realm_packet::LogonChallenge, *this, &World::OnLogonChallenge);
	}

	void World::Disconnect()
	{
		Destroy();
	}

	void World::Destroy()
	{
		// The manager holds the last reference in most cases and drops it below.
		const std::shared_ptr<World> keepAlive = shared_from_this();

		// Whoever returns to one of its dungeons gets a new instance with an id of its own.
		for (const InstanceId& instanceId : m_hostedInstanceIds)
		{
			m_playerManager.OnInstanceDestroyed(instanceId);
		}

		destroyed(*this);

		m_connection->resetListener();

		// close(), not reset(). Dropping the shared_ptr leaves the connection alive -- the
		// outstanding async_read holds its own reference -- so the socket stayed open with a null
		// listener and the world node never saw a disconnect.
		m_connection->close();

		m_manager.WorldDisconnected(*this);
		m_manager.GetCharacterOwnership().ReleaseNode(m_nodeId);

		// Characters on their way to this node would wait on the loading screen forever. Last, so a
		// retry cannot pick this node again.
		if (const size_t failed = m_joinCallbacks.FailAll(); failed > 0)
		{
			WLOG("World node " << m_worldName << " was lost while " << failed << " characters were joining it");
		}
	}

	void World::connectionLost()
	{
		ILOG("World node " << m_address << " disconnected");
		Destroy();
	}

	void World::connectionMalformedPacket()
	{
		ILOG("World node " << m_address << " sent malformed packet");
		Destroy();
	}

	PacketParseResult World::connectionPacketReceived(auth::IncomingPacket & packet)
	{
		const auto packetId = packet.GetId();
		const CrashContextScope crashContext("world node packet 0x%02x from %s",
			static_cast<uint32>(packetId), m_address.c_str());
		bool isValid = true;

		PacketHandler handler = nullptr;

		{
			// Lock packet handler access
			std::scoped_lock lock{ m_packetHandlerMutex };

			// Check for packet handlers
			const auto handlerIt = m_packetHandlers.find(packetId);
			if (handlerIt == m_packetHandlers.end())
			{
				WLOG("Packet 0x" << std::hex << static_cast<uint32>(packetId) << " is either unhandled or simply currently not handled");
				return PacketParseResult::Pass;
			}

			handler = handlerIt->second;
		}

		// Execute the packet handler and return the result
		return handler(packet);
	}

	PacketParseResult World::OnLogonChallenge(auth::IncomingPacket& packet)
	{
		ClearPacketHandler(auth::world_realm_packet::LogonChallenge);

		// Read the packet data
		if (!(packet
			>> io::read<uint8>(m_version1)
			>> io::read<uint8>(m_version2)
			>> io::read<uint8>(m_version3)
			>> io::read<uint16>(m_build)
			>> io::read<uint32>(m_authProtocol)
			>> io::read<uint32>(m_gameProtocol)
			>> io::read_container<uint8>(m_worldName)))
		{
			// The overwhelmingly likely cause, so say it rather than making the operator guess.
			// A world server built before the protocol version fields were added sends eight
			// fewer bytes, and its world name is consumed as the two version values; the name
			// length byte then lands past the end of the payload and this read fails. Only a
			// world name of roughly forty characters or more would survive to be rejected as a
			// version mismatch below, so this branch -- not that one -- is where an outdated
			// world node actually ends up.
			WLOG("Malformed logon challenge from a world node at " << m_address
				<< ". A world server that predates auth protocol version " << auth::ProtocolVersion
				<< " does not send the protocol version fields and fails here."
				<< " Rebuild the world and realm servers from the same revision.");
			return PacketParseResult::Disconnect;
		}

		// Write the login attempt to the logs
		ILOG("Received logon challenge for world " << m_worldName << "...");

		// Until now this link negotiated no version at all, which made it the weakest of the
		// three: the realm and world exchange auth packets directly AND proxy game packets
		// through each other, so both protocols have to match, and a mismatch showed up only as
		// a misparsed packet somewhere downstream of a successful handshake.
		if (m_authProtocol != auth::ProtocolVersion || m_gameProtocol != game::ProtocolVersion)
		{
			const bool authMismatch = m_authProtocol != auth::ProtocolVersion;

			// Both are reported when both differ. Reporting only the first would have the
			// operator rebuild, reconnect, and meet the second one on the next attempt.
			if (authMismatch)
			{
				WLOG("World node " << m_worldName << " uses auth protocol version " << m_authProtocol
					<< ", this realm server speaks " << auth::ProtocolVersion << " - rejecting");
			}
			if (m_gameProtocol != game::ProtocolVersion)
			{
				WLOG("World node " << m_worldName << " uses game protocol version " << m_gameProtocol
					<< ", this realm server speaks " << game::ProtocolVersion << " - rejecting");
			}

			const uint32 reported = authMismatch ? m_authProtocol : m_gameProtocol;
			const uint32 expected = authMismatch ? auth::ProtocolVersion : game::ProtocolVersion;

			// Answers the challenge it asked for: the world node is waiting on a LogonChallenge
			// response and would not recognise anything else.
			const auth::AuthResult versionResult = reported < expected ?
				auth::auth_result::FailVersionUpdate : auth::auth_result::FailVersionInvalid;
			m_connection->sendSinglePacket([versionResult](auth::OutgoingPacket& outPacket) {
				outPacket.Start(auth::realm_world_packet::LogonChallenge);
				outPacket << io::write<uint8>(versionResult);
				outPacket.Finish();
			});

			return PacketParseResult::Disconnect;
		}

		// RequestHandler
		std::weak_ptr weakThis{ shared_from_this() };
		auto handler = [weakThis](std::optional<WorldAuthData> result) {
			if (auto strongThis = weakThis.lock())
			{
				// The temporary result
				auth::AuthResult authResult = auth::auth_result::FailWrongCredentials;
				if (result)
				{
					strongThis->m_s.setHexStr(result->s);
					strongThis->m_v.setHexStr(result->v);

					// Store realm infos
					strongThis->m_worldId = result->id;
					strongThis->m_worldName = result->name;

					// We are NOT banned so continue
					authResult = auth::auth_result::Success;

					strongThis->m_b.setRand(19 * 8);
					const auto gmod = constants::srp::g.modExp(strongThis->m_b, constants::srp::N);
					strongThis->m_B = ((strongThis->m_v * 3) + gmod) % constants::srp::N;

					assert(gmod.getNumBytes() <= 32);
					strongThis->m_unk3.setRand(16 * 8);

					// Allow handling the logon proof packet now
					strongThis->RegisterPacketHandler(auth::world_realm_packet::LogonProof, *strongThis.get(), &World::OnLogonProof);
				}
				else
				{
					// Invalid account name display
					WLOG("Invalid world name " << strongThis->GetWorldName());
				}

				// Send packet with result
				strongThis->m_connection->sendSinglePacket([authResult, &strongThis](auth::OutgoingPacket& outPacket) {
					outPacket.Start(auth::realm_world_packet::LogonChallenge);
					outPacket << io::write<uint8>(authResult);

					// On success, there are more data values to write
					if (authResult == auth::auth_result::Success)
					{
						// Write B with 32 byte length and g
						std::vector<uint8> B_ = strongThis->m_B.asByteArray(32);
						outPacket
							<< io::write_range(B_.begin(), B_.end())
							<< io::write<uint8>(constants::srp::g.asUInt32());

						// Write N with 32 byte length
						const std::vector<uint8> N_ = constants::srp::N.asByteArray(32);
						outPacket << io::write_range(N_.begin(), N_.end());

						// Write s as a fixed 32-byte value. The world server reads the salt
						// into a fixed 32-byte buffer, so a variable-length salt (asByteArray()
						// strips leading zero bytes) would break authentication for any
						// world whose salt happens to have a high zero byte.
						const std::vector<uint8> s_ = strongThis->m_s.asByteArray(32);
						outPacket << io::write_range(s_.begin(), s_.end());
					}

					outPacket.Finish();
				});
			}
		};

		// Execute. By value: the request runs on the database thread and may outlive this connection.
		m_database.asyncRequest(std::move(handler), &IDatabase::GetWorldAuthData, m_worldName);
		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnLogonProof(auth::IncomingPacket& packet)
	{
		ClearPacketHandler(auth::world_realm_packet::LogonProof);

		// Read packet data
		std::array<uint8, 32> rec_A{};
		std::array<uint8, 20> rec_M1{};
		if (!(packet
			>> io::read_range(rec_A.begin(), rec_A.end())
			>> io::read_range(rec_M1.begin(), rec_M1.end())
			))
		{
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

		// Build hash
		SHA1Hash hash = Sha1_BigNumbers({ A, m_B });

		// Calculate u and S
		BigNumber u{ hash.data(), hash.size() };
		BigNumber S = (A * (m_v.modExp(u, constants::srp::N))).modExp(m_b, constants::srp::N);

		// Build t
		const auto t = S.asByteArray(32);
		std::array<uint8, 16> t1{};
		for (size_t i = 0; i < t1.size(); ++i)
		{
			t1[i] = t[i * 2];
		}
		hash = sha1(reinterpret_cast<const char*>(t1.data()), t1.size());

		std::array<uint8, 40> vK{};
		for (size_t i = 0; i < 20; ++i)
		{
			vK[i * 2] = hash[i];
		}
		for (size_t i = 0; i < 16; ++i)
		{
			t1[i] = t[i * 2 + 1];
		}

		hash = sha1(reinterpret_cast<const char*>(t1.data()), t1.size());
		for (size_t i = 0; i < 20; ++i)
		{
			vK[i * 2 + 1] = hash[i];
		}

		BigNumber K{ vK.data(), vK.size() };

		SHA1Hash h;
		h = Sha1_BigNumbers({ constants::srp::N });
		hash = Sha1_BigNumbers({ constants::srp::g });
		for (size_t i = 0; i < h.size(); ++i)
		{
			h[i] ^= hash[i];
		}

		BigNumber t3{ h.data(), h.size() };

		HashGeneratorSha1 sha;
		Sha1_Add_BigNumbers(sha, { t3 });
		const auto t4 = sha1(reinterpret_cast<const char*>(m_worldName.data()), m_worldName.size());
		sha.update(reinterpret_cast<const char*>(t4.data()), t4.size());
		Sha1_Add_BigNumbers(sha, { m_s, A, m_B, K });
		hash = sha.finalize();

		// Proof result which will be sent to the client
		auth::AuthResult proofResult = auth::auth_result::FailWrongCredentials;

		// Calculate M1 hash on server using values sent by the client and compare it against
		// the M1 hash sent by the client to see if the passwords do match.
		const BigNumber m1{ hash.data(), hash.size() };
		if (auto sArr = m1.asByteArray(20); std::equal(sArr.begin(), sArr.end(), rec_M1.begin()))
		{
			// Finish SRP6 by calculating the M2 hash value that is sent back to the client for
			// verification as well.
			m_m2 = Sha1_BigNumbers({ A, m1, K });
			m_sessionKey = 0;
			
			// Handler method
			std::weak_ptr weakThis{ shared_from_this() };
			auto handler = [weakThis, K](const bool success)
			{
				if (const auto strongThis = weakThis.lock())
				{
					if (success)
					{
						// Add log entry about successful login as the hashes do indeed mach (and thus, so
						// do the passwords)
						ILOG("World node " << strongThis->m_worldName << " successfully authenticated");

						// Store the calculated session key value internally for later use, also store it in the 
						// database maybe.
						strongThis->m_sessionKey = K;
						strongThis->m_manager.DisconnectOlderConnections(*strongThis);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::PropagateMapList, *strongThis, &World::OnPropagateMapList);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::PlayerCharacterPrepared, *strongThis, &World::OnPlayerCharacterPrepared);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::PlayerCharacterJoined, *strongThis, &World::OnPlayerCharacterJoined);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::PlayerCharacterJoinFailed, *strongThis, &World::OnPlayerCharacterJoinFailed);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::PlayerCharacterLeft, *strongThis, &World::OnPlayerCharacterLeft);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::InstanceCreated, *strongThis, &World::OnInstanceCreated);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::InstanceDestroyed, *strongThis, &World::OnInstanceDestroyed);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::ShardCreateFailed, *strongThis, &World::OnShardCreateFailed);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::ShardMoveReady, *strongThis, &World::OnShardMoveReady);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::ShardMoveRefused, *strongThis, &World::OnShardMoveRefused);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::ReservationStatus, *strongThis, &World::OnReservationStatus);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::HandOverGivenUp, *strongThis, &World::OnHandOverGivenUp);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::CharacterTransit, *strongThis, &World::OnCharacterTransit);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::ProxyPacket, *strongThis, &World::OnProxyPacket);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::CharacterData, *strongThis, &World::OnCharacterData);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::QuestData, *strongThis, &World::OnQuestData);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::TeleportRequest, *strongThis, &World::OnTeleportRequest);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::CharacterLocationResponse, *strongThis, &World::OnCharacterLocationResponse);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::PlayerGroupUpdate, *strongThis, &World::OnPlayerGroupUpdate);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::SaveInventoryItems, *strongThis, &World::OnSaveInventoryItems);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::DeleteInventoryItems, *strongThis, &World::OnDeleteInventoryItems);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::MailDraft, *strongThis, &World::OnMailDraft);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::MailTakeMoney, *strongThis, &World::OnMailTakeMoney);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::MailTakeItem, *strongThis, &World::OnMailTakeItem);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::MailRestoreItem, *strongThis, &World::OnMailRestoreItem);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::SubsystemStatus, *strongThis, &World::OnSubsystemStatus);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::BugReportResult, *strongThis, &World::OnBugReportResult);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::PetData, *strongThis, &World::OnPetData);
						strongThis->RegisterPacketHandler(auth::world_realm_packet::CreatePet, *strongThis, &World::OnCreatePet);

						// If the login attempt succeeded, then we will accept RealmList request packets from now
						// on to send the realm list to the client on manual request
						strongThis->SendAuthProof(auth::AuthResult::Success);

						// The world node registers its handlers when it reads the proof, so this
						// arrives right after, before any player could join an instance there.
						strongThis->SendTimeOfDay(strongThis->m_timeOfDayManager.GetTimeOfDay(), 0);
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
			m_database.asyncRequestKeyed<void>(m_worldId, 
				// Captured by value: this runs on the database thread and must not touch the World,
				// which is destroyed if the connection drops before the request runs.
				[worldId = m_worldId, address = m_address, sessionKey = K.asHexStr(), capture1 = versionBuilder.str()](auto&& database)
				{
					database->WorldLogin(worldId, sessionKey, address, capture1);
				},
				std::move(handler));

			// Stop here since we wait for the database callback
			return PacketParseResult::Pass;
		}
		else
		{
			// Log error
			WLOG("Invalid password for world " << m_worldName);
		}

		// Send proof result
		SendAuthProof(proofResult);
		return PacketParseResult::Pass;
	}

	void World::SendAuthProof(auth::AuthResult result)
	{
		// Send proof packet to the client
		m_connection->sendSinglePacket([result, this](auth::OutgoingPacket& packet) {
			packet.Start(auth::realm_world_packet::LogonProof);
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

	void World::SendTimeOfDay(const GameTime timeOfDay, const uint32 transitionMs) const
	{
		m_connection->sendSinglePacket([timeOfDay, transitionMs](auth::OutgoingPacket& packet) {
			packet.Start(auth::realm_world_packet::TimeOfDay);
			packet
				<< io::write<uint64>(timeOfDay)
				<< io::write<uint32>(transitionMs);
			packet.Finish();
		});
	}

	void World::AnswerJoin(const uint64 characterGuid, const JoinAnswer answer, const InstanceId& instanceId)
	{
		if (!m_joinCallbacks.Answer(characterGuid, instanceId, answer))
		{
			// Expected when the client asked again while a slow instance creation was still
			// running: the node answers both requests, only one of them is still waiting.
			WLOG("World node answered a join of character " << log_hex_digit(characterGuid) << " that has no pending join request, ignoring it");
		}
	}

	PacketParseResult World::OnPropagateMapList(auth::IncomingPacket& packet)
	{
		std::unique_lock lock{ m_hostedMapIdMutex };
		
		m_hostedMapIds.clear();
		if (!(packet
			>> io::read_container<uint16>(m_hostedMapIds)
			>> io::read<uint32>(m_playerCapacity)
			>> io::read_container<uint8>(m_publicAddress)
			>> io::read<uint16>(m_publicPort)))
		{
			return PacketParseResult::Disconnect;
		}

		DLOG("Received new list of hosted map ids from world node, containing " << m_hostedMapIds.size() << " map ids");
		for(const auto& mapId : m_hostedMapIds)
		{
			if (const proto::MapEntry* mapEntry = m_project.maps.getById(mapId))
			{
				DLOG("\tMap: " << mapId << " (" << mapEntry->name() << ")");
			}
			else
			{
				WLOG("World node hosts unknown map id '" << mapId << "'");
			}
			
		}
		lock.unlock();

		if (IsDirect())
		{
			ILOG("Players connect to world node " << m_worldName << " at " << m_publicAddress << ":" << m_publicPort);
		}
		else
		{
			ILOG("Players reach world node " << m_worldName << " through the realm");
		}

		hostingChanged(*this);
		return PacketParseResult::Pass;
	}

	void World::Join(CharacterData characterData, const std::vector<std::string>& accountFeatures, const LocaleIndex locale,
		const uint8 gmLevel, const std::optional<Ticket>& ticket, const bool landsSafely, JoinWorldCallback callback)
	{
		SendJoin(characterData, accountFeatures, locale, gmLevel, std::move(callback), [&ticket, landsSafely](io::Writer& writer)
		{
			writer << io::write<uint8>(landsSafely);
			writer << io::write<uint8>(ticket ? auth::join_mode::Ticket : auth::join_mode::Proxied);
			if (ticket)
			{
				writer << io::write<uint64>(ticket->id) << io::write_range(ticket->key);
			}
		});
	}

	void World::Adopt(const CharacterData& characterData, const std::vector<std::string>& accountFeatures, const LocaleIndex locale,
		const uint8 gmLevel, const uint64 ticketId, const CharacterTransit& transit, JoinWorldCallback callback)
	{
		SendJoin(characterData, accountFeatures, locale, gmLevel, std::move(callback), [ticketId, &transit](io::Writer& writer)
		{
			writer << io::write<uint8>(false) << io::write<uint8>(auth::join_mode::Adopt) << io::write<uint64>(ticketId) << transit;
		});
	}

	void World::SendJoin(const CharacterData& characterData, const std::vector<std::string>& accountFeatures, const LocaleIndex locale,
		const uint8 gmLevel, JoinWorldCallback callback, const std::function<void(io::Writer&)>& writeMode)
	{
		m_manager.GetCharacterOwnership().Acquire(characterData.characterId, m_nodeId);

		// A request still waiting for this character is replaced, see JoinCallbackRegistry.
		m_joinCallbacks.Register(characterData.characterId, std::move(callback));

		GetConnection().sendSinglePacket([&](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::realm_world_packet::PlayerCharacterJoin);
			outPacket << characterData;

			// Append the account's active feature keys so world systems can query them.
			outPacket << io::write<uint8>(static_cast<uint8>(std::min<size_t>(accountFeatures.size(), 0xFF)));
			size_t written = 0;
			for (const auto& feature : accountFeatures)
			{
				if (written++ >= 0xFF)
				{
					break;
				}
				outPacket << io::write_dynamic_range<uint8>(feature);
			}

			// Append the client locale so the world can serve localized gossip / quest-giver text.
			outPacket << io::write<uint32>(static_cast<uint32>(locale));

			outPacket << io::write<uint8>(gmLevel);
			writeMode(outPacket);
			outPacket.Finish();
		});
	}

	void World::ReserveCharacter(const uint64 characterGuid, const InstanceId& instanceId, const uint8 gmLevel, const Ticket& ticket) const
	{
		GetConnection().sendSinglePacket([&](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::realm_world_packet::ReserveCharacter);
			outPacket << io::write<uint64>(characterGuid) << instanceId << io::write<uint8>(gmLevel)
				<< io::write<uint64>(ticket.id) << io::write_range(ticket.key);
			outPacket.Finish();
		});
	}

	void World::CancelReservation(const uint64 characterGuid, const uint64 ticketId) const
	{
		GetConnection().sendSinglePacket([characterGuid, ticketId](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::realm_world_packet::CancelReservation);
			outPacket << io::write<uint64>(characterGuid) << io::write<uint64>(ticketId);
			outPacket.Finish();
		});
	}

	void World::OrderHandOver(const uint64 characterGuid, const uint64 ticketId, const uint32 validForMs) const
	{
		m_manager.GetOrderJournal().Begin(characterGuid);
		GetConnection().sendSinglePacket([characterGuid, ticketId, validForMs](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::realm_world_packet::HandOverCharacter);
			outPacket << io::write<uint64>(characterGuid) << io::write<uint64>(ticketId) << io::write<uint32>(validForMs);
			outPacket.Finish();
		});
	}

	void World::SendCharacterOrder(const uint64 characterGuid, const uint16 opCode, const std::function<void(io::Writer&)>& write) const
	{
		ASSERT(auth::IsCharacterOrder(opCode));

		CharacterOrderJournal::Order order;
		order.opCode = opCode;
		io::VectorSink sink(order.payload);
		io::Writer writer(sink);
		writer << io::write<uint64>(characterGuid);
		write(writer);

		ReplayOrders({ order });
		m_manager.GetOrderJournal().Record(characterGuid, opCode, std::move(order.payload));
	}

	void World::ReplayOrders(const std::vector<CharacterOrderJournal::Order>& orders) const
	{
		for (const CharacterOrderJournal::Order& order : orders)
		{
			GetConnection().sendSinglePacket([&order](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(static_cast<uint8>(order.opCode));
				outPacket << io::write_range(order.payload);
				outPacket.Finish();
			});
		}
	}

	void World::SendGmFlags(const ObjectGuid characterGuid, const uint8 flags) const
	{
		SendCharacterOrder(characterGuid, auth::realm_world_packet::SetGmFlags, [flags](io::Writer& writer)
		{
			writer << io::write<uint8>(flags);
		});
	}

	void World::ExpectInstance(const InstanceId& instanceId)
	{
		if (!IsHostingInstanceId(instanceId))
		{
			std::scoped_lock lock{ m_hostedInstanceIdMutex };
			m_expectedInstanceIds.insert(instanceId);
		}
	}

	void World::ForgetExpectedInstance(const InstanceId& instanceId)
	{
		std::scoped_lock lock{ m_hostedInstanceIdMutex };
		m_expectedInstanceIds.erase(instanceId);
	}

	void World::Leave(ObjectGuid characterGuid, auth::WorldLeftReason reason)
	{
		GetConnection().sendSinglePacket([characterGuid, reason](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::realm_world_packet::PlayerCharacterLeave);
			outPacket << io::write<uint64>(characterGuid) << io::write<uint8>(reason);
			outPacket.Finish();
		});
	}

	void World::RegisterPacketHandler(uint16 opCode, PacketHandler && handler)
	{
		std::scoped_lock lock{ m_packetHandlerMutex };

		if (const auto it = m_packetHandlers.find(opCode); it == m_packetHandlers.end())
		{
			m_packetHandlers.emplace(std::make_pair(opCode, std::forward<PacketHandler>(handler)));
		}
		else
		{
			it->second = std::forward<PacketHandler>(handler);
		}
	}

	void World::ClearPacketHandler(uint16 opCode)
	{
		std::scoped_lock lock{ m_packetHandlerMutex };

		const auto it = m_packetHandlers.find(opCode);
		if (it != m_packetHandlers.end())
		{
			m_packetHandlers.erase(it);
		}
	}

	bool World::IsHostingMapId(const MapId mapId)
	{
		std::scoped_lock lock{ m_hostedMapIdMutex };
		return std::find(m_hostedMapIds.begin(), m_hostedMapIds.end(), mapId) != m_hostedMapIds.end();
	}

	auto World::IsHostingInstanceId(const InstanceId instanceId) -> bool
	{
		std::scoped_lock lock{ m_hostedInstanceIdMutex };
		return m_expectedInstanceIds.contains(instanceId) ||
			std::find(m_hostedInstanceIds.begin(), m_hostedInstanceIds.end(), instanceId) != m_hostedInstanceIds.end();
	}

	bool World::HasReportedInstance(const InstanceId& instanceId)
	{
		std::scoped_lock lock{ m_hostedInstanceIdMutex };
		return std::find(m_hostedInstanceIds.begin(), m_hostedInstanceIds.end(), instanceId) != m_hostedInstanceIds.end();
	}

	void World::RequestShard(const InstanceId& instanceId, const MapId mapId) const
	{
		GetConnection().sendSinglePacket([&instanceId, mapId](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::realm_world_packet::CreateShard);
			outPacket << instanceId << io::write<uint32>(mapId);
			outPacket.Finish();
		});
	}

	void World::RequestShardMove(const uint64 characterGuid, const InstanceId& target, const auth::ShardMoveMode mode) const
	{
		GetConnection().sendSinglePacket([characterGuid, &target, mode](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::realm_world_packet::MoveToShard);
			outPacket << io::write<uint64>(characterGuid) << target << io::write<uint8>(mode);
			outPacket.Finish();
		});
	}

	void World::CancelShardMove(const uint64 characterGuid) const
	{
		GetConnection().sendSinglePacket([characterGuid](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::realm_world_packet::CancelMoveToShard);
			outPacket << io::write<uint64>(characterGuid);
			outPacket.Finish();
		});
	}

	void World::LocalChatMessage(const uint64 playerGuid, const ChatType chatType, const std::string& message) const
	{
		GetConnection().sendSinglePacket([playerGuid, chatType, &message](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::realm_world_packet::LocalChatMessage);
				outPacket
					<< io::write_packed_guid(playerGuid)
					<< io::write<uint8>(chatType)
					<< io::write_dynamic_range<uint16>(message);
				outPacket.Finish();
			});
	}

	void World::SendFetchLocationRequestAsync(uint64 characterId, uint64 ackId)
	{
		GetConnection().sendSinglePacket([characterId, ackId](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::realm_world_packet::FetchCharacterLocation);
				outPacket
					<< io::write<uint64>(characterId)
					<< io::write<uint64>(ackId);
				outPacket.Finish();
			});
	}

	void World::SendTeleportRequest(uint64 characterId, uint32 mapId, const Vector3& position, const Radian& facing, const InstanceId& instanceId)
	{
		SendCharacterOrder(characterId, auth::realm_world_packet::TeleportRequest, [mapId, &position, &facing, &instanceId](io::Writer& writer)
		{
			writer
				<< io::write<uint32>(mapId)
				<< io::write<float>(position.x)
				<< io::write<float>(position.y)
				<< io::write<float>(position.z)
				<< io::write<float>(facing.GetValueRadians())
				<< instanceId;
		});
	}

	void World::NotifyPlayerGroupChanged(uint64 characterId, uint64 groupId, uint8 lootMethod, uint8 lootThreshold)
	{
		SendCharacterOrder(characterId, auth::realm_world_packet::PlayerGroupChanged, [groupId, lootMethod, lootThreshold](io::Writer& writer)
		{
			writer
				<< io::write<uint64>(groupId)
				<< io::write<uint8>(lootMethod)
				<< io::write<uint8>(lootThreshold);
		});
	}

	void World::NotifyPlayerGuildChanged(uint64 characterId, uint64 guildId)
	{
		SendCharacterOrder(characterId, auth::realm_world_packet::PlayerGuildChanged, [guildId](io::Writer& writer)
		{
			writer << io::write<uint64>(guildId);
		});
	}

	void World::NotifyPlayerGroupLootMethodChanged(const uint64 characterId, const uint8 lootMethod, const uint64 lootMasterGuid, const uint8 lootThreshold)
	{
		SendCharacterOrder(characterId, auth::realm_world_packet::PlayerGroupLootMethodChanged, [lootMethod, lootMasterGuid, lootThreshold](io::Writer& writer)
		{
			writer
				<< io::write<uint8>(lootMethod)
				<< io::write<uint64>(lootMasterGuid)
				<< io::write<uint8>(lootThreshold);
		});
	}

	void World::EndShard(const InstanceId& instanceId, const bool hasEnded) const
	{
		GetConnection().sendSinglePacket([instanceId, hasEnded](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::realm_world_packet::EndShard);
				outPacket << instanceId << io::write<uint8>(hasEnded);
				outPacket.Finish();
			});
	}

	void World::RequestInstanceReset(const InstanceId& instanceId, const bool isForced) const
	{
		GetConnection().sendSinglePacket([instanceId, isForced](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::realm_world_packet::ResetInstance);
				outPacket << instanceId << io::write<uint8>(isForced);
				outPacket.Finish();
			});
	}

	PacketParseResult World::OnPlayerCharacterPrepared(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		InstanceId instanceId;
		if (!(packet >> io::read_packed_guid(characterGuid) >> instanceId))
		{
			return PacketParseResult::Disconnect;
		}

		DLOG("World node waits for the client of character " << log_hex_digit(characterGuid));
		AnswerJoin(characterGuid, JoinAnswer::Prepared, instanceId);
		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnPlayerCharacterJoined(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		InstanceId instanceId;
		if (!(packet >> io::read_packed_guid(characterGuid) >> instanceId))
		{
			return PacketParseResult::Disconnect;
		}
		
		DLOG("Player character " << log_hex_digit(characterGuid) << " successfully joined world instance!");
		AnswerJoin(characterGuid, JoinAnswer::Joined, instanceId);
		
		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnPlayerCharacterJoinFailed(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		if (!(packet >> io::read_packed_guid(characterGuid)))
		{
			return PacketParseResult::Disconnect;
		}
		
		DLOG("Player character " << log_hex_digit(characterGuid) << " failed to join world instance!");
		m_manager.GetCharacterOwnership().Release(characterGuid, m_nodeId);
		AnswerJoin(characterGuid, JoinAnswer::Failed, InstanceId());
		
		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnInstanceCreated(auth::IncomingPacket& packet)
	{
		InstanceId instanceId;
		if (!(packet >> instanceId))
		{
			return PacketParseResult::Disconnect;
		}
		
		ILOG("New world instance hosted: " << instanceId.to_string());

		{
			std::scoped_lock lock { m_hostedInstanceIdMutex };
			m_expectedInstanceIds.erase(instanceId);
			m_hostedInstanceIds.push_back(instanceId);
		}

		instanceCreated(*this, instanceId);

		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnShardCreateFailed(auth::IncomingPacket& packet)
	{
		InstanceId instanceId;
		if (!(packet >> instanceId))
		{
			return PacketParseResult::Disconnect;
		}

		ELOG("World node " << m_worldName << " could not create shard " << instanceId.to_string());
		shardCreateFailed(*this, instanceId);

		return PacketParseResult::Pass;
	}

	Player* World::FindPlayerHere(const uint64 characterGuid) const
	{
		if (m_manager.GetCharacterOwnership().GetOwner(characterGuid) != m_nodeId)
		{
			return nullptr;
		}
		return m_playerManager.GetPlayerByCharacterGuid(characterGuid);
	}

	PacketParseResult World::OnShardMoveReady(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		InstanceId target;
		if (!(packet >> io::read<uint64>(characterGuid) >> target))
		{
			return PacketParseResult::Disconnect;
		}

		if (Player* player = FindPlayerHere(characterGuid))
		{
			player->OnShardMoveReady(*this, target);
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnShardMoveRefused(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		if (!(packet >> io::read<uint64>(characterGuid)))
		{
			return PacketParseResult::Disconnect;
		}

		if (Player* player = FindPlayerHere(characterGuid))
		{
			player->OnShardMoveRefused();
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnReservationStatus(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint64 ticketId = 0;
		uint8 status = 0;
		if (!(packet >> io::read<uint64>(characterGuid) >> io::read<uint64>(ticketId) >> io::read<uint8>(status)) ||
			status >= auth::reservation_status::Count_)
		{
			return PacketParseResult::Disconnect;
		}

		// This node does not own the character. The ticket tells whether the answer still matters.
		if (Player* player = m_playerManager.GetPlayerByCharacterGuid(characterGuid))
		{
			player->OnReservationStatus(ticketId, static_cast<auth::ReservationStatus>(status));
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnHandOverGivenUp(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint64 ticketId = 0;
		if (!(packet >> io::read<uint64>(characterGuid) >> io::read<uint64>(ticketId)))
		{
			return PacketParseResult::Disconnect;
		}

		if (Player* player = FindPlayerHere(characterGuid))
		{
			player->OnHandOverGivenUp(ticketId);
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnCharacterTransit(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint32 ordersSeen = 0;
		CharacterTransit transit;
		if (!(packet >> io::read<uint64>(characterGuid) >> io::read<uint32>(ordersSeen) >> transit))
		{
			return PacketParseResult::Disconnect;
		}

		if (Player* player = FindPlayerHere(characterGuid))
		{
			player->SetTransit(transit, ordersSeen);
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnInstanceDestroyed(auth::IncomingPacket& packet)
	{
		InstanceId instanceId;
		if (!(packet >> instanceId))
		{
			return PacketParseResult::Disconnect;
		}

		ILOG("World instance host terminated: " << instanceId.to_string());

		{
			std::scoped_lock lock { m_hostedInstanceIdMutex };
			const auto it = std::find(m_hostedInstanceIds.begin(), m_hostedInstanceIds.end(), instanceId);
			if (it != m_hostedInstanceIds.end())
			{
				m_hostedInstanceIds.erase(it);
			}
		}

		// Notify player manager to clear any dungeon bindings for this instance
		m_playerManager.OnInstanceDestroyed(instanceId);

		instanceDestroyed(*this, instanceId);

		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnProxyPacket(auth::IncomingPacket& packet)
	{
		uint64 characterGuid;
		uint16 packetId;
		uint32 packetSize;
		std::vector<uint8> packetContent;
		if (!(packet 
			>> io::read<uint64>(characterGuid)
			>> io::read<uint16>(packetId)
			>> io::read<uint32>(packetSize)
			>> io::read_container<uint32>(packetContent)
			))
		{
			return PacketParseResult::Disconnect;
		}
		
		auto* player = m_playerManager.GetPlayerByCharacterGuid(characterGuid);
		if (!player)
		{
			WLOG("Could not find player to redirect proxy packet");
			return PacketParseResult::Pass;
		}

		std::vector<char> outBuffer;
		io::VectorSink sink { outBuffer };

		game::OutgoingPacket proxyPacket(sink, true);
		proxyPacket
			<< io::write_range(packetContent);
		player->SendProxyPacket(packetId, outBuffer);
		
		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnCharacterData(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint32 mapId = 0;
		InstanceId instanceId;
		uint32 timePlayed = 0;

		GamePlayerS player(m_project, m_timerQueue);
		player.Initialize();

		if (!(packet
			>> io::read<uint64>(characterGuid)
			>> io::read<uint32>(mapId)
			>> instanceId
			>> io::read<uint32>(timePlayed)
			>> player
			))
		{
			return PacketParseResult::Disconnect;
		}

		DLOG("Received character data for character " << log_hex_digit(characterGuid) << ", persisting character data...");
		DLOG("Time played: " << timePlayed << " seconds");

		// Persist the full known-spell set (across all classes, talent spells already excluded). This
		// preserves spells of inactive classes that are not part of the live (active) spellbook.
		const auto& knownSpells = player.GetKnownSpellIds();
		std::vector<uint32> spellIds(knownSpells.begin(), knownSpells.end());

		// Persist the unlocked (non-default) emote set.
		const auto& knownEmotes = player.GetKnownEmoteIds();
		std::vector<uint32> emoteIds(knownEmotes.begin(), knownEmotes.end());

		Player* playerConnection = m_playerManager.GetPlayerByCharacterGuid(characterGuid);
		if (playerConnection)
		{
			playerConnection->NotifyCharacterUpdate(mapId, instanceId, player, timePlayed);
		}

		// Build the per-class data set to persist. NotifyCharacterUpdate (above) has merged the live
		// talents / attribute spending into the active class entry, so the connection's known classes
		// are authoritative. If there is no connection, fall back to a single active-class entry
		// reconstructed from the transferred player object.
		const uint32 activeClassId = player.Get<uint32>(object_fields::Class);
		std::vector<CharacterClassData> knownClasses;
		if (playerConnection && playerConnection->HasCharacterGuid())
		{
			knownClasses = playerConnection->GetCharacterData().knownClasses;
		}
		if (knownClasses.empty())
		{
			knownClasses = player.GetKnownClasses();
		}
		if (knownClasses.empty())
		{
			CharacterClassData activeClass;
			activeClass.classId = activeClassId;
			activeClass.classLevel = 1;
			for (uint32 i = 0; i < activeClass.attributePointsSpent.size(); ++i)
			{
				activeClass.attributePointsSpent[i] = player.GetAttributePointsByAttribute(i);
			}
			activeClass.attributeLayout = player.GetAttributeLayout();
			for (const auto& [talentId, rank] : player.GetTalents())
			{
				activeClass.talentRanks[talentId] = static_cast<uint8>(rank);
			}
			knownClasses.push_back(std::move(activeClass));
		}

		// RequestHandler
		auto handler = [](const bool result)
		{
			if (!result)
			{
				ELOG("Failed to persist character data");
				return;
			}
		};
		
		// NOTE: Inventory is persisted separately via SaveInventoryItems/DeleteInventoryItems
		
		m_database.asyncRequestKeyed(characterGuid, std::move(handler), &IDatabase::UpdateCharacter, characterGuid, mapId, player.GetMovementInfo().position,
			player.GetMovementInfo().facing, player.Get<uint32>(object_fields::Level),
			player.Get<uint32>(object_fields::Xp), 
			player.Get<uint32>(object_fields::Health), 
			player.Get<uint32>(object_fields::Mana), 
			player.Get<uint32>(object_fields::Rage), 
			player.Get<uint32>(object_fields::Energy),
			player.Get<uint32>(object_fields::Money),
			player.Get<uint32>(object_fields::BankBagSlotCount),
			player.GetBindMap(),
			player.GetBindPosition(),
			player.GetBindFacing(),
			spellIds,
			knownClasses,
			activeClassId,
			timePlayed,
			emoteIds,
			player.Get<uint32>(object_fields::MoodEmote),
			player.Get<uint32>(object_fields::IdlePoseEmote),
			player.Get<uint32>(object_fields::SitPoseEmote),
			player.Get<uint32>(object_fields::SleepPoseEmote)
			);

		// Persist auras (remaining-duration based) exactly as received.
		m_database.asyncRequestKeyed(characterGuid, [characterGuid](bool result)
			{
				if (!result)
				{
					WLOG("Failed to persist auras for character " << log_hex_digit(characterGuid));
				}
			}, &IDatabase::UpdateCharacterAuras, characterGuid, player.GetDeserializedAuras());

		// Persist profession skill values and caps; the keyed queue preserves order per character.
		m_database.asyncRequestKeyed(characterGuid, [characterGuid](bool result)
			{
				if (!result)
				{
					WLOG("Failed to persist trade skills for character " << log_hex_digit(characterGuid));
				}
			}, &IDatabase::UpdateCharacterTradeSkills, characterGuid, player.GetTradeSkills().GetAll());

		// Persist cooldowns using realtime: convert each remaining-millisecond snapshot into an
		// absolute wall-clock end timestamp (seconds) so offline time continues to elapse.
		const GameTime nowSeconds = static_cast<GameTime>(std::time(nullptr));
		std::vector<std::pair<uint32, GameTime>> cooldownEnds;
		cooldownEnds.reserve(player.GetDeserializedCooldowns().size());
		for (const auto& cooldown : player.GetDeserializedCooldowns())
		{
			cooldownEnds.emplace_back(cooldown.spellId, nowSeconds + (cooldown.remainingMs + 999) / 1000);
		}

		m_database.asyncRequestKeyed(characterGuid, [characterGuid](bool result)
			{
				if (!result)
				{
					WLOG("Failed to persist cooldowns for character " << log_hex_digit(characterGuid));
				}
			}, &IDatabase::UpdateCharacterCooldowns, characterGuid, std::move(cooldownEnds));

		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnQuestData(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint32 questId = 0;
		QuestStatusData questData;

		if (!(packet
			>> io::read<uint64>(characterGuid)
			>> io::read<uint32>(questId)
			>> questData
			))
		{
			return PacketParseResult::Disconnect;
		}

		if (Player* player = m_playerManager.GetPlayerByCharacterGuid(characterGuid))
		{
			player->NotifyQuestData(questId, questData);
		}

		// RequestHandler
		auto handler = [characterGuid](bool result)
		{
			if (!result)
			{
				WLOG("Failed to persist quest data for character " << log_hex_digit(characterGuid));
			}
		};
		m_database.asyncRequestKeyed(characterGuid, std::move(handler), &IDatabase::SetQuestData, characterGuid, questId, questData);

		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnTeleportRequest(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint32 mapId;
		Vector3 position;
		float facingRadianVal;
		uint8 landsSafely = 0;
		if (!(packet >> io::read<uint64>(characterGuid)
			>> io::read<uint32>(mapId)
			>> io::read<float>(position.x)
			>> io::read<float>(position.y)
			>> io::read<float>(position.z)
			>> io::read<float>(facingRadianVal)
			>> io::read<uint8>(landsSafely)
			))
		{
			return PacketParseResult::Disconnect;
		}

		// Find the player using this character
		auto player = m_playerManager.GetPlayerByCharacterGuid(characterGuid);
		if (!player)
		{
			ELOG("Can't find player by character id - transfer failed");
			return PacketParseResult::Pass;
		}

		ILOG("Initializing transfer of player " << log_hex_digit(characterGuid) << " to: " << mapId << " - " << position);
		player->InitializeTransfer(mapId, position, facingRadianVal, false, landsSafely != 0);

		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnCharacterLocationResponse(auth::IncomingPacket& packet)
	{
		bool result;
		uint64 characterId;
		uint64 ackId;
		Vector3 position;
		Radian facing;
		uint32 mapId;
		if (!(packet >> io::read<uint64>(characterId)
			>> io::read<uint64>(ackId)
			>> io::read<uint8>(result)))
		{
			ELOG("Failed to read CharacterLocationResponse");
			return PacketParseResult::Disconnect;
		}

		DLOG("Received player location response for character " << log_hex_digit(characterId) << " with result " << result);
		if (result)
		{
			if (!(packet
				>> io::read<uint32>(mapId)
				>> io::read<float>(position.x)
				>> io::read<float>(position.y)
				>> io::read<float>(position.z)
				>> io::read<float>(facing)
				))
			{
				ELOG("Failed to read CharacterLocationResponse");
				return PacketParseResult::Disconnect;
			}
		}

		// Character found and location data received
		Player* player = m_playerManager.GetPlayerByCharacterGuid(characterId);
		if (!player)
		{
			WLOG("Received player location response for character which seems to be no longer connected!");
			return PacketParseResult::Pass;
		}

		// Trigger ack
		player->CharacterLocationResponseNotification(result, ackId, mapId, position, facing);
		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnPlayerGroupUpdate(auth::IncomingPacket& packet)
	{
		uint64 characterId;
		if (!(packet >> io::read<uint64>(characterId)))
		{
			return PacketParseResult::Disconnect;
		}

		auto player = m_playerManager.GetPlayerByCharacterGuid(characterId);
		if (!player)
		{
			WLOG("Couldn't find player by character id for group update");
			return PacketParseResult::Pass;
		}

		return player->OnGroupUpdate(packet);
	}

	PacketParseResult World::OnSaveInventoryItems(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint32 operationId = 0;
		uint16 itemCount = 0;

		if (!(packet
			>> io::read<uint64>(characterGuid)
			>> io::read<uint32>(operationId)
			>> io::read<uint16>(itemCount)))
		{
			ELOG("Failed to parse SAVE_INVENTORY_ITEMS packet header");
			return PacketParseResult::Disconnect;
		}

		DLOG("Received request to save " << itemCount << " inventory items for character " << log_hex_digit(characterGuid) 
			<< " (operationId: " << operationId << ")");

		// Parse all items
		std::vector<ItemData> items;
		items.reserve(itemCount);

		for (uint16 i = 0; i < itemCount; ++i)
		{
			ItemData item;
			if (!(packet >> item))
			{
				ELOG("Failed to parse item " << i << " in SAVE_INVENTORY_ITEMS packet");
				return PacketParseResult::Disconnect;
			}
			items.push_back(item);
		}

		// Send result back to World Server. Holds the World weakly: the database pool drains its
		// queue, so this can run after the world node disconnected and the World was destroyed.
		std::weak_ptr weakThis{ shared_from_this() };
		auto sendResult = [weakThis, characterGuid, operationId](bool success)
		{
			const auto strongThis = weakThis.lock();
			if (!strongThis)
			{
				return;
			}

			strongThis->GetConnection().sendSinglePacket([characterGuid, operationId, success](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::realm_world_packet::InventoryOperationResult);
				outPacket
					<< io::write<uint64>(characterGuid)
					<< io::write<uint32>(operationId)
					<< io::write<uint8>(0)  // Save operation
					<< io::write<uint8>(success ? 1 : 0);  // Convert bool to uint8
				outPacket.Finish();
			});
		};

		// Call database to save items asynchronously
		// CRITICAL: Pass items by value (copy) to ensure they persist through async operation
		m_database.asyncRequestKeyed(characterGuid, std::move(sendResult), &IDatabase::SaveInventoryItems, characterGuid, items);

		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnMailDraft(auth::IncomingPacket& packet)
	{
		MailDraft draft;
		if (!(packet >> draft))
		{
			ELOG("Failed to parse MailDraft packet");
			return PacketParseResult::Disconnect;
		}

		// The World is held weakly (see OnSaveInventoryItems); the player manager outlives every World.
		std::weak_ptr weakThis{ shared_from_this() };
		auto sendResult = [weakThis, &playerManager = m_playerManager, senderGuid = draft.senderGuid](MailCreationResult result)
		{
			// Notify the recipient about the new mail if they are online
			if (result.result == mail_result::Ok)
			{
				if (Player* recipient = playerManager.GetPlayerByCharacterGuid(result.recipientId))
				{
					recipient->SendMailNotify();
				}
			}

			const auto strongThis = weakThis.lock();
			if (!strongThis)
			{
				return;
			}

			strongThis->GetConnection().sendSinglePacket([senderGuid, &result](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::realm_world_packet::MailDraftResult);
				outPacket
					<< io::write<uint64>(senderGuid)
					<< io::write<uint8>(result.result);
				outPacket.Finish();
			});
		};

		m_database.asyncRequestKeyed(draft.senderGuid, std::move(sendResult), &IDatabase::CreateMail, draft);
		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnMailTakeMoney(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint64 mailId = 0;
		if (!(packet >> io::read<uint64>(characterGuid) >> io::read<uint64>(mailId)))
		{
			ELOG("Failed to parse MailTakeMoney packet");
			return PacketParseResult::Disconnect;
		}

		std::weak_ptr weakThis{ shared_from_this() };
		auto sendResult = [weakThis, characterGuid, mailId](std::optional<uint32> money)
		{
			const auto strongThis = weakThis.lock();
			if (!strongThis)
			{
				return;
			}

			uint8 result = mail_result::Ok;
			if (!money)
			{
				result = mail_result::InternalError;
			}
			else if (*money == 0)
			{
				result = mail_result::MailNotFound;
			}

			strongThis->GetConnection().sendSinglePacket([characterGuid, mailId, result, amount = money.value_or(0)](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::realm_world_packet::MailTakeMoneyResult);
				outPacket
					<< io::write<uint64>(characterGuid)
					<< io::write<uint64>(mailId)
					<< io::write<uint8>(result)
					<< io::write<uint32>(amount);
				outPacket.Finish();
			});
		};

		m_database.asyncRequestKeyed(characterGuid, std::move(sendResult), &IDatabase::TakeMailMoney, characterGuid, mailId);
		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnMailTakeItem(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint64 mailId = 0;
		uint64 attachmentId = 0;
		if (!(packet >> io::read<uint64>(characterGuid) >> io::read<uint64>(mailId) >> io::read<uint64>(attachmentId)))
		{
			ELOG("Failed to parse MailTakeItem packet");
			return PacketParseResult::Disconnect;
		}

		std::weak_ptr weakThis{ shared_from_this() };
		auto sendResult = [weakThis, characterGuid, mailId](std::optional<MailAttachment> attachment)
		{
			const auto strongThis = weakThis.lock();
			if (!strongThis)
			{
				return;
			}

			const uint8 result = attachment ? mail_result::Ok : mail_result::MailNotFound;

			strongThis->GetConnection().sendSinglePacket([characterGuid, mailId, result, attachment = attachment.value_or(MailAttachment{})](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::realm_world_packet::MailTakeItemResult);
				outPacket
					<< io::write<uint64>(characterGuid)
					<< io::write<uint64>(mailId)
					<< io::write<uint8>(result)
					<< attachment;
				outPacket.Finish();
			});
		};

		m_database.asyncRequestKeyed(characterGuid, std::move(sendResult), &IDatabase::TakeMailItem, characterGuid, mailId, attachmentId);
		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnMailRestoreItem(auth::IncomingPacket& packet)
	{
		uint64 mailId = 0;
		MailAttachment attachment;
		if (!(packet >> io::read<uint64>(mailId) >> attachment))
		{
			ELOG("Failed to parse MailRestoreItem packet");
			return PacketParseResult::Disconnect;
		}

		m_database.asyncRequest([mailId](bool success)
		{
			if (!success)
			{
				ELOG("Failed to restore mail item attachment for mail " << mailId << " - the item is lost!");
			}
		}, &IDatabase::RestoreMailItem, mailId, attachment);

		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnDeleteInventoryItems(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint32 operationId = 0;
		uint16 slotCount = 0;

		if (!(packet
			>> io::read<uint64>(characterGuid)
			>> io::read<uint32>(operationId)
			>> io::read<uint16>(slotCount)))
		{
			ELOG("Failed to parse DELETE_INVENTORY_ITEMS packet header");
			return PacketParseResult::Disconnect;
		}

		DLOG("Received request to delete " << slotCount << " inventory items for character " << log_hex_digit(characterGuid)
			<< " (operationId: " << operationId << ")");

		// Parse all slot indices
		std::vector<uint16> slots;
		slots.reserve(slotCount);

		for (uint16 i = 0; i < slotCount; ++i)
		{
			uint16 slot = 0;
			if (!(packet >> io::read<uint16>(slot)))
			{
				ELOG("Failed to parse slot " << i << " in DELETE_INVENTORY_ITEMS packet");
				return PacketParseResult::Disconnect;
			}
			slots.push_back(slot);
		}

		// Send result back to World Server. Held weakly for the same reason as in OnSaveInventoryItems.
		std::weak_ptr weakThis{ shared_from_this() };
		auto sendResult = [weakThis, characterGuid, operationId](bool success)
		{
			const auto strongThis = weakThis.lock();
			if (!strongThis)
			{
				return;
			}

			strongThis->GetConnection().sendSinglePacket([characterGuid, operationId, success](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::realm_world_packet::InventoryOperationResult);
				outPacket
					<< io::write<uint64>(characterGuid)
					<< io::write<uint32>(operationId)
					<< io::write<uint8>(1)  // Delete operation
					<< io::write<uint8>(success ? 1 : 0);  // Convert bool to uint8
				outPacket.Finish();
			});
		};

		// Call database to delete items asynchronously
		// CRITICAL: Pass slots by value (copy) to ensure they persist through async operation
		m_database.asyncRequestKeyed(characterGuid, std::move(sendResult), &IDatabase::DeleteInventoryItems, characterGuid, slots);

		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnPlayerCharacterLeft(auth::IncomingPacket& packet)
	{
		auth::WorldLeftReason reason;
		uint64 playerGuid = 0;
		if (!(packet >> io::read<uint64>(playerGuid) >> io::read<uint8>(reason)))
		{
			return PacketParseResult::Disconnect;
		}
		
		DLOG("Player character " << log_hex_digit(playerGuid) << " left world instance!");

		CharacterOwnership& ownership = m_manager.GetCharacterOwnership();
		if (ownership.GetOwner(playerGuid) != m_nodeId)
		{
			WLOG("World node " << m_worldName << " reported that character " << log_hex_digit(playerGuid) << " left, but it no longer owned it");
			return PacketParseResult::Pass;
		}

		// Even when the session is gone already: a new session of the same character waits for this.
		// The node saved the character before it sent this, so a load from here on is up to date.
		ownership.Release(playerGuid, m_nodeId);
		m_joinCallbacks.Forget(playerGuid);

		// Notify player about this
		const auto player = m_playerManager.GetPlayerByCharacterGuid(playerGuid);
		if (!player)
		{
			WLOG("Could not find player with character id " << log_hex_digit(playerGuid));
			return PacketParseResult::Pass;
		}

		// Send world instance data
		const auto strong = shared_from_this();
		player->OnWorldLeft(strong, reason);

		return PacketParseResult::Pass;
	}
	void World::SendBugReport(const uint64 characterGuid, const uint64 accountId, const String& characterName, const String& realmName, const game::BugReportPayload& payload) const
	{
		m_connection->sendSinglePacket([&](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_world_packet::BugReport);
			packet
				<< io::write<uint64>(characterGuid)
				<< io::write<uint64>(accountId)
				<< io::write_dynamic_range<uint8>(characterName)
				<< io::write_dynamic_range<uint8>(realmName)
				<< payload;
			packet.Finish();
		});
	}

	void World::SendShutdown() const
	{
		m_connection->sendSinglePacket([](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_world_packet::Shutdown);
			packet.Finish();
		});
	}

	void World::SendPlayerPetData(const uint64 characterGuid, const std::vector<PersistentPetData>& pets) const
	{
		m_connection->sendSinglePacket([characterGuid, &pets](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_world_packet::PlayerPetData);
			packet << io::write<uint64>(characterGuid);
			WritePersistentPets(packet, pets);
			packet.Finish();
		});
	}

	void World::SendPetCreated(const uint64 characterGuid, const PersistentPetData& pet) const
	{
		SendCharacterOrder(characterGuid, auth::realm_world_packet::PetCreated, [&pet](io::Writer& writer)
		{
			writer << pet;
		});
	}

	PacketParseResult World::OnPetData(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		std::vector<PersistentPetData> pets;
		if (!(packet >> io::read<uint64>(characterGuid)) || !ReadPersistentPets(packet, pets))
		{
			ELOG("Failed to read PetData packet");
			return PacketParseResult::Disconnect;
		}

		m_petModule.SavePets(characterGuid, std::move(pets));
		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnCreatePet(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		PersistentPetData request;
		if (!(packet >> io::read<uint64>(characterGuid) >> request))
		{
			ELOG("Failed to read CreatePet packet");
			return PacketParseResult::Disconnect;
		}

		// The answer goes to the node the character is on when the pet exists, which is not this one
		// if the character changed its node meanwhile (then the next join hands the pet over).
		PlayerManager& playerManager = m_playerManager;
		m_petModule.CreatePet(characterGuid, request, [&playerManager, characterGuid](const PersistentPetData& created)
		{
			const Player* player = playerManager.GetPlayerByCharacterGuid(characterGuid);
			if (!player)
			{
				return;
			}

			if (const auto world = player->GetOwningWorld())
			{
				world->SendPetCreated(characterGuid, created);
			}
		});

		return PacketParseResult::Pass;
	}

	void World::SendSetSubsystemEnabled(const game::Subsystem subsystem, const bool enabled) const
	{
		m_connection->sendSinglePacket([subsystem, enabled](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_world_packet::SetSubsystemEnabled);
			packet << io::write<uint8>(subsystem) << io::write<uint8>(enabled ? 1 : 0);
			packet.Finish();
		});
	}

	PacketParseResult World::OnSubsystemStatus(auth::IncomingPacket& packet)
	{
		uint8 count = 0;
		if (!(packet >> io::read<uint8>(count)))
		{
			ELOG("Failed to read SubsystemStatus packet");
			return PacketParseResult::Disconnect;
		}

		SubsystemStatusList changed;
		for (uint8 i = 0; i < count; ++i)
		{
			uint8 id = 0;
			uint8 status = 0;
			if (!(packet >> io::read<uint8>(id) >> io::read<uint8>(status)))
			{
				ELOG("Failed to read SubsystemStatus packet entry");
				return PacketParseResult::Disconnect;
			}

			// Only world-owned subsystems are this node's to decide.
			if (id >= game::subsystem::Count_ || status >= game::subsystem_status::Count_ ||
				game::GetSubsystemOwner(static_cast<game::Subsystem>(id)) != game::subsystem_owner::World)
			{
				continue;
			}

			const auto typedStatus = static_cast<game::SubsystemStatus>(status);
			if (m_subsystemStatus[id] != typedStatus)
			{
				m_subsystemStatus[id] = typedStatus;
				changed.emplace_back(static_cast<game::Subsystem>(id), typedStatus);
			}
		}

		if (changed.empty())
		{
			return PacketParseResult::Pass;
		}

		for (const auto& [id, status] : changed)
		{
			ILOG("World node " << m_worldName << ": subsystem " << game::GetSubsystemName(id) << " is now " << (status == game::subsystem_status::Available ? "available" : "unavailable"));
		}

		m_playerManager.ForEachPlayer([this, &changed](Player& player)
		{
			if (player.GetWorld().get() == this)
			{
				player.SendSubsystemStatus(changed);
			}
		});

		return PacketParseResult::Pass;
	}

	PacketParseResult World::OnBugReportResult(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint8 result = 0;
		if (!(packet >> io::read<uint64>(characterGuid) >> io::read<uint8>(result)))
		{
			ELOG("Failed to read BugReportResult packet");
			return PacketParseResult::Disconnect;
		}

		if (result >= game::bug_report_result::Count_)
		{
			result = game::bug_report_result::Invalid;
		}

		if (Player* player = m_playerManager.GetPlayerByCharacterGuid(characterGuid))
		{
			SendBugReportResult(*player, static_cast<game::BugReportResult>(result));
		}

		return PacketParseResult::Pass;
	}
}
