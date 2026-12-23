// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game_protocol/node_ticket.h"

#include <functional>
#include <map>
#include <optional>
#include <vector>

namespace mmo
{
	/// A one-time ticket the realm issued for a character's own connection to this node.
	struct NodeTicket
	{
		uint64 id { 0 };
		game::NodeKey key {};

		/// GM level of the account.
		uint8 gmLevel { 0 };
	};

	/// Characters the realm handed to this node whose clients have not connected yet. The node owns
	/// them, but they are not in the world.
	class PreparedCharacters final
	{
	public:
		/// How long a ticket is valid. A client loads the world while its ticket waits, and the first
		/// start on a slow disk blocks it for well over ten seconds. A client that is gone does not
		/// hold the character that long: the realm takes it back when its own connection ends.
		static constexpr GameTime TicketLifetimeMs = 60000;

		using Action = std::function<void()>;

	public:
		/// Adds a character. One that is already prepared is replaced.
		/// @param spawn Brings the character into the world, called by Redeem.
		void Add(uint64 characterGuid, const NodeTicket& ticket, Action spawn, GameTime now);

		/// Keeps an action until the character is in the world.
		/// @returns false if the character is not prepared.
		bool Defer(uint64 characterGuid, Action action);

		/// Finds the character a valid ticket is for, without using the ticket up.
		[[nodiscard]] std::optional<uint64> FindByTicket(uint64 ticketId, GameTime now) const;

		/// Gets a prepared character's ticket, nullptr if it is not prepared.
		[[nodiscard]] const NodeTicket* GetTicket(uint64 characterGuid) const;

		/// Uses the ticket up: spawns the character, then runs the deferred actions in order.
		/// @returns false if the character is not prepared.
		bool Redeem(uint64 characterGuid);

		/// Forgets a character together with its deferred actions.
		/// @returns false if the character is not prepared.
		bool Remove(uint64 characterGuid);

		[[nodiscard]] bool Contains(const uint64 characterGuid) const { return m_characters.contains(characterGuid); }

		/// Characters whose ticket has expired. They stay prepared until removed.
		[[nodiscard]] std::vector<uint64> GetExpired(GameTime now) const;

		/// Every prepared character.
		[[nodiscard]] std::vector<uint64> GetCharacterGuids() const;

	private:
		struct Entry
		{
			NodeTicket ticket;
			Action spawn;
			std::vector<Action> deferred;
			GameTime expiresAt { 0 };
		};

		std::map<uint64, Entry> m_characters;
	};
}
