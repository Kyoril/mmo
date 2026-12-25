// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "realm_subsystem_table.h"

#include "base/non_copyable.h"
#include "base/typedefs.h"

#include <functional>
#include <optional>

namespace mmo
{
	struct RealmStateKnown;

	/// What a worker knows of the whole realm. The operations service owns all of it; this is the copy that
	/// a login reads without asking.
	class RealmState final : public NonCopyable
	{
	public:
		/// @param systemTimeOfDay Gets the time of day of this machine in milliseconds since midnight. It may differ
		///        from the one of the service.
		/// @param now Gets the current time.
		explicit RealmState(std::function<GameTime()> systemTimeOfDay, std::function<GameTime()> now);

	public:
		/// Takes over everything the service said.
		void Fill(const RealmStateKnown& state);

		void SetMotd(String text);

		/// @param timeOfDay In milliseconds since midnight. The clock runs on from there.
		void SetTimeOfDay(GameTime timeOfDay);

		/// @param seconds Until the realm ends, or ShutdownCountdownCancelled.
		void SetShutdown(uint32 seconds);

		/// Switches a feature the realm owns.
		/// @returns Whether that changed something.
		bool SwitchSubsystem(game::Subsystem subsystem, bool isEnabled);

	public:
		/// Gets the name of the realm. Empty until the service has answered.
		[[nodiscard]] const String& GetName() const { return m_name; }

		[[nodiscard]] const String& GetMotd() const { return m_motd; }

		/// Gets the time of day in milliseconds since midnight.
		[[nodiscard]] GameTime GetTimeOfDay() const;

		/// Gets the seconds until an announced shutdown, rounded up, or nothing if there is none.
		[[nodiscard]] std::optional<uint32> GetShutdownSeconds() const;

		/// Gets which features are switched on.
		[[nodiscard]] const RealmSubsystemTable& GetSubsystems() const { return m_subsystems; }

	private:
		std::function<GameTime()> m_systemTimeOfDay;
		std::function<GameTime()> m_now;
		String m_name;
		String m_motd;

		/// From the time of day of this machine to the one of the realm.
		GameTime m_offset = 0;

		std::optional<GameTime> m_shutdownAt;
		RealmSubsystemTable m_subsystems;
	};
}
