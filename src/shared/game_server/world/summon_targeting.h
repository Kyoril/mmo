// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "game_server/objects/game_unit_s.h"
#include "game_server/world/world_instance.h"

namespace mmo
{
	/// How far away a unit may be on a persistent map for a summoned creature to attack it right away.
	constexpr float SummonEngageDistance = 100.0f;

	/// @brief Returns whether a creature summoned by a trigger may attack a unit as soon as it appears.
	/// @details A trigger can summon several waves over time. Whoever started it may have died, left
	///	or changed the map by then, and a summon which attacks regardless keeps that player in combat
	///	from the other end of the world. Inside an instance the whole group belongs to the encounter,
	///	so distance does not matter there.
	/// @param world The world instance the creature was summoned in.
	/// @param spawnPosition Where the creature appeared.
	/// @param target The unit it is supposed to attack.
	/// @return True if the creature may attack the unit.
	[[nodiscard]] inline bool CanSummonEngage(const WorldInstance& world, const Vector3& spawnPosition, GameUnitS& target)
	{
		if (!target.IsAlive() || target.GetWorldInstance() != &world)
		{
			return false;
		}

		return !world.IsPersistent() ||
			(target.GetPosition() - spawnPosition).GetSquaredLength() <= SummonEngageDistance * SummonEngageDistance;
	}
}
