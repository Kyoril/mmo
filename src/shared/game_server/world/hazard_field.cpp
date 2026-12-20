// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "hazard_field.h"

#include "trigger_volume.h"
#include "log/default_log_levels.h"
#include "shared/proto_data/area_triggers.pb.h"

#include <cmath>

namespace mmo
{
	namespace
	{
		constexpr float CellSize = 32.0f;

		int32 cellCoordinate(const float value)
		{
			return static_cast<int32>(std::floor(value / CellSize));
		}

		uint64 cellKey(const int32 x, const int32 z)
		{
			return (static_cast<uint64>(static_cast<uint32>(x)) << 32) | static_cast<uint32>(z);
		}
	}

	void HazardField::Build(const proto::AreaTriggers& triggers, const uint32 mapId)
	{
		m_hazards.clear();
		m_cells.clear();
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
			const float reach = volume->radius > 0.0f
				? volume->radius
				: std::sqrt(volume->halfExtents.x * volume->halfExtents.x + volume->halfExtents.z * volume->halfExtents.z);

			const uint32 index = static_cast<uint32>(m_hazards.size());
			for (int32 x = cellCoordinate(volume->center.x - reach); x <= cellCoordinate(volume->center.x + reach); ++x)
			{
				for (int32 z = cellCoordinate(volume->center.z - reach); z <= cellCoordinate(volume->center.z + reach); ++z)
				{
					m_cells[cellKey(x, z)].push_back(index);
				}
			}

			m_hazards.push_back(hazard);
		}
	}

	const Hazard* HazardField::Find(const Vector3& position) const
	{
		const auto cell = m_cells.find(cellKey(cellCoordinate(position.x), cellCoordinate(position.z)));
		if (cell == m_cells.end())
		{
			return nullptr;
		}

		for (const uint32 index : cell->second)
		{
			if (IsInsideVolume(m_hazards[index].volume, position))
			{
				return &m_hazards[index];
			}
		}

		return nullptr;
	}

	uint32 HazardField::Check(const uint64 playerGuid, const Vector3& position, const GameTime now)
	{
		const Hazard* hazard = Find(position);
		const auto next = m_nextHurtAt.find(playerGuid);

		if (!hazard)
		{
			if (next != m_nextHurtAt.end() && now >= next->second)
			{
				m_nextHurtAt.erase(next);
			}

			return 0;
		}

		if (next == m_nextHurtAt.end())
		{
			m_nextHurtAt.emplace(playerGuid, now + hazard->interval);
			return hazard->spellId;
		}

		if (now < next->second)
		{
			return 0;
		}

		// Keep the beat when the check comes a little late, but never make up for missed beats.
		const GameTime late = now - next->second;
		next->second = late < hazard->interval ? next->second + hazard->interval : now + hazard->interval;
		return hazard->spellId;
	}
}
