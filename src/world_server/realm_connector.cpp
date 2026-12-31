// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "binary_io/vector_sink.h"
#include "base/crash_context.h"
#include "game/gm_flags.h"
#include "realm_connector.h"

#include "player.h"
#include "player_manager.h"
#include "game_server/world/world_instance_manager.h"
#include "game_server/world/world_instance.h"

#include "base/utilities.h"
#include "base/clock.h"
#include "base/constants.h"
#include "base/timer_queue.h"
#include "game_server/character_data.h"
#include "game_server/inventory.h"
#include "game/chat_type.h"
#include "game_server/objects/game_player_s.h"
#include "game_protocol/game_protocol.h"
#include "world_server_inventory_repository.h"
#include "group_manager.h"
#include "bug_report_service.h"
#include "log/default_log_levels.h"
#include "proto_data/project.h"

namespace mmo
{
	namespace
	{
		void WriteInstance(auth::OutgoingPacket& packet, const uint8 opCode, const InstanceId& instanceId)
		{
			packet.Start(opCode);
			packet << instanceId;
			packet.Finish();
		}

		void WriteSubsystems(auth::OutgoingPacket& packet, const WorldSubsystemState::StatusList& entries)
		{
			packet.Start(auth::world_realm_packet::SubsystemStatus);
			packet << io::write<uint8>(entries.size());
			for (const auto& [id, status] : entries)
			{
				packet << io::write<uint8>(id) << io::write<uint8>(status);
			}
			packet.Finish();
		}
	}

	RealmConnector::RealmConnector(asio::io_service& io, TimerQueue& queue, const std::set<uint64>& hostedMapIds, PlayerManager& playerManager, WorldInstanceManager& worldInstanceManager,
		const proto::Project& project, ConditionMgr& conditionMgr, GroupManager& groupManager)
		: m_ioService(io)
		, m_timerQueue(queue)
		, m_playerManager(playerManager)
		, m_worldInstanceManager(worldInstanceManager)
		, m_links(io, [&queue]() { return queue.GetNow(); })
		, m_saves([this](const SaveKeeper::WritePacket& write) { m_links.SendToHub(write); },
			[this](const WorkerId worker, const SaveKeeper::WritePacket& write) { m_links.SendTo(worker, write); })
		, m_hostedMapIds(hostedMapIds.begin(), hostedMapIds.end())
		, m_project(project)
		, m_conditionMgr(conditionMgr)
		, m_groupManager(groupManager)
	{
		m_links.SetHandlers([this](auth::IncomingPacket& packet) { return OnHubPacket(packet); },
			[this](const WorkerId worker, auth::IncomingPacket& packet) { return OnWorkerPacket(worker, packet); });
		m_links.loggedIn.connect([this]()
		{
			// The realm that did not confirm them is gone.
			m_saves.Clear();
			AnnounceMaps();
		});
		m_links.adopted.connect([this]() { ReportToHub(); });
		m_links.hubLost.connect([]() { WLOG("The hub is lost. This node goes on, but it opens and closes no shards until the hub returns"); });
		m_links.realmReplaced.connect([this]() { DiscardWorld(); });
		m_links.workerLinked.connect([this](const WorkerId worker)
		{
			if (m_subsystems)
			{
				m_links.SendTo(worker, [this](auth::OutgoingPacket& packet) { WriteSubsystems(packet, m_subsystems->GetWorldOwnedStatus()); });
			}
			m_saves.OnWorkerLinked(worker);
		});
		m_links.workerLost.connect([this](const WorkerId worker, const uint64 link) { RemoveWorker(worker, link); });

		m_worldInstanceManager.instanceCreated += [this](const InstanceId id)
		{
			m_links.SendToHub([&id](auth::OutgoingPacket& packet) { WriteInstance(packet, auth::world_realm_packet::InstanceCreated, id); });
		};
		m_worldInstanceManager.instanceDestroyed += [this](const InstanceId id)
		{
			m_links.SendToHub([&id](auth::OutgoingPacket& packet) { WriteInstance(packet, auth::world_realm_packet::InstanceDestroyed, id); });
		};
	}

	RealmConnector::~RealmConnector() = default;

	bool RealmConnector::Login(const std::string& serverAddress, const uint16 port, const std::string& worldName, const std::string& password)
	{
		bool hexParseError = false;
		std::string source = password;
		const SHA1Hash passwordHash = sha1ParseHex(source, &hexParseError);
		if (hexParseError)
		{
			ELOG("Invalid world password hash string provided! SHA1 hashes are represented by a 20-character hex string!");
			return false;
		}

		String name = worldName;
		std::transform(name.begin(), name.end(), name.begin(), ::toupper);
		m_links.Login(serverAddress, port, name, passwordHash, m_publicAddress, m_publicPort);
		return true;
	}

	void RealmConnector::Update()
	{
		m_links.Update();
		m_timerQueue.AddEvent([weakThis = weak_from_this()]()
		{
			if (const auto strongThis = weakThis.lock())
			{
				strongThis->Update();
			}
		}, m_timerQueue.GetNow() + constants::OneSecond / 4);
	}

	void RealmConnector::Leave(std::function<void()> done)
	{
		RemoveAllPlayers();
		if (m_playerServer)
		{
			m_playerServer->Stop();
		}
		m_links.Leave(LeaveLimit, std::move(done));
	}

	void RealmConnector::Flush(const uint64 characterGuid)
	{
		if (const auto worker = m_characterWorkers.Find(characterGuid))
		{
			m_links.Flush(*worker);
		}
	}

	bool RealmConnector::IsOfOther(const WorkerId worker, const uint64 characterGuid) const
	{
		// Many answers arrive after the character has left. Those who handle them know that.
		if (!m_characterWorkers.Find(characterGuid) || m_characterWorkers.Owns(worker, characterGuid))
		{
			return false;
		}

		WLOG("Worker " << worker << " gives an order for character " << log_hex_digit(characterGuid) << ", which belongs to another one");
		return true;
	}

	PacketParseResult RealmConnector::OnHubPacket(auth::IncomingPacket& packet)
	{
		const CrashContextScope crashContext("realm hub packet 0x%02x", static_cast<uint32>(packet.GetId()));
		if (const auto result = m_saves.HandleHubPacket(packet))
		{
			return *result;
		}

		switch (packet.GetId())
		{
		case auth::realm_world_packet::TimeOfDay: return OnTimeOfDay(packet);
		case auth::realm_world_packet::SetSubsystemEnabled: return OnSetSubsystemEnabled(packet);
		case auth::realm_world_packet::Shutdown: return OnShutdown(packet);
		case auth::realm_world_packet::CreateShard: return OnCreateShard(packet);
		case auth::realm_world_packet::ResetInstance: return OnResetInstance(packet);
		case auth::realm_world_packet::EndShard: return OnEndShard(packet);
		default:
			WLOG("The hub sent the unexpected packet " << static_cast<uint32>(packet.GetId()));
			return PacketParseResult::Pass;
		}
	}

	PacketParseResult RealmConnector::OnWorkerPacket(const WorkerId worker, auth::IncomingPacket& packet)
	{
		const CrashContextScope crashContext("realm worker packet 0x%02x", static_cast<uint32>(packet.GetId()));
		switch (packet.GetId())
		{
		case auth::realm_world_packet::PlayerCharacterJoin: return OnPlayerCharacterJoin(worker, packet);
		case auth::realm_world_packet::PlayerCharacterLeave: return OnPlayerCharacterLeave(worker, packet);
		case auth::realm_world_packet::SetGmFlags: return OnSetGmFlags(worker, packet);
		case auth::realm_world_packet::ProxyPacket: return OnProxyPacket(worker, packet);
		case auth::realm_world_packet::LocalChatMessage: return OnLocalChatMessage(worker, packet);
		case auth::realm_world_packet::FetchCharacterLocation: return OnFetchCharacterLocation(worker, packet);
		case auth::realm_world_packet::TeleportRequest: return OnTeleportRequest(worker, packet);
		case auth::realm_world_packet::TeleportAnswer: return OnTeleportAnswer(worker, packet);
		case auth::realm_world_packet::PlayerGroupChanged: return OnPlayerGroupChanged(worker, packet);
		case auth::realm_world_packet::PlayerGuildChanged: return OnPlayerGuildChanged(worker, packet);
		case auth::realm_world_packet::PlayerGroupLootMethodChanged: return OnPlayerGroupLootMethodChanged(worker, packet);
		case auth::realm_world_packet::SaveDone: return OnSaveDone(packet);
		case auth::realm_world_packet::KeptSavesDone: return m_saves.OnKeptSavesDone(worker, packet);
		case auth::realm_world_packet::MailDraftResult: return OnMailDraftResult(worker, packet);
		case auth::realm_world_packet::MailTakeMoneyResult: return OnMailTakeMoneyResult(worker, packet);
		case auth::realm_world_packet::MailTakeItemResult: return OnMailTakeItemResult(worker, packet);
		case auth::realm_world_packet::BugReport: return OnBugReport(worker, packet);
		case auth::realm_world_packet::PlayerPetData: return OnPlayerPetData(worker, packet);
		case auth::realm_world_packet::PetCreated: return OnPetCreated(worker, packet);
		case auth::realm_world_packet::MoveToShard: return OnMoveToShard(worker, packet);
		case auth::realm_world_packet::CancelMoveToShard: return OnCancelMoveToShard(worker, packet);
		case auth::realm_world_packet::ReserveCharacter: return OnReserveCharacter(worker, packet);
		case auth::realm_world_packet::CancelReservation: return OnCancelReservation(worker, packet);
		case auth::realm_world_packet::HandOverCharacter: return OnHandOverCharacter(worker, packet);
		default:
			WLOG("Worker " << worker << " sent the unexpected packet " << static_cast<uint32>(packet.GetId()));
			return PacketParseResult::Pass;
		}
	}

	void RealmConnector::RemoveWorker(const WorkerId worker, const uint64 link)
	{
		const std::vector<uint64> characters = m_characterWorkers.GetOf(worker);
		WLOG("Worker " << worker << " is lost, and with it " << characters.size() << " characters");
		for (const uint64 characterGuid : characters)
		{
			RemoveCharacter(characterGuid, auth::world_left_reason::Disconnect);
		}

		for (const ReservedCharacters::Reservation& reservation : m_reservedCharacters.TakeOf(worker))
		{
			m_playerServer->DropWaiting(reservation.ticket.id);
		}

		// Last, so that the final saves of the characters are among what is kept.
		m_saves.OnWorkerLost(worker, link);
	}

	void RealmConnector::DiscardWorld()
	{
		WLOG("Discarding the world of this node with " << m_playerManager.GetCharacterGuids().size() << " players: the realm has forgotten it");
		RemoveAllPlayers();
		for (const ReservedCharacters::Reservation& reservation : m_reservedCharacters.TakeAll())
		{
			m_playerServer->DropWaiting(reservation.ticket.id);
		}
		m_worldInstanceManager.WithdrawAllInstances();
		m_worldInstanceManager.DestroyAllInstances();
	}

	void RealmConnector::ReportToHub()
	{
		AnnounceMaps();

		// The new hub knows nothing of what the last one ordered.
		m_worldInstanceManager.WithdrawAllInstances();

		NodeReport report;
		report.links = m_links.GetWorkerLinks();
		m_worldInstanceManager.ForEachInstance([&report](WorldInstance& instance)
		{
			// The last hub may have wanted to end it. The new one does not know that, and sends players there.
			instance.Resume();
			report.instances.push_back({ instance.GetId(), instance.GetMapId() });
		});
		report.characters = m_characterWorkers.GetAll();
		report.kept = m_saves.GetLeft();
		ILOG("Another hub has taken this node over with " << report.instances.size() << " instances and " << report.characters.size() << " characters");
		m_saves.AddUnconfirmed(report.characters);
		for (const NodeReport& part : report.Split())
		{
			m_links.SendToHub([&part](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::world_realm_packet::NodeReport);
				part.Write(packet);
				packet.Finish();
			});
		}
	}

	void RealmConnector::AnnounceMaps()
	{
		ILOG("Successfully authenticated at the realm server! Players should now be ready to play on this world node!");
		m_links.SendToHub([this](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::world_realm_packet::PropagateMapList);
			packet << io::write_dynamic_range<uint16>(m_hostedMapIds) << io::write<uint32>(m_playerCapacity);
			packet.Finish();
		});
	}

	bool RealmConnector::AcceptPlayers(const uint16 port, const asio::ip::address& bindAddress, const String& publicAddress, const uint16 publicPort,
		const std::chrono::milliseconds sendInterval)
	{
		PlayerServerLimits limits;
		limits.sendInterval = sendInterval;
		m_playerServer = std::make_unique<PlayerServer>(m_ioService, *this, limits);
		if (!m_playerServer->Start(port, bindAddress))
		{
			return false;
		}

		m_publicAddress = publicAddress;
		m_publicPort = publicPort;
		ILOG("Accepting players on port " << port << ", they reach this node at " << publicAddress << ":" << publicPort);
		return true;
	}

	void RealmConnector::SendCharacterGroupUpdate(GamePlayerS& character, const std::vector<uint64>& nearbyMembers)
	{
		SendAbout(character.GetGuid(), [&character, &nearbyMembers](auth::OutgoingPacket& outPacket)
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

	void RealmConnector::SendProxyPacket(uint64 characterGuid, uint16 packetId, uint32 packetSize, const std::vector<char>& packetContent, bool flush)
	{
		if (m_directCharacters.contains(characterGuid))
		{
			m_playerServer->Send(characterGuid, packetContent);
			return;
		}

		SendAbout(characterGuid, [characterGuid, packetId, packetSize, &packetContent](auth::OutgoingPacket& outPacket)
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

	void RealmConnector::SendSave(const uint64 characterGuid, const uint8 opCode, const uint32 questId, const std::function<void(io::Writer&)>& write)
	{
		const auto worker = m_characterWorkers.Find(characterGuid);
		if (!worker)
		{
			return;
		}

		std::vector<char> content;
		io::VectorSink sink(content);
		io::Writer writer(sink);
		write(writer);

		m_saves.Save(characterGuid, *worker, m_characterWorkers.GetStay(characterGuid), opCode, questId, std::move(content));
	}

	void RealmConnector::SendCharacterData(uint32 mapId, const InstanceId& instanceId, uint32 timePlayed, const GamePlayerS& character)
	{
		SendSave(character.GetGuid(), auth::world_realm_packet::CharacterData, 0, [&](io::Writer& writer)
		{
			writer << io::write<uint32>(mapId) << instanceId << io::write<uint32>(timePlayed) << character;
		});
	}

	void RealmConnector::SendQuestData(uint64 characterGuid, uint32 questId, const QuestStatusData& questData)
	{
		SendSave(characterGuid, auth::world_realm_packet::QuestData, questId, [&](io::Writer& writer)
		{
			writer << io::write<uint32>(questId) << questData;
		});
	}

	void RealmConnector::SendPetData(const uint64 characterGuid, const std::vector<PersistentPetData>& pets)
	{
		SendSave(characterGuid, auth::world_realm_packet::PetData, 0, [&pets](io::Writer& writer) { WritePersistentPets(writer, pets); });
	}

	void RealmConnector::SendCreatePet(const uint64 characterGuid, const PersistentPetData& request)
	{
		SendAbout(characterGuid, [characterGuid, &request](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::CreatePet);
				outPacket << io::write<uint64>(characterGuid) << request;
				outPacket.Finish();
			});
	}

	void RealmConnector::SendTeleportRequest(uint64 characterGuid, const uint32 number, uint32 mapId, const Vector3& position, const Radian& facing, const bool landsSafely)
	{
		SendAbout(characterGuid, [characterGuid, number, mapId, &position, &facing, landsSafely](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::TeleportRequest);
				outPacket
					<< io::write<uint64>(characterGuid)
					<< io::write<uint32>(number)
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
		SendAbout(characterGuid, [characterGuid, &target](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::ShardMoveReady);
				outPacket << io::write<uint64>(characterGuid) << target;
				outPacket.Finish();
			});
	}

	void RealmConnector::SendShardMoveRefused(const uint64 characterGuid)
	{
		SendAbout(characterGuid, [characterGuid](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::ShardMoveRefused);
				outPacket << io::write<uint64>(characterGuid);
				outPacket.Finish();
			});
	}

	void RealmConnector::SendHandOverGivenUp(const uint64 characterGuid, const uint64 ticketId)
	{
		if (const auto worker = m_characterWorkers.Find(characterGuid))
		{
			SendHandOverGivenUp(*worker, characterGuid, ticketId);
		}
	}

	void RealmConnector::SendHandOverGivenUp(const WorkerId worker, const uint64 characterGuid, const uint64 ticketId)
	{
		m_links.SendTo(worker, [characterGuid, ticketId](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::HandOverGivenUp);
				outPacket << io::write<uint64>(characterGuid) << io::write<uint64>(ticketId);
				outPacket.Finish();
			});
	}

	void RealmConnector::SendCharacterTransit(const uint64 characterGuid, const uint32 ordersSeen, const CharacterTransit& transit)
	{
		SendAbout(characterGuid, [characterGuid, ordersSeen, &transit](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::CharacterTransit);
				outPacket << io::write<uint64>(characterGuid) << io::write<uint32>(ordersSeen) << transit;
				outPacket.Finish();
			});
	}

	void RealmConnector::SendReservationStatus(const WorkerId worker, const uint64 characterGuid, const uint64 ticketId, const auth::ReservationStatus status)
	{
		m_links.SendTo(worker, [characterGuid, ticketId, status](auth::OutgoingPacket& outPacket)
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

		SendAbout(characterGuid, [characterGuid, reason](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::PlayerCharacterLeft);
				outPacket
					<< io::write<uint64>(characterGuid)
					<< io::write<uint8>(static_cast<uint8>(reason));
				outPacket.Finish();
			});
		m_characterWorkers.Remove(characterGuid);
	}

	void RealmConnector::SendSaveInventoryItems(uint64 characterGuid, const std::vector<ItemData>& items)
	{
		SendSave(characterGuid, auth::world_realm_packet::SaveInventoryItems, 0, [&items](io::Writer& writer)
		{
			writer << io::write<uint16>(static_cast<uint16>(items.size()));
			for (const auto& item : items)
			{
				writer << item;
			}
		});
	}

	void RealmConnector::SendDeleteInventoryItems(uint64 characterGuid, const std::vector<uint16>& slots)
	{
		SendSave(characterGuid, auth::world_realm_packet::DeleteInventoryItems, 0, [&slots](io::Writer& writer)
		{
			writer << io::write_dynamic_range<uint16>(slots);
		});
	}

	PacketParseResult RealmConnector::OnPlayerCharacterJoin(const WorkerId worker, auth::IncomingPacket& packet)
	{
		// Read packet data
		const auto request = std::make_shared<JoinRequest>();
		CharacterData& characterData = request->characterData;
		CharacterStay stay;
		if (!(packet >> characterData) || !stay.Read(packet))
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
		m_characterWorkers.Set(characterData.characterId, worker, stay);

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

		SendAbout(characterData.characterId, [&characterData](auth::OutgoingPacket& outPacket)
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
			if (const auto strongThis = weakThis.lock())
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
		SendAbout(characterGuid, [characterGuid](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::world_realm_packet::PlayerCharacterJoinFailed);
			outPacket << io::write_packed_guid(characterGuid);
			outPacket.Finish();
		});
		m_characterWorkers.Remove(characterGuid);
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
			SendReservationStatus(reservation.worker, reservation.characterGuid, reservation.ticket.id, auth::reservation_status::Lost);
		}
	}

	PacketParseResult RealmConnector::OnReserveCharacter(const WorkerId worker, auth::IncomingPacket& packet)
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
			SendReservationStatus(worker, characterGuid, ticket.id, auth::reservation_status::Refused);
			return PacketParseResult::Pass;
		}

		if (const auto replaced = m_reservedCharacters.Add(characterGuid, ticket, instanceId, instance->Reserve(), GetAsyncTimeMs(), worker))
		{
			m_playerServer->DropWaiting(replaced->ticket.id);
		}
		ScheduleExpiry(ReservedCharacters::LifetimeMs);
		SendReservationStatus(worker, characterGuid, ticket.id, auth::reservation_status::Reserved);
		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnCancelReservation(const WorkerId, auth::IncomingPacket& packet)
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

	PacketParseResult RealmConnector::OnHandOverCharacter(const WorkerId worker, auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint64 ticketId = 0;
		uint32 validForMs = 0;
		if (!(packet >> io::read<uint64>(characterGuid) >> io::read<uint64>(ticketId) >> io::read<uint32>(validForMs)))
		{
			ELOG("Failed to read HandOverCharacter packet from realm");
			return PacketParseResult::Disconnect;
		}

		if (IsOfOther(worker, characterGuid))
		{
			return PacketParseResult::Pass;
		}

		const std::shared_ptr<Player> player = m_playerManager.GetPlayerByCharacterGuid(characterGuid);
		if (!player || !m_directCharacters.contains(characterGuid))
		{
			SendHandOverGivenUp(worker, characterGuid, ticketId);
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
		if (const ReservedCharacters::Reservation* reservation = m_reservedCharacters.FindByTicket(ticketId, GetAsyncTimeMs()))
		{
			SendReservationStatus(reservation->worker, characterGuid, ticketId, auth::reservation_status::ClientWaiting);
		}
	}

	void RealmConnector::OnWaitingClientLost(const uint64 characterGuid, const uint64 ticketId)
	{
		if (const auto reservation = m_reservedCharacters.Take(characterGuid, ticketId))
		{
			SendReservationStatus(reservation->worker, characterGuid, ticketId, auth::reservation_status::Lost);
		}
	}

	PacketParseResult RealmConnector::OnSetGmFlags(const WorkerId worker, auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint8 flags = 0;
		if (!(packet >> io::read<uint64>(characterGuid) >> io::read<uint8>(flags)))
		{
			ELOG("Failed to read SetGmFlags packet from realm");
			return PacketParseResult::Disconnect;
		}

		if (IsOfOther(worker, characterGuid))
		{
			return PacketParseResult::Pass;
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
		characterObject->Set<uint32>(object_fields::ExtraBagSlotCount, characterData.extraBagSlotCount);
		characterObject->Set<uint32>(object_fields::RealmBagSlotCount, characterData.realmBagSlotCount);
		characterObject->Set<uint32>(object_fields::LootToRealmBags, characterData.lootToRealmBags ? 1 : 0);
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
		SendAbout(characterData.characterId, [&characterData](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::world_realm_packet::PlayerCharacterJoined);
			outPacket << io::write_packed_guid(characterData.characterId) << characterData.instanceId;
			outPacket.Finish();
		});
	}

	PacketParseResult RealmConnector::OnPlayerCharacterLeave(const WorkerId worker, auth::IncomingPacket& packet)
	{
		ObjectGuid characterGuid;
		auth::WorldLeftReason reason;
		if (!(packet >> io::read<uint64>(characterGuid) >> io::read<uint8>(reason)))
		{
			ELOG("Failed to read PLAYER_CHARACTER_LEAVE packet");
			return PacketParseResult::Disconnect;
		}

		if (IsOfOther(worker, characterGuid))
		{
			return PacketParseResult::Pass;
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

		// Destroying the player despawns its character, which sends the character data to the realm. It has to happen here:
		// afterwards the character belongs to no worker any more, and nobody would get the data.
		if (player.use_count() > 1)
		{
			ELOG("Character " << log_hex_digit(characterGuid) << " is still in use while it leaves, its last changes will be lost");
		}
		player.reset();

		NotifyWorldInstanceLeft(characterGuid, reason);
	}

	void RealmConnector::QueueKick(const ObjectGuid characterGuid)
	{
		asio::post(m_ioService, [weakThis = weak_from_this(), characterGuid]()
		{
			if (const auto strongThis = weakThis.lock())
			{
				strongThis->RemoveCharacter(characterGuid, auth::world_left_reason::Disconnect);
			}
		});
	}

	PacketParseResult RealmConnector::OnProxyPacket(const WorkerId worker, auth::IncomingPacket& packet)
	{
		ObjectId characterId;
		if (!(packet >> io::read<uint64>(characterId)))
		{
			ELOG("Failed to read PROXY_PACKET packet");
			return PacketParseResult::Disconnect;
		}

		if (IsOfOther(worker, characterId))
		{
			return PacketParseResult::Pass;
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

	PacketParseResult RealmConnector::OnLocalChatMessage(const WorkerId worker, auth::IncomingPacket& packet)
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

		if (IsOfOther(worker, playerGuid))
		{
			return PacketParseResult::Pass;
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

	PacketParseResult RealmConnector::OnFetchCharacterLocation(const WorkerId worker, auth::IncomingPacket& packet)
	{
		uint64 characterId, ackId;
		if (!(packet >> io::read<uint64>(characterId) >> io::read<uint64>(ackId)))
		{
			ELOG("Failed to read CHARACTER_LOCATION_REQUEST packet");
			return PacketParseResult::Disconnect;
		}

		if (IsOfOther(worker, characterId))
		{
			return PacketParseResult::Pass;
		}

		std::shared_ptr<Player> player = m_playerManager.GetPlayerByCharacterGuid(characterId);
		if (!player)
		{
			// Send error response
			WLOG("Received character location request for character " << log_hex_digit(characterId) << ", but such a character is not currently connected!");
			m_links.SendTo(worker, [characterId, ackId](auth::OutgoingPacket& packet)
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
		SendAbout(characterId, [characterId, ackId, mapId, &position, &facing](auth::OutgoingPacket& packet)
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

	PacketParseResult RealmConnector::OnTeleportRequest(const WorkerId worker, auth::IncomingPacket& packet)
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

		if (IsOfOther(worker, characterId))
		{
			return PacketParseResult::Pass;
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

	PacketParseResult RealmConnector::OnTeleportAnswer(const WorkerId worker, auth::IncomingPacket& packet)
	{
		uint64 characterId = 0;
		uint32 number = 0;
		uint8 isGranted = 0;
		if (!(packet >> io::read<uint64>(characterId) >> io::read<uint32>(number) >> io::read<uint8>(isGranted)))
		{
			ELOG("Failed to read TeleportAnswer packet from realm");
			return PacketParseResult::Disconnect;
		}

		if (IsOfOther(worker, characterId))
		{
			return PacketParseResult::Pass;
		}

		if (const std::shared_ptr<Player> player = m_playerManager.GetPlayerByCharacterGuid(characterId))
		{
			player->OnMapTransferAnswered(number, isGranted != 0);
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnPlayerGroupChanged(const WorkerId worker, auth::IncomingPacket& packet)
	{
		uint64 characterId, groupId;
		uint8 lootMethod = 0;
		uint8 lootThreshold = 0;
		if (!(packet >> io::read<uint64>(characterId) >> io::read<uint64>(groupId) >> io::read<uint8>(lootMethod) >> io::read<uint8>(lootThreshold)))
		{
			ELOG("Failed to read PLAYER_GROUP_CHANGED packet");
			return PacketParseResult::Disconnect;
		}

		if (IsOfOther(worker, characterId))
		{
			return PacketParseResult::Pass;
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

	bool RealmConnector::IsWorkerConnected(const uint64 characterGuid) const
	{
		const auto worker = m_characterWorkers.Find(characterGuid);
		return worker && m_links.IsConnected(*worker);
	}

	void RealmConnector::SendMailDraft(const MailDraft& draft)
	{
		SendSave(draft.senderGuid, auth::world_realm_packet::MailDraft, 0, [&draft](io::Writer& writer) { writer << draft; });
	}

	void RealmConnector::SendMailTakeMoney(uint64 characterGuid, uint64 mailId)
	{
		SendAbout(characterGuid, [characterGuid, mailId](auth::OutgoingPacket& outPacket)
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
		SendAbout(characterGuid, [characterGuid, mailId, attachmentId](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::MailTakeItem);
				outPacket
					<< io::write<uint64>(characterGuid)
					<< io::write<uint64>(mailId)
					<< io::write<uint64>(attachmentId);
				outPacket.Finish();
			});
	}

	void RealmConnector::SendMailRestoreItem(const uint64 characterGuid, const uint64 mailId, const MailAttachment& attachment)
	{
		SendAbout(characterGuid, [mailId, &attachment](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::MailRestoreItem);
				outPacket
					<< io::write<uint64>(mailId)
					<< attachment;
				outPacket.Finish();
			});
	}

	PacketParseResult RealmConnector::OnMailDraftResult(const WorkerId worker, auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint64 number = 0;
		uint8 result = 0;
		if (!(packet >> io::read<uint64>(characterGuid) >> io::read<uint64>(number) >> io::read<uint8>(result)))
		{
			ELOG("Failed to read MAIL_DRAFT_RESULT packet");
			return PacketParseResult::Disconnect;
		}

		// Together with telling the player: if the worker was lost in between, somebody else would write a mail whose content the player has back.
		m_saves.OnSaveDone(characterGuid, number);

		if (IsOfOther(worker, characterGuid))
		{
			return PacketParseResult::Pass;
		}

		if (const std::shared_ptr<Player> player = m_playerManager.GetPlayerByCharacterGuid(characterGuid))
		{
			player->OnMailDraftResult(result);
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnMailTakeMoneyResult(const WorkerId worker, auth::IncomingPacket& packet)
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

		if (IsOfOther(worker, characterGuid))
		{
			return PacketParseResult::Pass;
		}

		if (const std::shared_ptr<Player> player = m_playerManager.GetPlayerByCharacterGuid(characterGuid))
		{
			player->OnMailTakeMoneyResult(mailId, result, money);
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnMailTakeItemResult(const WorkerId worker, auth::IncomingPacket& packet)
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

		if (IsOfOther(worker, characterGuid))
		{
			return PacketParseResult::Pass;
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

		const auto refuse = [this, instanceId, mapId](const char* reason)
		{
			ELOG("Could not open shard " << instanceId << " of map " << mapId << reason);
			m_links.SendToHub([&instanceId](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::ShardCreateFailed);
				outPacket << instanceId;
				outPacket.Finish();
			});
		};
		if (std::find(m_hostedMapIds.begin(), m_hostedMapIds.end(), mapId) == m_hostedMapIds.end())
		{
			refuse(": this node does not host the map");
			return PacketParseResult::Pass;
		}

		// A large map takes a while after a fresh start. This node must answer the realm meanwhile, or it counts as dead.
		m_worldInstanceManager.CreateInstanceWhenLoaded(mapId, instanceId, [weakThis = weak_from_this(), refuse, instanceId, mapId](const bool created)
		{
			if (created)
			{
				// The manager's signal has told the realm already.
				ILOG("Opened shard " << instanceId << " of map " << mapId);
			}
			else if (const auto strongThis = weakThis.lock())
			{
				refuse("");
			}
		});
		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnMoveToShard(const WorkerId worker, auth::IncomingPacket& packet)
	{
		uint64 characterId = 0;
		InstanceId target;
		uint8 mode = 0;
		if (!(packet >> io::read<uint64>(characterId) >> target >> io::read<uint8>(mode)) || mode >= auth::shard_move_mode::Count_)
		{
			ELOG("Failed to read MoveToShard packet from realm");
			return PacketParseResult::Disconnect;
		}

		if (IsOfOther(worker, characterId))
		{
			return PacketParseResult::Pass;
		}

		if (const std::shared_ptr<Player> player = m_playerManager.GetPlayerByCharacterGuid(characterId))
		{
			player->RequestShardMove(target, static_cast<auth::ShardMoveMode>(mode));
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnCancelMoveToShard(const WorkerId worker, auth::IncomingPacket& packet)
	{
		uint64 characterId = 0;
		if (!(packet >> io::read<uint64>(characterId)))
		{
			ELOG("Failed to read CancelMoveToShard packet from realm");
			return PacketParseResult::Disconnect;
		}

		if (IsOfOther(worker, characterId))
		{
			return PacketParseResult::Pass;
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
			// Nobody may hold the player during RemoveCharacter, see there.
			const auto hasToGo = [this, guid]()
			{
				const auto player = m_playerManager.GetPlayerByCharacterGuid(guid);
				return player && !player->MustStay();
			};
			if (hasToGo())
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

		if (m_worldInstanceManager.WithdrawInstance(instanceId))
		{
			return PacketParseResult::Pass;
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

	PacketParseResult RealmConnector::OnPlayerGuildChanged(const WorkerId worker, auth::IncomingPacket& packet)
	{
		uint64 characterId, guildId;
		if (!(packet >> io::read<uint64>(characterId) >> io::read<uint64>(guildId)))
		{
			ELOG("Failed to read PLAYER_GUILD_CHANGED packet");
			return PacketParseResult::Disconnect;
		}

		if (IsOfOther(worker, characterId))
		{
			return PacketParseResult::Pass;
		}

		DLOG("Player " << log_hex_digit(characterId) << " is now a member of guild " << log_hex_digit(guildId));

		if (!WithPlayer(characterId, [guildId](Player& player) { player.UpdateCharacterGuild(guildId); }))
		{
			WLOG("Could not find character by guid " << log_hex_digit(characterId));
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnPlayerGroupLootMethodChanged(const WorkerId worker, auth::IncomingPacket& packet)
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

		if (IsOfOther(worker, characterId))
		{
			return PacketParseResult::Pass;
		}

		DLOG("Player " << log_hex_digit(characterId) << " loot method changed to " << static_cast<uint32>(lootMethod));

		WithPlayer(characterId, [lootMethod, lootMasterGuid, lootThreshold](Player& player)
		{
			player.UpdateCharacterGroupLootMethod(static_cast<LootMethod>(lootMethod), lootMasterGuid, lootThreshold);
		});

		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnSaveDone(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		uint64 number = 0;
		uint8 result = 0;
		if (!(packet >> io::read<uint64>(characterGuid) >> io::read<uint64>(number) >> io::read<uint8>(result)))
		{
			ELOG("Failed to read SaveDone packet");
			return PacketParseResult::Disconnect;
		}

		const std::optional<uint8> opCode = m_saves.OnSaveDone(characterGuid, number);
		if (result == 0 || !opCode)
		{
			// Written, or a newer save is on its way.
			return PacketParseResult::Pass;
		}

		WLOG("Save " << number << " (packet " << static_cast<uint32>(*opCode) << ") of character " << log_hex_digit(characterGuid) << " was not written, result " << static_cast<uint32>(result));
		if (*opCode != auth::world_realm_packet::SaveInventoryItems && *opCode != auth::world_realm_packet::DeleteInventoryItems)
		{
			return PacketParseResult::Pass;
		}

		// The inventory took itself for saved as soon as the snapshot was sent. Flagging it again makes the next save send the current state.
		if (const std::shared_ptr<Player> player = m_playerManager.GetPlayerByCharacterGuid(characterGuid))
		{
			player->GetCharacter().GetInventory().MarkDirty();
		}
		else
		{
			// It left this node before the result arrived: the database keeps the state of the last successful save.
			ELOG("The last inventory of character " << log_hex_digit(characterGuid) << " is lost, it is not on this node any more");
		}
		return PacketParseResult::Pass;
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
			m_links.SendToWorkers([&entries](auth::OutgoingPacket& packet) { WriteSubsystems(packet, entries); });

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

	void RealmConnector::SendBugReportResult(const WorkerId worker, const uint64 characterGuid, const game::BugReportResult result)
	{
		m_links.SendTo(worker, [characterGuid, result](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::world_realm_packet::BugReportResult);
			packet << io::write<uint64>(characterGuid) << io::write<uint8>(result);
			packet.Finish();
		});
	}

	PacketParseResult RealmConnector::OnBugReport(const WorkerId worker, auth::IncomingPacket& packet)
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

		if (IsOfOther(worker, reporter.characterGuid))
		{
			return PacketParseResult::Pass;
		}

		// The realm already validated the payload, but a bad one must only cost the report,
		// never the realm link.
		game::BugReportPayload payload;
		if (!(packet >> payload))
		{
			WLOG("Received an unreadable bug report from " << reporter.characterName);
			SendBugReportResult(worker, reporter.characterGuid, game::bug_report_result::Invalid);
			return PacketParseResult::Pass;
		}

		const auto player = m_playerManager.GetPlayerByCharacterGuid(reporter.characterGuid);
		if (!player || !m_bugReports)
		{
			SendBugReportResult(worker, reporter.characterGuid, game::bug_report_result::Disabled);
			return PacketParseResult::Pass;
		}

		SendBugReportResult(worker, reporter.characterGuid, m_bugReports->HandleReport(*player, reporter, payload));
		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnShutdown(auth::IncomingPacket& packet)
	{
		ILOG("The realm ordered this world node to shut down");

		// The realm logs its players out before sending this. Whoever is still here, because that order comes over
		// another link, leaves the same way.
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

	PacketParseResult RealmConnector::OnPlayerPetData(const WorkerId worker, auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		std::vector<PersistentPetData> pets;
		if (!(packet >> io::read<uint64>(characterGuid)) || !ReadPersistentPets(packet, pets))
		{
			ELOG("Failed to read PlayerPetData packet from realm");
			return PacketParseResult::Disconnect;
		}

		if (IsOfOther(worker, characterGuid))
		{
			return PacketParseResult::Pass;
		}

		if (!WithPlayer(characterGuid, [pets = std::move(pets)](Player& player) { player.ApplyStoredPets(pets); }, false))
		{
			WLOG("Received stored pets for unknown player character " << log_hex_digit(characterGuid));
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult RealmConnector::OnPetCreated(const WorkerId worker, auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		PersistentPetData pet;
		if (!(packet >> io::read<uint64>(characterGuid) >> pet))
		{
			ELOG("Failed to read PetCreated packet from realm");
			return PacketParseResult::Disconnect;
		}

		if (IsOfOther(worker, characterGuid))
		{
			return PacketParseResult::Pass;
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
