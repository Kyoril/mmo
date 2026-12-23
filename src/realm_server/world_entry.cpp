// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "world_entry.h"

namespace mmo
{
	void WorldEntry::BeginJoin(const uint64 ticketId)
	{
		Reset();
		m_phase = Phase::Joining;
		m_ticketId = ticketId;
	}

	void WorldEntry::BeginShardChange(const uint64 ticketId)
	{
		BeginJoin(ticketId);
		m_isShardChange = true;
	}

	bool WorldEntry::OnPrepared()
	{
		if (m_phase != Phase::Joining)
		{
			return false;
		}
		m_phase = Phase::Prepared;
		return !m_isLeaveOrdered;
	}

	bool WorldEntry::OnJoined()
	{
		if (m_phase == Phase::Outside)
		{
			return false;
		}
		m_phase = Phase::InWorld;
		return !m_isLeaveOrdered;
	}

	WorldEntry::FailureAction WorldEntry::OnJoinFailed()
	{
		const bool wasLoggingOut = m_isLoggingOut;
		const bool wasPrepared = m_phase == Phase::Prepared;
		const bool wasShardChange = m_isShardChange && m_phase == Phase::Joining;
		Reset();

		if (wasLoggingOut)
		{
			return FailureAction::FinishLogout;
		}
		if (wasShardChange)
		{
			return FailureAction::ShowLoadingScreen;
		}
		// Once it was prepared, the client is loading already and cannot be sent elsewhere.
		return wasPrepared ? FailureAction::ReturnToSelection : FailureAction::TryElsewhere;
	}

	WorldEntry::LogoutAction WorldEntry::OnLogoutRequested()
	{
		if (m_phase == Phase::Outside)
		{
			return LogoutAction::Finish;
		}

		m_isLoggingOut = true;
		if (m_isLeaveOrdered)
		{
			return LogoutAction::Wait;
		}
		m_isLeaveOrdered = true;
		return LogoutAction::OrderLeave;
	}

	bool WorldEntry::OnClientLostNode(const uint64 ticketId)
	{
		if (ticketId == 0 || ticketId != m_ticketId || m_isLeaveOrdered ||
			(m_phase != Phase::Prepared && m_phase != Phase::InWorld))
		{
			return false;
		}
		m_isLeaveOrdered = true;
		return true;
	}

	WorldEntry::LeftAction WorldEntry::OnLeft(const auth::WorldLeftReason reason)
	{
		const Phase phase = m_phase;
		const bool wasLoggingOut = m_isLoggingOut;
		const bool wasShardChange = m_isShardChange;
		Reset();

		if (phase == Phase::Outside)
		{
			return LeftAction::Ignore;
		}
		if (reason == auth::world_left_reason::Disconnect)
		{
			return LeftAction::EndSession;
		}
		if (wasLoggingOut || reason == auth::world_left_reason::Logout)
		{
			return LeftAction::FinishLogout;
		}
		if (reason == auth::world_left_reason::ShardChange)
		{
			return LeftAction::ChangeShard;
		}
		if (phase != Phase::InWorld)
		{
			return wasShardChange ? LeftAction::ShowLoadingScreen : LeftAction::ReturnUnreachable;
		}
		return reason == auth::world_left_reason::Teleport ? LeftAction::ChangeMap : LeftAction::ReturnConnectionLost;
	}

	void WorldEntry::Reset()
	{
		*this = WorldEntry();
	}
}
