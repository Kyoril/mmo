// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "hub_records.h"

#include "log/default_log_levels.h"

#include <limits>
#include <stdexcept>
#include <utility>

namespace mmo
{
	HubRecords::HubRecords(AsyncHubDatabase& database, const bool isTakingOver)
		: m_database(database)
		, m_isTakingOver(isTakingOver)
	{
	}

	void HubRecords::Load()
	{
		const auto loaded = [this](const std::optional<HubStateData>& state)
		{
			if (!state)
			{
				ELOG("Failed to load what the last hub left behind!");
				throw std::runtime_error("Failed to load the state of the hub!");
			}

			m_state = *state;
			if (!m_isTakingOver || m_state.members.empty())
			{
				m_state.members.clear();
				m_state.switches.clear();
				m_state.shutdownAt = 0;
				m_state.timeOffset = 0;
				m_state.isTimeChanged = false;
				Store(&IHubDatabase::ForgetHub);
			}
			ILOG("Start " << m_state.starts << " of the hub, " << m_state.members.size() << " workers and world nodes were logged in at the last one");
			m_isLoaded = true;
		};
		m_database.asyncRequestKeyedOrFail(database_key::Global, loaded, [loaded]() { loaded(std::nullopt); }, &IHubDatabase::StartHub);
	}

	uint64 HubRecords::GetNextNumber(const LinkKind kind) const
	{
		if (kind == LinkKind::Node)
		{
			return m_state.nextNode;
		}
		return m_state.nextWorker < std::numeric_limits<WorkerId>::max() ? m_state.nextWorker : 1;
	}

	void HubRecords::OnJoined(const HubMember& member)
	{
		Store(&IHubDatabase::AddHubMember, member);
	}

	void HubRecords::OnLost(const LinkKind kind, const uint64 number)
	{
		Store(&IHubDatabase::RemoveHubMember, kind, number);
	}

	void HubRecords::SetShutdown(const uint64 at)
	{
		Store(&IHubDatabase::SetRealmShutdown, at);
	}

	void HubRecords::SetTimeOffset(const std::optional<GameTime> offset)
	{
		Store(&IHubDatabase::SetRealmTime, offset.value_or(0), offset.has_value());
	}

	void HubRecords::SetSwitch(const uint8 subsystem, const bool isEnabled)
	{
		Store(&IHubDatabase::SetSubsystemSwitch, subsystem, isEnabled);
	}

	void HubRecords::Forget()
	{
		Store(&IHubDatabase::ForgetHub);
	}

	template<class... Parameters, class... Arguments>
	void HubRecords::Store(void(IHubDatabase::*method)(Parameters...), Arguments&&... arguments)
	{
		m_database.asyncRequestKeyed(database_key::Global, [](const bool success)
		{
			if (!success)
			{
				ELOG("Could not store the state of the hub: the next one may not take over the realm");
			}
		}, method, std::forward<Arguments>(arguments)...);
	}
}
