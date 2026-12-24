// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "effect_audience.h"

#include "game_unit_c.h"
#include "object_mgr.h"

namespace mmo
{
	ParticleAudience GetEffectAudience(const GameUnitC* source, const GameUnitC* actor)
	{
		const uint64 localPlayer = ObjectMgr::GetActivePlayerGuid();

		EffectSource kind = EffectSource::Unknown;
		if (source)
		{
			const GameUnitC& owner = source->GetTopOwner();
			if (owner.GetGuid() == localPlayer)
			{
				kind = EffectSource::LocalPlayer;
			}
			else
			{
				kind = owner.IsPlayer() ? EffectSource::OtherPlayer : EffectSource::Creature;
			}
		}

		return particle_lod::GetAudience(kind, actor && actor->GetGuid() == localPlayer);
	}
}
