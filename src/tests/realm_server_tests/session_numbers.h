// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <deque>
#include <functional>
#include <optional>
#include <set>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace mmo
{
	/// Stands for the columns with the session numbers of the characters and the nodes they are on.
	struct SessionNumbers
	{
		using Raised = std::function<void(std::optional<uint64> session)>;

		std::unordered_map<uint64, uint64> numbers;

		/// By character: the number somebody got it with last.
		std::unordered_map<uint64, uint64> played;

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
		std::deque<std::tuple<uint64, uint64, Raised>> waiting;

		[[nodiscard]] std::function<void(uint64, uint64, Raised)> GetRaise()
		{
			return [this](const uint64 character, const uint64 session, Raised raised)
			{
				waiting.emplace_back(character, session, std::move(raised));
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

		/// Whether the questions for nodes wait until AnswerNodes.
		bool areNodesHeld = false;
		std::deque<std::pair<uint64, Raised>> waitingForNodes;

		[[nodiscard]] std::function<void(uint64, Raised)> GetFindNode()
		{
			return [this](const uint64 character, Raised found)
			{
				++nodeQuestions;
				waitingForNodes.emplace_back(character, std::move(found));
				if (!areNodesHeld)
				{
					AnswerNodes();
				}
			};
		}

		void AnswerNodes()
		{
			while (!waitingForNodes.empty())
			{
				const auto [character, found] = std::move(waitingForNodes.front());
				waitingForNodes.pop_front();
				found(isBroken ? std::nullopt : std::optional(nodes[character]));
			}
		}

		uint64 Raise(const uint64 character, const uint64 session)
		{
			if (missing.contains(character) || (session != 0 && session != played[character]))
			{
				return 0;
			}
			const uint64 number = ++numbers[character];
			if (session == 0)
			{
				played[character] = number;
			}
			return number;
		}

		void Work()
		{
			while (!waiting.empty())
			{
				const auto [character, session, raised] = std::move(waiting.front());
				waiting.pop_front();
				raised(isBroken ? std::nullopt : std::optional(Raise(character, session)));
			}
		}
	};
}
