// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "shard_assignment.h"

#include <map>
#include <vector>

namespace mmo
{
	/// Players of a closing shard who have to end up in the same place: a group, or one player.
	struct ClosingParty
	{
		std::vector<uint64> members;

		/// The shard the rest of the group is in already, or nil.
		InstanceId preferred;

		/// The possible targets as the party sees them. Only the social counts and the language matter.
		std::vector<ShardView> views;
	};

	/// A shard that can take players of a closing one.
	struct ClosingTarget
	{
		InstanceId id;
		NodeId node = 0;

		/// Places taken, reservations included.
		uint32 players = 0;
	};

	/// Everything the plan for a closing depends on besides the players.
	struct ClosingInput
	{
		std::vector<ClosingTarget> targets;

		/// How many more players a node carries. A node that is missing here has no limit.
		std::map<NodeId, uint32> nodeRoom;

		/// Players a target may have afterwards.
		uint32 limit = 0;
	};

	/// Where the players of a closing shard go.
	struct ClosingPlan
	{
		std::map<uint64, InstanceId> targets;

		/// Players without a target. The shard can only close if there are none.
		uint32 missingPlaces = 0;
	};

	/// Finds a place for everybody in a closing shard without filling any target above the limit.
	/// Parties stay together. Those with a preferred target choose first, then the biggest ones.
	[[nodiscard]] ClosingPlan PlanClosing(const ClosingInput& input, const std::vector<ClosingParty>& leaving);
}
