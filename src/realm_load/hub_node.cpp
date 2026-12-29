// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "hub_node.h"

#include "realm_link/node_report.h"

#include <utility>

namespace mmo
{
	HubNode::HubNode(asio::io_service& io, std::function<GameTime()> now, std::vector<uint32> maps, const uint32 capacity)
		: m_maps(std::move(maps))
		, m_capacity(capacity)
		, m_client(io, std::move(now), LinkKind::Node, {}, LinkClient::ReconnectInterval, [this](auth::IncomingPacket& packet) { return OnReceived(packet); })
	{
		m_client.ready.connect([this](const uint64 number)
		{
			AnnounceMaps();
			ready(number);
		});
		m_client.adopted.connect([this](uint64) { ReportToHub(); });
		m_client.replaced.connect([this]() { lost(); });
	}

	void HubNode::AnnounceMaps() const
	{
		m_client.GetSession()->SendPacket([this](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::world_realm_packet::PropagateMapList);
			packet << io::write_dynamic_range<uint16>(m_maps) << io::write<uint32>(m_capacity);
			packet.Finish();
		});
	}

	void HubNode::ReportToHub()
	{
		AnnounceMaps();

		NodeReport report;
		for (auto& [id, instance] : m_instances)
		{
			instance.isEnding = false;
			report.instances.push_back({ id, instance.map });
		}
		for (const NodeReport& part : report.Split())
		{
			m_client.GetSession()->SendPacket([&part](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::world_realm_packet::NodeReport);
				part.Write(packet);
				packet.Finish();
			});
		}
	}

	PacketParseResult HubNode::OnReceived(auth::IncomingPacket& packet)
	{
		switch (packet.GetId())
		{
		case auth::realm_world_packet::CreateShard: return OnCreateShard(packet);
		case auth::realm_world_packet::EndShard: return OnEndShard(packet);
		case auth::realm_world_packet::ResetInstance: return OnResetInstance(packet);

		// Time of day, switches and the list of workers mean nothing here.
		default: return PacketParseResult::Pass;
		}
	}

	PacketParseResult HubNode::OnCreateShard(auth::IncomingPacket& packet)
	{
		InstanceId id;
		uint32 map = 0;
		if (!(packet >> id >> io::read<uint32>(map)))
		{
			return PacketParseResult::Disconnect;
		}

		m_instances[id].map = map;
		SendInstancePacket(auth::world_realm_packet::InstanceCreated, id);
		return PacketParseResult::Pass;
	}

	PacketParseResult HubNode::OnEndShard(auth::IncomingPacket& packet)
	{
		InstanceId id;
		uint8 hasEnded = 0;
		if (!(packet >> id >> io::read<uint8>(hasEnded)))
		{
			return PacketParseResult::Disconnect;
		}

		if (const auto it = m_instances.find(id); it != m_instances.end())
		{
			it->second.isEnding = hasEnded != 0;
			DestroyIfUnused(id);
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult HubNode::OnResetInstance(auth::IncomingPacket& packet)
	{
		InstanceId id;
		uint8 isForced = 0;
		if (!(packet >> id >> io::read<uint8>(isForced)))
		{
			return PacketParseResult::Disconnect;
		}

		if (const auto it = m_instances.find(id); it != m_instances.end() && it->second.players == 0)
		{
			it->second.isEnding = true;
			DestroyIfUnused(id);
		}
		return PacketParseResult::Pass;
	}

	void HubNode::Enter(const InstanceId& instance)
	{
		if (const auto it = m_instances.find(instance); it != m_instances.end())
		{
			++it->second.players;
		}
	}

	void HubNode::Leave(const InstanceId& instance)
	{
		if (const auto it = m_instances.find(instance); it != m_instances.end() && it->second.players > 0)
		{
			--it->second.players;
			DestroyIfUnused(instance);
		}
	}

	void HubNode::DestroyIfUnused(const InstanceId& instance)
	{
		const auto it = m_instances.find(instance);
		if (it != m_instances.end() && it->second.isEnding && it->second.players == 0)
		{
			// Whoever calls may pass the key of the entry.
			const InstanceId id = instance;
			m_instances.erase(it);
			SendInstancePacket(auth::world_realm_packet::InstanceDestroyed, id);
		}
	}

	void HubNode::SendInstancePacket(const uint8 opCode, const InstanceId& instance) const
	{
		if (LinkSession* const session = m_client.GetSession())
		{
			session->SendPacket([opCode, &instance](auth::OutgoingPacket& packet)
			{
				packet.Start(opCode);
				packet << instance;
				packet.Finish();
			});
		}
	}
}
