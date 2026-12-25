// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "after_writes.h"
#include "base/constants.h"
#include "messaging/message_bus.h"
#include "node_id.h"

#include <functional>
#include <optional>
#include <unordered_map>

namespace mmo
{
	/// The characters the directory gave to this worker, and which world node simulates them. A character is given back when
	/// neither a session (or somebody who changes it) nor a world node needs it any more, and what they saved is written: a node
	/// saves a character while removing it, and until then nobody else may load it.
	class CharacterClaims final : public NonCopyable
	{
	public:
		/// How long to wait for a character that somebody else still has. If its world node hangs, a player is told so
		/// instead of waiting forever.
		static constexpr GameTime WaitLimit = constants::OneSecond * 15;

		/// @param claim Number of the claim, never used again by this worker, or nothing if the character did not become free
		///        in time. With a number, EndUse has to follow.
		using Completed = std::function<void(std::optional<uint64> claim)>;

	public:
		explicit CharacterClaims(MessageBus& bus, AfterWrites afterWrites);

	public:
		/// Asks for a character, to play it or to change it while it is offline.
		/// @param completed Called once, never during the call.
		void Claim(uint64 character, Completed completed);

		/// The session is over, or the change is done.
		void EndUse(uint64 character, uint64 claim);

		/// A world node is about to get the character, instead of any other.
		/// @returns The number of this stay, higher than those of the nodes before.
		uint32 SetNode(uint64 character, NodeId node);

		/// A world node has saved and removed the character, or did not take it.
		/// @returns false if the node was not the one that had it, which is no news then.
		bool RemoveNode(uint64 character, NodeId node);

		/// A world node is lost.
		void RemoveNode(NodeId node);

		/// Gets the world node that has the character or was asked to take it.
		[[nodiscard]] std::optional<NodeId> GetNode(uint64 character) const;

		/// Gets the session number of a character this worker has. Everything that is written for it carries this number.
		[[nodiscard]] std::optional<uint64> GetSession(uint64 character) const;

		/// Whether nobody uses a character or asks for one any more, and everything about them is written.
		[[nodiscard]] bool IsEmpty() const { return m_held.empty() && m_asked == 0 && m_writing == 0; }

	private:
		struct Held
		{
			uint64 claim = 0;
			uint64 session = 0;
			bool isUsed = true;
			std::optional<NodeId> node;

			/// How often the character was sent to a node.
			uint32 stays = 0;
		};

		using HeldCharacters = std::unordered_map<uint64, Held>;

	private:
		/// Gives a character back if nobody needs it.
		/// @returns The one after it if it was given back.
		HeldCharacters::iterator GiveBackUnneeded(HeldCharacters::iterator held);

		void Release(uint64 character, uint64 claim);

	private:
		MessageBus& m_bus;
		AfterWrites m_afterWrites;
		uint64 m_nextClaim = 1;
		HeldCharacters m_held;

		/// How many characters were asked for without an answer yet.
		size_t m_asked = 0;

		/// How many characters are no longer needed but not written yet.
		size_t m_writing = 0;
	};
}
