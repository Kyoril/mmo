// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "services/placement/shard_service.h"

namespace mmo
{
	class World;
	class WorldManager;

	/// Connects the shard service with the world nodes: passes its orders on, and tells it what the
	/// nodes report.
	class WorldShardLink final : public IShardNodeLink, public NonCopyable
	{
	public:
		explicit WorldShardLink(WorldManager& worldManager);

		/// Lets the service know everything a new world node reports from now on.
		/// @param world The world node.
		/// @param service The shard service. Must outlive the connection of the node.
		void Connect(World& world, ShardService& service) const;

	public:
		/// @copydoc IShardNodeLink::RequestShard
		void RequestShard(NodeId node, InstanceId id, MapId mapId) override;

		/// @copydoc IShardNodeLink::CloseShard
		void CloseShard(NodeId node, InstanceId id) override;

		/// @copydoc IShardNodeLink::EndShard
		void EndShard(NodeId node, InstanceId id) override;

		/// @copydoc IShardNodeLink::ResumeShard
		void ResumeShard(NodeId node, InstanceId id) override;

		/// @copydoc IShardNodeLink::ForceCloseShard
		void ForceCloseShard(NodeId node, InstanceId id) override;

	private:
		WorldManager& m_worldManager;
	};
}
