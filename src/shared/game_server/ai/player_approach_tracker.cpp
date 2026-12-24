// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game_server/ai/player_approach_tracker.h"

#include "shared/proto_data/triggers.pb.h"

#include <algorithm>

namespace mmo
{
	uint32 GetPlayerApproachRadius(const proto::TriggerEvent& event)
	{
		const uint32 radius = event.data_size() > 0 ? event.data(0) : 0;
		return radius == 0 ? PlayerApproachTracker::DefaultRadius : std::min(radius, PlayerApproachTracker::MaxRadius);
	}

	PlayerApproachTracker::PlayerApproachTracker(const uint32 radius)
		: m_radius(radius)
	{
	}
}
