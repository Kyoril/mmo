// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "load_node.h"

#include "base/clock.h"
#include "base/constants.h"
#include "base/timer_queue.h"
#include "base/utilities.h"
#include "binary_io/vector_sink.h"
#include "game_protocol/game_protocol.h"
#include "game_server/character_data.h"
#include "game_server/objects/game_player_s.h"
#include "log/default_log_levels.h"
#include "proto_data/project.h"

namespace mmo
{
	LoadNode::LoadNode(asio::io_service& ioService, TimerQueue& timerQueue, const proto::Project& project, String name, const SHA1Hash& passwordHash, std::vector<uint32> maps, const uint32 capacity)
		: m_timerQueue(timerQueue)
		, m_project(project)
		, m_links(ioService, &GetAsyncTimeMs)
		, m_saves([this](const SaveKeeper::WritePacket& write) { m_links.SendToHub(write); },
			[this](const WorkerId worker, const SaveKeeper::WritePacket& write) { m_links.SendTo(worker, write); })
		, m_name(std::move(name))
		, m_passwordHash(passwordHash)
		, m_maps(std::move(maps))
		, m_capacity(capacity)
	{
		m_links.SetHandlers([this](auth::IncomingPacket& packet) { return OnHubPacket(packet); },
			[this](const WorkerId worker, auth::IncomingPacket& packet) { return OnWorkerPacket(worker, packet); });
		m_links.loggedIn.connect([this]() { AnnounceMaps(); });
		m_links.adopted.connect([this]() { ReportToHub(); });
		m_links.workerLinked.connect([this](const WorkerId worker)
		{
			m_saves.OnWorkerLinked(worker);
			if (!std::exchange(m_isReady, true))
			{
				ready();
			}
		});
		m_links.workerLost.connect([this](const WorkerId worker, const uint64 link) { RemoveWorker(worker, link); });
		m_links.realmReplaced.connect([this]() { Fail("lost the realm"); });
	}

	LoadNode::~LoadNode() = default;

	void LoadNode::Connect(const String& host, const uint16 port)
	{
		m_loginDeadline = GetAsyncTimeMs() + LoginLimit;
		m_links.Login(host, port, m_name, m_passwordHash);
	}

	void LoadNode::Update()
	{
		m_links.Update();
		if (!m_isReady && m_loginDeadline != 0 && GetAsyncTimeMs() >= m_loginDeadline)
		{
			m_loginDeadline = 0;
			failed("node " + m_name + " could not log in at the realm");
		}
	}

	void LoadNode::Fail(const String& reason)
	{
		m_characters.clear();
		m_instances.clear();
		failed(reason);
	}

	void LoadNode::AnnounceMaps()
	{
		m_links.SendToHub([this](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::world_realm_packet::PropagateMapList);
				// The realm reads map ids of 32 bits.
				packet << io::write_dynamic_range<uint16>(m_maps) << io::write<uint32>(m_capacity);
				packet.Finish();
			});
	}

	void LoadNode::ReportToHub()
	{
		AnnounceMaps();

		NodeReport report;
		report.links = m_links.GetWorkerLinks();
		for (auto& [id, instance] : m_instances)
		{
			instance.isEnding = false;
			report.instances.push_back({ id, instance.mapId });
		}
		for (const auto& [guid, character] : m_characters)
		{
			report.characters.push_back({ guid, character.worker, character.stay });
		}
		report.kept = m_saves.GetLeft();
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

	PacketParseResult LoadNode::OnHubPacket(auth::IncomingPacket& packet)
	{
		if (const auto result = m_saves.HandleHubPacket(packet))
		{
			return *result;
		}

		switch (packet.GetId())
		{
		case auth::realm_world_packet::CreateShard: return OnCreateShard(packet);
		case auth::realm_world_packet::EndShard: return OnEndShard(packet);
		case auth::realm_world_packet::ResetInstance: return OnResetInstance(packet);

		// Expected and without meaning for a node that simulates nothing.
		case auth::realm_world_packet::TimeOfDay:
		case auth::realm_world_packet::SetSubsystemEnabled:
			return PacketParseResult::Pass;

		default:
			++m_ignoredOrders[packet.GetId()];
			return PacketParseResult::Pass;
		}
	}

	PacketParseResult LoadNode::OnWorkerPacket(const WorkerId worker, auth::IncomingPacket& packet)
	{
		switch (packet.GetId())
		{
		case auth::realm_world_packet::PlayerCharacterJoin: return OnCharacterJoin(worker, packet);
		case auth::realm_world_packet::PlayerCharacterLeave: return OnCharacterLeave(packet);
		case auth::realm_world_packet::PlayerGroupChanged: return OnGroupChanged(packet);
		case auth::realm_world_packet::SaveDone: return OnSaveDone(packet);
		case auth::realm_world_packet::TeleportAnswer: return OnTeleportAnswer(packet);
		case auth::realm_world_packet::KeptSavesDone: return m_saves.OnKeptSavesDone(worker, packet);

		// Expected and without meaning for a node that simulates nothing.
		case auth::realm_world_packet::ProxyPacket:
		case auth::realm_world_packet::PlayerPetData:
		case auth::realm_world_packet::SetGmFlags:
		case auth::realm_world_packet::PlayerGroupLootMethodChanged:
		case auth::realm_world_packet::PlayerGuildChanged:
			return PacketParseResult::Pass;

		default:
			++m_ignoredOrders[packet.GetId()];
			return PacketParseResult::Pass;
		}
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
		const uint64 save = SendSave(guid, it->second, auth::world_realm_packet::SaveInventoryItems, [&items](io::Writer& writer)
			{
				writer << io::write<uint16>(static_cast<uint16>(items.size()));
				for (const ItemData& item : items)
				{
					writer << item;
				}
			});
		m_pendingSaves[save] = { GetAsyncTimeMs(), it->second.worker };
	}

	void LoadNode::SendGroupUpdate(const uint64 guid)
	{
		const auto it = m_characters.find(guid);
		if (it == m_characters.end())
		{
			return;
		}

		const CharacterData& data = *it->second.data;
		m_links.SendTo(it->second.worker, [&data](auth::OutgoingPacket& packet)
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

		it->second.wantedMap = mapId;
		const uint32 number = ++it->second.mapQuestion;
		m_links.SendTo(it->second.worker, [&data, number, mapId](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::world_realm_packet::TeleportRequest);
				packet
					<< io::write<uint64>(data.characterId)
					<< io::write<uint32>(number)
					<< io::write<uint32>(mapId)
					<< io::write<float>(data.position.x)
					<< io::write<float>(data.position.y)
					<< io::write<float>(data.position.z)
					<< io::write<float>(data.facing.GetValueRadians())
					<< io::write<uint8>(0);
				packet.Finish();
			});
	}

	PacketParseResult LoadNode::OnTeleportAnswer(auth::IncomingPacket& packet)
	{
		uint64 guid = 0;
		uint32 number = 0;
		uint8 isGranted = 0;
		if (!(packet >> io::read<uint64>(guid) >> io::read<uint32>(number) >> io::read<uint8>(isGranted)))
		{
			return PacketParseResult::Disconnect;
		}

		const auto it = m_characters.find(guid);
		if (it == m_characters.end() || it->second.mapQuestion != number)
		{
			return PacketParseResult::Pass;
		}
		if (isGranted == 0)
		{
			WLOG("There is no place on map " << it->second.wantedMap << " for character " << log_hex_digit(guid));
			return PacketParseResult::Pass;
		}

		// What the client sees first of a transfer.
		std::vector<char> content;
		io::VectorSink sink(content);
		game::OutgoingPacket pending(sink);
		pending.Start(game::realm_client_packet::TransferPending);
		pending << io::write<uint32>(it->second.wantedMap);
		pending.Finish();
		m_links.SendTo(it->second.worker, [guid, &pending, &content](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::world_realm_packet::ProxyPacket);
				packet
					<< io::write<uint64>(guid)
					<< io::write<uint16>(pending.GetId())
					<< io::write<uint32>(pending.GetSize())
					<< io::write_dynamic_range<uint32>(content);
				packet.Finish();
			});

		RemoveCharacter(guid, auth::world_left_reason::Teleport);
		return PacketParseResult::Pass;
	}

	void LoadNode::SendInstancePacket(const uint8 opCode, const InstanceId& instanceId)
	{
		m_links.SendToHub([opCode, &instanceId](auth::OutgoingPacket& packet)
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

	PacketParseResult LoadNode::OnCharacterJoin(const WorkerId worker, auth::IncomingPacket& packet)
	{
		Character character;
		character.data = std::make_unique<CharacterData>();
		character.joined = GetAsyncTimeMs();
		character.worker = worker;
		if (!(packet >> *character.data) || !character.stay.Read(packet))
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
			m_links.SendTo(worker, [guid](auth::OutgoingPacket& outPacket)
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

		m_links.SendTo(worker, [guid, &instanceId](auth::OutgoingPacket& outPacket)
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

	PacketParseResult LoadNode::OnSaveDone(auth::IncomingPacket& packet)
	{
		uint64 guid = 0;
		uint64 save = 0;
		uint8 result = 0;
		if (!(packet >> io::read<uint64>(guid) >> io::read<uint64>(save) >> io::read<uint8>(result)))
		{
			return PacketParseResult::Disconnect;
		}

		m_saves.OnSaveDone(guid, save);
		const auto it = m_pendingSaves.find(save);
		if (it == m_pendingSaves.end())
		{
			if (result != 0)
			{
				saveFailed();
			}
			return PacketParseResult::Pass;
		}

		const GameTime duration = GetAsyncTimeMs() - it->second.sent;
		m_pendingSaves.erase(it);
		if (result == 0)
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
		const WorkerId worker = it->second.worker;
		m_characters.erase(it);

		if (isReported)
		{
			m_links.SendTo(worker, [guid, reason](auth::OutgoingPacket& packet)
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

	void LoadNode::RemoveWorker(const WorkerId worker, const uint64 link)
	{
		std::vector<uint64> lost;
		for (const auto& [guid, character] : m_characters)
		{
			if (character.worker == worker)
			{
				lost.push_back(guid);
			}
		}
		WLOG("Node " << m_name << " lost worker " << worker << " and " << lost.size() << " characters");
		for (const uint64 guid : lost)
		{
			RemoveCharacter(guid, auth::world_left_reason::Disconnect, false);
		}

		// Whether they are written now shows in the number of unwritten saves, not in their time.
		std::erase_if(m_pendingSaves, [worker](const auto& pending) { return pending.second.worker == worker; });
		m_saves.OnWorkerLost(worker, link);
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
		SendSave(data.characterId, character, auth::world_realm_packet::CharacterData, [&data, &object, timePlayed](io::Writer& writer)
			{
				writer << io::write<uint32>(data.mapId) << data.instanceId << io::write<uint32>(timePlayed) << *object;
			});
	}

	uint64 LoadNode::SendSave(const uint64 guid, const Character& character, const uint8 opCode, const std::function<void(io::Writer&)>& write)
	{
		std::vector<char> content;
		io::VectorSink sink(content);
		io::Writer writer(sink);
		write(writer);

		return m_saves.Save(guid, character.worker, character.stay, opCode, 0, std::move(content));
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
		object->Set<uint32>(object_fields::ExtraBagSlotCount, data.extraBagSlotCount);
		object->Set<uint32>(object_fields::RealmBagSlotCount, data.realmBagSlotCount);
		object->Set<uint32>(object_fields::LootToRealmBags, data.lootToRealmBags ? 1 : 0);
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
