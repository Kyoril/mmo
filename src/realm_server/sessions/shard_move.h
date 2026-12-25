// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "services/placement/placement_messages.h"

#include <optional>

namespace mmo
{
	/// The order of placement to go to another shard that a session follows. There is one at a time, and news of an
	/// older one mean nothing.
	class ShardMove final
	{
	public:
		/// A new order replaces the one before.
		void Order(const MoveCharacter& order) { m_order = order; }

		/// The character goes nowhere any more, or is there.
		void Reset() { m_order.reset(); }

		/// The order is over.
		/// @param number Number of the order that is meant.
		/// @returns False if that is not the current one. Nothing changes then.
		bool End(const uint64 number)
		{
			if (!m_order || m_order->move != number)
			{
				return false;
			}
			m_order.reset();
			return true;
		}

		/// Gets the current order, or nothing.
		[[nodiscard]] const std::optional<MoveCharacter>& Get() const { return m_order; }

		/// Whether the character is to go to this shard.
		[[nodiscard]] bool IsTo(const InstanceId& shard) const { return m_order && m_order->target == shard; }

		/// Whether the game master who plays the character ordered it.
		[[nodiscard]] bool IsOrdered() const { return m_order && m_order->kind == MoveKind::Now; }

		/// Placement has refused a place on a map. Whether the character was about to carry out the current order with that: a loading
		/// screen on its own map. Placement has to hear that the order has failed, or it waits for the character forever.
		/// @param asked The map a place was asked for.
		/// @param current The map the character is on.
		[[nodiscard]] bool IsRefused(const uint32 asked, const uint32 current) const
		{
			return m_order && !IsOrdered() && m_changing != m_order->move && asked == current;
		}

		/// A change without a loading screen begins, to carry out the current order.
		void BeginChange() { m_changing = m_order ? m_order->move : 0; }

		/// Gets the number of the order the last change belongs to, which may be over or replaced by now.
		[[nodiscard]] uint64 GetChanging() const { return m_changing; }

		/// Whether the last change belongs to the current order, and a game master ordered it.
		[[nodiscard]] bool IsChangeOrdered() const { return IsOrdered() && m_order->move == m_changing; }

	private:
		std::optional<MoveCharacter> m_order;
		uint64 m_changing = 0;
	};
}
