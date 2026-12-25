// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "map_departure.h"

#include <utility>

namespace mmo
{
	std::optional<uint32> MapDeparture::Ask(Target target)
	{
		if (m_target && m_target->map == target.map)
		{
			return std::nullopt;
		}

		m_target = std::move(target);
		return ++m_number;
	}

	std::optional<MapDeparture::Target> MapDeparture::OnAnswer(const uint32 number, const bool isGranted)
	{
		if (!m_target || number != m_number)
		{
			return std::nullopt;
		}

		std::optional<Target> target = std::exchange(m_target, std::nullopt);
		return isGranted ? std::move(target) : std::nullopt;
	}
}
