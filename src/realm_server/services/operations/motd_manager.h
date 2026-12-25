// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "database.h"

#include "base/signal.h"
#include "base/typedefs.h"

#include <functional>

namespace mmo
{
	/// Owns the message of the day.
	class MOTDManager final : public NonCopyable
	{
	public:
		/// Starts loading the message.
		explicit MOTDManager(AsyncMOTDDatabase& database);

	public:
		/// Returns the current message, a default one until it is loaded.
		[[nodiscard]] const String& GetMessageOfTheDay() const { return m_motd; }

		/// Stores a new message, which counts once it is stored.
		/// @param completed Called with whether it was stored.
		void SetMessageOfTheDay(const String& motd, std::function<void(bool isStored)> completed);

	public:
		/// Fired when there is another message, also once the one from the database is loaded.
		signal<void(const String&)> motdChanged;

	private:
		void LoadMessageOfTheDay();

	private:
		AsyncMOTDDatabase& m_database;
		String m_motd = "Welcome to the server!";
	};
}
