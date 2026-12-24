// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game_server/ai/creature_ai_state.h"
#include "game_server/ai/creature_ai.h"
#include "game_server/objects/game_creature_s.h"
#include "game_server/world/universe.h"
#include "game_server/world/world_instance.h"
#include "base/macros.h"

namespace mmo
{
	CreatureAIState::CreatureAIState(CreatureAI& ai)
		: m_ai(ai)
		, m_isActive(false)
	{
	}

	CreatureAIState::~CreatureAIState()
	{
	}

	CreatureAI& CreatureAIState::GetAI() const
	{
		return m_ai;
	}

	GameCreatureS& CreatureAIState::GetControlled() const
	{
		return m_ai.GetControlled();
	}

	void CreatureAIState::OnEnter()
	{
		ASSERT(!m_isActive);
		m_isActive = true;
	}

	void CreatureAIState::OnLeave()
	{
		ASSERT(m_isActive);
		m_isActive = false;
	}

	void CreatureAIState::PostTransition(std::function<void(CreatureAI&)> transition)
	{
		WorldInstance* world = GetControlled().GetWorldInstance();
		if (!world)
		{
			return;
		}

		// Weak on purpose: the state refers to its AI and creature by reference, so keeping the state
		// alive would not keep them alive.
		world->GetUniverse().Post([weakThis = weak_from_this(), transition = std::move(transition)]()
			{
				const auto strongThis = weakThis.lock();
				if (!strongThis || !strongThis->IsActive())
				{
					return;
				}

				transition(strongThis->GetAI());
			});
	}

	void CreatureAIState::OnDamage(GameUnitS& attacker)
	{
	}

	void CreatureAIState::OnHeal(GameUnitS& healer)
	{
	}

	void CreatureAIState::OnControlledDeath()
	{
	}

	void CreatureAIState::OnCombatMovementChanged()
	{
		// Does nothing
	}

	void CreatureAIState::OnCreatureMovementChanged()
	{
		// Does nothing
	}
	void CreatureAIState::OnControlledMoved()
	{
	}
}
