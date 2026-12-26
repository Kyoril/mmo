// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "database.h"

#include "base/non_copyable.h"

namespace mmo
{
	/// What the hub stores about itself, so that the next one can take over the realm: numbers that must not come twice, and who is logged in.
	///
	/// Main thread only.
	class HubRecords final : public NonCopyable
	{
	public:
		/// @param isTakingOver Whether workers and world nodes of the last hub may be taken over. If not, they are forgotten.
		explicit HubRecords(AsyncHubDatabase& database, bool isTakingOver);

	public:
		/// Counts the start and loads what the last hub left behind. Throws from the main loop if that fails: numbers might come twice.
		void Load();

		[[nodiscard]] bool IsLoaded() const { return m_isLoaded; }

		/// Gets a number that is higher than those of all links and moves of hubs before.
		[[nodiscard]] uint64 GetFirstLink() const { return m_state.starts << 32 | 1; }

		/// Gets the first number to give out.
		[[nodiscard]] uint64 GetNextNumber(LinkKind kind) const;

		/// Gets what the last hub left behind. It has no members if there is nothing to take over, and everything else is as normal then.
		[[nodiscard]] const HubStateData& GetLastState() const { return m_state; }

		/// Somebody has logged in with a new number.
		void OnJoined(const HubMember& member);

		/// Somebody is given up.
		void OnLost(LinkKind kind, uint64 number);

		/// What the realm is told to be, for the next hub.
		/// @param at In seconds of the system clock, 0 if it does not shut down.
		void SetShutdown(uint64 at);

		/// @param offset To the system time, or nothing if it is the system time.
		void SetTimeOffset(std::optional<GameTime> offset);
		void SetSwitch(uint8 subsystem, bool isEnabled);

		/// The realm ends. The next hub has nothing to take over.
		void Forget();

	private:
		template<class... Parameters, class... Arguments>
		void Store(void(IHubDatabase::*method)(Parameters...), Arguments&&... arguments);

	private:
		AsyncHubDatabase& m_database;
		bool m_isTakingOver;
		bool m_isLoaded = false;
		HubStateData m_state;
	};
}
