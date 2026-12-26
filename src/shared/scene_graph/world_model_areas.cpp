// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "world_model_areas.h"

#include "world_model.h"

namespace mmo
{
    void FindWorldModelZone(const WorldModel& model, const Vector3& localPoint, const uint32 placementZoneId, const float sizeScale, WorldModelZoneHit& hit)
    {
        for (const WorldModelArea& area : model.GetAreas())
        {
            const uint32 zoneId = area.zoneId != 0 ? area.zoneId : placementZoneId;
            if (zoneId == 0)
            {
                continue;
            }

            for (const ContainmentVolume& volume : area.volumes)
            {
                if (!volume.ContainsPoint(localPoint))
                {
                    continue;
                }

                const Vector3 extent = volume.boundingBox.max - volume.boundingBox.min;
                const float size = extent.x * extent.y * extent.z * sizeScale;
                if (size < hit.size)
                {
                    hit.zoneId = zoneId;
                    hit.size = size;
                }
            }
        }
    }
}
