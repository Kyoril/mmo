// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "kept_characters.h"

#include "base/non_copyable.h"
#include "base/signal.h"
#include "messaging/endpoint.h"
#include "realm_link/kept_saves.h"

#include <deque>
#include <functional>
#include <optional>
#include <map>
#include <set>
#include <unordered_map>

namespace mmo
{
	/// Gives every character to one user at a time: a session that plays it, or somebody who changes it while it is
	/// offline. A world node saves a character while removing it, and whoever loaded it before that would see old data.
	///
	/// If a worker is lost, or its link to a node, the node keeps the saves that were not confirmed. They are written, by any
	/// worker, before the character is given to somebody else.
	class CharacterRegistry final : public NonCopyable
	{
	public:
		/// @param session The session number of the character from now on. Nothing if the claim was released while it waited, or
		///        if the number could not be stored.
		using Answer = std::function<void(std::optional<uint64> session)>;

		/// Raises the session number of a character in the database.
		/// @param played 0 to give the character to somebody. Otherwise what is left of the session with this number is written, unless
		///        somebody has got the character since.
		/// @param raised To be called once, now or later, with the new number, 0 if there is no such character or somebody has got it
		///        since, or nothing if that failed.
		using RaiseNumber = std::function<void(uint64 character, uint64 played, std::function<void(std::optional<uint64> session)> raised)>;

		/// The node a character was on when its worker lost the link to it.
		struct Keeper
		{
			NodeId node = 0;
			uint64 link = 0;
		};

		/// Reads from the database to which node a character was last sent.
		/// @param found Called once with the node, 0 if it has left it in order, or nothing if that failed.
		using FindNode = std::function<void(uint64 character, std::function<void(std::optional<NodeId> node)> found)>;

		/// @param findNode Only needed if a hub is taken over, see Open.
		explicit CharacterRegistry(RaiseNumber raise, FindNode findNode = nullptr);

	public:
		/// Fired when a node has to have written what it keeps, with this session number. OnKeptWritten has to follow, or OnNodeLost.
		signal<void(NodeId node, const KeptStay& kept, uint64 session)> writeKept;

		/// Fired when two workers of the last hub have the same character, for the one that loses it.
		signal<void(WorkerId worker, uint64 character)> displaced;

		/// Fired when nobody needs what a node keeps.
		signal<void(NodeId node, const KeptStay& kept)> forgetKept;

	public:
		/// Asks for a character.
		/// @param claim Number of the claim, which its worker never uses twice.
		/// @param answer Called once, as soon as everybody who asked before has released the character.
		void Claim(uint64 character, WorkerId worker, uint64 claim, Answer answer);

		/// Ends a claim, whether it was granted or still waits. Ignored if it is not known.
		/// @param keeper If set, this node may keep saves the worker did not get. Without it everything is written.
		void Release(uint64 character, WorkerId worker, uint64 claim, const std::optional<Keeper>& keeper = std::nullopt);

		/// A worker is lost. What it had is free when the nodes have written what they keep of it.
		void RemoveWorker(WorkerId worker);

		/// A node and a worker got a new link.
		void OnNodeLinked(const NodeId node, const WorkerId worker, const uint64 link) { m_kept.OnLinked(node, worker, link); }

		/// A node has given up its link to a worker.
		void OnWorkerLinkLost(NodeId node, const WorkerLinkReport& report);

		/// What a node kept of a character is written.
		void OnKeptWritten(NodeId node, const KeptStay& kept);

		/// A node is gone, and with it what it kept.
		void OnNodeLost(NodeId node);

		/// A node of the last hub has a character nobody claims, and its link to the worker of it does not go on. The node reports that link.
		void OnNodeCharacter(WorkerId worker, const Keeper& keeper, const KeptStay& stay);

		/// A node of the last hub keeps something. Nobody but the last hub may have known it.
		void OnKeptReturned(NodeId node, const KeptStay& kept);

		/// The workers and nodes of the last hub are still coming back. Until Open nobody gets a character, and what is over is only noted.
		void Gather() { m_isGathering = true; }

		/// A worker of the last hub has this character.
		/// @param session The number it was granted with. If two workers have it, the higher one counts.
		void OnClaimReturned(uint64 character, WorkerId worker, uint64 claim, uint64 session);

		/// Every worker that is here has told what it has. To be called after OnNodeCharacter and OnKeptReturned for the nodes that are here.
		/// @param awaited Nodes that may still come back. Whoever asks for a character that may be on one of them waits.
		void Open(const std::vector<NodeId>& awaited = {});

		/// A node Open named has returned and everything it has is told.
		void OnNodeReturned(NodeId node);

		/// Tries again what the database could not do. To be called every second.
		void Update();

	private:
		/// All but Waiting are only for the first claim of a character. Up to AwaitingNode it does not have it.
		enum class State : uint8
		{
			Waiting,

			/// The database is asked for the node of the character.
			AskingNode,

			/// It waits until the node of the character has returned or is given up.
			AwaitingNode,

			/// The number for it is being stored.
			Raising,

			/// It was answered. It has the character unless it was refused.
			Held,

			/// It is over, and waits until the nodes have said what they keep.
			Settling,

			/// The number for writing what a node keeps is being stored.
			RaisingToWrite,

			/// A node has something written.
			Writing,
		};

		struct Claimant
		{
			WorkerId worker = 0;
			uint64 claim = 0;

			/// Empty once it was called.
			Answer answer;

			State state = State::Waiting;

			/// Released while its number is being stored. It has to stay the first one until that is done.
			bool isReleased = false;

			/// The session number it was granted with, or 0.
			uint64 session = 0;

			/// Set if only one node can keep something, see Release.
			std::optional<Keeper> keeper;

			/// Whether only the nodes of the last hub know it. It is over, and several nodes can keep something.
			bool isFromNodes = false;

			/// Who writes, while the state is Writing.
			NodeStay writer;
		};

	private:
		/// Gets the first claim of a character only nodes know, and adds it if it is new. The last session they tell of counts.
		/// @returns Nothing if somebody has the character, or if this session is an older one.
		Claimant* FindFromNodes(const KeptStay& stay);

		/// Gives a character to the first one who waits for it.
		void Grant(uint64 character);
		void OnNodeFound(uint64 character, WorkerId worker, uint64 claim, std::optional<NodeId> node);
		void Raise(uint64 character);
		void OnRaised(uint64 character, std::optional<uint64> session);

		/// Whether somebody has a character, or what the nodes keep for the last one who had it is being written.
		[[nodiscard]] bool IsTaken(uint64 character) const;

		/// A node is no longer awaited, whether it has returned or not.
		void StopAwaiting(NodeId node);

		/// The first claim is over, except for what the nodes keep.
		void Settle(uint64 character);

		/// Has the next node write what it keeps, or ends the first claim if there is none.
		void Advance(uint64 character);
		void OnRaisedToWrite(uint64 character, std::optional<uint64> session);

		/// Tries to go on with every claim that is over.
		void AdvanceAll();

		/// The first claim is over.
		void RemoveFirst(uint64 character);

		/// Whether what a node keeps of a character belongs to its first claim.
		[[nodiscard]] bool IsNeeded(NodeId node, const KeptStay& kept) const;

		/// Nobody needs what the nodes keep of a character.
		/// @param except Its entries stay.
		void Forget(uint64 character, std::optional<NodeId> except = std::nullopt);

	private:
		RaiseNumber m_raise;
		FindNode m_findNode;

		/// By character, never empty. The first one has the character, the others wait.
		std::unordered_map<uint64, std::deque<Claimant>> m_claims;
		KeptCharacters m_kept;

		/// The characters whose first claim is over.
		std::set<uint64> m_settling;

		/// Those of them for which the database has failed.
		std::set<uint64> m_failed;

		bool m_isGathering = false;

		/// Nodes that may still come back.
		std::set<NodeId> m_awaitedNodes;

		/// Characters that may be on one of them, and that somebody waits for.
		std::map<uint64, NodeId> m_onAwaitedNodes;

		/// What has happened since Gather, in this order.
		std::vector<std::function<void()>> m_untilOpen;
	};
}
