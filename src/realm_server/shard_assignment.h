// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "node_id.h"

#include "base/clock.h"
#include "base/typedefs.h"
#include "game/game.h"

#include <map>
#include <optional>
#include <variant>
#include <vector>

namespace mmo
{
	/// Limits of the shards of one persistent map.
	struct ShardLimits
	{
		/// Shards a map may have at the same time. With 1, no limit below applies.
		uint32 maxShardsPerMap = 1;

		/// Players at which a shard stops attracting new ones and another shard opens.
		uint32 softLimit = 150;

		/// Players at which a shard takes only characters that have nowhere else to go.
		uint32 hardLimit = 200;

		/// How long an additional shard stays empty before it closes.
		GameTime emptyShardTimeout = constants::OneMinute * 10;
	};

	/// Life of a shard.
	enum class ShardState : uint8
	{
		/// Ordered from a node, which has not confirmed it yet. Players already get places in it.
		Creating,

		Open,

		/// Closes as soon as it is empty and attracts nobody new.
		Draining
	};

	/// Gets the name of a shard state for logs and the REST API.
	[[nodiscard]] const char* GetShardStateName(ShardState state);

	/// One shard of the requested map, as the requesting player sees it.
	struct ShardView
	{
		InstanceId id;
		ShardState state = ShardState::Open;

		/// Places taken, reservations included, the requesting player excluded.
		uint32 players = 0;

		/// Whether the world node of the shard reached its capacity.
		bool nodeFull = false;

		uint32 friends = 0;
		uint32 guildMates = 0;
		uint32 sameLanguage = 0;
	};

	/// One world node of the pool.
	struct NodeView
	{
		NodeId id = 0;
		uint32 players = 0;
		uint32 capacity = 0;
		uint32 instances = 0;
		bool hostsMap = false;
		bool hasShardOfMap = false;
	};

	/// Everything the decision for one player depends on.
	struct AssignmentInput
	{
		std::vector<ShardView> shards;
		std::vector<NodeView> nodes;

		/// The shard of the player's group on this map, nil if there is none.
		InstanceId groupShard;

		/// The shard the player was in last on this map, nil if there is none.
		InstanceId lastShard;

		ShardLimits limits;
	};

	/// Why a player got the place, for the log.
	enum class AssignmentRule : uint8
	{
		Single,
		Group,
		Return,
		Score,
		NewShard,
		Overflow
	};

	/// Enter an existing shard.
	struct JoinShard
	{
		InstanceId id;
		AssignmentRule rule;
	};

	/// Open a new shard on a node and enter it.
	struct OpenShard
	{
		NodeId node;
		AssignmentRule rule;
	};

	/// No connected world node hosts the map.
	struct NoNode {};

	/// Every place is taken.
	struct WorldFull {};

	/// Result for a character that is in the game: it always gets a place if any node has the map.
	typedef std::variant<JoinShard, OpenShard, NoNode> InGamePlan;

	/// Result for a login, which may have to wait.
	typedef std::variant<JoinShard, OpenShard, NoNode, WorldFull> LoginPlan;

	/// Plans the place of a character that is already in the game.
	[[nodiscard]] InGamePlan PlanInGame(const AssignmentInput& input);

	/// Plans the place of a character that logs in.
	[[nodiscard]] LoginPlan PlanLogin(const AssignmentInput& input);

	/// Chooses the world node for a new shard or dungeon instance: the least loaded one, and among
	/// similarly loaded ones the one without a shard of the map, then the one with fewer instances.
	/// @param nodes The pool.
	/// @param minFreePlaces Skips nodes with fewer free places. 0 ignores the capacity.
	[[nodiscard]] std::optional<NodeId> ChooseNode(const std::vector<NodeView>& nodes, uint32 minFreePlaces);

	/// Finds the shard a group belongs to on one map.
	/// @param leader The group leader.
	/// @param memberShards The shard of every member who is on the map.
	/// @returns The leader's shard, else the one with most members (on a tie the smallest id), or nil.
	[[nodiscard]] InstanceId FindGroupShard(uint64 leader, const std::map<uint64, InstanceId>& memberShards);

	/// Gets the name of a rule for the log.
	[[nodiscard]] const char* GetAssignmentRuleName(AssignmentRule rule);
}
