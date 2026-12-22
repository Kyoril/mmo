// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "base/typedefs.h"

#include <map>
#include <vector>

namespace mmo
{
	/// Remembers what a world node was told about a character while it is giving that character away
	/// (see auth::IsCharacterOrder). Whatever reaches the node too late goes to the next one.
	class CharacterOrderJournal final : public NonCopyable
	{
	public:
		struct Order
		{
			uint16 opCode { 0 };
			std::vector<char> payload;
		};

	public:
		/// The node is asked to give the character away. Starts anew if it was asked before.
		void Begin(uint64 characterGuid);

		/// The node is told something about a character. Ignored unless it is giving it away.
		void Record(uint64 characterGuid, uint16 opCode, std::vector<char> payload);

		/// The character is gone from the node.
		/// @param seen How many orders the node carried out since Begin.
		/// @returns The others, in their order.
		[[nodiscard]] std::vector<Order> Take(uint64 characterGuid, uint32 seen);

		/// The character stays, or nobody plays it any more.
		void End(uint64 characterGuid);

	private:
		std::map<uint64, std::vector<Order>> m_orders;
	};
}
