// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <functional>
#include <memory>

namespace mmo
{
	class CreatureAI;
	class GameCreatureS;
	class GameUnitS;

	/// Represents a specific AI state of a creature (for example the idle state or the combat state).
	class CreatureAIState : public std::enable_shared_from_this<CreatureAIState>
	{
	public:

		/// Initializes a new instance of the CreatureAIState class.
		/// @param ai The ai class instance this state belongs to.
		explicit CreatureAIState(CreatureAI& ai);
		/// Default destructor.
		virtual ~CreatureAIState();

	public:
		/// Gets a reference of the AI this state belongs to.
		CreatureAI& GetAI() const;

		/// Gets a reference of the controlled creature.
		GameCreatureS& GetControlled() const;

		/// Executed when the AI state is activated.
		virtual void OnEnter();

		/// Executed when the AI state becomes inactive.
		virtual void OnLeave();

		/// Executed when the controlled unit was damaged by a known attacker (not executed when
		/// the attacker is unknown, for example in case of Auras where the caster is despawned)
		/// @param attacker The unit which damaged the controlled unit.
		virtual void OnDamage(GameUnitS& attacker);

		/// Executed when the controlled unit was healed by a known healer (same as onDamage).
		/// @param healer The unit which healed the controlled unit.
		virtual void OnHeal(GameUnitS& healer);

		/// Executed when the controlled unit dies.
		virtual void OnControlledDeath();

		/// Executed when combat movement for the controlled unit is enabled or disabled.
		virtual void OnCombatMovementChanged();

		/// 
		virtual void OnCreatureMovementChanged();

		/// Executed when the controlled unit moved.
		virtual void OnControlledMoved();

		/// Determines if this ai state is currently active.
		bool IsActive() const { return m_isActive; }

	protected:
		/// Posts a state change to the universe. Signal handlers must not change the state directly, as
		/// that destroys the state they are running in.
		/// The change is dropped if this state is no longer the active one by then: the creature may have
		/// died, despawned or been freed in between, or another posted change came first.
		/// @param transition Performs the state change. Must not capture the state or its creature.
		void PostTransition(std::function<void(CreatureAI&)> transition);

	private:

		CreatureAI& m_ai;
		bool m_isActive;
	};
}
