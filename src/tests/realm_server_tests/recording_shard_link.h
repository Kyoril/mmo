// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "realm_server/services/placement/shard_service.h"

#include <algorithm>
#include <vector>

namespace mmo
{
	/// Writes down what the shard service orders from the world nodes and from sessions.
	struct RecordingShardLink final : IShardNodeLink, ICharacterMover
	{
		struct Order
		{
			NodeId node;
			InstanceId id;
			MapId mapId;
		};

		struct Move
		{
			uint64 guid;
			uint64 number;
			InstanceId target;
			NodeId targetNode;
			MoveKind kind;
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
		void RequestMove(const uint64 guid, const uint64 number, const InstanceId& target, const NodeId targetNode, const MoveKind kind) override { moves.push_back({ guid, number, target, targetNode, kind }); }
		void EndShard(NodeId, const InstanceId id) override { ended.push_back(id); }
		void ResumeShard(NodeId, const InstanceId id) override { resumed.push_back(id); }
		void ForceCloseShard(NodeId, const InstanceId id) override { forceClosed.push_back(id); }
		void CancelMove(const uint64 guid, uint64) override { cancelled.push_back(guid); }

		/// Gets the number of the latest attempt to move a character, 0 if there was none.
		[[nodiscard]] uint64 GetAttempt(const uint64 guid) const
		{
			const auto move = std::find_if(moves.rbegin(), moves.rend(), [guid](const Move& entry) { return entry.guid == guid; });
			return move != moves.rend() ? move->number : 0;
		}
	};
}
