// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "shard_change.h"

#include "auth_protocol/reservation_lifetime.h"
#include "base/clock.h"

namespace mmo
{
	void ShardChange::Begin(const InstanceId& target, const NodeId node, const uint64 ticketId, const GameTime now)
	{
		*this = ShardChange();
		m_phase = Phase::Reserving;
		m_target = target;
		m_node = node;
		m_ticketId = ticketId;
		m_startedAt = now;
	}

	ShardChange::Action ShardChange::OnReservation(const uint64 ticketId, const auth::ReservationStatus status)
	{
		if (ticketId != m_ticketId)
		{
			return Action::Nothing;
		}

		switch (status)
		{
		case auth::reservation_status::Reserved:
			if (m_phase == Phase::Reserving)
			{
				m_phase = Phase::ClientConnecting;
				return Action::SendPrepareNode;
			}
			return Action::Nothing;

		case auth::reservation_status::ClientWaiting:
			if (m_phase == Phase::ClientConnecting)
			{
				m_phase = Phase::HandingOver;
				return Action::OrderHandOver;
			}
			return Action::Nothing;

		default:
			break;
		}

		switch (m_phase)
		{
		case Phase::Reserving:
		case Phase::ClientConnecting:
			return End(Action::Fail);

		case Phase::HandingOver:
			// The character may have gone already, so its node has the last word.
			m_phase = Phase::Cancelling;
			m_afterRecall = Action::Fail;
			return Action::RecallHandOver;

		default:
			return Action::Nothing;
		}
	}

	ShardChange::Action ShardChange::OnHandOverGivenUp(const uint64 ticketId)
	{
		if (ticketId != m_ticketId)
		{
			return Action::Nothing;
		}

		switch (m_phase)
		{
		case Phase::HandingOver:
			return End(Action::StartOver);
		case Phase::Cancelling:
			return End(m_afterRecall);
		default:
			return Action::Nothing;
		}
	}

	ShardChange::Action ShardChange::OnCharacterReleased()
	{
		if (m_phase == Phase::HandingOver || m_phase == Phase::Cancelling)
		{
			m_phase = Phase::Adopting;
			return Action::Adopt;
		}
		return End(Action::ShowLoadingScreen);
	}

	ShardChange::Action ShardChange::OnAdoptionFailed()
	{
		return End(Action::ShowLoadingScreen);
	}

	void ShardChange::OnArrived()
	{
		m_phase = Phase::None;
	}

	ShardChange::Action ShardChange::Cancel()
	{
		switch (m_phase)
		{
		case Phase::Reserving:
		case Phase::ClientConnecting:
			return End(Action::DropReservation);

		case Phase::HandingOver:
			m_phase = Phase::Cancelling;
			m_afterRecall = Action::DropReservation;
			return Action::RecallHandOver;

		case Phase::Cancelling:
			m_afterRecall = Action::DropReservation;
			return Action::Nothing;

		default:
			return Action::Nothing;
		}
	}

	uint32 ShardChange::GetHandOverTime(const GameTime now) const
	{
		// The reservation must outlive the last attempt, or the character would go to a node that no
		// longer expects it.
		constexpr GameTime margin = 2 * constants::OneSecond;
		const GameTime end = m_startedAt + auth::ReservationLifetimeMs - margin;
		return now < end ? static_cast<uint32>(end - now) : 0;
	}

	ShardChange::Action ShardChange::End(const Action action)
	{
		m_phase = Phase::None;
		return action;
	}
}
