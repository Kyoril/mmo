// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "world_shard_link.h"

#include "sessions/world.h"
#include "sessions/world_manager.h"

namespace mmo
{
	WorldShardLink::WorldShardLink(WorldManager& worldManager)
		: m_worldManager(worldManager)
	{
	}

	void WorldShardLink::Connect(World& world, ShardService& service) const
	{
		world.hostingChanged.connect([&service](World& node)
		{
			service.OnNodeChanged(node.GetNodeId(), node.GetHostedMaps(), node.GetPlayerCapacity());
			service.OnInstanceCountChanged(node.GetNodeId(), node.GetInstanceCount());
		});
		world.instanceCreated.connect([&service](World& node, const InstanceId id)
		{
			service.OnInstanceCountChanged(node.GetNodeId(), node.GetInstanceCount());
			service.OnShardOpened(id);
		});
		world.instanceDestroyed.connect([&service](World& node, const InstanceId id)
		{
			service.OnInstanceCountChanged(node.GetNodeId(), node.GetInstanceCount());
			service.OnShardClosed(id);
		});
		world.shardCreateFailed.connect([&service](World&, const InstanceId id)
		{
			service.OnShardFailed(id);
		});
		world.destroyed.connect([&service](World& node)
		{
			service.OnNodeLost(node.GetNodeId());
		});
	}

	void WorldShardLink::RequestShard(const NodeId node, const InstanceId id, const MapId mapId)
	{
		// A node that is gone is reported to the service by its destroyed signal.
		if (const auto world = m_worldManager.GetWorldById(node))
		{
			world->RequestShard(id, mapId);
		}
	}

	void WorldShardLink::CloseShard(const NodeId node, const InstanceId id)
	{
		if (const auto world = m_worldManager.GetWorldById(node))
		{
			world->RequestInstanceReset(id);
		}
	}

	void WorldShardLink::EndShard(const NodeId node, const InstanceId id)
	{
		if (const auto world = m_worldManager.GetWorldById(node))
		{
			world->EndShard(id, true);
		}
	}

	void WorldShardLink::ResumeShard(const NodeId node, const InstanceId id)
	{
		if (const auto world = m_worldManager.GetWorldById(node))
		{
			world->EndShard(id, false);
		}
	}

	void WorldShardLink::ForceCloseShard(const NodeId node, const InstanceId id)
	{
		if (const auto world = m_worldManager.GetWorldById(node))
		{
			world->RequestInstanceReset(id, true);
		}
	}
}
