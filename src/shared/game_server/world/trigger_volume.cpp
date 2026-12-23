// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "trigger_volume.h"

#include "shared/proto_data/area_triggers.pb.h"

namespace mmo
{
	std::optional<UpdraftVolume> ReadTriggerVolume(const proto::AreaTriggerEntry& trigger)
	{
		UpdraftVolume volume;
		volume.center = Vector3(trigger.x(), trigger.y(), trigger.z());

		if (trigger.has_radius())
		{
			if (trigger.radius() <= 0.0f)
			{
				return std::nullopt;
			}

			volume.radius = trigger.radius();
			return volume;
		}

		if (trigger.has_box_x() && trigger.has_box_y() && trigger.has_box_z())
		{
			volume.halfExtents = Vector3(trigger.box_x() * 0.5f, trigger.box_y() * 0.5f, trigger.box_z() * 0.5f);
			volume.orientation = trigger.has_box_o() ? trigger.box_o() : 0.0f;
			return volume;
		}

		return std::nullopt;
	}
}
