// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "load_node.h"

#include "version.h"

#include "base/clock.h"
#include "base/constants.h"
#include "base/timer_queue.h"
#include "binary_io/vector_sink.h"
#include "game_protocol/game_protocol.h"
#include "game_server/character_data.h"
#include "game_server/objects/game_player_s.h"
#include "log/default_log_levels.h"
#include "proto_data/project.h"

namespace mmo
{
	LoadNode::LoadNode(asio::io_service& ioService, TimerQueue& timerQueue, const proto::Project& project, String name, const SHA1Hash& passwordHash, std::vector<uint32> maps, const uint32 capacity)
		: auth::Connector(std::make_unique<asio::ip::tcp::socket>(ioService), nullptr)
		, m_ioService(ioService)
		, m_timerQueue(timerQueue)
		, m_project(project)
		, m_name(std::move(name))
		, m_passwordHash(passwordHash)
		, m_maps(std::move(maps))
		, m_capacity(capacity)
	{
	}

	LoadNode::~LoadNode() = default;

	void LoadNode::Connect(const String& host, const uint16 port)
	{
		connect(host, port, *this, m_ioService);
	}

	bool LoadNode::IsGrouped(const uint64 guid) const
	{
		const auto it = m_characters.find(guid);
		return it != m_characters.end() && it->second.data->groupId != 0;
	}

	uint32 LoadNode::GetMapOf(const uint64 guid) const
	{
		const auto it = m_characters.find(guid);
		return it != m_characters.end() ? it->second.data->mapId : 0;
	}

	void LoadNode::Save(const uint64 guid)
	{
		const auto it = m_characters.find(guid);
		if (it == m_characters.end())
		{
			return;
		}

		SendCharacterData(it->second);

		const std::vector<ItemData>& items = it->second.data->items;
		const uint32 operation = m_nextOperation++;
		m_pendingSaves[operation] = GetAsyncTimeMs();
		sendSinglePacket([guid, operation, &items](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::world_realm_packet::SaveInventoryItems);
				packet << io::write<uint64>(guid) << io::write<uint32>(operation) << io::write<uint16>(static_cast<uint16>(items.size()));
				for (const ItemData& item : items)
				{
					packet << item;
				}
				packet.Finish();
			});
	}

	void LoadNode::SendGroupUpdate(const uint64 guid)
	{
		const auto it = m_characters.find(guid);
		if (it == m_characters.end())
		{
			return;
		}

		const CharacterData& data = *it->second.data;
		sendSinglePacket([&data](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::world_realm_packet::PlayerGroupUpdate);
				packet
					<< io::write<uint64>(data.characterId)
					<< io::write_dynamic_range<uint8>(std::vector<uint64>{})	// Nobody is near, so that everybody is told
					<< io::write<uint32>(data.hp)
					<< io::write<uint32>(std::max(data.hp, 1u))
					<< io::write<uint8>(power_type::Mana)
					<< io::write<uint32>(data.mana)
					<< io::write<uint32>(std::max(data.mana, 1u))
					<< io::write<uint8>(data.level)
					<< io::write<uint32>(data.mapId)
					<< io::write<uint32>(0)	// Zone
					<< io::write<float>(data.position.x)
					<< io::write<float>(data.position.y)
					<< io::write<float>(data.position.z);
				packet.Finish();
			});
	}

	void LoadNode::RequestMapChange(const uint64 guid, const uint32 mapId)
	{
		const auto it = m_characters.find(guid);
		if (it == m_characters.end())
		{
			return;
		}

		const CharacterData& data = *it->second.data;

		// What the client sees first of a transfer.
		std::vector<char> content;
		io::VectorSink sink(content);
		game::OutgoingPacket pending(sink);
		pending.Start(game::realm_client_packet::TransferPending);
		pending << io::write<uint32>(mapId);
		pending.Finish();
		sendSinglePacket([guid, &pending, &content](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::world_realm_packet::ProxyPacket);
				packet
					<< io::write<uint64>(guid)
					<< io::write<uint16>(pending.GetId())
					<< io::write<uint32>(pending.GetSize())
					<< io::write_dynamic_range<uint32>(content);
				packet.Finish();
			});

		sendSinglePacket([&data, mapId](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::world_realm_packet::TeleportRequest);
				packet
					<< io::write<uint64>(data.characterId)
					<< io::write<uint32>(mapId)
					<< io::write<float>(data.position.x)
					<< io::write<float>(data.position.y)
					<< io::write<float>(data.position.z)
					<< io::write<float>(data.facing.GetValueRadians())
					<< io::write<uint8>(0);
				packet.Finish();
			});

		RemoveCharacter(guid, auth::world_left_reason::Teleport);
	}

	bool LoadNode::connectionEstablished(const bool success)
	{
		if (!success)
		{
			failed("could not connect to the realm");
			return true;
		}

		sendSinglePacket([this](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::world_realm_packet::LogonChallenge);
				packet
					<< io::write<uint8>(mmo::Major)
					<< io::write<uint8>(mmo::Minor)
					<< io::write<uint8>(mmo::Build)
					<< io::write<uint16>(mmo::Revision)
					<< io::write<uint32>(auth::ProtocolVersion)
					<< io::write<uint32>(game::ProtocolVersion)
					<< io::write_dynamic_range<uint8>(m_name);
				packet.Finish();
			});
		return true;
	}

	void LoadNode::connectionLost()
	{
		m_isLoggedIn = false;
		m_characters.clear();
		m_instances.clear();
		failed("lost the connection to the realm");
	}

	void LoadNode::connectionMalformedPacket()
	{
		m_isLoggedIn = false;
		failed("received a malformed packet");
	}

	PacketParseResult LoadNode::connectionPacketReceived(auth::IncomingPacket& packet)
	{
		if (!m_isLoggedIn)
		{
			switch (packet.GetId())
			{
			case auth::realm_world_packet::LogonChallenge: return OnLogonChallenge(packet);
			case auth::realm_world_packet::LogonProof: return OnLogonProof(packet);
			default: return PacketParseResult::Disconnect;
			}
		}

		switch (packet.GetId())
		{
		case auth::realm_world_packet::CreateShard: return OnCreateShard(packet);
		case auth::realm_world_packet::EndShard: return OnEndShard(packet);
		case auth::realm_world_packet::ResetInstance: return OnResetInstance(packet);
		case auth::realm_world_packet::PlayerCharacterJoin: return OnCharacterJoin(packet);
		case auth::realm_world_packet::PlayerCharacterLeave: return OnCharacterLeave(packet);
		case auth::realm_world_packet::PlayerGroupChanged: return OnGroupChanged(packet);
		case auth::realm_world_packet::InventoryOperationResult: return OnInventoryResult(packet);

		// Expected and without meaning for a node that simulates nothing.
		case auth::realm_world_packet::ProxyPacket:
		case auth::realm_world_packet::TimeOfDay:
		case auth::realm_world_packet::PlayerPetData:
		case auth::realm_world_packet::SetGmFlags:
		case auth::realm_world_packet::PlayerGroupLootMethodChanged:
		case auth::realm_world_packet::PlayerGuildChanged:
		case auth::realm_world_packet::SetSubsystemEnabled:
			return PacketParseResult::Pass;

		default:
			++m_ignoredOrders[packet.GetId()];
			return PacketParseResult::Pass;
		}
	}

	PacketParseResult LoadNode::OnLogonChallenge(auth::IncomingPacket& packet)
	{
		uint8 result = 0;
		if (!(packet >> io::read<uint8>(result)))
		{
			return PacketParseResult::Disconnect;
		}
		if (result != auth::auth_result::Success)
		{
			failed("the realm refuses node " + m_name + " with code " + std::to_string(result));
			return PacketParseResult::Disconnect;
		}

		std::array<uint8, 32> B {};
		uint8 g = 0;
		std::array<uint8, 32> N {};
		std::array<uint8, 32> s {};
		if (!(packet >> io::read_range(B) >> io::read<uint8>(g) >> io::read_range(N) >> io::read_range(s)))
		{
			return PacketParseResult::Disconnect;
		}

		m_login.emplace(m_name, m_passwordHash);
		m_login->Calculate(BigNumber{ B.data(), B.size() }, BigNumber{ s.data(), s.size() });
		sendSinglePacket([this](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::LogonProof);
				outPacket << io::write_range(m_login->GetA().asByteArray(32)) << io::write_range(m_login->GetProof());
				outPacket.Finish();
			});
		return PacketParseResult::Pass;
	}

	PacketParseResult LoadNode::OnLogonProof(auth::IncomingPacket& packet)
	{
		uint8 result = 0;
		SHA1Hash answer {};
		if (!(packet >> io::read<uint8>(result)) || result != auth::auth_result::Success)
		{
			failed("the realm refuses the password of node " + m_name);
			return PacketParseResult::Disconnect;
		}
		if (!(packet >> io::read_range(answer)) || !m_login || answer != m_login->GetExpectedAnswer())
		{
			failed("the realm could not prove itself");
			return PacketParseResult::Disconnect;
		}

		m_isLoggedIn = true;
		AnnounceMaps();
		ready();
		return PacketParseResult::Pass;
	}

	void LoadNode::AnnounceMaps()
	{
		sendSinglePacket([this](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::world_realm_packet::PropagateMapList);
				// The realm reads map ids of 32 bits.
				packet << io::write_dynamic_range<uint16>(m_maps) << io::write<uint32>(m_capacity)
					<< io::write_dynamic_range<uint8>(String()) << io::write<uint16>(0);
				packet.Finish();
			});
	}

	void LoadNode::SendInstancePacket(const uint8 opCode, const InstanceId& instanceId)
	{
		sendSinglePacket([opCode, &instanceId](auth::OutgoingPacket& packet)
			{
				packet.Start(opCode);
				packet << instanceId;
				packet.Finish();
			});
	}

	PacketParseResult LoadNode::OnCreateShard(auth::IncomingPacket& packet)
	{
		InstanceId instanceId;
		uint32 mapId = 0;
		if (!(packet >> instanceId >> io::read<uint32>(mapId)))
		{
			return PacketParseResult::Disconnect;
		}

		m_instances[instanceId].mapId = mapId;
		SendInstancePacket(auth::world_realm_packet::InstanceCreated, instanceId);
		return PacketParseResult::Pass;
	}

	PacketParseResult LoadNode::OnEndShard(auth::IncomingPacket& packet)
	{
		InstanceId instanceId;
		uint8 hasEnded = 0;
		if (!(packet >> instanceId >> io::read<uint8>(hasEnded)))
		{
			return PacketParseResult::Disconnect;
		}

		if (const auto it = m_instances.find(instanceId); it != m_instances.end())
		{
			it->second.isEnding = hasEnded != 0;
			DestroyIfUnused(instanceId);
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult LoadNode::OnResetInstance(auth::IncomingPacket& packet)
	{
		InstanceId instanceId;
		uint8 isForced = 0;
		if (!(packet >> instanceId >> io::read<uint8>(isForced)))
		{
			return PacketParseResult::Disconnect;
		}

		const auto it = m_instances.find(instanceId);
		if (it == m_instances.end())
		{
			return PacketParseResult::Pass;
		}

		if (isForced)
		{
			std::vector<uint64> inside;
			for (const auto& [guid, character] : m_characters)
			{
				if (character.data->instanceId == instanceId)
				{
					inside.push_back(guid);
				}
			}
			for (const uint64 guid : inside)
			{
				RemoveCharacter(guid, auth::world_left_reason::Logout);
			}
		}

		if (const auto rest = m_instances.find(instanceId); rest != m_instances.end() && rest->second.players == 0)
		{
			rest->second.isEnding = true;
			DestroyIfUnused(instanceId);
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult LoadNode::OnCharacterJoin(auth::IncomingPacket& packet)
	{
		Character character;
		character.data = std::make_unique<CharacterData>();
		character.joined = GetAsyncTimeMs();
		if (!(packet >> *character.data))
		{
			return PacketParseResult::Disconnect;
		}

		uint8 features = 0;
		packet >> io::read<uint8>(features);
		for (uint8 i = 0; i < features; ++i)
		{
			String feature;
			packet >> io::read_container<uint8>(feature);
		}

		uint32 locale = 0;
		uint8 gmLevel = 0;
		uint8 landsSafely = 0;
		uint8 joinMode = 0;
		if (!(packet >> io::read<uint32>(locale) >> io::read<uint8>(gmLevel) >> io::read<uint8>(landsSafely) >> io::read<uint8>(joinMode)))
		{
			return PacketParseResult::Disconnect;
		}

		const uint64 guid = character.data->characterId;
		const InstanceId instanceId = character.data->instanceId;
		const uint32 mapId = character.data->mapId;

		// A new session can overtake the end of the old one, see RealmConnector::OnPlayerCharacterJoin.
		RemoveCharacter(guid, auth::world_left_reason::Disconnect, false);

		const proto::MapEntry* map = m_project.maps.getById(mapId);
		const bool isPersistent = map && map->instancetype() == proto::MapEntry_MapInstanceType_GLOBAL;
		if (joinMode != auth::join_mode::Proxied || (isPersistent && !m_instances.contains(instanceId)))
		{
			sendSinglePacket([guid](auth::OutgoingPacket& outPacket)
				{
					outPacket.Start(auth::world_realm_packet::PlayerCharacterJoinFailed);
					outPacket << io::write_packed_guid(guid);
					outPacket.Finish();
				});
			return PacketParseResult::Pass;
		}

		if (!m_instances.contains(instanceId))
		{
			m_instances[instanceId].mapId = mapId;
			SendInstancePacket(auth::world_realm_packet::InstanceCreated, instanceId);
		}
		++m_instances[instanceId].players;
		m_characters[guid] = std::move(character);

		sendSinglePacket([guid, &instanceId](auth::OutgoingPacket& outPacket)
			{
				outPacket.Start(auth::world_realm_packet::PlayerCharacterJoined);
				outPacket << io::write_packed_guid(guid) << instanceId;
				outPacket.Finish();
			});
		return PacketParseResult::Pass;
	}

	PacketParseResult LoadNode::OnCharacterLeave(auth::IncomingPacket& packet)
	{
		uint64 guid = 0;
		uint8 reason = 0;
		if (!(packet >> io::read<uint64>(guid) >> io::read<uint8>(reason)))
		{
			return PacketParseResult::Disconnect;
		}

		RemoveCharacter(guid, reason);
		return PacketParseResult::Pass;
	}

	PacketParseResult LoadNode::OnGroupChanged(auth::IncomingPacket& packet)
	{
		uint64 guid = 0;
		uint64 groupId = 0;
		if (!(packet >> io::read<uint64>(guid) >> io::read<uint64>(groupId)))
		{
			return PacketParseResult::Disconnect;
		}
		packet.getSource()->skip(2);	// Loot method and threshold

		if (const auto it = m_characters.find(guid); it != m_characters.end())
		{
			it->second.data->groupId = groupId;
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult LoadNode::OnInventoryResult(auth::IncomingPacket& packet)
	{
		uint64 guid = 0;
		uint32 operation = 0;
		uint8 type = 0;
		uint8 isSuccess = 0;
		if (!(packet >> io::read<uint64>(guid) >> io::read<uint32>(operation) >> io::read<uint8>(type) >> io::read<uint8>(isSuccess)))
		{
			return PacketParseResult::Disconnect;
		}

		const auto it = m_pendingSaves.find(operation);
		if (it == m_pendingSaves.end())
		{
			return PacketParseResult::Pass;
		}

		const GameTime duration = GetAsyncTimeMs() - it->second;
		m_pendingSaves.erase(it);
		if (isSuccess)
		{
			saveConfirmed(duration);
		}
		else
		{
			saveFailed();
		}
		return PacketParseResult::Pass;
	}

	void LoadNode::RemoveCharacter(const uint64 guid, const uint8 reason, const bool isReported)
	{
		const auto it = m_characters.find(guid);
		if (it == m_characters.end())
		{
			return;
		}

		SendCharacterData(it->second);
		const InstanceId instanceId = it->second.data->instanceId;
		m_characters.erase(it);

		if (isReported)
		{
			sendSinglePacket([guid, reason](auth::OutgoingPacket& packet)
				{
					packet.Start(auth::world_realm_packet::PlayerCharacterLeft);
					packet << io::write<uint64>(guid) << io::write<uint8>(reason);
					packet.Finish();
				});
		}

		if (const auto instance = m_instances.find(instanceId); instance != m_instances.end())
		{
			--instance->second.players;
			DestroyIfUnused(instanceId);
		}
	}

	void LoadNode::DestroyIfUnused(const InstanceId& instanceId)
	{
		const auto it = m_instances.find(instanceId);
		if (it == m_instances.end() || !it->second.isEnding || it->second.players > 0)
		{
			return;
		}

		SendInstancePacket(auth::world_realm_packet::InstanceDestroyed, instanceId);
		m_instances.erase(it);
	}

	void LoadNode::SendCharacterData(const Character& character)
	{
		const CharacterData& data = *character.data;
		const std::shared_ptr<GamePlayerS> object = BuildCharacter(data);
		if (!object)
		{
			return;
		}

		const uint32 timePlayed = data.timePlayed + static_cast<uint32>((GetAsyncTimeMs() - character.joined) / constants::OneSecond);
		sendSinglePacket([&data, &object, timePlayed](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::world_realm_packet::CharacterData);
				packet << io::write<uint64>(data.characterId) << io::write<uint32>(data.mapId) << data.instanceId << io::write<uint32>(timePlayed) << *object;
				packet.Finish();
			});
	}

	std::shared_ptr<GamePlayerS> LoadNode::BuildCharacter(const CharacterData& data) const
	{
		const proto::ClassEntry* classEntry = m_project.classes.getById(data.classId);
		const proto::RaceEntry* raceEntry = m_project.races.getById(data.raceId);
		if (!classEntry || !raceEntry)
		{
			return nullptr;
		}

		auto object = std::make_shared<GamePlayerS>(m_project, m_timerQueue);
		object->Initialize();
		object->SetName(data.name);
		object->SetConfiguration(data.configuration);
		object->Set(object_fields::Guid, data.characterId);
		object->Relocate(data.position, data.facing);
		object->SetKnownClasses(data.knownClasses);
		object->SetClass(*classEntry);
		object->SetRace(*raceEntry);
		object->SetGender(data.gender);
		object->SetLevel(data.level);
		object->Set<uint32>(object_fields::Xp, data.xp);
		object->Set<uint32>(object_fields::Money, data.money);
		object->Set<uint32>(object_fields::BankBagSlotCount, data.bankBagSlotCount);
		object->Set<uint64>(object_fields::Guild, data.guildId);
		for (const auto& [questId, status] : data.questStatus)
		{
			object->SetQuestData(questId, status);
		}
		object->SetBinding(data.bindMap, data.bindPosition, data.bindFacing);
		if (const CharacterClassData* activeClass = data.GetActiveClass())
		{
			object->ApplyAttributeSpending(*activeClass);
		}
		object->Set<uint32>(object_fields::Health, std::min(data.hp, object->Get<uint32>(object_fields::MaxHealth)));
		object->Set<uint32>(object_fields::Mana, std::min(data.mana, object->Get<uint32>(object_fields::MaxMana)));
		object->Set<uint32>(object_fields::Rage, data.rage);
		object->Set<uint32>(object_fields::Energy, data.energy);

		// What a real node restores when the character is spawned; without it a save would lose the spells and emotes.
		object->SetTradeSkills(data.tradeSkills);
		object->SetKnownSpells(data.spellIds);
		object->SetKnownEmotes(data.emoteIds);
		return object;
	}
}
