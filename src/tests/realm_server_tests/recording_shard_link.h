// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "realm_server/services/placement/shard_service.h"

#include <vector>

namespace mmo
{
	/// Writes down what the shard service orders from the world nodes.
	struct RecordingShardLink final : IShardNodeLink
	{
		struct Order
		{
			NodeId node;
			InstanceId id;
			MapId mapId;
		};

		struct Move
		{
			NodeId node;
			uint64 guid;
			InstanceId target;
			NodeId targetNode;
			MoveUrgency urgency;
		};

		std::vector<Order> requested;
		std::vector<InstanceId> closed;
		std::vector<Move> moves;
		std::vector<uint64> cancelled;
		std::vector<InstanceId> ended;
		std::vector<InstanceId> resumed;
		std::vector<InstanceId> forceClosed;

		void RequestShard(const NodeId node, const InstanceId id, const MapId mapId) override { requested.push_back({ node, id, mapId }); }
		void CloseShard(NodeId, const InstanceId id) override { closed.push_back(id); }
		void RequestMove(const NodeId node, const uint64 guid, const InstanceId target, const NodeId targetNode, const MoveUrgency urgency) override { moves.push_back({ node, guid, target, targetNode, urgency }); }
		void EndShard(NodeId, const InstanceId id) override { ended.push_back(id); }
		void ResumeShard(NodeId, const InstanceId id) override { resumed.push_back(id); }
		void ForceCloseShard(NodeId, const InstanceId id) override { forceClosed.push_back(id); }
		void CancelMove(NodeId, const uint64 guid) override { cancelled.push_back(guid); }
	};
}
