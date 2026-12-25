// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "motd_manager.h"

#include "log/default_log_levels.h"

namespace mmo
{
	MOTDManager::MOTDManager(AsyncMOTDDatabase& database)
		: m_database(database)
	{
		LoadMessageOfTheDay();
	}

	void MOTDManager::SetMessageOfTheDay(const String& motd, std::function<void(bool isStored)> completed)
	{
		m_database.asyncRequest([this, motd, completed = std::move(completed)](const bool isStored)
		{
			if (isStored)
			{
				ILOG("Message of the Day updated: " << motd);
				m_motd = motd;
				motdChanged(motd);
			}
			else
			{
				WLOG("Failed to update Message of the Day in the database");
			}
			completed(isStored);
		}, &IMOTDDatabase::SetMessageOfTheDay, motd);
	}

	void MOTDManager::LoadMessageOfTheDay()
	{
		m_database.asyncRequest([this](const std::optional<String>& motd)
		{
			if (motd)
			{
				ILOG("Message of the Day loaded: " << *motd);
				m_motd = *motd;
				motdChanged(m_motd);
			}
			else
			{
				WLOG("Failed to load Message of the Day, using default");
			}
		}, &IMOTDDatabase::GetMessageOfTheDay);
	}
}
