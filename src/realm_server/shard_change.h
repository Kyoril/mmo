// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "node_id.h"

#include "auth_protocol/auth_protocol.h"
#include "base/typedefs.h"
#include "game/game.h"

namespace mmo
{
	/// Follows a character that changes the shard without a loading screen, from the moment its node
	/// says it may go until it arrived. Decides what happens next; Player carries that out.
	///
	/// Who owns the character is not decided here: until OnCharacterReleased it is the old node.
	class ShardChange final
	{
	public:
		enum class Phase : uint8
		{
			None,

			/// The target node was asked for a reservation.
			Reserving,

			/// The client was told to connect to the target node.
			ClientConnecting,

			/// The old node was asked to give the character away.
			HandingOver,

			/// That order was taken back. The old node may have carried it out already.
			Cancelling,

			/// The character was handed over and is on its way into the target node.
			Adopting
		};

		enum class Action : uint8
		{
			Nothing,

			/// Send the client to the target node.
			SendPrepareNode,

			/// Ask the old node to give the character away.
			OrderHandOver,

			/// Take that back and wait for the answer.
			RecallHandOver,

			/// The change ends on somebody's wish.
			DropReservation,

			/// The change ends because it did not work. The character is fine where it is.
			Fail,

			/// The change ends because the character could not go in time.
			StartOver,

			/// Give the character to the target node.
			Adopt,

			/// The old node no longer has the character and the target node does not take it.
			ShowLoadingScreen
		};

	public:
		/// The old node says that the character may go, and the target node is asked for a reservation.
		void Begin(const InstanceId& target, NodeId node, uint64 ticketId, GameTime now);

		/// The target node reports on its reservation.
		Action OnReservation(uint64 ticketId, auth::ReservationStatus status);

		/// The old node keeps the character.
		Action OnHandOverGivenUp(uint64 ticketId);

		/// The old node gave the character away.
		Action OnCharacterReleased();

		/// The target node did not take the character, or lost its client before it was there.
		Action OnAdoptionFailed();

		/// The character is in its new shard.
		void OnArrived();

		/// The character is to stay after all. Does nothing once it has gone.
		Action Cancel();

		[[nodiscard]] Phase GetPhase() const { return m_phase; }

		/// Whether the target node or the old one may still hold something for this change.
		[[nodiscard]] bool IsActive() const { return m_phase != Phase::None; }

		/// How long the old node may try to give the character away, in milliseconds.
		[[nodiscard]] uint32 GetHandOverTime(GameTime now) const;

		/// These describe the latest change, even if it has ended.
		[[nodiscard]] const InstanceId& GetTarget() const { return m_target; }
		[[nodiscard]] NodeId GetNode() const { return m_node; }
		[[nodiscard]] uint64 GetTicketId() const { return m_ticketId; }

	private:
		Action End(Action action);

	private:
		Phase m_phase { Phase::None };
		InstanceId m_target;
		NodeId m_node { 0 };
		uint64 m_ticketId { 0 };
		GameTime m_startedAt { 0 };

		/// What to do if the old node still has the character when it answers to the recall.
		Action m_afterRecall { Action::Nothing };
	};
}
