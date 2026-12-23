// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "auth_protocol/auth_protocol.h"
#include "base/typedefs.h"

namespace mmo
{
	/// Follows a character on its way into and out of the world, and decides what an event means at
	/// that point. Player carries the decisions out.
	class WorldEntry final
	{
	public:
		enum class Phase : uint8
		{
			/// No world node has the character: character selection, login queue, or between two maps.
			Outside,

			/// The world node was asked to take the character.
			Joining,

			/// The world node has the character and waits for its client.
			Prepared,

			/// The character is in the world.
			InWorld
		};

		enum class LogoutAction : uint8
		{
			/// Nobody has to be asked, the logout is complete.
			Finish,

			/// The world node has to give the character back first.
			OrderLeave,

			/// It was told to already.
			Wait
		};

		enum class FailureAction : uint8
		{
			TryElsewhere,

			/// The client shows the world, so it needs a loading screen before it can go elsewhere.
			ShowLoadingScreen,
			FinishLogout,
			ReturnToSelection
		};

		enum class LeftAction : uint8
		{
			Ignore,

			/// The login ends.
			EndSession,
			FinishLogout,
			ChangeMap,

			/// Give it to the node its client waits at.
			ChangeShard,

			/// The change of the shard failed after the character had left its node.
			ShowLoadingScreen,

			/// To character selection, because the connection to the world broke.
			ReturnConnectionLost,

			/// To character selection, because the client never reached the world node.
			ReturnUnreachable
		};

	public:
		/// A world node is asked to take the character.
		/// @param ticketId Ticket of the client's own connection to the node, 0 if the realm forwards.
		void BeginJoin(uint64 ticketId);

		/// A world node is asked to take a character whose client waits there and still shows the world.
		void BeginShardChange(uint64 ticketId);

		/// The node has the character.
		/// @returns Whether the client should be sent there.
		bool OnPrepared();

		/// The character is in the world.
		/// @returns Whether the entry goes on. If not, the node was told to give the character back.
		bool OnJoined();

		/// The node did not take the character, or it is gone.
		FailureAction OnJoinFailed();

		/// The client wants to leave.
		LogoutAction OnLogoutRequested();

		/// The client says that its connection to the node is gone.
		/// @returns Whether the node has to be told to give the character back.
		bool OnClientLostNode(uint64 ticketId);

		/// The node gave the character back.
		LeftAction OnLeft(auth::WorldLeftReason reason);

		/// The character is out of the world, for a reason that came from elsewhere.
		void Reset();

		[[nodiscard]] Phase GetPhase() const { return m_phase; }

		/// Whether the client has its own connection to the node.
		[[nodiscard]] bool IsDirect() const { return m_ticketId != 0; }

	private:
		Phase m_phase { Phase::Outside };
		uint64 m_ticketId { 0 };
		bool m_isLeaveOrdered { false };
		bool m_isLoggingOut { false };

		/// Whether the client shows the world while the character is Joining.
		bool m_isShardChange { false };
	};
}
