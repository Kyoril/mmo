// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "world.h"

#include "kept_saves_writer.h"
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

namespace mmo
{
	World::World(
		const NodeKnown& node,
		LinkSession& link,
		WorldManager& worldManager,
		PlayerManager& playerManager,
		AsyncDatabase& database,
		const CharacterWriter& characterWriter,
		KeptSavesWriter& keptSavesWriter,
		PetModule& petModule)
		: m_nodeId(node.node)
		, m_worldName(node.name)
		, m_publicAddress(node.address)
		, m_publicPort(node.port)
		, m_linkNumber(node.link)
		, m_link(&link)
		, m_manager(worldManager)
		, m_playerManager(playerManager)
		, m_database(database)
		, m_characterWriter(characterWriter)
		, m_keptSavesWriter(keptSavesWriter)
		, m_petModule(petModule)
	{
	}

	void World::OnLost()
	{
		// The manager holds the last reference in most cases and drops it below.
		const std::shared_ptr<World> keepAlive = shared_from_this();
		ILOG("World node " << m_worldName << " is gone");
		m_link = nullptr;

		destroyed(*this);

		m_manager.RemoveWorld(*this);
		m_manager.GetCharacterClaims().OnNodeLost(m_nodeId, m_linkNumber);

		// Characters on their way to this node would wait on the loading screen forever. Last, so a
		// retry cannot pick this node again.
		if (const size_t failed = m_joinCallbacks.FailAll(); failed > 0)
		{
			WLOG("World node " << m_worldName << " was lost while " << failed << " characters were joining it");
		}
	}

	PacketParseResult World::HandlePacket(auth::IncomingPacket& packet)
	{
		const CrashContextScope crashContext("world node packet 0x%02x from %s", static_cast<uint32>(packet.GetId()), m_worldName.c_str());
		switch (packet.GetId())
		{
		case auth::world_realm_packet::PlayerCharacterPrepared: return OnPlayerCharacterPrepared(packet);
		case auth::world_realm_packet::PlayerCharacterJoined: return OnPlayerCharacterJoined(packet);
		case auth::world_realm_packet::PlayerCharacterJoinFailed: return OnPlayerCharacterJoinFailed(packet);
		case auth::world_realm_packet::PlayerCharacterLeft: return OnPlayerCharacterLeft(packet);
		case auth::world_realm_packet::ShardMoveReady: return OnShardMoveReady(packet);
		case auth::world_realm_packet::ShardMoveRefused: return OnShardMoveRefused(packet);
		case auth::world_realm_packet::ReservationStatus: return OnReservationStatus(packet);
		case auth::world_realm_packet::HandOverGivenUp: return OnHandOverGivenUp(packet);
		case auth::world_realm_packet::CharacterTransit: return OnCharacterTransit(packet);
		case auth::world_realm_packet::ProxyPacket: return OnProxyPacket(packet);
		case auth::world_realm_packet::CharacterData: return OnSave(packet);
		case auth::world_realm_packet::QuestData: return OnSave(packet);
		case auth::world_realm_packet::TeleportRequest: return OnTeleportRequest(packet);
		case auth::world_realm_packet::CharacterLocationResponse: return OnCharacterLocationResponse(packet);
		case auth::world_realm_packet::PlayerGroupUpdate: return OnPlayerGroupUpdate(packet);
		case auth::world_realm_packet::SaveInventoryItems: return OnSave(packet);
		case auth::world_realm_packet::DeleteInventoryItems: return OnSave(packet);
		case auth::world_realm_packet::MailDraft: return OnMailDraft(packet);
		case auth::world_realm_packet::MailTakeMoney: return OnMailTakeMoney(packet);
		case auth::world_realm_packet::MailTakeItem: return OnMailTakeItem(packet);
		case auth::world_realm_packet::MailRestoreItem: return OnMailRestoreItem(packet);
		case auth::world_realm_packet::SubsystemStatus: return OnSubsystemStatus(packet);
		case auth::world_realm_packet::BugReportResult: return OnBugReportResult(packet);
		case auth::world_realm_packet::PetData: return OnSave(packet);
		case auth::world_realm_packet::KeptSaves: return OnKeptSaves(packet);
		case auth::world_realm_packet::CreatePet: return OnCreatePet(packet);
		default:
			WLOG("World node " << m_worldName << " sent the unexpected packet " << static_cast<uint32>(packet.GetId()));
			return PacketParseResult::Pass;
		}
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
		const CharacterStay stay = m_manager.GetCharacterClaims().SetNode(characterData.characterId, m_nodeId);

		// A request still waiting for this character is replaced, see JoinCallbackRegistry.
		m_joinCallbacks.Register(characterData.characterId, std::move(callback));

		SendPacket([&](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::realm_world_packet::PlayerCharacterJoin);
			outPacket << characterData;
			stay.Write(outPacket);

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
		SendPacket([&](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::realm_world_packet::ReserveCharacter);
			outPacket << io::write<uint64>(characterGuid) << instanceId << io::write<uint8>(gmLevel)
				<< io::write<uint64>(ticket.id) << io::write_range(ticket.key);
			outPacket.Finish();
		});
	}

	void World::CancelReservation(const uint64 characterGuid, const uint64 ticketId) const
	{
		SendPacket([characterGuid, ticketId](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::realm_world_packet::CancelReservation);
			outPacket << io::write<uint64>(characterGuid) << io::write<uint64>(ticketId);
			outPacket.Finish();
		});
	}

	void World::OrderHandOver(const uint64 characterGuid, const uint64 ticketId, const uint32 validForMs) const
	{
		m_manager.GetOrderJournal().Begin(characterGuid);
		SendPacket([characterGuid, ticketId, validForMs](auth::OutgoingPacket& outPacket)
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
			SendPacket([&order](auth::OutgoingPacket& outPacket)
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

	void World::Leave(ObjectGuid characterGuid, auth::WorldLeftReason reason)
	{
		SendPacket([characterGuid, reason](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::realm_world_packet::PlayerCharacterLeave);
			outPacket << io::write<uint64>(characterGuid) << io::write<uint8>(reason);
			outPacket.Finish();
		});
	}

	void World::RequestShardMove(const uint64 characterGuid, const InstanceId& target, const auth::ShardMoveMode mode) const
	{
		SendPacket([characterGuid, &target, mode](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::realm_world_packet::MoveToShard);
			outPacket << io::write<uint64>(characterGuid) << target << io::write<uint8>(mode);
			outPacket.Finish();
		});
	}

	void World::CancelShardMove(const uint64 characterGuid) const
	{
		SendPacket([characterGuid](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::realm_world_packet::CancelMoveToShard);
			outPacket << io::write<uint64>(characterGuid);
			outPacket.Finish();
		});
	}

	void World::ForwardPacket(const uint64 characterGuid, const uint16 opCode, const std::vector<uint8>& content) const
	{
		SendPacket([characterGuid, opCode, &content](auth::OutgoingPacket& outPacket)
		{
			outPacket.Start(auth::realm_world_packet::ProxyPacket);
			outPacket
				<< io::write<uint64>(characterGuid)
				<< io::write<uint16>(opCode)
				<< io::write<uint32>(content.size())
				<< io::write_range(content);
			outPacket.Finish();
		});
	}

	void World::LocalChatMessage(const uint64 playerGuid, const ChatType chatType, const std::string& message) const
	{
		SendPacket([playerGuid, chatType, &message](auth::OutgoingPacket& outPacket)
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
		SendPacket([characterId, ackId](auth::OutgoingPacket& outPacket)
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
		m_manager.GetCharacterClaims().RemoveNode(characterGuid, m_nodeId);
		AnswerJoin(characterGuid, JoinAnswer::Failed, InstanceId());
		
		return PacketParseResult::Pass;
	}

	Player* World::FindPlayerHere(const uint64 characterGuid) const
	{
		if (m_manager.GetCharacterClaims().GetNode(characterGuid) != m_nodeId)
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

	PacketParseResult World::OnSave(auth::IncomingPacket& packet)
	{
		uint64 save = 0;
		uint64 character = 0;
		if (!(packet >> io::read<uint64>(save) >> io::read<uint64>(character)))
		{
			return PacketParseResult::Disconnect;
		}

		const std::optional<uint64> session = m_manager.GetCharacterClaims().GetSession(character);
		if (!session)
		{
			ELOG("World node " << m_worldName << " saves character " << log_hex_digit(character) << ", which this worker does not have. Nothing is written");
			SendSaveDone(character, save, SaveResult::Outdated);
			return PacketParseResult::Pass;
		}

		// The node may be gone when the database is done, the managers are not.
		const auto done = [weakThis = weak_from_this(), &claims = m_manager.GetCharacterClaims(), &players = m_playerManager, character, session, save](const SaveResult result)
		{
			if (Player* const player = result == SaveResult::Outdated && claims.GetSession(character) == session ? players.GetPlayerByCharacterGuid(character) : nullptr)
			{
				ELOG("Somebody else has character " << log_hex_digit(character) << " or the realm bags of its account, its player is disconnected");
				player->Kick(std::nullopt);
			}

			if (const auto strongThis = weakThis.lock())
			{
				strongThis->SendSaveDone(character, save, result);
			}
		};
		if (!WriteSave(packet, character, *session, done))
		{
			ELOG("World node " << m_worldName << " sent a save (packet " << static_cast<uint32>(packet.GetId()) << ") of character " << log_hex_digit(character) << " that cannot be read");
			return PacketParseResult::Disconnect;
		}
		return PacketParseResult::Pass;
	}

	bool World::WriteSave(auth::IncomingPacket& packet, const uint64 character, const uint64 session, CharacterWriter::Done done) const
	{
		switch (packet.GetId())
		{
		case auth::world_realm_packet::CharacterData:
			return m_characterWriter.WriteCharacter(character, session, packet, std::move(done),
				[this, character](const uint32 map, const InstanceId& instance, const uint32 timePlayed, const GamePlayerS& saved) -> std::vector<CharacterClassData>
				{
					Player* const player = m_playerManager.GetPlayerByCharacterGuid(character);
					if (!player)
					{
						return {};
					}

					// Merges the talents and attributes of the class it plays into what the session knows of all classes, which counts from then on.
					player->NotifyCharacterUpdate(map, instance, saved, timePlayed);
					return player->HasCharacterGuid() ? player->GetCharacterData().knownClasses : std::vector<CharacterClassData>();
				});
		case auth::world_realm_packet::QuestData:
			return m_characterWriter.WriteQuest(character, session, packet, std::move(done), [this, character](const uint32 quest, const QuestStatusData& data)
				{
					if (Player* const player = m_playerManager.GetPlayerByCharacterGuid(character))
					{
						player->NotifyQuestData(quest, data);
					}
				});
		case auth::world_realm_packet::SaveInventoryItems:
			return m_characterWriter.WriteInventory(character, session, packet, std::move(done));
		case auth::world_realm_packet::DeleteInventoryItems:
			return m_characterWriter.WriteInventoryRemoval(character, session, packet, std::move(done));
		default:
			std::vector<PersistentPetData> pets;
			if (!ReadPersistentPets(packet, pets))
			{
				return false;
			}
			m_petModule.SavePets(character, session, std::move(pets), std::move(done));
			return true;
		}
	}

	PacketParseResult World::OnKeptSaves(auth::IncomingPacket& packet)
	{
		KeptSaves kept;
		if (!kept.Read(packet))
		{
			return PacketParseResult::Disconnect;
		}

		ILOG("Writes " << kept.saves.size() << " saves world node " << m_worldName << " kept of character " << log_hex_digit(kept.of.character));
		m_keptSavesWriter.Write(kept, [weakThis = weak_from_this(), of = kept.of, session = kept.session]()
		{
			// If the node is lost, it has asked somebody else, or has nothing to tell any more.
			if (const auto strongThis = weakThis.lock())
			{
				strongThis->SendPacket([&of, session](auth::OutgoingPacket& answer)
				{
					answer.Start(auth::realm_world_packet::KeptSavesDone);
					of.Write(answer);
					answer << io::write<uint64>(session);
					answer.Finish();
				});
			}
		});
		return PacketParseResult::Pass;
	}

	void World::SendSaveDone(const uint64 character, const uint64 save, const SaveResult result) const
	{
		SendPacket([character, save, result](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_world_packet::SaveDone);
			packet << io::write<uint64>(character) << io::write<uint64>(save) << io::write<uint8>(result);
			packet.Finish();
		});
	}

	PacketParseResult World::OnTeleportRequest(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		MapChange::Question question;
		uint8 landsSafely = 0;
		if (!(packet >> io::read<uint64>(characterGuid)
			>> io::read<uint32>(question.number)
			>> io::read<uint32>(question.map)
			>> io::read<float>(question.position.x)
			>> io::read<float>(question.position.y)
			>> io::read<float>(question.position.z)
			>> io::read<float>(question.facing)
			>> io::read<uint8>(landsSafely)
			))
		{
			return PacketParseResult::Disconnect;
		}

		// Find the player using this character
		auto player = m_playerManager.GetPlayerByCharacterGuid(characterGuid);
		if (!player || player->GetOwningWorld().get() != this)
		{
			ELOG("Can't find player by character id - transfer failed");
			SendTeleportAnswer(characterGuid, question.number, false);
			return PacketParseResult::Pass;
		}

		question.landsSafely = landsSafely != 0;
		player->ChangeMap(question);
		return PacketParseResult::Pass;
	}

	void World::SendTeleportAnswer(const uint64 characterId, const uint32 number, const bool isGranted)
	{
		SendPacket([characterId, number, isGranted](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_world_packet::TeleportAnswer);
			packet << io::write<uint64>(characterId) << io::write<uint32>(number) << io::write<uint8>(isGranted);
			packet.Finish();
		});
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

	PacketParseResult World::OnMailDraft(auth::IncomingPacket& packet)
	{
		uint64 save = 0;
		MailDraft draft;
		if (!(packet >> io::read<uint64>(save) >> io::read<uint64>(draft.senderGuid) >> draft))
		{
			ELOG("Failed to parse MailDraft packet");
			return PacketParseResult::Disconnect;
		}

		// The World is held weakly, the node may be gone when the database is done; the player manager outlives every World.
		const auto answer = [weakThis = weak_from_this(), &playerManager = m_playerManager, sender = draft.senderGuid, save](const MailCreationResult& result)
		{
			// Notify the recipient about the new mail if they are online
			if (result.result == mail_result::Ok && result.recipientId != 0)
			{
				playerManager.NotifyMail(result.recipientId);
			}

			if (const auto strongThis = weakThis.lock())
			{
				strongThis->SendPacket([sender, save, &result](auth::OutgoingPacket& outPacket)
				{
					outPacket.Start(auth::realm_world_packet::MailDraftResult);
					outPacket
						<< io::write<uint64>(sender)
						<< io::write<uint64>(save)
						<< io::write<uint8>(result.result);
					outPacket.Finish();
				});
			}
		};

		// What was taken from the character for the mail is not written either then.
		if (!m_manager.GetCharacterClaims().GetSession(draft.senderGuid))
		{
			ELOG("World node " << m_worldName << " sends a mail of character " << log_hex_digit(draft.senderGuid) << ", which this worker does not have. Nothing is written");
			answer({});
			return PacketParseResult::Pass;
		}

		m_database.asyncRequestKeyedOrFail(draft.senderGuid, answer, [answer]() { answer({}); }, &IDatabase::CreateMail, draft);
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

			strongThis->SendPacket([characterGuid, mailId, result, amount = money.value_or(0)](auth::OutgoingPacket& outPacket)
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

			strongThis->SendPacket([characterGuid, mailId, result, attachment = attachment.value_or(MailAttachment{})](auth::OutgoingPacket& outPacket)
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

	PacketParseResult World::OnPlayerCharacterLeft(auth::IncomingPacket& packet)
	{
		auth::WorldLeftReason reason;
		uint64 playerGuid = 0;
		if (!(packet >> io::read<uint64>(playerGuid) >> io::read<uint8>(reason)))
		{
			return PacketParseResult::Disconnect;
		}
		
		DLOG("Player character " << log_hex_digit(playerGuid) << " left world instance!");

		// Even when the session is gone already: a new session of the same character waits for this.
		// The node saved the character before it sent this, so a load from here on is up to date.
		if (!m_manager.GetCharacterClaims().RemoveNode(playerGuid, m_nodeId))
		{
			WLOG("World node " << m_worldName << " reported that character " << log_hex_digit(playerGuid) << " left, but it no longer owned it");
			return PacketParseResult::Pass;
		}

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
		SendPacket([&](auth::OutgoingPacket& packet)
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

	void World::SendPlayerPetData(const uint64 characterGuid, const std::vector<PersistentPetData>& pets) const
	{
		SendPacket([characterGuid, &pets](auth::OutgoingPacket& packet)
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

	PacketParseResult World::OnCreatePet(auth::IncomingPacket& packet)
	{
		uint64 characterGuid = 0;
		PersistentPetData request;
		if (!(packet >> io::read<uint64>(characterGuid) >> request))
		{
			ELOG("Failed to read CreatePet packet");
			return PacketParseResult::Disconnect;
		}

		const std::optional<uint64> session = m_manager.GetCharacterClaims().GetSession(characterGuid);
		if (!session)
		{
			ELOG("World node " << m_worldName << " wants a pet for character " << log_hex_digit(characterGuid) << ", which this worker does not have");
			return PacketParseResult::Pass;
		}

		// The answer goes to the node the character is on when the pet exists, which is not this one
		// if the character changed its node meanwhile (then the next join hands the pet over).
		PlayerManager& playerManager = m_playerManager;
		m_petModule.CreatePet(characterGuid, *session, request, [&playerManager, characterGuid](const PersistentPetData& created)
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
