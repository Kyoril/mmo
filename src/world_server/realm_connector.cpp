// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "base/crash_context.h"
#include "game/gm_flags.h"
#include "realm_connector.h"

#include "player.h"
#include "player_manager.h"
#include "game_server/world/world_instance_manager.h"
#include "game_server/world/world_instance.h"
#include "version.h"

#include "base/utilities.h"
#include "base/clock.h"
#include "base/constants.h"
#include "base/timer_queue.h"
#include "game_server/character_data.h"
#include "game_server/inventory.h"
#include "game/chat_type.h"
#include "game_server/objects/game_player_s.h"
#include "game_protocol/game_protocol.h"
#include "game_server/world_server_inventory_repository.h"
#include "group_manager.h"
#include "bug_report_service.h"
#include "log/default_log_levels.h"
#include "proto_data/project.h"


namespace mmo
{
	RealmConnector::RealmConnector(asio::io_service& io, TimerQueue& queue, const std::set<uint64>& defaultHostedMapIds, PlayerManager& playerManager, WorldInstanceManager& worldInstanceManager,
		const proto::Project& project, ConditionMgr& conditionMgr, GroupManager& groupManager)
		: auth::Connector(std::make_unique<asio::ip::tcp::socket>(io), nullptr)
		, m_ioService(io)
		, m_timerQueue(queue)
		, m_playerManager(playerManager)
		, m_worldInstanceManager(worldInstanceManager)
		, m_willReconnect(false)
		, m_project(project)
		, m_conditionMgr(conditionMgr)
		, m_groupManager(groupManager)
	{
		UpdateHostedMapList(defaultHostedMapIds);

		m_worldInstanceManager.instanceCreated += [&](const InstanceId id)
		{
			NotifyInstanceCreated(id);
		};
		m_worldInstanceManager.instanceDestroyed += [&](const InstanceId id)
		{
			NotifyInstanceDestroyed(id);
		};
	}

	RealmConnector::~RealmConnector() = default;

	void RealmConnector::Reset()
	{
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

		// Clear all packet handlers just to be sure
		m_packetHandlers.clear();
	}
	
	void RealmConnector::DoSRP6ACalculation()
	{
		// Generate a
		m_a.setRand(19 * 8);
		assert(m_a.asUInt32() > 0);

		// Hash generator
		HashGeneratorSha1 gen;

		// Calculate x
		gen.update(reinterpret_cast<const char*>(m_s.asByteArray().data()), m_s.getNumBytes());
		gen.update(reinterpret_cast<const char*>(m_authHash.data()), m_authHash.size());
		SHA1Hash xHash = gen.finalize();
		m_x.setBinary(xHash.data(), xHash.size());

		// Calculate v
		m_v = constants::srp::g.modExp(m_x, constants::srp::N);

		// Calculate A
		m_A = constants::srp::g.modExp(m_a, constants::srp::N);

		// Calculate u
		SHA1Hash uHash = Sha1_BigNumbers({ m_A, m_B });
		m_u.setBinary(uHash.data(), uHash.size());

		// Calculate S
		BigNumber k{ 3 };
		m_S = (m_B - k * constants::srp::g.modExp(m_x, constants::srp::N)).modExp((m_a + m_u * m_x), constants::srp::N);
		assert(m_S.asUInt32() > 0);

		// Calculate proof hashes M1 (client) and M2 (server)

		// Split it into 2 separate strings, interleaved
		// Leave space for terminating 0
		char S1[16 + 1], S2[16 + 1];
		auto arrS = m_S.asByteArray(32);
		for (uint32 i = 0; i < 16; i++)
		{
			S1[i] = arrS[i * 2];
			S2[i] = arrS[i * 2 + 1];
		}

		// Calculate the hash for each string
		gen.update(static_cast<const char*>(S1), 16);
		SHA1Hash S1hash = gen.finalize();
		gen.update(static_cast<const char*>(S2), 16);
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
		m_sessionKey.setBinary(static_cast<uint8*>(S_hash), 40);

		// Generate hash of plain username
		gen.update(static_cast<const char*>(m_authName.c_str()), m_authName.size());
		const auto userhash2 = gen.finalize();

		// Generate N and g hashes
		const auto Nhash = Sha1_BigNumbers({ constants::srp::N });
		const auto ghash = Sha1_BigNumbers({ constants::srp::g });

		// Combine N and g hash like this: (N ^ g)
		uint8 Ng_hash[20];
		for (uint32 i = 0; i < 20; i++) Ng_hash[i] = Nhash[i] ^ ghash[i];

		// Convert hashes into big numbers so we can calculate easier
		BigNumber t_acc{ userhash2.data(), userhash2.size() };
		BigNumber t_Ng_hash{ Ng_hash, 20 };

		// Caluclate M1 hash sent to the server
		Sha1_Add_BigNumbers(gen, { t_Ng_hash, t_acc, m_s, m_A, m_B });
		gen.update(reinterpret_cast<const char*>(S_hash), 40);
		M1hash = gen.finalize();

		// Calculate M2 hash to store for later comparison on server answer
		Sha1_Add_BigNumbers(gen, { m_A });
		gen.update(reinterpret_cast<const char*>(M1hash.data()), M1hash.size());
		gen.update(reinterpret_cast<const char*>(S_hash), 40);
		M2hash = gen.finalize();
	}

	bool RealmConnector::Login(const std::string& serverAddress, uint16 port, const std::string& worldName, std::string password)
	{
		// Reset authentication status
		Reset();

		// Copy data for later use in reconnect timer
		m_realmAddress = serverAddress;
		m_realmPort = port;

		// Apply username and convert it to uppercase letters
		m_authName = worldName;
		std::transform(m_authName.begin(), m_authName.end(), m_authName.begin(), ::toupper);

		// Calculate auth hash
		bool hexParseError = false;
		m_authHash = sha1ParseHex(password, &hexParseError);

		// Check for errors
		if (hexParseError)
		{
			ELOG("Invalid world password hash string provided! SHA1 hashes are represented by a 20-character hex string!");
			return false;
		}

		// Connect to the server at localhost
		connect(serverAddress, port, *this, m_ioService);
		return true;
	}
	
	PacketParseResult RealmConnector::OnLogonChallenge(auth::Protocol::IncomingPacket& packet)
	{
		ClearPacketHandler(auth::realm_world_packet::LogonChallenge);

		// Read the response code
		uint8 result = 0;
		packet >> io::read<uint8>(result);

		// If it was successful, read additional server data
		if (result == auth::auth_result::Success)
		{
			// Read B number
			std::array<uint8, 32> B{};
			packet >> io::read_range(B);
			m_B.setBinary(B.data(), B.size());

			// Read and verify g
			uint8 g = 0;
			packet >> io::read<uint8>(g);
			ASSERT(g == constants::srp::g.asUInt32());

			// Read and verify N
			std::array<uint8, 32> N{};
			packet >> io::read_range(N);
			BigNumber numN{ N.data(), N.size() };
			ASSERT(numN == constants::srp::N);

			// Read s (salt)
			std::array<uint8, 32> s{};
			packet >> io::read_range(s);
			m_s.setBinary(s.data(), s.size());

			// Do srp6a calculations
			DoSRP6ACalculation();

			// Accept LogonProof packets from the login server from here on
			RegisterPacketHandler(auth::realm_world_packet::LogonProof, *this, &RealmConnector::OnLogonProof);

			// Send response packet
			sendSinglePacket([&](auth::OutgoingPacket& outPacket)
			{
				// Proof packet contains only A and M1 hash value
				outPacket.Start(auth::world_realm_packet::LogonProof);
				// A must be sent as a fixed 32-byte value. asByteArray() without a minimum
				// size strips leading zero bytes (~1/256 logins), which would shorten the
				// payload and misalign the realm server's fixed-size read of A and M1.
				outPacket << io::write_range(m_A.asByteArray(32));
				outPacket << io::write_range(M1hash);
				outPacket.Finish();
			});
		}
		else
		{
			OnLoginError(static_cast<auth::AuthResult>(result));
			return PacketParseResult::Disconnect;
		}

		return PacketParseResult::Pass;
	}

	void RealmConnector::OnLoginError(auth::AuthResult result)
	{
		// A version mismatch is worth spelling out. It is not a misconfiguration the operator can
		// fix by editing anything -- the two binaries were built from different revisions of the
		// protocol -- and the reconnect loop below would otherwise repeat a bare hex code forever.
		if (result == auth::auth_result::FailVersionUpdate || result == auth::auth_result::FailVersionInvalid)
		{
			ELOG("[Realm Server] This world server speaks auth protocol " << auth::ProtocolVersion
				<< " / game protocol " << game::ProtocolVersion << ", which the realm server rejected."
				<< " Rebuild the world and realm servers from the same revision.");
			QueueReconnect();
			return;
		}

		// Output error code in chat before terminating the application
		ELOG("[Realm Server] Could not authenticate world at realm server. Error code 0x" << std::hex << static_cast<uint16>(result));
		QueueReconnect();
	}

	void RealmConnector::Shutdown()
	{
		m_shuttingDown = true;
		m_willReconnect = false;

		if (m_playerServer)
		{
			m_playerServer->Stop();
		}

		resetListener();
		close();
	}

	bool RealmConnector::AcceptPlayers(const uint16 port, const String& publicAddress, const uint16 publicPort)
	{
		m_playerServer = std::make_unique<PlayerServer>(m_ioService, *this);
		if (!m_playerServer->Start(port))
		{
			return false;
		}

		m_publicAddress = publicAddress;
		m_publicPort = publicPort;
		ILOG("Accepting players on port " << port << ", they reach this node at " << publicAddress << ":" << publicPort);
		return true;
	}

	void RealmConnector::QueueReconnect()
	{
		// Nothing to reconnect to during shutdown -- see Shutdown().
		if (m_shuttingDown)
		{
			return;
		}

		// Prevent double timer
		if (m_willReconnect)
		{
			return;
		}

		Reset();
		close();

		m_willReconnect = true;


		// Termination callback
		const auto reconnect = [this]() {
			m_willReconnect = false;

			// Re-checked here as well as above: the timer event cannot be cancelled once queued,
			// so shutdown between queueing and firing has to be caught at the point of use.
			if (m_shuttingDown)
			{
				return;
			}

			connect(m_realmAddress, m_realmPort, *this, m_ioService);
		};

		// Notify the user
		WLOG("Reconnect in 5 seconds...");
		m_timerQueue.AddEvent(reconnect, m_timerQueue.GetNow() + constants::OneSecond * 5);
	}

	void RealmConnector::PropagateHostedMapIds()
	{
		sendSinglePacket([&](auth::OutgoingPacket& outPacket)
		{
			// Proof packet contains only A and M1 hash value
			outPacket.Start(auth::world_realm_packet::PropagateMapList);
			outPacket << io::write_dynamic_range<uint16>(m_hostedMapIds) << io::write<uint32>(m_playerCapacity)
				<< io::write_dynamic_range<uint8>(m_publicAddress) << io::write<uint16>(m_publicPort);
			outPacket.Finish();
		});
	}

	void RealmConnector::SendCharacterGroupUpdate(GamePlayerS& character, const std::vector<uint64>& nearbyMembers)
	{
		sendSinglePacket([&character, &nearbyMembers](auth::OutgoingPacket& outPacket)
			{
				const Vector3 location(character.GetPosition());
				const uint32 powerType = character.Get<uint32>(object_fields::PowerType);

				outPacket.Start(auth::world_realm_packet::PlayerGroupUpdate);
				outPacket
					<< io::write<uint64>(character.GetGuid())
					<< io::write_dynamic_range<uint8>(nearbyMembers)
					<< io::write<uint32>(character.Get<uint32>(object_fields::Health))
					<< io::write<uint32>(character.Get<uint32>(object_fields::MaxHealth))
					<< io::write<uint8>(powerType)
					<< io::write<uint32>(character.Get<uint32>(object_fields::Mana + powerType))
					<< io::write<uint32>(character.Get<uint32>(object_fields::MaxMana + powerType))
					<< io::write<uint8>(character.GetLevel())
					<< io::write<uint32>(character.GetWorldInstance()->GetMapId())
					<< io::write<uint32>(0) // Zone
					<< io::write<float>(location.x)
					<< io::write<float>(location.y)
					<< io::write<float>(location.z);
				outPacket.Finish();
			});
	}

	void RealmConnector::UpdateHostedMapList(const std::set<uint64>& mapIds)
	{
		m_hostedMapIds.clear();
		std::copy(mapIds.begin(), mapIds.end(), std::back_inserter(m_hostedMapIds));

		if (!m_sessionKey.isZero())
		{
			PropagateHostedMapIds();
		}
	}

	void RealmConnector::NotifyInstanceCreated(InstanceId instanceId)
	{
		sendSinglePacket([instanceId](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::world_realm_packet::InstanceCreated);
			outPacket << instanceId;
			outPacket.Finish();
		});
	}

	void RealmConnector::NotifyInstanceDestroyed(InstanceId instanceId)
	{
		sendSinglePacket([instanceId](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::world_realm_packet::InstanceDestroyed);
			outPacket << instanceId;
			outPacket.Finish();
		});
	}

	void RealmConnector::SendProxyPacket(uint64 characterGuid, uint16 packetId, uint32 packetSize, const std::vector<char>& packetContent, bool flush)
	{
		if (m_directCharacters.contains(characterGuid))
		{
			m_playerServer->Send(characterGuid, packetContent, flush);
			return;
		}

		sendSinglePacket([characterGuid, packetId, packetSize, &packetContent](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::world_realm_packet::ProxyPacket);
			outPacket
				<< io::write<uint64>(characterGuid)
				<< io::write<uint16>(packetId)
				<< io::write<uint32>(packetSize)
				<< io::write_dynamic_range<uint32>(packetContent);
			outPacket.Finish();
		}, flush);
	}

	void RealmConnector::SendCharacterData(uint32 mapId, const InstanceId& instanceId, uint32 timePlayed, const GamePlayerS& character)
	{
		sendSinglePacket([&character, mapId, &instanceId, timePlayed](auth::OutgoingPacket & outPacket)
		{
			outPacket.Start(auth::world_realm_packet::CharacterData);
			outPacket
				<< io::write<uint64>(character.GetGuid())
				<< io::write<uint32>(mapId)
				<< instanceId
				<< io::write<uint32>(timePlayed)
				<< character;
			outPacket.Finish();
		});
	}

	void RealmConnector::SendQuestData(uint64 characterGuid, uint32 questId, const QuestStatusData& questData)
	{
		sendSinglePacket([characterGuid, questId, &questData](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::QuestData);
				outPacket
					<< io::write<uint64>(characterGuid)
					<< io::write<uint32>(questId)
					<< questData;
				outPacket.Finish();
			});
	}

	void RealmConnector::SendPetData(const uint64 characterGuid, const std::vector<PersistentPetData>& pets)
	{
		sendSinglePacket([characterGuid, &pets](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::PetData);
				outPacket << io::write<uint64>(characterGuid);
				WritePersistentPets(outPacket, pets);
				outPacket.Finish();
			});
	}

	void RealmConnector::SendCreatePet(const uint64 characterGuid, const PersistentPetData& request)
	{
		sendSinglePacket([characterGuid, &request](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::CreatePet);
				outPacket << io::write<uint64>(characterGuid) << request;
				outPacket.Finish();
			});
	}

	void RealmConnector::SendTeleportRequest(uint64 characterGuid, uint32 mapId, const Vector3& position, const Radian& facing, const bool landsSafely)
	{
		sendSinglePacket([characterGuid, mapId, &position, &facing, landsSafely](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::TeleportRequest);
				outPacket
					<< io::write<uint64>(characterGuid)
					<< io::write<uint32>(mapId)
					<< io::write<float>(position.x)
					<< io::write<float>(position.y)
					<< io::write<float>(position.z)
					<< io::write<float>(facing.GetValueRadians())
					<< io::write<uint8>(landsSafely);
				outPacket.Finish();
			});
	}

	void RealmConnector::SendShardMoveReady(const uint64 characterGuid, const InstanceId& target)
	{
		sendSinglePacket([characterGuid, &target](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::ShardMoveReady);
				outPacket << io::write<uint64>(characterGuid) << target;
				outPacket.Finish();
			});
	}

	void RealmConnector::SendShardMoveRefused(const uint64 characterGuid)
	{
		sendSinglePacket([characterGuid](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::ShardMoveRefused);
				outPacket << io::write<uint64>(characterGuid);
				outPacket.Finish();
			});
	}

	void RealmConnector::SendHandOverGivenUp(const uint64 characterGuid, const uint64 ticketId)
	{
		sendSinglePacket([characterGuid, ticketId](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::HandOverGivenUp);
				outPacket << io::write<uint64>(characterGuid) << io::write<uint64>(ticketId);
				outPacket.Finish();
			});
	}

	void RealmConnector::SendCharacterTransit(const uint64 characterGuid, const uint32 ordersSeen, const CharacterTransit& transit)
	{
		sendSinglePacket([characterGuid, ordersSeen, &transit](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::CharacterTransit);
				outPacket << io::write<uint64>(characterGuid) << io::write<uint32>(ordersSeen) << transit;
				outPacket.Finish();
			});
	}

	void RealmConnector::SendReservationStatus(const uint64 characterGuid, const uint64 ticketId, const auth::ReservationStatus status)
	{
		sendSinglePacket([characterGuid, ticketId, status](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::ReservationStatus);
				outPacket << io::write<uint64>(characterGuid) << io::write<uint64>(ticketId) << io::write<uint8>(status);
				outPacket.Finish();
			});
	}

	void RealmConnector::NotifyWorldInstanceLeft(uint64 characterGuid, auth::WorldLeftReason reason)
	{
		// Everything the client still has to know is sent by now.
		if (m_directCharacters.erase(characterGuid) > 0)
		{
			m_playerServer->Farewell(characterGuid);
		}

		sendSinglePacket([characterGuid, reason](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::PlayerCharacterLeft);
				outPacket
					<< io::write<uint64>(characterGuid)
					<< io::write<uint8>(static_cast<uint8>(reason));
				outPacket.Finish();
			});
	}

void RealmConnector::SendSaveInventoryItems(uint64 characterGuid, uint32 operationId, const std::vector<ItemData>& items)
{
	// CRITICAL: Capture items by value to ensure they're not destroyed before async send
	sendSinglePacket([characterGuid, operationId, items](auth::OutgoingPacket& outPacket)
	{
		outPacket.Start(auth::world_realm_packet::SaveInventoryItems);
		outPacket
			<< io::write<uint64>(characterGuid)
			<< io::write<uint32>(operationId)
			<< io::write<uint16>(static_cast<uint16>(items.size()));

		for (const auto& item : items)
		{
			outPacket << item;
		}

		outPacket.Finish();
	});
}

void RealmConnector::SendDeleteInventoryItems(uint64 characterGuid, uint32 operationId, const std::vector<uint16>& slots)
{
		// CRITICAL: Capture slots by value to ensure they're not destroyed before async send
		sendSinglePacket([characterGuid, operationId, slots](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::world_realm_packet::DeleteInventoryItems);
			outPacket
				<< io::write<uint64>(characterGuid)
				<< io::write<uint32>(operationId)
				<< io::write<uint16>(static_cast<uint16>(slots.size()));

			for (const auto slot : slots)
			{
				outPacket << io::write<uint16>(slot);
			}

			outPacket.Finish();
		});
	}

	PacketParseResult RealmConnector::OnLogonProof(auth::IncomingPacket& packet)
	{
		ClearPacketHandler(auth::realm_world_packet::LogonProof);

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
				ILOG("Successfully authenticated at the realm server! Players should now be ready to play on this world node!");
				RegisterPacketHandler(auth::realm_world_packet::PlayerCharacterJoin, *this, &RealmConnector::OnPlayerCharacterJoin);
				RegisterPacketHandler(auth::realm_world_packet::SetGmFlags, *this, &RealmConnector::OnSetGmFlags);
				RegisterPacketHandler(auth::realm_world_packet::PlayerCharacterLeave, *this, &RealmConnector::OnPlayerCharacterLeave);
				RegisterPacketHandler(auth::realm_world_packet::ProxyPacket, *this, &RealmConnector::OnProxyPacket);
				RegisterPacketHandler(auth::realm_world_packet::LocalChatMessage, *this, &RealmConnector::OnLocalChatMessage);
				RegisterPacketHandler(auth::realm_world_packet::FetchCharacterLocation, *this, &RealmConnector::OnFetchCharacterLocation);
				RegisterPacketHandler(auth::realm_world_packet::TeleportRequest, *this, &RealmConnector::OnTeleportRequest);
				RegisterPacketHandler(auth::realm_world_packet::PlayerGroupChanged, *this, &RealmConnector::OnPlayerGroupChanged);
				RegisterPacketHandler(auth::realm_world_packet::PlayerGuildChanged, *this, &RealmConnector::OnPlayerGuildChanged);
				RegisterPacketHandler(auth::realm_world_packet::PlayerGroupLootMethodChanged, *this, &RealmConnector::OnPlayerGroupLootMethodChanged);
				RegisterPacketHandler(auth::realm_world_packet::InventoryOperationResult, *this, &RealmConnector::OnInventoryOperationResult);
				RegisterPacketHandler(auth::realm_world_packet::MailDraftResult, *this, &RealmConnector::OnMailDraftResult);
				RegisterPacketHandler(auth::realm_world_packet::MailTakeMoneyResult, *this, &RealmConnector::OnMailTakeMoneyResult);
				RegisterPacketHandler(auth::realm_world_packet::MailTakeItemResult, *this, &RealmConnector::OnMailTakeItemResult);
				RegisterPacketHandler(auth::realm_world_packet::TimeOfDay, *this, &RealmConnector::OnTimeOfDay);
				RegisterPacketHandler(auth::realm_world_packet::BugReport, *this, &RealmConnector::OnBugReport);
				RegisterPacketHandler(auth::realm_world_packet::SetSubsystemEnabled, *this, &RealmConnector::OnSetSubsystemEnabled);
				RegisterPacketHandler(auth::realm_world_packet::Shutdown, *this, &RealmConnector::OnShutdown);
				RegisterPacketHandler(auth::realm_world_packet::ResetInstance, *this, &RealmConnector::OnResetInstance);
				RegisterPacketHandler(auth::realm_world_packet::EndShard, *this, &RealmConnector::OnEndShard);
				RegisterPacketHandler(auth::realm_world_packet::PlayerPetData, *this, &RealmConnector::OnPlayerPetData);
				RegisterPacketHandler(auth::realm_world_packet::PetCreated, *this, &RealmConnector::OnPetCreated);
				RegisterPacketHandler(auth::realm_world_packet::CreateShard, *this, &RealmConnector::OnCreateShard);
				RegisterPacketHandler(auth::realm_world_packet::MoveToShard, *this, &RealmConnector::OnMoveToShard);
				RegisterPacketHandler(auth::realm_world_packet::CancelMoveToShard, *this, &RealmConnector::OnCancelMoveToShard);
				RegisterPacketHandler(auth::realm_world_packet::ReserveCharacter, *this, &RealmConnector::OnReserveCharacter);
				RegisterPacketHandler(auth::realm_world_packet::CancelReservation, *this, &RealmConnector::OnCancelReservation);
				RegisterPacketHandler(auth::realm_world_packet::HandOverCharacter, *this, &RealmConnector::OnHandOverCharacter);

				m_loggedIn = true;
				if (m_subsystems)
				{
					SendSubsystemStatus(m_subsystems->GetWorldOwnedStatus());
				}
				
				PropagateHostedMapIds();
			}
			else
			{
				// Output error code in chat before terminating the application
				ELOG("[Login Server] Could not authenticate world at realm server, hash mismatch detected!");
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
	
	PacketParseResult RealmConnector::OnPlayerCharacterJoin(auth::IncomingPacket& packet)
	{
		// Read packet data
		const auto request = std::make_shared<JoinRequest>();
		CharacterData& characterData = request->characterData;
		if (!(packet >> characterData))
		{
			ELOG("Failed to read PLAYER_CHARACTER_JOIN packet");
			return PacketParseResult::Disconnect;
		}

		// Read the account's active feature keys (entitlements).
		std::vector<std::string>& accountFeatures = request->accountFeatures;
		uint8 featureCount = 0;
		if (!(packet >> io::read<uint8>(featureCount)))
		{
			ELOG("Failed to read PLAYER_CHARACTER_JOIN packet");
			return PacketParseResult::Disconnect;
		}
		accountFeatures.reserve(featureCount);
		for (uint8 i = 0; i < featureCount; ++i)
		{
			std::string key;
			if (!(packet >> io::read_container<uint8>(key)))
			{
				ELOG("Failed to read PLAYER_CHARACTER_JOIN packet");
				return PacketParseResult::Disconnect;
			}
			accountFeatures.push_back(std::move(key));
		}

		// Read the client locale so localized game data (gossip / quest-giver text) is served correctly.
		uint32 localeValue = 0;
		uint8 landsSafely = 0;
		uint8 joinMode = auth::join_mode::Proxied;
		if (!(packet >> io::read<uint32>(localeValue) >> io::read<uint8>(request->gmLevel) >> io::read<uint8>(landsSafely) >> io::read<uint8>(joinMode)) ||
			joinMode >= auth::join_mode::Count_)
		{
			ELOG("Failed to read PLAYER_CHARACTER_JOIN packet");
			return PacketParseResult::Disconnect;
		}
		request->locale = LocaleIndexFromValue(localeValue);
		request->landsSafely = landsSafely != 0;

		NodeTicket ticket;
		ticket.gmLevel = request->gmLevel;
		if (joinMode == auth::join_mode::Ticket && !(packet >> io::read<uint64>(ticket.id) >> io::read_range(ticket.key)))
		{
			ELOG("Failed to read PLAYER_CHARACTER_JOIN packet");
			return PacketParseResult::Disconnect;
		}
		if (joinMode == auth::join_mode::Adopt && !(packet >> io::read<uint64>(ticket.id) >> request->transit.emplace()))
		{
			ELOG("Failed to read PLAYER_CHARACTER_JOIN packet");
			return PacketParseResult::Disconnect;
		}

		DLOG("Player character " << log_hex_digit(characterData.characterId) << " wants to join world...");

		// A join can arrive for a character that is still registered here. The realm kicks the old
		// session and admits the new one, and the leave and join packets that result are not
		// ordered against each other - a player who reconnects quickly enough overtakes their own
		// logout. The new session wins, so the stale one is torn down rather than asserted on.
		//
		// Letting it through was fatal both ways round. PlayerManager::AddPlayer asserts the guid
		// is absent, so a debug server aborted outright; without the assert its emplace keeps the
		// existing entry and silently drops the new player, which then dies unregistered - taking
		// with it the WorldInstance registration that GameUnitS::OnDespawn needs in order to
		// abandon an in-flight cast, and the cast-time countdown later fires into freed memory.
		// Both crashes were found by the bot swarm within minutes of it running.
		RemoveStaleCharacter(characterData.characterId);

		if (!m_project.classes.getById(characterData.classId) || !m_project.races.getById(characterData.raceId))
		{
			ELOG("Character data contains unknown class id " << characterData.classId << " or race id " << characterData.raceId
				<< " - ensure data project is up to date with the realm!");
			DropReservation(characterData.characterId, ticket.id);
			SendJoinFailed(characterData.characterId);
			return PacketParseResult::Pass;
		}

		WorldInstance* instance = characterData.instanceId.is_nil() ? nullptr : m_worldInstanceManager.GetInstanceById(characterData.instanceId);
		if (!instance)
		{
			const proto::MapEntry* mapEntry = m_project.maps.getById(characterData.mapId);
			if (mapEntry && mapEntry->instancetype() == proto::MapEntry_MapInstanceType_GLOBAL)
			{
				// Shards of persistent maps exist only on the realm's order. It chose one that is gone.
				WLOG("Character " << log_hex_digit(characterData.characterId) << " cannot join map " << characterData.mapId
					<< ": there is no shard " << characterData.instanceId);
				DropReservation(characterData.characterId, ticket.id);
				SendJoinFailed(characterData.characterId);
				return PacketParseResult::Pass;
			}

			// The realm chooses the ids of dungeon instances, so that a group that enters together
			// ends up in the same one.
			DLOG("Creating new dungeon instance for map " << characterData.mapId);
			instance = m_worldInstanceManager.CreateInstanceWithId(characterData.mapId, characterData.instanceId);
			if (!instance)
			{
				ELOG("Could not create instance " << characterData.instanceId << " of map " << characterData.mapId);
				SendJoinFailed(characterData.characterId);
				return PacketParseResult::Pass;
			}
		}
		request->reservation = instance->Reserve();

		if (joinMode == auth::join_mode::Proxied)
		{
			SpawnCharacter(*request);
			return PacketParseResult::Pass;
		}

		if (joinMode == auth::join_mode::Adopt)
		{
			const auto reservation = m_reservedCharacters.Take(characterData.characterId, ticket.id);
			if (!reservation || !m_playerServer->Activate(characterData.characterId, ticket.id))
			{
				WLOG("The client of character " << log_hex_digit(characterData.characterId) << " does not wait here any more");
				SendJoinFailed(characterData.characterId);
				return PacketParseResult::Pass;
			}

			m_directCharacters.insert(characterData.characterId);
			SpawnCharacter(*request);
			return PacketParseResult::Pass;
		}

		m_preparedCharacters.Add(characterData.characterId, ticket, [this, request]() { SpawnCharacter(*request); }, GetAsyncTimeMs());
		ScheduleExpiry(PreparedCharacters::TicketLifetimeMs);

		sendSinglePacket([&characterData](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::world_realm_packet::PlayerCharacterPrepared);
			outPacket << io::write_packed_guid(characterData.characterId) << characterData.instanceId;
			outPacket.Finish();
		});
		return PacketParseResult::Pass;
	}

	void RealmConnector::ScheduleExpiry(const GameTime lifetime)
	{
		m_timerQueue.AddEvent([weakThis = weak_from_this()]()
		{
			if (const auto strongThis = std::static_pointer_cast<RealmConnector>(weakThis.lock()))
			{
				strongThis->RemoveExpiredCharacters();
			}
		}, m_timerQueue.GetNow() + lifetime + 100);
	}

	void RealmConnector::DropReservation(const uint64 characterGuid, const uint64 ticketId)
	{
		if (m_reservedCharacters.Take(characterGuid, ticketId))
		{
			m_playerServer->DropWaiting(ticketId);
		}
	}

	void RealmConnector::SendJoinFailed(const ObjectGuid characterGuid)
	{
		sendSinglePacket([characterGuid](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::world_realm_packet::PlayerCharacterJoinFailed);
			outPacket << io::write_packed_guid(characterGuid);
			outPacket.Finish();
		});
	}

	void RealmConnector::RemoveStaleCharacter(const ObjectGuid characterGuid)
	{
		m_preparedCharacters.Remove(characterGuid);
		if (const auto stale = m_playerManager.GetPlayerByCharacterGuid(characterGuid))
		{
			WLOG("Character " << log_hex_digit(characterGuid) << " joined while a previous "
				"session was still registered; removing the stale session first");
			m_playerManager.RemovePlayer(stale);
		}
		if (m_directCharacters.erase(characterGuid) > 0)
		{
			m_playerServer->Farewell(characterGuid);
		}
	}

	void RealmConnector::RemoveExpiredCharacters()
	{
		for (const uint64 characterGuid : m_preparedCharacters.GetExpired(GetAsyncTimeMs()))
		{
			WLOG("The client of character " << log_hex_digit(characterGuid) << " did not connect in time");
			RemoveCharacter(characterGuid, auth::world_left_reason::ConnectionLost);
		}

		for (const ReservedCharacters::Reservation& reservation : m_reservedCharacters.TakeExpired(GetAsyncTimeMs()))
		{
			m_playerServer->DropWaiting(reservation.ticket.id);
			SendReservationStatus(reservation.characterGuid, reservation.ticket.id, auth::reservation_status::Lost);
		}
	}

	PacketParseResult RealmConnector::OnReserveCharacter(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		InstanceId instanceId;
		NodeTicket ticket;
		if (!(packet >> io::read<uint64>(characterGuid) >> instanceId >> io::read<uint8>(ticket.gmLevel)
			>> io::read<uint64>(ticket.id) >> io::read_range(ticket.key)))
		{
			ELOG("Failed to read ReserveCharacter packet from realm");
			return PacketParseResult::Disconnect;
		}

		const WorldInstance* instance = m_worldInstanceManager.GetInstanceById(instanceId);
		if (!instance || !m_playerServer)
		{
			WLOG("Cannot reserve a place for character " << log_hex_digit(characterGuid) << " in instance " << instanceId);
			SendReservationStatus(characterGuid, ticket.id, auth::reservation_status::Refused);
			return PacketParseResult::Pass;
		}

		if (const auto replaced = m_reservedCharacters.Add(characterGuid, ticket, instanceId, instance->Reserve(), GetAsyncTimeMs()))
		{
			m_playerServer->DropWaiting(replaced->ticket.id);
		}
		ScheduleExpiry(ReservedCharacters::LifetimeMs);
		SendReservationStatus(characterGuid, ticket.id, auth::reservation_status::Reserved);
		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnCancelReservation(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint64 ticketId = 0;
		if (!(packet >> io::read<uint64>(characterGuid) >> io::read<uint64>(ticketId)))
		{
			ELOG("Failed to read CancelReservation packet from realm");
			return PacketParseResult::Disconnect;
		}

		DropReservation(characterGuid, ticketId);
		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnHandOverCharacter(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint64 ticketId = 0;
		uint32 validForMs = 0;
		if (!(packet >> io::read<uint64>(characterGuid) >> io::read<uint64>(ticketId) >> io::read<uint32>(validForMs)))
		{
			ELOG("Failed to read HandOverCharacter packet from realm");
			return PacketParseResult::Disconnect;
		}

		const std::shared_ptr<Player> player = m_playerManager.GetPlayerByCharacterGuid(characterGuid);
		if (!player || !m_directCharacters.contains(characterGuid))
		{
			SendHandOverGivenUp(characterGuid, ticketId);
			return PacketParseResult::Pass;
		}

		player->HandOver(ticketId, validForMs);
		return PacketParseResult::Pass;
	}

	bool RealmConnector::WithPlayer(const ObjectGuid characterGuid, std::function<void(Player&)> order, const bool isCounted)
	{
		if (const auto player = m_playerManager.GetPlayerByCharacterGuid(characterGuid))
		{
			if (isCounted)
			{
				player->CountOrder();
			}
			order(*player);
			return true;
		}

		return m_preparedCharacters.Defer(characterGuid, [this, characterGuid, order = std::move(order)]()
		{
			if (const auto player = m_playerManager.GetPlayerByCharacterGuid(characterGuid))
			{
				order(*player);
			}
		});
	}

	std::optional<IPlayerServerHost::TicketInfo> RealmConnector::FindTicket(const uint64 ticketId)
	{
		const std::optional<uint64> characterGuid = m_preparedCharacters.FindByTicket(ticketId, GetAsyncTimeMs());
		if (!characterGuid)
		{
			if (const ReservedCharacters::Reservation* reservation = m_reservedCharacters.FindByTicket(ticketId, GetAsyncTimeMs()))
			{
				return TicketInfo{ reservation->characterGuid, reservation->ticket.gmLevel, reservation->ticket.key, true };
			}
			return std::nullopt;
		}

		const NodeTicket& ticket = *m_preparedCharacters.GetTicket(*characterGuid);
		return TicketInfo{ *characterGuid, ticket.gmLevel, ticket.key };
	}

	void RealmConnector::OnClientReady(const uint64 characterGuid)
	{
		m_directCharacters.insert(characterGuid);
		m_preparedCharacters.Redeem(characterGuid);
	}

	void RealmConnector::OnClientPacket(const uint64 characterGuid, const uint16 opCode, std::vector<uint8>& body)
	{
		if (const auto player = m_playerManager.GetPlayerByCharacterGuid(characterGuid))
		{
			player->HandleProxyPacket(static_cast<game::client_realm_packet::Type>(opCode), body);
		}
	}

	void RealmConnector::OnClientLost(const uint64 characterGuid, const ClientLossReason reason)
	{
		ILOG("Lost the connection to the client of character " << log_hex_digit(characterGuid));
		RemoveCharacter(characterGuid, reason == ClientLossReason::Violation
			? auth::world_left_reason::Disconnect
			: auth::world_left_reason::ConnectionLost);
	}

	void RealmConnector::OnWaitingClientReady(const uint64 characterGuid, const uint64 ticketId)
	{
		SendReservationStatus(characterGuid, ticketId, auth::reservation_status::ClientWaiting);
	}

	void RealmConnector::OnWaitingClientLost(const uint64 characterGuid, const uint64 ticketId)
	{
		if (m_reservedCharacters.Take(characterGuid, ticketId))
		{
			SendReservationStatus(characterGuid, ticketId, auth::reservation_status::Lost);
		}
	}

	PacketParseResult RealmConnector::OnSetGmFlags(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint8 flags = 0;
		if (!(packet >> io::read<uint64>(characterGuid) >> io::read<uint8>(flags)))
		{
			ELOG("Failed to read SetGmFlags packet from realm");
			return PacketParseResult::Disconnect;
		}

		WithPlayer(characterGuid, [flags](Player& player)
		{
			player.SetGodmode((flags & gm_flags::Godmode) != 0);
			player.GetCharacter().SetGmInvisible((flags & gm_flags::Invisible) != 0);
		});
		return PacketParseResult::Pass;
	}

	void RealmConnector::SpawnCharacter(const JoinRequest& request)
	{
		const CharacterData& characterData = request.characterData;
		WorldInstance* const instance = m_worldInstanceManager.GetInstanceById(characterData.instanceId);
		const proto::ClassEntry* const classEntry = m_project.classes.getById(characterData.classId);
		const proto::RaceEntry* const raceEntry = m_project.races.getById(characterData.raceId);
		if (!instance || !classEntry || !raceEntry)
		{
			// Checked when the character was handed over, and the reservation keeps the instance open.
			ELOG("Character " << log_hex_digit(characterData.characterId) << " cannot enter its world instance any more");
			NotifyWorldInstanceLeft(characterData.characterId, auth::world_left_reason::ConnectionLost);
			return;
		}

		// Create the character object
		auto characterObject = std::make_shared<GamePlayerS>(m_project, m_timerQueue);
		characterObject->Initialize();
		characterObject->SetName(characterData.name);
		characterObject->SetConfiguration(characterData.configuration);
		characterObject->Set(object_fields::Guid, characterData.characterId);
		characterObject->Relocate(characterData.position, characterData.facing);

		MovementInfo info = characterObject->GetMovementInfo();
		if (request.transit)
		{
			// It goes on as it was. Auras that root it do so again when they are restored.
			info = request.transit->movement;
			info.timestamp = GetAsyncTimeMs();
			info.movementFlags &= ~(movement_flags::Rooted | movement_flags::PendingRoot | movement_flags::Falling |
				movement_flags::FallingFar | movement_flags::Gliding);
		}
		else
		{
			// Make character fall on login
			info.movementFlags |= movement_flags::Falling;
		}
		characterObject->ApplyMovementInfo(info);

		// Load all known classes before applying the active class so per-class budgets (e.g. talent
		// points derived from class level) resolve correctly.
		characterObject->SetKnownClasses(characterData.knownClasses);

		characterObject->SetClass(*classEntry);
		characterObject->SetRace(*raceEntry);
		characterObject->SetGender(characterData.gender);
		characterObject->SetLevel(characterData.level);
		characterObject->Set<uint32>(object_fields::Xp, characterData.xp);
		characterObject->Set<uint32>(object_fields::Money, characterData.money);
		characterObject->Set<uint32>(object_fields::BankBagSlotCount, characterData.bankBagSlotCount);
		characterObject->Set<uint64>(object_fields::Guild, characterData.guildId);

		// Restore the persisted mood and per-context pose selections (the stand state itself
		// intentionally resets to Stand on spawn - only the selections are remembered).
		characterObject->Set<uint32>(object_fields::MoodEmote, characterData.moodEmote);
		characterObject->Set<uint32>(object_fields::IdlePoseEmote, characterData.idlePoseEmote);
		characterObject->Set<uint32>(object_fields::SitPoseEmote, characterData.sitPoseEmote);
		characterObject->Set<uint32>(object_fields::SleepPoseEmote, characterData.sleepPoseEmote);

		// Mark rewarded quests
		for (const uint32& questId : characterData.rewardedQuestIds)
		{
			characterObject->NotifyQuestRewarded(questId);
		}

		// Mark daily/weekly quests that are still on cooldown
		for (const auto& [questId, resetTime] : characterData.repeatableQuestResets)
		{
			characterObject->NotifyRepeatableQuestReset(questId, resetTime);
		}

		// Set quest status data
		for (const auto& questData : characterData.questStatus)
		{
			characterObject->SetQuestData(questData.first, questData.second);
		}

		// Re-arm fail countdowns for timed quests (and fail any that expired while offline)
		characterObject->InitializeQuestTimers();

		characterObject->SetBinding(characterData.bindMap, characterData.bindPosition, characterData.bindFacing);

		// Spending made under a different attribute set (or no longer affordable) is refunded entirely;
		// the player is told once they are in the world.
		bool attributePointsRefunded = false;
		if (const CharacterClassData* activeClass = characterData.GetActiveClass())
		{
			attributePointsRefunded = !characterObject->ApplyAttributeSpending(*activeClass);
		}

		// Construct inventory data
		for (const auto& itemData : characterData.items)
		{
			characterObject->GetInventory().AddRealmData(itemData);
		}

		// Apply health and powers after binding attribute points
		characterObject->Set<uint32>(object_fields::Health, Clamp(characterData.hp, 0u, characterObject->Get<uint32>(object_fields::MaxHealth)));
		characterObject->Set<uint32>(object_fields::Mana, Clamp(characterData.mana, 0u, characterObject->Get<uint32>(object_fields::MaxMana)));
		characterObject->Set<uint32>(object_fields::Rage, characterData.rage);
		characterObject->Set<uint32>(object_fields::Energy, characterData.energy);
		characterObject->SetIsGameMaster(characterData.isGameMaster);

		// Persistent GM state (the realm already cleared it for accounts without a gm level). Applied
		// before the character enters the instance so an invisible observer is never spawned to
		// other players and never counted as an instance player.
		characterObject->SetGodmode((characterData.gmFlags & gm_flags::Godmode) != 0);
		characterObject->SetGmInvisible((characterData.gmFlags & gm_flags::Invisible) != 0);

		characterObject->ClearFieldChanges();

		// Create a new player object
		auto player = std::make_shared<Player>(m_playerManager, *this, characterObject, characterData, m_project, *instance, m_conditionMgr);
		player->SetAccountFeatures(request.accountFeatures);
		player->SetLocale(request.locale);
		player->SetGmLevel(request.gmLevel);
		if (request.landsSafely)
		{
			player->SetLandsSafely();
		}
		player->SetSaveInterval(m_characterSaveInterval);
		player->SetFallDamageConfig(m_fallDamageMinHeight, m_fallDamageLethalHeight);
		if (request.transit)
		{
			player->SetArrival(*request.transit);
		}
		if (attributePointsRefunded)
		{
			player->NotifyAttributePointsRefundedOnSpawn();
		}

		m_playerManager.AddPlayer(player);

		// Set up inventory persistence (World Server)
		auto inventoryRepo = std::make_shared<WorldServerInventoryRepository>(*this, characterData.characterId);
		player->SetInventoryRepository(inventoryRepo);

		// Enter the world using the character object. Persisted auras/cooldowns are restored in
		// Player::OnSpawned (triggered by AddGameObject) so they are part of the spawn packet and
		// the client can be informed of active cooldowns.
		instance->AddGameObject(*characterObject);

		// For now just tell the realm server that we joined
		sendSinglePacket([&characterData](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::world_realm_packet::PlayerCharacterJoined);
			outPacket << io::write_packed_guid(characterData.characterId) << characterData.instanceId;
			outPacket.Finish();
		});
	}

	PacketParseResult RealmConnector::OnPlayerCharacterLeave(auth::IncomingPacket& packet)
	{
		ObjectGuid characterGuid;
		auth::WorldLeftReason reason;
		if (!(packet >> io::read<uint64>(characterGuid) >> io::read<uint8>(reason)))
		{
			ELOG("Failed to read PLAYER_CHARACTER_LEAVE packet");
			return PacketParseResult::Disconnect;
		}

		DLOG("Received PLAYER_CHARACTER_LEAVE packet for character " << log_hex_digit(characterGuid) << " from realm due to reason " << reason);

		RemoveCharacter(characterGuid, reason);
		return PacketParseResult::Pass;
	}

	void RealmConnector::RemoveCharacter(const ObjectGuid characterGuid, const auth::WorldLeftReason reason)
	{
		// A prepared character was never in the world, so there is nothing to save.
		if (m_preparedCharacters.Remove(characterGuid))
		{
			NotifyWorldInstanceLeft(characterGuid, reason);
			return;
		}

		auto player = m_playerManager.GetPlayerByCharacterGuid(characterGuid);
		if (!player)
		{
			return;
		}

		m_playerManager.RemovePlayer(player);

		// Destroying the player despawns its character, which sends the character data to the realm.
		player.reset();

		NotifyWorldInstanceLeft(characterGuid, reason);
	}

	void RealmConnector::QueueKick(const ObjectGuid characterGuid)
	{
		asio::post(m_ioService, [weakThis = weak_from_this(), characterGuid]()
		{
			if (const auto strongThis = std::static_pointer_cast<RealmConnector>(weakThis.lock()))
			{
				strongThis->RemoveCharacter(characterGuid, auth::world_left_reason::Disconnect);
			}
		});
	}

	PacketParseResult RealmConnector::OnProxyPacket(auth::IncomingPacket& packet)
	{
		ObjectId characterId;
		if (!(packet >> io::read<uint64>(characterId)))
		{
			ELOG("Failed to read PROXY_PACKET packet");
			return PacketParseResult::Disconnect;
		}

		const auto player = m_playerManager.GetPlayerByCharacterGuid(characterId);
		if (!player)
		{
			WLOG("Received proxy packet for unknown player character");
			return PacketParseResult::Pass;
		}

		uint16 opCode;
		uint32 packetSize;
		if (!(packet >> io::read<uint16>(opCode) >> io::read<uint32>(packetSize)))
		{
			ELOG("Failed to read PROXY_PACKET packet");
			return PacketParseResult::Disconnect;
		}
		
		std::vector<uint8> buffer;

		if (packetSize > 0)
		{
			buffer.resize(packetSize);
			packet.getSource()->read(reinterpret_cast<char*>(&buffer[0]), buffer.size());
			if (!packet)
			{
				ELOG("Failed to read PROXY_PACKET packet");
				return PacketParseResult::Disconnect;
			}
		}

		player->HandleProxyPacket(static_cast<game::client_realm_packet::Type>(opCode), buffer);
		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnLocalChatMessage(auth::IncomingPacket& packet)
	{
		ObjectId playerGuid;
		ChatType chatType;
		String message;

		if (!(packet 
			>> io::read_packed_guid(playerGuid) 
			>> io::read<uint8>(chatType)
			>> io::read_container<uint16>(message)))
		{
			ELOG("Failed to read LOCAL_CHAT packet")
			return PacketParseResult::Disconnect;
		}

		const auto player = m_playerManager.GetPlayerByCharacterGuid(playerGuid);
		if (!player)
		{
			WLOG("Received local chat message packet for unknown player character " << log_hex_digit(playerGuid));
			return PacketParseResult::Pass;
		}

		DLOG("Received local chat message from player " << log_hex_digit(playerGuid));

		switch(chatType)
		{
		case ChatType::Say:
		case ChatType::Yell:
		case ChatType::Emote:
			player->LocalChatMessage(chatType, message);
			break;
		default:
			ELOG("Unsupported chat type received: " << log_hex_digit(static_cast<uint16>(chatType)));
			return PacketParseResult::Pass;
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnFetchCharacterLocation(auth::IncomingPacket& packet)
	{
		uint64 characterId, ackId;
		if (!(packet >> io::read<uint64>(characterId) >> io::read<uint64>(ackId)))
		{
			ELOG("Failed to read CHARACTER_LOCATION_REQUEST packet");
			return PacketParseResult::Disconnect;
		}

		std::shared_ptr<Player> player = m_playerManager.GetPlayerByCharacterGuid(characterId);
		if (!player)
		{
			// Send error response
			WLOG("Received character location request for character " << log_hex_digit(characterId) << ", but such a character is not currently connected!");
			sendSinglePacket([characterId, ackId](auth::OutgoingPacket& packet)
				{
					packet.Start(auth::world_realm_packet::CharacterLocationResponse);
					packet << io::write<uint64>(characterId) << io::write<uint64>(ackId) << io::write<uint8>(false);
					packet.Finish();
				});
			return PacketParseResult::Pass;
		}

		const GameUnitS& unit = player->GetGameUnit();
		const uint32 mapId = unit.GetMapId();
		const Vector3 position = unit.GetPosition();
		const Radian facing = unit.GetFacing();

		DLOG("Character location request for character " << log_hex_digit(characterId) << " received (Map Id: " << mapId << "; Loc: " << position << ")");
		sendSinglePacket([characterId, ackId, mapId, &position, &facing](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::world_realm_packet::CharacterLocationResponse);
				packet << io::write<uint64>(characterId) << io::write<uint64>(ackId) << io::write<uint8>(true)
					<< io::write<uint32>(mapId)
					<< io::write<float>(position.x)
					<< io::write<float>(position.y)
					<< io::write<float>(position.z)
					<< io::write<float>(facing.GetValueRadians());
				packet.Finish();
			});

		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnTeleportRequest(auth::IncomingPacket& packet)
	{
		uint64 characterId;
		uint32 mapId;
		Vector3 position;
		float facingRadianValue;
		InstanceId instanceId{};

		if (!(packet >> io::read<uint64>(characterId) >> io::read<uint32>(mapId)
			>> io::read<float>(position.x)
			>> io::read<float>(position.y)
			>> io::read<float>(position.z)
			>> io::read<float>(facingRadianValue)
			>> instanceId))
		{
			ELOG("Failed to read CHARACTER_LOCATION_REQUEST packet");
			return PacketParseResult::Disconnect;
		}

		// Find player
		std::shared_ptr<Player> player = m_playerManager.GetPlayerByCharacterGuid(characterId);
		if (!player)
		{
			WLOG("Received teleport request for non-connected player character " << log_hex_digit(characterId));
			return PacketParseResult::Pass;
		}

		player->CountOrder();

		// A GM following a player into another copy of the same dungeon map: the in-instance
		// relocation would keep them in their own copy, so force a real transfer.
		const WorldInstance* current = player->GetGameUnit().GetWorldInstance();
		if (!instanceId.is_nil() && current && current->GetMapId() == mapId && current->GetId() != instanceId)
		{
			player->BeginMapTransfer(mapId, position, Radian(facingRadianValue));
			return PacketParseResult::Pass;
		}

		// Teleport the player
		player->GetGameUnit().Teleport(mapId, position, Radian(facingRadianValue));

		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnPlayerGroupChanged(auth::IncomingPacket& packet)
	{
		uint64 characterId, groupId;
		uint8 lootMethod = 0;
		uint8 lootThreshold = 0;
		if (!(packet >> io::read<uint64>(characterId) >> io::read<uint64>(groupId) >> io::read<uint8>(lootMethod) >> io::read<uint8>(lootThreshold)))
		{
			ELOG("Failed to read PLAYER_GROUP_CHANGED packet");
			return PacketParseResult::Disconnect;
		}

		DLOG("Player " << log_hex_digit(characterId) << " is now a member of group " << log_hex_digit(groupId));

		if (!WithPlayer(characterId, [groupId, lootMethod, lootThreshold](Player& player)
			{
				player.UpdateCharacterGroup(groupId, std::make_pair(static_cast<LootMethod>(lootMethod), lootThreshold));
			}))
		{
			WLOG("Could not find character by guid " << log_hex_digit(characterId));
		}
		return PacketParseResult::Pass;
	}

	void RealmConnector::SendMailDraft(const MailDraft& draft)
	{
		sendSinglePacket([&draft](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::MailDraft);
				outPacket << draft;
				outPacket.Finish();
			});
	}

	void RealmConnector::SendMailTakeMoney(uint64 characterGuid, uint64 mailId)
	{
		sendSinglePacket([characterGuid, mailId](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::MailTakeMoney);
				outPacket
					<< io::write<uint64>(characterGuid)
					<< io::write<uint64>(mailId);
				outPacket.Finish();
			});
	}

	void RealmConnector::SendMailTakeItem(uint64 characterGuid, uint64 mailId, uint64 attachmentId)
	{
		sendSinglePacket([characterGuid, mailId, attachmentId](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::MailTakeItem);
				outPacket
					<< io::write<uint64>(characterGuid)
					<< io::write<uint64>(mailId)
					<< io::write<uint64>(attachmentId);
				outPacket.Finish();
			});
	}

	void RealmConnector::SendMailRestoreItem(uint64 mailId, const MailAttachment& attachment)
	{
		sendSinglePacket([mailId, &attachment](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::MailRestoreItem);
				outPacket
					<< io::write<uint64>(mailId)
					<< attachment;
				outPacket.Finish();
			});
	}

	PacketParseResult RealmConnector::OnMailDraftResult(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint8 result = 0;
		if (!(packet >> io::read<uint64>(characterGuid) >> io::read<uint8>(result)))
		{
			ELOG("Failed to read MAIL_DRAFT_RESULT packet");
			return PacketParseResult::Disconnect;
		}

		if (const std::shared_ptr<Player> player = m_playerManager.GetPlayerByCharacterGuid(characterGuid))
		{
			player->OnMailDraftResult(result);
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnMailTakeMoneyResult(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint64 mailId = 0;
		uint8 result = 0;
		uint32 money = 0;
		if (!(packet >> io::read<uint64>(characterGuid) >> io::read<uint64>(mailId) >> io::read<uint8>(result) >> io::read<uint32>(money)))
		{
			ELOG("Failed to read MAIL_TAKE_MONEY_RESULT packet");
			return PacketParseResult::Disconnect;
		}

		if (const std::shared_ptr<Player> player = m_playerManager.GetPlayerByCharacterGuid(characterGuid))
		{
			player->OnMailTakeMoneyResult(mailId, result, money);
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnMailTakeItemResult(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint64 mailId = 0;
		uint8 result = 0;
		MailAttachment attachment;
		if (!(packet >> io::read<uint64>(characterGuid) >> io::read<uint64>(mailId) >> io::read<uint8>(result) >> attachment))
		{
			ELOG("Failed to read MAIL_TAKE_ITEM_RESULT packet");
			return PacketParseResult::Disconnect;
		}

		if (const std::shared_ptr<Player> player = m_playerManager.GetPlayerByCharacterGuid(characterGuid))
		{
			player->OnMailTakeItemResult(mailId, result, attachment);
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnTimeOfDay(auth::IncomingPacket& packet)
	{
		uint64 timeOfDay = 0;
		uint32 transitionMs = 0;
		if (!(packet >> io::read<uint64>(timeOfDay) >> io::read<uint32>(transitionMs)))
		{
			ELOG("Failed to read TimeOfDay packet from realm");
			return PacketParseResult::Disconnect;
		}

		m_worldInstanceManager.SetTimeOfDay(timeOfDay, transitionMs);
		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnCreateShard(auth::IncomingPacket& packet)
	{
		InstanceId instanceId;
		uint32 mapId = 0;
		if (!(packet >> instanceId >> io::read<uint32>(mapId)))
		{
			ELOG("Failed to read CreateShard packet from realm");
			return PacketParseResult::Disconnect;
		}

		const bool hosted = std::find(m_hostedMapIds.begin(), m_hostedMapIds.end(), mapId) != m_hostedMapIds.end();
		if (hosted && m_worldInstanceManager.CreateInstanceWithId(mapId, instanceId))
		{
			// The manager's signal has told the realm already.
			ILOG("Opened shard " << instanceId << " of map " << mapId);
			return PacketParseResult::Pass;
		}

		ELOG("Could not open shard " << instanceId << " of map " << mapId << (hosted ? "" : ": this node does not host the map"));
		sendSinglePacket([&instanceId](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::world_realm_packet::ShardCreateFailed);
			outPacket << instanceId;
			outPacket.Finish();
		});
		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnMoveToShard(auth::IncomingPacket& packet)
	{
		uint64 characterId = 0;
		InstanceId target;
		uint8 mode = 0;
		if (!(packet >> io::read<uint64>(characterId) >> target >> io::read<uint8>(mode)) || mode >= auth::shard_move_mode::Count_)
		{
			ELOG("Failed to read MoveToShard packet from realm");
			return PacketParseResult::Disconnect;
		}

		if (const std::shared_ptr<Player> player = m_playerManager.GetPlayerByCharacterGuid(characterId))
		{
			player->RequestShardMove(target, static_cast<auth::ShardMoveMode>(mode));
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnCancelMoveToShard(auth::IncomingPacket& packet)
	{
		uint64 characterId = 0;
		if (!(packet >> io::read<uint64>(characterId)))
		{
			ELOG("Failed to read CancelMoveToShard packet from realm");
			return PacketParseResult::Disconnect;
		}

		if (const std::shared_ptr<Player> player = m_playerManager.GetPlayerByCharacterGuid(characterId))
		{
			player->CancelShardMove();
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnEndShard(auth::IncomingPacket& packet)
	{
		InstanceId instanceId;
		uint8 hasEnded = 0;
		if (!(packet >> instanceId >> io::read<uint8>(hasEnded)))
		{
			ELOG("Failed to read EndShard packet from realm");
			return PacketParseResult::Disconnect;
		}

		WorldInstance* instance = m_worldInstanceManager.GetInstanceById(instanceId);
		if (instance && !hasEnded)
		{
			instance->Resume();
		}
		else if (instance)
		{
			for (const uint64 guid : GetPlayersIn(*instance))
			{
				if (const auto player = m_playerManager.GetPlayerByCharacterGuid(guid))
				{
					player->CancelTradeSession(static_cast<uint8>(game::trade_close_reason::Cancelled));
				}
			}
			instance->End();
		}
		return PacketParseResult::Pass;
	}

	std::vector<uint64> RealmConnector::GetPlayersIn(const WorldInstance& instance)
	{
		std::vector<uint64> guids;
		instance.ForEachObject([&guids](const auto& object)
		{
			if (object.GetTypeId() == ObjectTypeId::Player)
			{
				guids.push_back(object.GetGuid());
			}
			return true;
		});
		return guids;
	}

	void RealmConnector::LogOutPlayers(const WorldInstance& instance)
	{
		for (const uint64 guid : GetPlayersIn(instance))
		{
			const auto player = m_playerManager.GetPlayerByCharacterGuid(guid);
			if (player && !player->MustStay())
			{
				WLOG("Character " << log_hex_digit(guid) << " is still in the closed shard " << instance.GetId() << " and is logged out");
				RemoveCharacter(guid, auth::world_left_reason::ConnectionLost);
			}
		}
	}

	PacketParseResult RealmConnector::OnResetInstance(auth::IncomingPacket& packet)
	{
		InstanceId instanceId;
		uint8 isForced = 0;
		if (!(packet >> instanceId >> io::read<uint8>(isForced)))
		{
			ELOG("Failed to read ResetInstance packet from realm");
			return PacketParseResult::Disconnect;
		}

		WorldInstance* instance = m_worldInstanceManager.GetInstanceById(instanceId);
		if (!instance)
		{
			// Already gone, which is exactly what the realm asked for.
			return PacketParseResult::Pass;
		}

		if (isForced != 0)
		{
			LogOutPlayers(*instance);
		}

		// The realm decides on what it knows about its sessions; this node knows for certain.
		if (instance->IsOccupied())
		{
			WLOG("Refusing to reset instance " << instanceId << ": players are still inside");
			return PacketParseResult::Pass;
		}

		ILOG("Resetting instance " << instanceId << " on request of the realm");
		m_worldInstanceManager.DestroyInstance(instanceId);

		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnPlayerGuildChanged(auth::IncomingPacket& packet)
	{
		uint64 characterId, guildId;
		if (!(packet >> io::read<uint64>(characterId) >> io::read<uint64>(guildId)))
		{
			ELOG("Failed to read PLAYER_GUILD_CHANGED packet");
			return PacketParseResult::Disconnect;
		}

		DLOG("Player " << log_hex_digit(characterId) << " is now a member of guild " << log_hex_digit(guildId));

		if (!WithPlayer(characterId, [guildId](Player& player) { player.UpdateCharacterGuild(guildId); }))
		{
			WLOG("Could not find character by guid " << log_hex_digit(characterId));
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnPlayerGroupLootMethodChanged(auth::IncomingPacket& packet)
	{
		uint64 characterId = 0;
		uint8 lootMethod = 0;
		uint64 lootMasterGuid = 0;
		uint8 lootThreshold = 0;
		if (!(packet >> io::read<uint64>(characterId) >> io::read<uint8>(lootMethod) >> io::read<uint64>(lootMasterGuid) >> io::read<uint8>(lootThreshold)))
		{
			ELOG("Failed to read PLAYER_GROUP_LOOT_METHOD_CHANGED packet");
			return PacketParseResult::Disconnect;
		}

		DLOG("Player " << log_hex_digit(characterId) << " loot method changed to " << static_cast<uint32>(lootMethod));

		WithPlayer(characterId, [lootMethod, lootMasterGuid, lootThreshold](Player& player)
		{
			player.UpdateCharacterGroupLootMethod(static_cast<LootMethod>(lootMethod), lootMasterGuid, lootThreshold);
		});

		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnInventoryOperationResult(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint32 operationId = 0;
		uint8 operationType = 0;
		uint8 successValue = 0;

		if (!(packet
			>> io::read<uint64>(characterGuid)
			>> io::read<uint32>(operationId)
			>> io::read<uint8>(operationType)
			>> io::read<uint8>(successValue)))
		{
			ELOG("Failed to read INVENTORY_OPERATION_RESULT packet");
			return PacketParseResult::Disconnect;
		}

		bool success = (successValue != 0);
		const char* operationName = (operationType == 0) ? "Save" : "Delete";
		
		if (success)
		{
			DLOG("Inventory operation " << operationName << " succeeded for character " << log_hex_digit(characterGuid) 
				<< " (operationId: " << operationId << ")");
		}
		else
		{
			WLOG("Inventory operation " << operationName << " FAILED for character " << log_hex_digit(characterGuid)
				<< " (operationId: " << operationId << ")");

			// Every save is a full snapshot that the realm writes as delete-all-then-insert, and the
			// inventory cleared its dirty flag as soon as the snapshot was sent. Flagging it dirty
			// again makes the next periodic, map-transfer or logout save resend the current state,
			// which supersedes the lost one. A stale failure that arrives after a later good save
			// only causes one redundant resend.
			if (const std::shared_ptr<Player> player = m_playerManager.GetPlayerByCharacterGuid(characterGuid))
			{
				player->GetCharacter().GetInventory().MarkDirty();
				WLOG("Inventory of character " << log_hex_digit(characterGuid) << " will be saved again");
			}
			else
			{
				// The player left this node (logout or map transfer) before the result arrived, and its
				// last snapshot left with it: the database keeps the state of the last successful save.
				ELOG("Inventory save for character " << log_hex_digit(characterGuid)
					<< " failed after the player left this world node - the unsaved inventory changes are lost");
			}
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::connectionPacketReceived(auth::IncomingPacket& packet)
	{
		const CrashContextScope crashContext("realm packet 0x%02x", static_cast<uint32>(packet.GetId()));
		return HandleIncomingPacket(packet);
	}

	bool RealmConnector::connectionEstablished(const bool success)
	{
		if (success)
		{
			m_linkUp = true;

			// Register for default packet handlers
			RegisterPacketHandler(auth::world_realm_packet::LogonChallenge, *this, &RealmConnector::OnLogonChallenge);

			// Send the auth packet
			sendSinglePacket([&](auth::OutgoingPacket& packet)
				{
					// Initialize packet using the op code
					packet.Start(auth::world_realm_packet::LogonChallenge);

					// Write the actual packet content. Laid out exactly like the realm's own
					// challenge to the login server, protocol versions included: this link carries
					// both auth packets (the handshake, instance routing) and proxied game packets,
					// so a disagreement about either one breaks it.
					const size_t contentStart = packet.Sink().Position();
					packet
						<< io::write<uint8>(mmo::Major)	// Version
						<< io::write<uint8>(mmo::Minor)
						<< io::write<uint8>(mmo::Build)
						<< io::write<uint16>(mmo::Revision)
						<< io::write<uint32>(auth::ProtocolVersion)
						<< io::write<uint32>(game::ProtocolVersion)
						<< io::write_dynamic_range<uint8>(m_authName);

					// Finish packet and send it
					packet.Finish();
				});
			
			ILOG("Handshaking...");
		}
		else
		{
			// Connection error!
			ELOG("Could not connect to the realm server.");

			// Clear packet handlers
			ClearPacketHandlers();
			QueueReconnect();
		}
		
		return true;
	}

	void RealmConnector::connectionLost()
	{
		ELOG("Lost connection to the realm server");
		OnLinkDown();

		// Clear packet handlers
		ClearPacketHandlers();
		QueueReconnect();
	}

	void RealmConnector::OnLinkDown()
	{
		m_loggedIn = false;
		m_linkUp = false;

		// Not right here: this can be called from inside a packet handler of a player who is about
		// to be removed. The reconnect only starts seconds later.
		asio::post(m_ioService, [weakThis = weak_from_this()]()
		{
			if (const auto strongThis = std::static_pointer_cast<RealmConnector>(weakThis.lock()))
			{
				strongThis->DiscardWorld();
			}
		});
	}

	void RealmConnector::DiscardWorld()
	{
		const std::vector<ObjectGuid> characterGuids = m_playerManager.GetCharacterGuids();
		WLOG("Discarding the world of this node with " << characterGuids.size() << " players: the realm link is down");

		for (const uint64 characterGuid : m_preparedCharacters.GetCharacterGuids())
		{
			RemoveCharacter(characterGuid, auth::world_left_reason::Disconnect);
		}

		for (const ObjectGuid characterGuid : characterGuids)
		{
			RemoveCharacter(characterGuid, auth::world_left_reason::Disconnect);
		}

		if (m_playerServer)
		{
			// The realm forgets its reservations as well.
			for (const ReservedCharacters::Reservation& reservation : m_reservedCharacters.TakeAll())
			{
				m_playerServer->DropWaiting(reservation.ticket.id);
			}
		}

		m_worldInstanceManager.DestroyAllInstances();
	}

	void RealmConnector::connectionMalformedPacket()
	{
		ELOG("Received a malformed packet");
		OnLinkDown();
		QueueReconnect();
	}

	void RealmConnector::SetFallDamageConfig(float minHeight, float lethalHeight)
	{
		m_fallDamageMinHeight = minHeight;
		m_fallDamageLethalHeight = lethalHeight;
	}
	void RealmConnector::SetBugReporting(WorldSubsystemState& subsystems, BugReportService& bugReports)
	{
		m_subsystems = &subsystems;
		m_bugReports = &bugReports;
		m_subsystemStatusChanged = subsystems.statusChanged.connect([this](const WorldSubsystemState::StatusList& entries)
		{
			SendSubsystemStatus(entries);

			// The PETS switch stops the live pets too, not just new pet actions.
			for (const auto& [id, status] : entries)
			{
				if (id == game::subsystem::Pets)
				{
					OnPetsAvailabilityChanged(status == game::subsystem_status::Available);
				}
			}
		});
	}

	void RealmConnector::OnPetsAvailabilityChanged(const bool available)
	{
		for (const ObjectGuid characterGuid : m_playerManager.GetCharacterGuids())
		{
			const auto player = m_playerManager.GetPlayerByCharacterGuid(characterGuid);
			if (player)
			{
				player->GetCharacter().OnPetsAvailabilityChanged(available);
			}
		}
	}

	void RealmConnector::SendSubsystemStatus(const WorldSubsystemState::StatusList& entries)
	{
		if (!m_loggedIn || entries.empty())
		{
			return;
		}

		sendSinglePacket([&entries](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::world_realm_packet::SubsystemStatus);
			packet << io::write<uint8>(entries.size());
			for (const auto& [id, status] : entries)
			{
				packet << io::write<uint8>(id) << io::write<uint8>(status);
			}
			packet.Finish();
		});
	}

	void RealmConnector::SendBugReportResult(const uint64 characterGuid, const game::BugReportResult result)
	{
		sendSinglePacket([characterGuid, result](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::world_realm_packet::BugReportResult);
			packet << io::write<uint64>(characterGuid) << io::write<uint8>(result);
			packet.Finish();
		});
	}

	PacketParseResult RealmConnector::OnBugReport(auth::IncomingPacket& packet)
	{
		BugReporterIdentity reporter;
		if (!(packet
			>> io::read<uint64>(reporter.characterGuid)
			>> io::read<uint64>(reporter.accountId)
			>> io::read_container<uint8>(reporter.characterName)
			>> io::read_container<uint8>(reporter.realmName)))
		{
			ELOG("Failed to read BugReport packet from realm");
			return PacketParseResult::Disconnect;
		}

		// The realm already validated the payload, but a bad one must only cost the report,
		// never the realm link.
		game::BugReportPayload payload;
		if (!(packet >> payload))
		{
			WLOG("Received an unreadable bug report from " << reporter.characterName);
			SendBugReportResult(reporter.characterGuid, game::bug_report_result::Invalid);
			return PacketParseResult::Pass;
		}

		const auto player = m_playerManager.GetPlayerByCharacterGuid(reporter.characterGuid);
		if (!player || !m_bugReports)
		{
			SendBugReportResult(reporter.characterGuid, game::bug_report_result::Disabled);
			return PacketParseResult::Pass;
		}

		SendBugReportResult(reporter.characterGuid, m_bugReports->HandleReport(*player, reporter, payload));
		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnShutdown(auth::IncomingPacket& packet)
	{
		ILOG("The realm ordered this world node to shut down");

		// The realm logs its players out before sending this, and those PlayerCharacterLeave
		// packets arrived first on this link. Anyone still here leaves the same way.
		RemoveAllPlayers();

		shutdownRequested();
		return PacketParseResult::Pass;
	}

	void RealmConnector::RemoveAllPlayers()
	{
		// The same path as PlayerCharacterLeave: the character data is sent to the realm right away,
		// ahead of anything the caller does next.
		for (const uint64 characterGuid : m_preparedCharacters.GetCharacterGuids())
		{
			RemoveCharacter(characterGuid, auth::world_left_reason::Disconnect);
		}

		for (const ObjectGuid characterGuid : m_playerManager.GetCharacterGuids())
		{
			RemoveCharacter(characterGuid, auth::world_left_reason::Disconnect);
		}
	}

	bool RealmConnector::IsSubsystemAvailable(const game::Subsystem subsystem) const
	{
		return !m_subsystems || m_subsystems->IsAvailable(subsystem);
	}

	PacketParseResult RealmConnector::OnPlayerPetData(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		std::vector<PersistentPetData> pets;
		if (!(packet >> io::read<uint64>(characterGuid)) || !ReadPersistentPets(packet, pets))
		{
			ELOG("Failed to read PlayerPetData packet from realm");
			return PacketParseResult::Disconnect;
		}

		if (!WithPlayer(characterGuid, [pets = std::move(pets)](Player& player) { player.ApplyStoredPets(pets); }, false))
		{
			WLOG("Received stored pets for unknown player character " << log_hex_digit(characterGuid));
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnPetCreated(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		PersistentPetData pet;
		if (!(packet >> io::read<uint64>(characterGuid) >> pet))
		{
			ELOG("Failed to read PetCreated packet from realm");
			return PacketParseResult::Disconnect;
		}

		if (!WithPlayer(characterGuid, [pet](Player& player) { player.GetCharacter().OnPetCreated(pet); }))
		{
			// The realm keeps the pet; the character gets it with its next join.
			WLOG("Received a created pet for unknown player character " << log_hex_digit(characterGuid));
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnSetSubsystemEnabled(auth::IncomingPacket& packet)
	{
		uint8 id = 0;
		uint8 enabled = 0;
		if (!(packet >> io::read<uint8>(id) >> io::read<uint8>(enabled)))
		{
			ELOG("Failed to read SetSubsystemEnabled packet from realm");
			return PacketParseResult::Disconnect;
		}

		if (id >= game::subsystem::Count_ || !m_subsystems)
		{
			WLOG("Realm toggled unknown subsystem " << static_cast<uint32>(id));
			return PacketParseResult::Pass;
		}

		ILOG("Subsystem " << game::GetSubsystemName(id) << (enabled ? " enabled" : " disabled") << " by the realm");
		m_subsystems->SetManualEnabled(static_cast<game::Subsystem>(id), enabled != 0);
		return PacketParseResult::Pass;
	}
}
