// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "character_stay.h"
#include "worker_id.h"

#include "auth_protocol/auth_protocol.h"
#include "game/game.h"
#include "game_protocol/node_ticket.h"

#include <functional>
#include <utility>
#include <vector>

namespace mmo
{
	/// From a world node to a hub that has taken it over: everything the hub has to know to go on where the last one has ended.
	struct NodeReport
	{
		/// How many characters, and how many stays, are in one packet at most.
		static constexpr size_t MaxEntries = 1000;

		/// A link to a worker.
		struct Link
		{
			WorkerId worker = 0;
			uint64 link = 0;
			game::NodeKey secret{};

			bool operator==(const Link& other) const = default;
		};

		struct Instance
		{
			InstanceId id;
			uint32 map = 0;

			bool operator==(const Instance& other) const = default;
		};

		/// A character on the node, or one that has left it and whose worker has not confirmed everything yet.
		struct Character
		{
			uint64 character = 0;
			WorkerId worker = 0;
			CharacterStay stay;

			bool operator==(const Character& other) const = default;
		};

		std::vector<Link> links;
		std::vector<Instance> instances;
		std::vector<Character> characters;

		/// Stays whose saves were not confirmed before the link to their worker was given up.
		std::vector<std::pair<uint64, CharacterStay>> kept;

		/// Whether this is the end of the report.
		bool isLast = false;

	public:
		/// Splits the report into parts that fit into a packet. The last one, and only that one, says so.
		[[nodiscard]] std::vector<NodeReport> Split() const;

		/// Adds the next part.
		void Append(NodeReport part);

		void Write(io::Writer& writer) const;
		[[nodiscard]] bool Read(io::Reader& reader);
	};
}
