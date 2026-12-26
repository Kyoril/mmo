// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "services/directory/directory_messages.h"
#include "after_writes.h"
#include "base/constants.h"
#include "messaging/message_bus.h"
#include "node_id.h"
#include "realm_link/character_stay.h"

#include <map>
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
		/// Stores to which node a character was sent, before anything that is given to AfterWrites later. 0 when it has left in order.
		/// If the hub and this worker are lost, the next hub knows from it for which node to wait.
		using StoreNode = std::function<void(uint64 character, uint64 session, NodeId node)>;

		explicit CharacterClaims(MessageBus& bus, AfterWrites afterWrites, StoreNode storeNode);

	public:
		/// Tells a hub that has taken this worker over which characters it has.
		void Report() const;

		/// Asks for a character, to play it or to change it while it is offline.
		/// @param completed Called once, never during the call.
		void Claim(uint64 character, Completed completed);

		/// The session is over, or the change is done.
		void EndUse(uint64 character, uint64 claim);

		/// A world node is about to get the character, instead of any other.
		/// @returns This stay, later than those on the nodes before.
		CharacterStay SetNode(uint64 character, NodeId node);

		/// A world node has saved and removed the character, or did not take it.
		/// @returns false if the node was not the one that had it, which is no news then.
		bool RemoveNode(uint64 character, NodeId node);

		/// The link to a world node is lost. Characters that were there are given back with a hint: the node may keep saves that did
		/// not arrive here, and they are written before somebody else gets the character.
		void OnNodeLost(NodeId node, uint64 link);

		/// Gets the world node that has the character or was asked to take it.
		[[nodiscard]] std::optional<NodeId> GetNode(uint64 character) const;

		/// Gets the session number of a character this worker has. Everything that is written for it carries this number.
		[[nodiscard]] std::optional<uint64> GetSession(uint64 character) const;

		/// Whether nobody uses a character or asks for one any more, and everything about them is written.
		[[nodiscard]] bool IsEmpty() const { return m_held.empty() && m_asked == 0 && m_writing.empty(); }

	private:
		struct Held
		{
			uint64 claim = 0;
			uint64 session = 0;
			bool isUsed = true;
			std::optional<NodeId> node;

			/// How often the character was sent to a node.
			uint32 stays = 0;

			/// The node that may keep saves of it, 0 if there is none, and the link it was lost with.
			NodeId keeper = 0;
			uint64 link = 0;
		};

		using HeldCharacters = std::unordered_map<uint64, Held>;

	private:
		/// Gives a character back if nobody needs it.
		/// @returns The one after it if it was given back.
		HeldCharacters::iterator GiveBackUnneeded(HeldCharacters::iterator held);

		void Release(uint64 character, uint64 claim, NodeId keeper = 0, uint64 link = 0);

	private:
		MessageBus& m_bus;
		AfterWrites m_afterWrites;
		StoreNode m_storeNode;
		uint64 m_nextClaim = 1;
		HeldCharacters m_held;

		/// How many characters were asked for without an answer yet.
		size_t m_asked = 0;

		/// Characters that are no longer needed but not written yet, by claim.
		std::map<uint64, ClaimsReturned::Entry> m_writing;
	};
}
