// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "map_change.h"

#include "realm_server/messaging/message_bus.h"
#include "realm_server/services/placement/placement_messages.h"

#include <utility>

namespace mmo
{
	MapChange::MapChange(MessageBus& bus)
		: m_bus(bus)
	{
	}

	void MapChange::Ask(const uint64 character, const uint64 session, const Question& question, Answered answered)
	{
		DropPlace();
		m_pending = std::make_shared<Pending>(Pending{ character, session, question, std::move(answered) });
		if (!m_bus.AreServicesReachable())
		{
			OnAnswer(false, false);
			return;
		}

		HoldPlace request;
		request.character = character;
		request.session = session;
		request.map = question.map;
		request.locale = question.locale;
		request.isGameMaster = question.isGameMaster;
		request.wanted = m_override && m_override->mapId == question.map ? m_override->instanceId : question.followed;
		m_bus.Request<HoldPlace>(m_bus.GetWorker(), Endpoint::Service(ServiceId::Placement), request, [this, weakPending = std::weak_ptr(m_pending)](const std::optional<PlaceHeld>& answer)
		{
			// Without the question this object may be gone as well.
			if (!weakPending.expired())
			{
				OnAnswer(answer.has_value(), answer && answer->isHeld != 0);
			}
		}, PlacementLimit);
	}

	void MapChange::OnAnswer(const bool isAnswered, const bool isHeld)
	{
		const std::shared_ptr<Pending> pending = m_pending;
		std::optional<game::world_notice::Type> refusal;
		if (!isHeld)
		{
			refusal = isAnswered || m_bus.AreServicesReachable() ? game::world_notice::NoPlace : game::world_notice::ServicesUnavailable;
			if (!isAnswered && m_bus.AreServicesReachable())
			{
				// Placement may find a place yet.
				DropPlace();
			}
			m_pending.reset();
			if (m_override && m_override->mapId == pending->question.map)
			{
				m_override.reset();
			}
		}
		pending->answered(pending->question, refusal);
	}

	void MapChange::DropPlace()
	{
		if (const std::shared_ptr<Pending> pending = std::exchange(m_pending, nullptr))
		{
			m_bus.Send(m_bus.GetWorker(), Endpoint::Service(ServiceId::Placement), DropHeldPlace{ pending->character, pending->session });
		}
	}

	void MapChange::Cancel()
	{
		DropPlace();
		m_override.reset();
	}

	std::optional<InstanceId> MapChange::Finish(const MapId map)
	{
		m_pending.reset();
		return ConsumeInstanceOverride(m_override, map);
	}
}
