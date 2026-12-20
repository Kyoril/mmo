// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "hazard_field.h"

#include "trigger_volume.h"
#include "log/default_log_levels.h"
#include "shared/proto_data/area_triggers.pb.h"

#include <cmath>
#include <iterator>

namespace mmo
{
	void HazardField::Build(const proto::AreaTriggers& triggers, const uint32 mapId)
	{
		m_hazards.clear();
		m_nextHurtAt.clear();

		for (const auto& trigger : triggers.entry())
		{
			if (trigger.map() != mapId || trigger.hazard_spell() == 0)
			{
				continue;
			}

			const std::optional<UpdraftVolume> volume = ReadTriggerVolume(trigger);
			if (!volume)
			{
				WLOG("Area trigger " << trigger.id() << " has a hazard spell but no shape");
				continue;
			}

			Hazard hazard;
			hazard.volume = *volume;
			hazard.spellId = trigger.hazard_spell();
			hazard.interval = trigger.hazard_interval() > 0 ? trigger.hazard_interval() : DefaultInterval;

			// A turned box never reaches further than its half diagonal.
			hazard.reach = volume->radius > 0.0f
				? volume->radius
				: std::sqrt(volume->halfExtents.x * volume->halfExtents.x + volume->halfExtents.z * volume->halfExtents.z);

			m_hazards.push_back(hazard);
		}
	}

	bool HazardField::Touch(const uint64 playerGuid, const Hazard& hazard, const GameTime now)
	{
		const auto [next, isNew] = m_nextHurtAt.try_emplace(playerGuid, now + hazard.interval);
		if (isNew)
		{
			return true;
		}

		if (now < next->second)
		{
			return false;
		}

		// Keep the beat when the check comes a little late, but never make up for missed beats.
		const GameTime late = now - next->second;
		next->second = late < hazard.interval ? next->second + hazard.interval : now + hazard.interval;
		return true;
	}

	void HazardField::ForgetExpired(const GameTime now)
	{
		for (auto it = m_nextHurtAt.begin(); it != m_nextHurtAt.end();)
		{
			it = it->second <= now ? m_nextHurtAt.erase(it) : std::next(it);
		}
	}
}
