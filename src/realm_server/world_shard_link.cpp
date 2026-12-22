// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "world_shard_link.h"

#include "player.h"
#include "player_manager.h"
#include "world.h"
#include "world_manager.h"

namespace mmo
{
	WorldShardLink::WorldShardLink(WorldManager& worldManager, PlayerManager& playerManager)
		: m_worldManager(worldManager)
		, m_playerManager(playerManager)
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

	void WorldShardLink::RequestMove(const NodeId node, const uint64 characterGuid, const InstanceId target, const NodeId targetNode, const MoveUrgency urgency)
	{
		const auto world = m_worldManager.GetWorldById(node);
		if (!world)
		{
			return;
		}

		const auto targetWorld = m_worldManager.GetWorldById(targetNode);
		const bool isForced = urgency != MoveUrgency::WhenFree;
		const bool isSeamless = urgency != MoveUrgency::ForcedLoadingScreen && targetWorld && world->IsDirect() && targetWorld->IsDirect() &&
			m_playerManager.GetSubsystemTable().IsAvailable(game::subsystem::SeamlessShards, nullptr);
		if (isSeamless)
		{
			world->RequestShardMove(characterGuid, target, isForced ? auth::shard_move_mode::Forced : auth::shard_move_mode::Seamless);
		}
		else
		{
			world->RequestShardMove(characterGuid, target, isForced ? auth::shard_move_mode::ForcedLoadingScreen : auth::shard_move_mode::LoadingScreen);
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

	void WorldShardLink::CancelMove(const NodeId node, const uint64 characterGuid)
	{
		if (const auto world = m_worldManager.GetWorldById(node))
		{
			world->CancelShardMove(characterGuid);
		}
		if (Player* player = m_playerManager.GetPlayerByCharacterGuid(characterGuid))
		{
			player->CancelShardChange();
		}
	}
}
