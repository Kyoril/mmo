// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "scene_graph/particle_lod.h"

namespace mmo
{
	class GameUnitC;

	/// @brief Gets for whom an effect on a unit matters, which decides how far the graphics options may thin it out.
	/// @param source The unit that caused the effect, or null if it is not known. Pets count as their owner.
	/// @param actor The unit the effect plays on or flies at, or null if there is none.
	[[nodiscard]] ParticleAudience GetEffectAudience(const GameUnitC* source, const GameUnitC* actor);
}
