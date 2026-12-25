// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "realm_state.h"

#include "services/operations/operations_messages.h"

#include "base/clock.h"
#include "game/shutdown_countdown.h"

namespace mmo
{
	RealmState::RealmState(std::function<GameTime()> systemTimeOfDay, std::function<GameTime()> now)
		: m_systemTimeOfDay(std::move(systemTimeOfDay))
		, m_now(std::move(now))
	{
	}

	void RealmState::Fill(const RealmStateKnown& state)
	{
		m_name = state.name;
		SetMotd(state.motd);
		SetTimeOfDay(state.timeOfDay);
		SetShutdown(state.shutdown == ShutdownState::Pending ? state.remainingSeconds : ShutdownCountdownCancelled);
		for (const SwitchedSubsystem& entry : state.switches)
		{
			SwitchSubsystem(static_cast<game::Subsystem>(entry.id), entry.isEnabled != 0);
		}
	}

	void RealmState::SetMotd(String text)
	{
		m_motd = std::move(text);
	}

	void RealmState::SetTimeOfDay(const GameTime timeOfDay)
	{
		m_offset = (timeOfDay % constants::OneDay + constants::OneDay - m_systemTimeOfDay() % constants::OneDay) % constants::OneDay;
	}

	void RealmState::SetShutdown(const uint32 seconds)
	{
		m_shutdownAt.reset();
		if (seconds != ShutdownCountdownCancelled)
		{
			m_shutdownAt = m_now() + seconds * constants::OneSecond;
		}
	}

	bool RealmState::SwitchSubsystem(const game::Subsystem subsystem, const bool isEnabled)
	{
		return m_subsystems.SetRealmOwned(subsystem, isEnabled);
	}

	GameTime RealmState::GetTimeOfDay() const
	{
		return (m_systemTimeOfDay() + m_offset) % constants::OneDay;
	}

	std::optional<uint32> RealmState::GetShutdownSeconds() const
	{
		const GameTime now = m_now();
		if (!m_shutdownAt || *m_shutdownAt <= now)
		{
			return std::nullopt;
		}
		return static_cast<uint32>((*m_shutdownAt - now + constants::OneSecond - 1) / constants::OneSecond);
	}
}
