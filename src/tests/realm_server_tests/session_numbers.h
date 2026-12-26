// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <deque>
#include <functional>
#include <optional>
#include <set>
#include <unordered_map>
#include <utility>

namespace mmo
{
	/// Stands for the columns with the session numbers of the characters and the nodes they are on.
	struct SessionNumbers
	{
		using Raised = std::function<void(std::optional<uint64> session)>;

		std::unordered_map<uint64, uint64> numbers;

		/// By character: the node it was sent to.
		std::unordered_map<uint64, uint64> nodes;

		/// How often somebody asked for a node.
		int32 nodeQuestions = 0;

		/// Whether the database cannot be reached.
		bool isBroken = false;

		/// Characters that do not exist.
		std::set<uint64> missing;

		/// Whether requests wait until Work.
		bool isHeld = false;
		std::deque<std::pair<uint64, Raised>> waiting;

		[[nodiscard]] std::function<void(uint64, Raised)> GetRaise()
		{
			return [this](const uint64 character, Raised raised)
			{
				waiting.emplace_back(character, std::move(raised));
				if (!isHeld)
				{
					Work();
				}
			};
		}

		[[nodiscard]] std::function<void(uint64, uint64, uint64)> GetStoreNode()
		{
			return [this](const uint64 character, const uint64 session, const uint64 node)
			{
				if (session == numbers[character])
				{
					nodes[character] = node;
				}
			};
		}

		[[nodiscard]] std::function<void(uint64, Raised)> GetFindNode()
		{
			return [this](const uint64 character, const Raised& found)
			{
				++nodeQuestions;
				found(isBroken ? std::nullopt : std::optional(nodes[character]));
			};
		}

		void Work()
		{
			while (!waiting.empty())
			{
				const auto [character, raised] = std::move(waiting.front());
				waiting.pop_front();
				raised(isBroken ? std::nullopt : std::optional(missing.contains(character) ? 0 : ++numbers[character]));
			}
		}
	};
}
