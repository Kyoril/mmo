// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "math/vector3.h"

#include <limits>

namespace mmo
{
    class WorldModel;

    /// @brief The zone found at a point so far. See FindWorldModelZone.
    struct WorldModelZoneHit
    {
        /// @brief The zone, or 0 if no area holds the point.
        uint32 zoneId { 0 };

        /// @brief Size of the volume that holds the point, in cubic world units.
        float size { std::numeric_limits<float>::max() };
    };

    /// @brief Looks for the zone a world model's areas define at a point. The smallest volume that
    ///        holds the point wins, so a cellar can lie inside a house and a house inside a town.
    /// @param model The world model. Its child world models are not searched.
    /// @param localPoint The point in world model space.
    /// @param placementZoneId Zone of areas which name none themselves (0 = these areas are ignored).
    /// @param sizeScale Factor from volumes in model space to volumes in world space, so that hits in
    ///        differently scaled models can be compared.
    /// @param hit Improved if an area with a smaller volume holds the point. Pass the same hit for
    ///        several world models to search all of them.
    void FindWorldModelZone(const WorldModel& model, const Vector3& localPoint, uint32 placementZoneId, float sizeScale, WorldModelZoneHit& hit);
}
