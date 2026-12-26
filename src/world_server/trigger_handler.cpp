
#include "trigger_handler.h"

#include "vector_sink.h"
#include "game/emote_defs.h"
#include "base/utilities.h"
#include "game_server/ai/creature_facing.h"
#include "game_server/chat_text_tokens.h"
#include "game_server/condition_mgr.h"
#include "game_server/objects/game_creature_s.h"
#include "game_server/objects/game_world_object_s.h"
#include "game_server/world/summon_targeting.h"
#include "game_server/world/universe.h"
#include "log/default_log_levels.h"
#include "proto_data/project.h"
#include "shared/proto_data/triggers.pb.h"
#include "shared/proto_data/spell_visualizations.pb.h"
#include "proto_data/trigger_helper.h"
#include "game/hour_chime.h"
#include "player_manager.h"
#include "player.h"

#include <limits>
#include <set>

namespace mmo
{
	TriggerHandler::TriggerHandler(proto::Project& project, PlayerManager& playerManager, TimerQueue& timers)
		: m_project(project)
		, m_playerManager(playerManager)
		, m_timers(timers)
	{
	}

	void TriggerHandler::ExecuteTrigger(const proto::TriggerEntry& entry, TriggerContext context, uint32 actionOffset/* = 0*/, bool ignoreProbability/* = false*/)
	{
		// Keep owner alive if provided
		std::shared_ptr<GameObjectS> strongOwner;
		if (context.owner) strongOwner = context.owner->shared_from_this();
		auto weakOwner = std::weak_ptr<GameObjectS>(strongOwner);

		if (actionOffset == 0)
		{
			if (entry.flags() & trigger_flags::OnlyOneInstance)
			{
				// Nothing to do here
				if (strongOwner && strongOwner->IsTriggerRunning(entry.id()))
				{
					DLOG("Trigger " << entry.id() << " is already running on " << log_hex_digit(strongOwner->GetGuid()));
					return;
				}
			}
		}
		
		// Remove all expired delays
		for (auto it = m_delays.begin(); it != m_delays.end();)
		{
			if (!it->countdown->IsRunning())
			{
				it = m_delays.erase(it);
			}
			else
			{
				++it;
			}
		}

		if (static_cast<int>(actionOffset) >= entry.actions_size())
		{
			// Nothing to do here
			return;
		}

		// Run probability roll
		if (!ignoreProbability && entry.probability() < 100)
		{
			// Never execute?
			if (entry.probability() <= 0)
				return;

			// Roll!
			std::uniform_int_distribution<uint32> roll(0, 99);
			if (roll(randomGenerator) >= entry.probability())
				return;	 // Didn't pass probability check
		}

		// The condition decides whether the trigger starts. A trigger that resumes after a delay goes
		// on, or it could stop halfway because the player who raised it has logged out.
		if (actionOffset == 0 && entry.has_condition())
		{
			if (!EvaluateCondition(entry.condition(), context))
			{
				return;
			}
		}

		// Notify trigger started
		if (strongOwner)
		{
			strongOwner->NotifyTriggerRunning(entry.id());
		}

		for (int i = actionOffset; i < entry.actions_size(); ++i)
		{
			// Abort the trigger on owner death, or if the owner left combat. An aborted trigger is not
			// running anymore, otherwise one flagged OnlyOneInstance could never start again.
			if (!CheckOwnerAliveFlag(entry, strongOwner.get()) || !CheckInCombatFlag(entry, strongOwner.get()))
			{
				if (strongOwner)
				{
					strongOwner->NotifyTriggerEnded(entry.id());
				}
				return;
			}

			const auto& action = entry.actions(i);
			switch (action.action())
			{
#define MMO_HANDLE_TRIGGER_ACTION(name) \
			case trigger_actions::name: \
				Handle##name(action, context); \
				break;

				MMO_HANDLE_TRIGGER_ACTION(Trigger)
				MMO_HANDLE_TRIGGER_ACTION(Say)
				MMO_HANDLE_TRIGGER_ACTION(Yell)
				MMO_HANDLE_TRIGGER_ACTION(SetWorldObjectState)
				MMO_HANDLE_TRIGGER_ACTION(SetSpawnState)
				MMO_HANDLE_TRIGGER_ACTION(SetRespawnState)
				MMO_HANDLE_TRIGGER_ACTION(CastSpell)
				MMO_HANDLE_TRIGGER_ACTION(SetCombatMovement)
				MMO_HANDLE_TRIGGER_ACTION(StopAutoAttack)
				MMO_HANDLE_TRIGGER_ACTION(CancelCast)
				MMO_HANDLE_TRIGGER_ACTION(SetStandState)
				MMO_HANDLE_TRIGGER_ACTION(SetVirtualEquipmentSlot)
				MMO_HANDLE_TRIGGER_ACTION(SetPhase)
				MMO_HANDLE_TRIGGER_ACTION(SetSpellCooldown)
				MMO_HANDLE_TRIGGER_ACTION(QuestKillCredit)
				MMO_HANDLE_TRIGGER_ACTION(QuestEventOrExploration)
				MMO_HANDLE_TRIGGER_ACTION(SetVariable)
				MMO_HANDLE_TRIGGER_ACTION(Dismount)
				MMO_HANDLE_TRIGGER_ACTION(SetMount)
				MMO_HANDLE_TRIGGER_ACTION(Despawn)
				MMO_HANDLE_TRIGGER_ACTION(Teleport)
				MMO_HANDLE_TRIGGER_ACTION(Emote)
				MMO_HANDLE_TRIGGER_ACTION(SetEncounterState)
				MMO_HANDLE_TRIGGER_ACTION(SummonCreature)
				MMO_HANDLE_TRIGGER_ACTION(Taunt)
				MMO_HANDLE_TRIGGER_ACTION(ModifyThreat)
				MMO_HANDLE_TRIGGER_ACTION(ResetThreat)
				MMO_HANDLE_TRIGGER_ACTION(ApplyAura)
				MMO_HANDLE_TRIGGER_ACTION(RemoveAura)
				MMO_HANDLE_TRIGGER_ACTION(SetInstanceVariable)
				MMO_HANDLE_TRIGGER_ACTION(BroadcastMessage)
				MMO_HANDLE_TRIGGER_ACTION(QuestExplorationCredit)
				MMO_HANDLE_TRIGGER_ACTION(QuestFailQuest)
				MMO_HANDLE_TRIGGER_ACTION(SetFollowTarget)
				MMO_HANDLE_TRIGGER_ACTION(ClearFollowTarget)
				MMO_HANDLE_TRIGGER_ACTION(PlaySpellVisual)
				MMO_HANDLE_TRIGGER_ACTION(PlaySound)
				MMO_HANDLE_TRIGGER_ACTION(RandomTrigger)
				MMO_HANDLE_TRIGGER_ACTION(SetFaction)
				MMO_HANDLE_TRIGGER_ACTION(DeliverFollowers)
				MMO_HANDLE_TRIGGER_ACTION(PlayCutscene)
				MMO_HANDLE_TRIGGER_ACTION(PlayEmote)
				MMO_HANDLE_TRIGGER_ACTION(Turn)

#undef MMO_HANDLE_TRIGGER_ACTION

			case trigger_actions::MoveTo:
				{
					const bool waitForArrival = (GetActionData(action, 3) != 0);

					if (waitForArrival && i < entry.actions_size() - 1)
					{
						GameObjectS* moveTarget = GetActionTarget(action, context);
						if (!moveTarget || !moveTarget->IsUnit())
						{
							ELOG("TRIGGER_ACTION_MOVE_TO (wait): No unit target");
							break;
						}

						auto& mover = reinterpret_cast<GameUnitS*>(moveTarget)->GetMover();

						// Shared flag: whichever signal fires first wins; prevents double-execution.
						auto fired = std::make_shared<bool>(false);

						mover.targetReached.connect([&entry, i, this, context, fired]() mutable
							{
								current_connection().disconnect();
								if (*fired)
									return;
								*fired = true;
								ExecuteTrigger(entry, context, i + 1, true);
							});

						mover.movementStopped.connect([fired]()
							{
								current_connection().disconnect();
								if (*fired)
									return;
								*fired = true;
								// Movement interrupted — trigger chain is abandoned here.
							});

						mover.MoveTo(
							Vector3(
								static_cast<float>(GetActionData(action, 0)),
								static_cast<float>(GetActionData(action, 1)),
								static_cast<float>(GetActionData(action, 2))
							),
							0.0f
						);

						if (strongOwner)
						{
							strongOwner->NotifyTriggerEnded(entry.id());
						}
						return;
					}

					HandleMoveTo(action, context);
					break;
				}

			case trigger_actions::Delay:
				{
					uint32 timeMS = GetActionData(action, 0);
					if (timeMS == 0)
					{
						WLOG("Delay with 0 ms ignored");
						break;
					}

					if (i == entry.actions_size() - 1)
					{
						WLOG("Delay as last trigger action has no effect and is ignored");
						break;
					}

					// The continuation captures the context by value, including its raw
					// WorldInstance pointer. Bind the delay to that instance's id so it can
					// be cancelled if the instance is destroyed before the timer fires.
					WorldInstance* boundWorld = context.world;
					if (!boundWorld && context.owner)
					{
						boundWorld = context.owner->GetWorldInstance();
					}

					// Save delay
					auto delayCountdown = std::make_unique<Countdown>(m_timers);
					delayCountdown->ended.connect([&entry, i, this, context, weakOwner]()
						{
							// The owner may have been destroyed while the delay was pending (e.g.
							// a player-owned reward trigger whose player logged out). The stored
							// raw owner pointer is dangling then and must not be passed on —
							// ExecuteTrigger calls shared_from_this() on it.
							TriggerContext continuationContext = context;
							if (continuationContext.owner != nullptr && weakOwner.lock() == nullptr)
							{
								WLOG("Trigger owner no longer exists; continuing delayed trigger without an owner.");
								continuationContext.owner = nullptr;
							}

							ExecuteTrigger(entry, continuationContext, i + 1, true);
						});
					delayCountdown->SetEnd(GetAsyncTimeMs() + timeMS);

					DelayedTrigger delayedTrigger;
					delayedTrigger.countdown = std::move(delayCountdown);
					if (boundWorld)
					{
						delayedTrigger.boundToWorld = true;
						delayedTrigger.worldInstanceId = boundWorld->GetId();
					}
					m_delays.emplace_back(std::move(delayedTrigger));

					// Skip the other actions for now
					return;
				}
			default:
			{
				WLOG("Unsupported trigger action: " << action.action());
				break;
			}
			}

			if (i >= entry.actions_size() - 1)
			{
				// Trigger is done
				if (strongOwner)
				{
					strongOwner->NotifyTriggerEnded(entry.id());
				}
			}
		}
	}

	void TriggerHandler::HandleTrigger(const proto::TriggerAction& action, TriggerContext& context)
	{
		if (action.target() != trigger_action_target::None)
		{
			WLOG("Unsupported target provided for TRIGGER_ACTION_TRIGGER - has no effect");
		}

		uint32 data = GetActionData(action, 0);

		// Find that trigger
		const auto* trigger = m_project.triggers.getById(data);
		if (!trigger)
		{
			ELOG("Unable to find trigger " << data << " - trigger is not executed");
			return;
		}

		// Execute another trigger
		ExecuteTrigger(*trigger, context, 0);
	}

	void TriggerHandler::HandleRandomTrigger(const proto::TriggerAction& action, TriggerContext& context)
	{
		if (action.target() != trigger_action_target::None)
		{
			WLOG("Unsupported target provided for TRIGGER_ACTION_RANDOM_TRIGGER - has no effect");
		}

		if (action.data_size() == 0)
		{
			WLOG("TRIGGER_ACTION_RANDOM_TRIGGER: No trigger ids given, action will be ignored");
			return;
		}

		std::uniform_int_distribution<int> pick(0, action.data_size() - 1);
		const uint32 triggerId = static_cast<uint32>(action.data(pick(randomGenerator)));

		const auto* trigger = m_project.triggers.getById(triggerId);
		if (!trigger)
		{
			ELOG("Unable to find trigger " << triggerId << " - trigger is not executed");
			return;
		}

		ExecuteTrigger(*trigger, context, 0);
	}

	namespace
	{
		/// Substitutes the authored name token in a trigger's chat text and in every localized
		/// variant of it, so that no raw "$N" ever reaches a player.
		/// @param localizedTexts Copy of the action's localized texts, substituted in place.
		/// @param text The action's default text.
		/// @param name Name of the unit the chat line is about, empty if there is none.
		/// @returns The substituted default text.
		String SubstituteChatTexts(google::protobuf::RepeatedPtrField<proto::LocalizedString>& localizedTexts, const String& text, const String& name)
		{
			for (proto::LocalizedString& localizedText : localizedTexts)
			{
				localizedText.set_value(SubstituteChatNameToken(localizedText.value(), name));
			}

			return SubstituteChatNameToken(text, name);
		}
	}

	void TriggerHandler::HandleSay(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			WLOG("TRIGGER_ACTION_SAY: No target found, action will be ignored");
			return;
		}

		auto* world = GetWorldInstance(target);
		if (!world)
		{
			return;
		}

		// Verify that "target" extends GameUnit class
		if (!target->IsUnit())
		{
			WLOG("TRIGGER_ACTION_SAY: Needs a unit target, but target is no unit - action ignored");
			return;
		}

		const auto triggeringUnit = context.triggeringUnit.lock();
		const String triggeringName = triggeringUnit ? triggeringUnit->GetName() : String();

		auto localizedTexts = action.texts_loc();
		const String text = SubstituteChatTexts(localizedTexts, GetActionText(action, 0), triggeringName);
		target->AsUnit().ChatSay(text, &localizedTexts);

		// Optional voice line, heard as far as the chat line is
		if (action.data_size() > 0)
		{
			PlaySoundEntry(action.data(0), target, GameUnitS::SayRange);
		}
	}

	void TriggerHandler::HandleYell(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			WLOG("TRIGGER_ACTION_YELL: No target found, action will be ignored");
			return;
		}

		auto* world = GetWorldInstance(target);
		if (!world)
		{
			return;
		}

		// Verify that "target" extends GameUnit class
		if (!target->IsUnit())
		{
			WLOG("TRIGGER_ACTION_YELL: Needs a unit target, but target is no unit - action ignored");
			return;
		}

		const auto triggeringUnit = context.triggeringUnit.lock();
		const String triggeringName = triggeringUnit ? triggeringUnit->GetName() : String();

		auto localizedTexts = action.texts_loc();
		const String text = SubstituteChatTexts(localizedTexts, GetActionText(action, 0), triggeringName);
		target->AsUnit().ChatYell(text, &localizedTexts);

		// Optional voice line, heard as far as the chat line is
		if (action.data_size() > 0)
		{
			PlaySoundEntry(action.data(0), target, GameUnitS::YellRange);
		}
	}

	void TriggerHandler::HandleEmote(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			WLOG("TRIGGER_ACTION_EMOTE: No target found, action will be ignored");
			return;
		}

		auto* world = GetWorldInstance(target);
		if (!world)
		{
			return;
		}

		// Verify that "target" extends GameUnit class
		if (!target->IsUnit())
		{
			WLOG("TRIGGER_ACTION_EMOTE: Needs a unit target, but target is no unit - action ignored");
			return;
		}

		const auto triggeringUnit = context.triggeringUnit.lock();
		const String triggeringName = triggeringUnit ? triggeringUnit->GetName() : String();

		auto localizedTexts = action.texts_loc();
		const String text = SubstituteChatTexts(localizedTexts, GetActionText(action, 0), triggeringName);
		target->AsUnit().ChatEmote(text, &localizedTexts);

		// Optional sound, heard as far as the emote text is
		if (action.data_size() > 0)
		{
			PlaySoundEntry(action.data(0), target, GameUnitS::EmoteRange);
		}
	}

	void TriggerHandler::HandleSetWorldObjectState(const proto::TriggerAction& action, TriggerContext& context)
	{
		auto* world = GetWorldInstance(context);
		if (!world)
		{
			ELOG("TRIGGER_ACTION_SET_WORLD_OBJECT_STATE: No world instance");
			return;
		}

		if (action.target() != trigger_action_target::NamedWorldObject || action.targetname().empty())
		{
			WLOG("TRIGGER_ACTION_SET_WORLD_OBJECT_STATE: Invalid target (requires NamedWorldObject with name)");
			return;
		}

		auto* spawner = world->FindObjectSpawner(action.targetname());
		if (!spawner)
		{
			WLOG("TRIGGER_ACTION_SET_WORLD_OBJECT_STATE: Could not find object spawner '" << action.targetname() << "'");
			return;
		}

		const uint32 newState = GetActionData(action, 0);
		for (auto& obj : spawner->getSpawnedObjects())
		{
			// Route through the state choke point so door collision stays in sync and
			// auto close is armed, exactly like player-driven state changes.
			obj->SetObjectState(newState);
		}

		DLOG("TRIGGER_ACTION_SET_WORLD_OBJECT_STATE: Set state to " << newState << " for spawner '" << action.targetname() << "'");
	}

	void TriggerHandler::HandleSetSpawnState(const proto::TriggerAction& action, TriggerContext& context)
	{
		auto world = GetWorldInstance(context);
		if (!world)
		{
			return;
		}

		if ((action.target() != trigger_action_target::NamedCreature && action.target() != trigger_action_target::NamedWorldObject) ||
			action.targetname().empty())
		{
			WLOG("TRIGGER_ACTION_SET_SPAWN_STATE: Invalid target");
			return;
		}

		if (action.target() == trigger_action_target::NamedCreature)
		{
			auto* spawner = world->FindCreatureSpawner(action.targetname());
			if (!spawner)
			{
				WLOG("TRIGGER_ACTION_SET_SPAWN_STATE: Could not find named creature spawner");
				return;
			}

			const bool isActive = (GetActionData(action, 0) != 0);
			spawner->SetState(isActive);

			// Asked to, send the creatures at whoever caused this, e.g. the courier walking into an ambush.
			// Posted, because this trigger may run inside the AI of the unit that raised it.
			if (isActive && GetActionData(action, 2) != 0)
			{
				world->GetUniverse().Post([world, spawner, weakTriggering = context.triggeringUnit]()
					{
						if (const auto triggering = weakTriggering.lock(); triggering && triggering->GetWorldInstance() == world)
						{
							EngageSpawnedCreatures(*world, *spawner, *triggering);
						}
					});
			}

			// Deactivating only stops further spawns. Asked to, also take away the creatures that
			// are out right now, e.g. a market trader going home for the night.
			if (!isActive && GetActionData(action, 1) != 0)
			{
				const auto creatures = spawner->GetCreatures();
				for (const auto& creature : creatures)
				{
					if (creature->IsInCombat())
					{
						continue;
					}

					std::weak_ptr<GameObjectS> weak(creature);
					world->GetUniverse().Post([weak]()
						{
							if (const auto strong = weak.lock())
							{
								if (auto* creatureWorld = strong->GetWorldInstance())
								{
									creatureWorld->RemoveGameObject(*strong);
								}
							}
						});
				}
			}
		}
		else
		{
			auto* spawner = world->FindObjectSpawner(action.targetname());
			if (!spawner)
			{
				WLOG("TRIGGER_ACTION_SET_SPAWN_STATE: Could not find named object spawner");
				return;
			}

			const bool isActive = (GetActionData(action, 0) != 0);
			spawner->SetState(isActive);
		}
	}

	void TriggerHandler::HandleSetRespawnState(const proto::TriggerAction& action, TriggerContext& context)
	{
		auto world = GetWorldInstance(context);
		if (!world)
		{
			return;
		}

		if ((action.target() != trigger_action_target::NamedCreature && action.target() != trigger_action_target::NamedWorldObject) ||
			action.targetname().empty())
		{
			WLOG("TRIGGER_ACTION_SET_RESPAWN_STATE: Invalid target");
			return;
		}

		if (action.target() == trigger_action_target::NamedCreature)
		{
			auto* spawner = world->FindCreatureSpawner(action.targetname());
			if (!spawner)
			{
				WLOG("TRIGGER_ACTION_SET_RESPAWN_STATE: Could not find named creature spawner");
				return;
			}

			const bool isEnabled = (GetActionData(action, 0) == 0 ? false : true);
			spawner->SetRespawn(isEnabled);
		}
		else
		{
			auto* spawner = world->FindObjectSpawner(action.targetname());
			if (!spawner)
			{
				WLOG("TRIGGER_ACTION_SET_RESPAWN_STATE: Could not find named object spawner");
				return;
			}

			const bool isEnabled = (GetActionData(action, 0) != 0);
			spawner->SetRespawn(isEnabled);
		}
	}

	void TriggerHandler::HandleCastSpell(const proto::TriggerAction& action, TriggerContext& context)
	{
		// Determine caster
		GameObjectS* caster = GetActionTarget(action, context);
		if (!caster)
		{
			ELOG("TRIGGER_ACTION_CAST_SPELL: No valid target found");
			return;
		}
		if (!caster->IsUnit())
		{
			ELOG("TRIGGER_ACTION_CAST_SPELL: Caster has to be a unit");
			return;
		}

		// Resolve spell id
		const auto* spell = m_project.spells.getById(GetActionData(action, 0));
		if (!spell)
		{
			ELOG("TRIGGER_ACTION_CAST_SPELL: Invalid spell index or spell not found");
			return;
		}

		// Determine spell target
		uint32 dataTarget = GetActionData(action, 1);
		GameObjectS* target = nullptr;
		switch (dataTarget)
		{
		case trigger_spell_cast_target::Caster:
			target = caster;
			break;
		case trigger_spell_cast_target::CurrentTarget:
			// Type of caster already checked above
			target = caster->AsUnit().GetVictim();
			break;
		case trigger_spell_cast_target::TriggeringUnit:
			target = context.triggeringUnit.lock().get();
			break;
		default:
			ELOG("TRIGGER_ACTION_CAST_SPELL: Invalid spell cast target value of " << dataTarget);
			return;
		}

		if (!target)
		{
			// Do a warning here because this could also happen when the caster simply has no target, which
			// is not always a bug, but could sometimes be intended behaviour (maybe we want to turn off this warning later).
			WLOG("TRIGGER_ACTION_CAST_SPELL: Could not find target");
			return;
		}

		DLOG("Make unit " << log_hex_digit(caster->GetGuid()) << " cast spell " << log_hex_digit(spell->id()) << " on target " << log_hex_digit(target->GetGuid()));

		// Create spell target map and cast that spell
		SpellTargetMap targetMap;
		if (target->IsUnit())
		{
			targetMap.SetTargetMap(spell_cast_target_flags::Unit);
			targetMap.SetUnitTarget(target->GetGuid());
		}
		
		auto& casterUnit = caster->AsUnit();

		// Face the target, for the same reason the AI does before its own casts: an in-front
		// requirement on the spell is checked against where the caster is actually looking, and a
		// cast that fails that check is thrown away silently. Triggers reach CastSpell directly
		// rather than through CreatureAICombatState, so the rule does not otherwise reach them.
		//
		// Only when the caster is already fighting this target, though. SetFacing writes the
		// movement info without sending anything (unlike Relocate), and only CreatureAIResetState
		// puts the spawn orientation back, so turning a unit that is not in combat rotates it
		// server-side for the rest of the process with no client ever told. That would hit every
		// trigger cast in the current data: the five innkeeper/trainer "Bind Player" triggers and
		// "Trainer - Reset Talent" all cast at the triggering player from a stationary NPC, and
		// "Low Health - Enrage 30%" targets the caster itself, where GetAngle would return 0 and
		// snap it to face north. A creature fighting its victim is re-faced by its AI anyway, so
		// this only closes the window where a scripted cast lands before the next swing does.
		if (target->IsUnit() && casterUnit.GetVictim() == &target->AsUnit() && CanTurnToFaceTarget(casterUnit))
		{
			casterUnit.SetFacing(casterUnit.GetAngle(*target));
		}

		// Triggers are server-authoritative, so bypass the "unit knows spell" check.
		casterUnit.CastSpell(std::move(targetMap), *spell, spell->casttime(), false, 0, true);
	}

	void TriggerHandler::HandleMoveTo(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_MOVE_TO: No target found, action will be ignored");
			return;
		}

		// Verify that "target" extends GameUnit class
		if (!target->IsUnit())
		{
			WLOG("TRIGGER_ACTION_MOVE_TO: Needs a creature target, but target is no unit - action ignored");
			return;
		}

		auto& mover = reinterpret_cast<GameUnitS*>(target)->GetMover();
		mover.targetReached.connect([target]() {
			// Raise reached target trigger
			reinterpret_cast<GameCreatureS*>(target)->RaiseTrigger(trigger_event::OnReachedTriggeredTarget);

			// This slot shall be executed only once
			current_connection().disconnect();
			});

		mover.MoveTo(
			Vector3(
				static_cast<float>(GetActionData(action, 0)),
				static_cast<float>(GetActionData(action, 1)),
				static_cast<float>(GetActionData(action, 2))
			),
			0.0f
		);
	}

	void TriggerHandler::HandleSetCombatMovement(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_SET_COMBAT_MOVEMENT: No target found, action will be ignored");
			return;
		}

		// Verify that "target" extends GameUnit class
		if (!target->IsUnit())
		{
			WLOG("TRIGGER_ACTION_SET_COMBAT_MOVEMENT: Needs a unit target, but target is no creature - action ignored");
			return;
		}

		// Update combat movement setting
		reinterpret_cast<GameCreatureS*>(target)->SetCombatMovement(
			GetActionData(action, 0) != 0);
	}

	void TriggerHandler::HandleStopAutoAttack(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_STOP_AUTO_ATTACK: No target found, action will be ignored");
			return;
		}

		// Verify that "target" extends GameUnit class
		if (!target->IsUnit())
		{
			WLOG("TRIGGER_ACTION_STOP_AUTO_ATTACK: Needs a unit target - action ignored");
			return;
		}

		// Stop auto attack
		reinterpret_cast<GameUnitS*>(target)->StopAttack();
	}

	void TriggerHandler::HandleCancelCast(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_CANCEL_CAST: No target found, action will be ignored");
			return;
		}

		// Verify that "target" extends GameUnit class
		if (!target->IsUnit())
		{
			WLOG("TRIGGER_ACTION_CANCEL_CAST: Needs a unit target - action ignored");
			return;
		}

		reinterpret_cast<GameUnitS*>(target)->CancelCast(spell_interrupt_flags::Any);
	}

	void TriggerHandler::HandleSetStandState(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_SET_STAND_STATE: No target found, action will be ignored");
			return;
		}

		// Verify that "target" extends GameUnit class
		if (!target->IsUnit())
		{
			WLOG("TRIGGER_ACTION_SET_STAND_STATE: Needs a unit target - action ignored");
			return;
		}

		const uint32 standState = GetActionData(action, 0);
		if (standState >= unit_stand_state::Count_)
		{
			WLOG("TRIGGER_ACTION_SET_STAND_STATE: Invalid stand state " << standState << " - action ignored");
			return;
		}

		target->AsUnit().SetStandState(static_cast<unit_stand_state::Type>(standState));
	}

	void TriggerHandler::HandleSetVirtualEquipmentSlot(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_SET_VIRTUAL_EQUIPMENT_SLOT: No target found, action will be ignored");
			return;
		}

		if (!target->IsUnit())
		{
			WLOG("TRIGGER_ACTION_SET_VIRTUAL_EQUIPMENT_SLOT: Needs a unit target - action ignored");
			return;
		}

		const uint32 slot = GetActionData(action, 0);
		const uint32 displayId = GetActionData(action, 1);

		if (slot >= 3)
		{
			WLOG("TRIGGER_ACTION_SET_VIRTUAL_EQUIPMENT_SLOT: Invalid slot " << slot << " (must be 0-2)");
			return;
		}

		static const uint16 virtualItemFields[] =
		{
			object_fields::VirtualItem0,
			object_fields::VirtualItem1,
			object_fields::VirtualItem2
		};

		target->AsUnit().Set<uint32>(virtualItemFields[slot], displayId);
		DLOG("TRIGGER_ACTION_SET_VIRTUAL_EQUIPMENT_SLOT: Set slot " << slot << " displayId=" << displayId);
	}

	void TriggerHandler::HandleSetPhase(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_SET_PHASE: No target found, action will be ignored");
			return;
		}

		if (!target->IsUnit())
		{
			WLOG("TRIGGER_ACTION_SET_PHASE: Needs a unit target - action ignored");
			return;
		}

		const uint32 phase = GetActionData(action, 0);
		auto* creature = reinterpret_cast<GameCreatureS*>(target);
		if (!creature->SetCombatPhase(phase))
		{
			WLOG("TRIGGER_ACTION_SET_PHASE: Target has no active combat script");
			return;
		}

		DLOG("TRIGGER_ACTION_SET_PHASE: Set combat phase to " << phase);
	}

	void TriggerHandler::HandleSetSpellCooldown(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_SET_SPELL_COOLDOWN: No target found, action will be ignored");
			return;
		}

		// Verify that "target" extends GameUnit class
		if (!target->IsUnit())
		{
			WLOG("TRIGGER_ACTION_SET_SPELL_COOLDOWN: Needs a unit target - action ignored");
			return;
		}

		reinterpret_cast<GameUnitS*>(target)->SetCooldown(GetActionData(action, 0), GetActionData(action, 1));
	}

	void TriggerHandler::HandleQuestKillCredit(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_QUEST_KILL_CREDIT: No target found, action will be ignored");
			return;
		}

		// Verify that "target" extends GameCharacter class
		if (!target->IsPlayer())
		{
			WLOG("TRIGGER_ACTION_QUEST_KILL_CREDIT: Needs a player target - action ignored");
			return;
		}

		uint32 entryId = GetActionData(action, 0);
		if (!entryId)
		{
			WLOG("TRIGGER_ACTION_QUEST_KILL_CREDIT: Needs a valid unit entry - action ignored");
			return;
		}

		const auto* entry = target->GetProject().units.getById(entryId);
		if (!entry)
		{
			WLOG("TRIGGER_ACTION_QUEST_KILL_CREDIT: Unknown unit id " << entryId << " - action ignored");
			return;
		}

		if (!context.owner)
		{
			WLOG("TRIGGER_ACTION_QUEST_KILL_CREDIT: Unknown trigger owner (this is most likely due to a wrong assigned trigger! Assign it to a unit)");
			return;
		}

		target->AsPlayer().OnQuestKillCredit(context.owner->GetGuid(), *entry);
	}

	void TriggerHandler::HandleQuestEventOrExploration(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_QUEST_EVENT_OR_EXPLORATION: No target found, action will be ignored");
			return;
		}

		// Verify that "target" extends GameCharacter class
		if (!target->IsPlayer())
		{
			WLOG("TRIGGER_ACTION_QUEST_EVENT_OR_EXPLORATION: Needs a player target - action ignored");
			return;
		}

		uint32 questId = GetActionData(action, 0);
		target->AsPlayer().CompleteQuest(questId);
	}

	void TriggerHandler::HandleQuestExplorationCredit(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_QUEST_EXPLORATION_CREDIT: No target found, action will be ignored");
			return;
		}

		if (!target->IsPlayer())
		{
			WLOG("TRIGGER_ACTION_QUEST_EXPLORATION_CREDIT: Needs a player target - action ignored");
			return;
		}

		const uint32 questId = GetActionData(action, 0);
		target->AsPlayer().OnQuestExploration(questId);
	}

	void TriggerHandler::HandleQuestFailQuest(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_QUEST_FAIL_QUEST: No target found, action will be ignored");
			return;
		}

		if (!target->IsPlayer())
		{
			WLOG("TRIGGER_ACTION_QUEST_FAIL_QUEST: Needs a player target - action ignored");
			return;
		}

		const uint32 questId = GetActionData(action, 0);

		// FailQuest is a no-op for players that do not have the quest in their quest log.
		target->AsPlayer().FailQuest(questId);
	}

	void TriggerHandler::HandleSetFollowTarget(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_SET_FOLLOW_TARGET: No target found, action will be ignored");
			return;
		}

		auto* creature = dynamic_cast<GameCreatureS*>(target);
		if (!creature)
		{
			WLOG("TRIGGER_ACTION_SET_FOLLOW_TARGET: Needs a creature target - action ignored");
			return;
		}

		const auto followedUnit = context.triggeringUnit.lock();
		if (!followedUnit)
		{
			WLOG("TRIGGER_ACTION_SET_FOLLOW_TARGET: No triggering unit to follow - action ignored");
			return;
		}

		if (followedUnit.get() == creature)
		{
			WLOG("TRIGGER_ACTION_SET_FOLLOW_TARGET: Creature cannot follow itself - check the action's target configuration");
			return;
		}

		// Data: optional follow distance in tenths of a world unit (0 = default 2.5).
		const int32 distanceTenths = GetActionData(action, 0);
		const float followDistance = distanceTenths > 0 ? static_cast<float>(distanceTenths) * 0.1f : 2.5f;

		creature->SetFollowedUnit(followedUnit, followDistance);
	}

	void TriggerHandler::HandleClearFollowTarget(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_CLEAR_FOLLOW_TARGET: No target found, action will be ignored");
			return;
		}

		auto* creature = dynamic_cast<GameCreatureS*>(target);
		if (!creature)
		{
			WLOG("TRIGGER_ACTION_CLEAR_FOLLOW_TARGET: Needs a creature target - action ignored");
			return;
		}

		creature->ClearFollowedUnit();
	}

	void TriggerHandler::HandlePlayEmote(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr || !target->IsUnit())
		{
			WLOG("TRIGGER_ACTION_PLAY_EMOTE: Needs a unit target - action ignored");
			return;
		}

		const auto* emote = m_project.emotes.getById(static_cast<uint32>(GetActionData(action, 0)));
		if (emote == nullptr || emote->emotetype() != emote_type::OneShot)
		{
			ELOG("TRIGGER_ACTION_PLAY_EMOTE: " << GetActionData(action, 0) << " is not a one-shot emote");
			return;
		}

		if (target->AsUnit().IsAlive())
		{
			target->AsUnit().NotifyEmote(emote->id());
		}
	}

	void TriggerHandler::HandleTurn(const proto::TriggerAction& action, TriggerContext& context)
	{
		auto* creature = dynamic_cast<GameCreatureS*>(GetActionTarget(action, context));
		if (creature == nullptr)
		{
			WLOG("TRIGGER_ACTION_TURN: Needs a creature target - action ignored");
			return;
		}

		if (GetActionData(action, 0) != 0)
		{
			creature->TurnToHomeFacing();
			return;
		}

		if (const auto triggeringUnit = context.triggeringUnit.lock())
		{
			creature->TurnTowards(*triggeringUnit);
		}
	}

	void TriggerHandler::HandlePlaySpellVisual(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_PLAY_SPELL_VISUAL: No target found, action will be ignored");
			return;
		}

		const int32 visualizationId = GetActionData(action, 0);
		if (visualizationId <= 0)
		{
			ELOG("TRIGGER_ACTION_PLAY_SPELL_VISUAL: Missing or invalid visualization id");
			return;
		}

		// The event defaults to IMPACT, which is the one-shot slot every non-spell visual should
		// use: the cast/aura events expect a matching lifecycle event to clean up after them, and
		// nothing raises those for a visual played this way.
		const int32 visualEvent = action.data_size() > 1
			? GetActionData(action, 1)
			: static_cast<int32>(proto::IMPACT);
		if (visualEvent < 0 || visualEvent > static_cast<int32>(proto::AURA_IDLE))
		{
			ELOG("TRIGGER_ACTION_PLAY_SPELL_VISUAL: Event " << visualEvent << " out of range");
			return;
		}

		auto* unit = dynamic_cast<GameUnitS*>(target);
		if (!unit)
		{
			WLOG("TRIGGER_ACTION_PLAY_SPELL_VISUAL: Needs a unit target - action ignored");
			return;
		}

		unit->NotifyPlaySpellVisual(static_cast<uint32>(visualizationId), static_cast<uint8>(visualEvent));
	}

	void TriggerHandler::HandleSetVariable(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_SET_VARIABLE: No target found, action will be ignored");
			return;
		}

		// Get variable
		uint32 entryId = GetActionData(action, 0);
		if (entryId == 0)
		{
			WLOG("TRIGGER_ACTION_SET_VARIABLE: Needs a valid variable entry - action ignored");
			return;
		}

		const auto* entry = target->GetProject().variables.getById(entryId);
		if (!entry)
		{
			WLOG("TRIGGER_ACTION_SET_VARIABLE: Unknown variable id " << entryId << " - action ignored");
			return;
		}

		// Determine variable type
		switch (entry->data_case())
		{
			// TODO
		case proto::VariableEntry::kIntvalue:
		case proto::VariableEntry::kLongvalue:
		case proto::VariableEntry::kFloatvalue:
		{
			target->SetVariable(entryId, static_cast<int64>(GetActionData(action, 1)));
			break;
		}
		case proto::VariableEntry::kStringvalue:
		{
			target->SetVariable(entryId, GetActionText(action, 0));
			break;
		}
		}
	}

	void TriggerHandler::HandleDismount(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_DISMOUNT: No target found, action will be ignored");
			return;
		}

		if (!target->IsUnit())
		{
			WLOG("TRIGGER_ACTION_DISMOUNT: Needs a unit target - action ignored");
			return;
		}

		target->AsUnit().Set<uint32>(object_fields::MountDisplayId, 0);
		DLOG("TRIGGER_ACTION_DISMOUNT: Cleared mount display");
	}

	void TriggerHandler::HandleSetMount(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_SET_MOUNT: No target found, action will be ignored");
			return;
		}

		if (!target->IsUnit())
		{
			WLOG("TRIGGER_ACTION_SET_MOUNT: Needs a unit target - action ignored");
			return;
		}

		const uint32 mountDisplayId = GetActionData(action, 0);
		target->AsUnit().Set<uint32>(object_fields::MountDisplayId, mountDisplayId);
		DLOG("TRIGGER_ACTION_SET_MOUNT: Set mount display " << mountDisplayId);
	}

	void TriggerHandler::HandleDespawn(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_DESPAWN: No target found, action will be ignored");
			return;
		}

		const bool isWorldObject = target->GetTypeId() == ObjectTypeId::Object;
		if (target->IsPlayer() || (!target->IsUnit() && !isWorldObject))
		{
			ELOG("TRIGGER_ACTION_DESPAWN: Target has to be a creature or world object");
			return;
		}

		auto* world = target->GetWorldInstance();
		if (!world)
		{
			ELOG("TRIGGER_ACTION_DESPAWN: Target isn't spawned right now");
			return;
		}

		// Remove object in next world tick
		auto strong = target->shared_from_this();
		std::weak_ptr<GameObjectS> weak(strong);
		world->GetUniverse().Post([weak]() {
			auto strong = weak.lock();
			if (strong)
			{
				auto* world = strong->GetWorldInstance();
				if (world)
					world->RemoveGameObject(*strong);
			}
			});
	}

	void TriggerHandler::HandleTeleport(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_TELEPORT: No target found, action will be ignored");
			return;
		}

		if (!target->IsPlayer())
		{
			ELOG("TRIGGER_ACTION_TELEPORT: Target has to be a player");
			return;
		}

		auto* world = target->GetWorldInstance();
		if (!world)
		{
			ELOG("TRIGGER_ACTION_TELEPORT: Target isn't spawned right now");
			return;
		}

		const uint32 map = GetActionData(action, 0);
		// Coordinates are signed: most of the world lies at negative x or z.
		const float x = static_cast<float>(GetActionData(action, 1));
		const float y = static_cast<float>(GetActionData(action, 2));
		const float z = static_cast<float>(GetActionData(action, 3));
		const Radian facing = Degree(static_cast<float>(GetActionData(action, 4)));

		// Remove object in next world tick
		auto strong = std::static_pointer_cast<GamePlayerS>(target->shared_from_this());
		std::weak_ptr weak(strong);
		world->GetUniverse().Post([weak, map, x, y, z, facing]() {
			const auto strong = weak.lock();
			if (strong)
			{
				auto* world = strong->GetWorldInstance();
				if (world)
				{
					strong->Teleport(map, Vector3(x, y, z), facing);
				}
			}
			});
	}

	bool TriggerHandler::CheckInCombatFlag(const proto::TriggerEntry& entry, const GameObjectS* owner)
	{
		if (entry.flags() & trigger_flags::OnlyInCombat)
		{
			if (owner)
			{
				if (owner->IsUnit())
				{
					if (!owner->AsUnit().IsInCombat())
					{
						// Stop trigger execution here
						return false;
					}
				}
			}
			else
			{
				// Stop trigger execution here
				return false;
			}
		}

		return true;
	}

	bool TriggerHandler::CheckOwnerAliveFlag(const proto::TriggerEntry& entry, const GameObjectS* owner)
	{
		if (entry.flags() & trigger_flags::AbortOnOwnerDeath)
		{
			if (owner)
			{
				if (owner->IsUnit())
				{
					if (!owner->AsUnit().IsAlive())
					{
						// Stop trigger execution here
						return false;
					}
				}
			}
			else
			{
				// Stop trigger execution here
				return false;
			}
		}

		return true;
	}

	int32 TriggerHandler::GetActionData(const proto::TriggerAction& action, uint32 index) const
	{
		// Return default value (0) if not enough data provided
		if (static_cast<int>(index) >= action.data_size())
			return 0;

		return action.data(index);
	}

	const String& TriggerHandler::GetActionText(const proto::TriggerAction& action, uint32 index) const
	{
		// Return default string (empty) if not enough data provided
		if (static_cast<int>(index) >= action.texts_size())
		{
			static String invalidString = "<INVALID_TEXT>";
			return invalidString;
		}

		return action.texts(index);
	}

	void TriggerHandler::OnWorldInstanceDestroyed(const InstanceId instanceId)
	{
		// Regression note: TriggerHandler outlives world instances (it is program-scoped, while
		// non-persistent dungeon instances are destroyed at runtime). A delayed continuation
		// firing after its instance was gone dereferenced the stale context.world pointer during
		// named-target resolution / GetPlayersInWorld — same crash class as the dangling-owner
		// bug fixed in 16b6d894. Dropping the countdowns here cancels their pending timers.
		for (auto it = m_delays.begin(); it != m_delays.end();)
		{
			if (it->boundToWorld && it->worldInstanceId == instanceId)
			{
				it = m_delays.erase(it);
			}
			else
			{
				++it;
			}
		}

		m_soundRepetitions.remove_if([instanceId](const SoundRepetition& repetition)
			{
				return repetition.worldInstanceId == instanceId;
			});
	}

	WorldInstance* TriggerHandler::GetWorldInstance(GameObjectS* owner) const
	{
		WorldInstance* world = nullptr;
		if (owner)
		{
			world = owner->GetWorldInstance();
		}

		if (!world)
		{
			ELOG("Could not get world instance - action will be ignored.");
		}

		return world;
	}

	WorldInstance* TriggerHandler::GetWorldInstance(TriggerContext& context) const
	{
		// Prefer the explicit world instance from the context. This is set even when there is no
		// owner (e.g. for map-instance-global triggers), allowing named target/spawner resolution.
		WorldInstance* world = context.world;
		if (!world && context.owner)
		{
			world = context.owner->GetWorldInstance();
		}

		if (!world)
		{
			ELOG("Could not get world instance - action will be ignored.");
		}

		return world;
	}

	void TriggerHandler::HandlePlaySound(const proto::TriggerAction& action, TriggerContext& context)
	{
		const uint32 soundId = static_cast<uint32>(GetActionData(action, 0));
		if (soundId == 0 || !m_project.sounds.getById(soundId))
		{
			ELOG("TRIGGER_ACTION_PLAY_SOUND: Unknown sound entry " << soundId);
			return;
		}

		WorldInstance* world = GetWorldInstance(context);
		if (!world)
		{
			return;
		}

		const Vector3 position(
			static_cast<float>(GetActionData(action, 1)),
			static_cast<float>(GetActionData(action, 2)),
			static_cast<float>(GetActionData(action, 3)));
		const float radius = static_cast<float>(GetActionData(action, 4));
		if (radius <= 0.0f)
		{
			ELOG("TRIGGER_ACTION_PLAY_SOUND: Radius must be greater than zero");
			return;
		}

		// Count: 1 by default, -1 strikes the hour of the instance's time of day
		const int32 countData = action.data_size() > 5 ? GetActionData(action, 5) : 1;
		uint32 count = 1;
		if (countData == -1)
		{
			count = GetClockStrikeCount(world->GetGameTime().GetTargetTime());
		}
		else if (countData > 0)
		{
			count = static_cast<uint32>(countData);
		}

		constexpr int32 DefaultInterval = 3000;
		const int32 intervalData = action.data_size() > 6 ? GetActionData(action, 6) : DefaultInterval;
		const GameTime interval = static_cast<GameTime>(intervalData > 0 ? intervalData : DefaultInterval);

		PlaySoundAtPosition(*world, soundId, position, radius);
		if (count <= 1)
		{
			return;
		}

		// Repetitions that have played out are dropped here rather than from their own timer
		// callback, which must not destroy the Countdown that is calling it.
		m_soundRepetitions.remove_if([](const SoundRepetition& repetition)
			{
				return repetition.remaining == 0;
			});

		SoundRepetition& repetition = m_soundRepetitions.emplace_back();
		repetition.countdown = std::make_unique<Countdown>(m_timers);
		repetition.worldInstanceId = world->GetId();
		repetition.world = world;
		repetition.soundId = soundId;
		repetition.position = position;
		repetition.radius = radius;
		repetition.remaining = count - 1;
		repetition.interval = interval;

		// std::list keeps the element's address stable, and OnWorldInstanceDestroyed drops the
		// entry (cancelling the timer) before its world pointer could dangle.
		SoundRepetition* repetitionPtr = &repetition;
		repetition.countdown->ended.connect([this, repetitionPtr]()
			{
				// Look for listeners anew: whoever entered the radius since the last one hears this one
				PlaySoundAtPosition(*repetitionPtr->world, repetitionPtr->soundId, repetitionPtr->position, repetitionPtr->radius);

				if (--repetitionPtr->remaining > 0)
				{
					repetitionPtr->countdown->SetEnd(GetAsyncTimeMs() + repetitionPtr->interval);
				}
			});
		repetition.countdown->SetEnd(GetAsyncTimeMs() + interval);
	}

	uint32 TriggerHandler::PlaySoundAtPosition(WorldInstance& world, const uint32 sound, const Vector3& position, const float radius)
	{
		const float radiusSquared = radius * radius;

		uint32 listeners = 0;
		world.ForEachObject([&](GameObjectS& obj)
			{
				if (!obj.IsPlayer() || (obj.GetPosition() - position).GetSquaredLength() > radiusSquared)
				{
					return true;
				}

				if (const auto player = m_playerManager.GetPlayerByCharacterGuid(obj.GetGuid()))
				{
					player->SendPlaySound(sound, position);
					++listeners;
				}
				return true;
			});

		return listeners;
	}

	bool TriggerHandler::PlaySoundEntry(const uint32 sound, GameObjectS* source, const float range)
	{
		if (sound == 0 || source == nullptr)
		{
			return false;
		}

		WorldInstance* world = GetWorldInstance(source);
		if (!world)
		{
			return false;
		}

		const Vector3 position = source->GetPosition();
		const float rangeSquared = range * range;
		const uint64 sourceGuid = source->GetGuid();

		// Not GetPlayersInWorld: that skips dead players, and a wiped group should still hear the
		// boss gloat over them.
		bool sent = false;
		world->ForEachObject([&](GameObjectS& obj)
			{
				if (!obj.IsPlayer() || (obj.GetPosition() - position).GetSquaredLength() > rangeSquared)
				{
					return true;
				}

				if (const auto player = m_playerManager.GetPlayerByCharacterGuid(obj.GetGuid()))
				{
					player->SendPlaySound(sound, sourceGuid, position);
					sent = true;
				}
				return true;
			});

		return sent;
	}

	GameObjectS* TriggerHandler::GetActionTarget(const proto::TriggerAction& action, TriggerContext& context)
	{
		switch (action.target())
		{
		case trigger_action_target::OwningObject:
			return context.owner;
		case trigger_action_target::TriggeringUnit:
			return context.triggeringUnit.lock().get();
		case trigger_action_target::OwningUnitVictim:
			return (context.owner && context.owner->IsUnit() ? context.owner->AsUnit().GetVictim() : nullptr);
		case trigger_action_target::NamedWorldObject:
		{
			auto* world = GetWorldInstance(context);
			if (!world) return nullptr;

			// Need to provide a name
			if (action.targetname().empty()) return nullptr;

			// Find spawner by name and return first spawned object
			auto* spawner = world->FindObjectSpawner(action.targetname());
			if (!spawner) return nullptr;

			return (spawner->getSpawnedObjects().empty() ? nullptr : spawner->getSpawnedObjects()[0].get());
		}
		case trigger_action_target::NamedCreature:
		{
			auto* world = GetWorldInstance(context);
			if (!world) return nullptr;

			// Need to provide a name
			if (action.targetname().empty()) return nullptr;

			// Find it
			auto* spawner = world->FindCreatureSpawner(action.targetname());
			if (!spawner) return nullptr;

			// The corpse of the previous creature may still be around next to the current one
			return spawner->FindPrimaryCreature();
		}
		case trigger_action_target::RandomUnit:
		{
			auto* world = GetWorldInstance(context);
			if (!world) return nullptr;

			// Collect all alive units in the instance and pick one at random. Invisible GMs are
			// observers and must never be picked by scripted encounters.
			std::vector<GameUnitS*> units;
			world->ForEachObject([&units](GameObjectS& obj)
				{
					if (obj.IsUnit() && obj.AsUnit().IsAlive() && !obj.AsUnit().IsGmInvisible())
					{
						units.push_back(&obj.AsUnit());
					}
					return true;
				});

			if (units.empty()) return nullptr;
			std::uniform_int_distribution<size_t> dist(0, units.size() - 1);
			return units[dist(randomGenerator)];
		}
		case trigger_action_target::RandomPlayer:
		{
			auto players = GetPlayersForRandomTarget(context);
			if (players.empty()) return nullptr;
			std::uniform_int_distribution<size_t> dist(0, players.size() - 1);
			return players[dist(randomGenerator)];
		}
		case trigger_action_target::NearestPlayer:
		{
			auto players = GetPlayersInWorld(GetWorldInstance(context));
			if (players.empty() || !context.owner) return nullptr;

			const Vector3 origin = context.owner->GetPosition();
			GameUnitS* nearest = nullptr;
			float nearestSqr = std::numeric_limits<float>::max();
			for (auto* player : players)
			{
				const float distSqr = (player->GetPosition() - origin).GetSquaredLength();
				if (distSqr < nearestSqr)
				{
					nearestSqr = distSqr;
					nearest = player;
				}
			}
			return nearest;
		}
		case trigger_action_target::HighestThreat:
			// The current victim of the owning creature is its highest threat target (tank).
			return (context.owner && context.owner->IsUnit() ? context.owner->AsUnit().GetVictim() : nullptr);
		case trigger_action_target::AllPlayers:
		{
			// Single-target callers get the first player; multi-target callers use ForEachActionTarget.
			auto players = GetPlayersInWorld(GetWorldInstance(context));
			return players.empty() ? nullptr : players[0];
		}
		case trigger_action_target::RandomPlayerNotVictim:
		{
			auto players = GetPlayersForRandomTarget(context);
			const GameUnitS* victim = (context.owner && context.owner->IsUnit()) ? context.owner->AsUnit().GetVictim() : nullptr;
			if (players.size() > 1)
			{
				std::erase(players, victim);
			}

			if (players.empty()) return nullptr;
			std::uniform_int_distribution<size_t> dist(0, players.size() - 1);
			return players[dist(randomGenerator)];
		}
		default:
			WLOG("Unhandled action target " << action.target());
			break;
		}

		return nullptr;
	}

	std::vector<GameUnitS*> TriggerHandler::GetPlayersInWorld(WorldInstance* world, const bool includeObservers) const
	{
		std::vector<GameUnitS*> players;
		if (!world)
		{
			return players;
		}

		world->ForEachObject([&players, includeObservers](GameObjectS& obj)
			{
				if (!obj.IsPlayer() || !obj.AsUnit().IsAlive())
				{
					return true;
				}

				// Invisible GMs observe without influencing the run: no target selection picks them.
				if (includeObservers || !obj.AsUnit().IsGmInvisible())
				{
					players.push_back(&obj.AsUnit());
				}
				return true;
			});

		return players;
	}

	std::vector<GameUnitS*> TriggerHandler::GetPlayersForRandomTarget(TriggerContext& context) const
	{
		WorldInstance* world = GetWorldInstance(context);
		std::vector<GameUnitS*> players = GetPlayersInWorld(world);

		const auto* creature = dynamic_cast<const GameCreatureS*>(context.owner);
		if (world && world->IsPersistent() && creature && creature->IsInCombat())
		{
			std::erase_if(players, [creature](const GameUnitS* player)
				{
					return !creature->IsCombatParticipant(player->GetGuid());
				});
		}

		return players;
	}

	void TriggerHandler::ForEachActionTarget(const proto::TriggerAction& action, TriggerContext& context, const std::function<void(GameObjectS&)>& callback)
	{
		if (action.target() == trigger_action_target::AllPlayers)
		{
			for (auto* player : GetPlayersInWorld(GetWorldInstance(context)))
			{
				callback(*player);
			}
			return;
		}

		if (GameObjectS* target = GetActionTarget(action, context))
		{
			callback(*target);
		}
	}

	void TriggerHandler::HandleSetEncounterState(const proto::TriggerAction& action, TriggerContext& context)
	{
		auto* world = GetWorldInstance(context);
		if (!world)
		{
			ELOG("TRIGGER_ACTION_SET_ENCOUNTER_STATE: No world instance");
			return;
		}

		const uint32 slotId   = static_cast<uint32>(GetActionData(action, 0));
		const uint32 newState = static_cast<uint32>(GetActionData(action, 1));

		if (newState > encounter_state::Fail)
		{
			WLOG("TRIGGER_ACTION_SET_ENCOUNTER_STATE: Invalid state " << newState);
			return;
		}

		world->SetEncounterState(slotId, newState);
		DLOG("TRIGGER_ACTION_SET_ENCOUNTER_STATE: Slot " << slotId << " set to " << newState);
	}

	void TriggerHandler::HandleSummonCreature(const proto::TriggerAction& action, TriggerContext& context)
	{
		WorldInstance* world = GetWorldInstance(context);
		if (!world)
		{
			ELOG("TRIGGER_ACTION_SUMMON_CREATURE: No world instance");
			return;
		}

		const uint32 entryId = static_cast<uint32>(GetActionData(action, 0));
		const auto* unitEntry = m_project.units.getById(entryId);
		if (!unitEntry)
		{
			ELOG("TRIGGER_ACTION_SUMMON_CREATURE: Unknown creature entry " << entryId);
			return;
		}

		// Determine spawn position: explicit coordinates (data 1..3) or the position of the resolved
		// target / owner. All-zero coordinates count as "none given", so that a summon at the owner
		// can still set the despawn time and the attack flag that follow them in the data.
		const bool hasExplicitPosition = action.data_size() >= 4 &&
			(GetActionData(action, 1) != 0 || GetActionData(action, 2) != 0 || GetActionData(action, 3) != 0);

		Vector3 position;
		if (hasExplicitPosition)
		{
			position = Vector3(
				static_cast<float>(GetActionData(action, 1)),
				static_cast<float>(GetActionData(action, 2)),
				static_cast<float>(GetActionData(action, 3)));
		}
		else
		{
			GameObjectS* origin = (action.target() != trigger_action_target::None) ? GetActionTarget(action, context) : nullptr;
			if (!origin)
			{
				origin = context.owner;
			}

			if (!origin)
			{
				ELOG("TRIGGER_ACTION_SUMMON_CREATURE: No spawn position (no explicit coords, no owner/target)");
				return;
			}
			position = origin->GetPosition();
		}

		const uint32 despawnMs = static_cast<uint32>(GetActionData(action, 4));
		const bool attackNearest = (GetActionData(action, 5) != 0);

		// Owner (for OnSummonedUnitDied) and triggering unit (potential aggro target) captured weakly.
		std::weak_ptr<GameObjectS> weakOwner;
		if (context.owner)
		{
			weakOwner = context.owner->shared_from_this();
		}
		std::weak_ptr<GameUnitS> weakTriggering = context.triggeringUnit;

		// World mutations must not happen during the world update tick — defer to the next tick.
		world->GetUniverse().Post([this, world, unitEntry, position, despawnMs, attackNearest, weakOwner, weakTriggering]()
			{
				auto summon = world->CreateTemporaryCreature(*unitEntry, position, 0.0f, 0.0f);
				if (!summon)
				{
					return;
				}
				summon->ClearFieldChanges();
				summon->SetGrantsKillRewards(false);

				GameCreatureS* summonPtr = summon.get();

				// Raise OnSummonedUnitDied on the owner (or as an instance event) when the summon dies.
				summon->killed.connect([world, weakOwner, summonPtr](GameUnitS* /*killer*/)
					{
						if (const auto owner = weakOwner.lock())
						{
							if (owner->IsUnit())
							{
								owner->AsUnit().RaiseTrigger(trigger_event::OnSummonedUnitDied, summonPtr);
								return;
							}
						}

						// Ownerless (instance) summon — raise the event on the instance instead.
						world->RaiseInstanceTrigger(trigger_event::OnSummonedUnitDied, summonPtr);
					});

				world->AddGameObject(*summon);

				if (despawnMs > 0)
				{
					summon->TriggerDespawnTimer(despawnMs);
				}

				// Make the summon hostile to a target so it joins the fight immediately.
				GameUnitS* aggroTarget = nullptr;
				if (const auto triggering = weakTriggering.lock())
				{
					aggroTarget = triggering.get();
				}
				else if (attackNearest)
				{
					auto players = GetPlayersInWorld(world);
					float nearestSqr = std::numeric_limits<float>::max();
					for (auto* player : players)
					{
						const float distSqr = (player->GetPosition() - position).GetSquaredLength();
						if (distSqr < nearestSqr)
						{
							nearestSqr = distSqr;
							aggroTarget = player;
						}
					}
				}

				if (aggroTarget && CanSummonEngage(*world, position, *aggroTarget))
				{
					// Generating threat causes the AI to enter combat with the target.
					summon->threatened(*aggroTarget, 1.0f);
				}
			});
	}

	namespace
	{
		/// Collects the living creatures of one entry that follow the given unit and stand within a
		/// radius of it. Collected up front, because handing a creature in changes its state and
		/// that must not happen while the world is still being walked.
		std::vector<GameCreatureS*> CollectFollowersOf(WorldInstance& world, const GameUnitS& followed, const uint32 entryId, const float radius)
		{
			std::vector<GameCreatureS*> followers;
			const Vector3 center = followed.GetPosition();

			world.ForEachObject([&](GameObjectS& object)
				{
					auto* creature = dynamic_cast<GameCreatureS*>(&object);
					if (creature == nullptr || !creature->IsAlive() || creature->GetEntry().id() != entryId)
					{
						return true;
					}

					const auto followTarget = creature->GetFollowedUnit();
					if (!followTarget || followTarget.get() != &followed)
					{
						return true;
					}

					if ((creature->GetPosition() - center).GetSquaredLength() <= radius * radius)
					{
						followers.push_back(creature);
					}

					return true;
				});

			return followers;
		}
	}

	void TriggerHandler::HandleSetFaction(const proto::TriggerAction& action, TriggerContext& context)
	{
		// The creature whose faction changes is the action target (defaults to the owner).
		GameObjectS* targetObj = (action.target() != trigger_action_target::None) ? GetActionTarget(action, context) : context.owner;
		auto* creature = dynamic_cast<GameCreatureS*>(targetObj);
		if (!creature)
		{
			WLOG("TRIGGER_ACTION_SET_FACTION: Needs a creature target - action ignored");
			return;
		}

		const uint32 factionTemplateId = static_cast<uint32>(GetActionData(action, 0));
		if (factionTemplateId == 0)
		{
			creature->ClearFactionTemplateOverride();
			return;
		}

		if (!creature->SetFactionTemplateOverride(factionTemplateId))
		{
			WLOG("TRIGGER_ACTION_SET_FACTION: Unknown faction template " << factionTemplateId << " - action ignored");
			return;
		}

		// Asked to, pick the fight with whoever caused this, e.g. the player who refused the toll.
		if (GetActionData(action, 1) != 0)
		{
			const auto triggering = context.triggeringUnit.lock();
			if (triggering && triggering.get() != creature && triggering->IsAlive() && creature->IsAlive() &&
				creature->UnitIsEnemy(*triggering))
			{
				// Generating threat causes the AI to enter combat with the target.
				creature->threatened(*triggering, 1.0f);
			}
		}
	}

	void TriggerHandler::HandlePlayCutscene(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr || !target->IsPlayer())
		{
			WLOG("TRIGGER_ACTION_PLAY_CUTSCENE: Needs a player target - action ignored");
			return;
		}

		const uint32 cutsceneId = static_cast<uint32>(GetActionData(action, 0));
		const auto player = m_playerManager.GetPlayerByCharacterGuid(target->GetGuid());
		if (!player)
		{
			return;
		}

		// Refusals (wrong map, in combat, ...) are logged by the player itself where they matter
		player->StartCutscene(cutsceneId);
	}

	void TriggerHandler::HandleDeliverFollowers(const proto::TriggerAction& action, TriggerContext& context)
	{
		GameObjectS* target = GetActionTarget(action, context);
		if (target == nullptr)
		{
			ELOG("TRIGGER_ACTION_DELIVER_FOLLOWERS: No target found, action will be ignored");
			return;
		}

		if (!target->IsPlayer())
		{
			WLOG("TRIGGER_ACTION_DELIVER_FOLLOWERS: Needs a player target - action ignored");
			return;
		}

		const uint32 entryId = static_cast<uint32>(GetActionData(action, 0));
		if (entryId == 0)
		{
			WLOG("TRIGGER_ACTION_DELIVER_FOLLOWERS: Needs a valid unit entry - action ignored");
			return;
		}

		auto* world = target->GetWorldInstance();
		if (!world)
		{
			return;
		}

		const int32 radiusData = GetActionData(action, 1);
		const int32 despawnData = GetActionData(action, 2);
		const float radius = radiusData > 0 ? static_cast<float>(radiusData) : 15.0f;
		const GameTime despawnDelay = despawnData > 0 ? static_cast<GameTime>(despawnData) : 3000;

		GamePlayerS& player = target->AsPlayer();

		const String& emoteText = GetActionText(action, 0);
		const bool hasEmote = !emoteText.empty() && emoteText != "<INVALID_TEXT>";

		const std::vector<GameCreatureS*> followers = CollectFollowersOf(*world, player, entryId, radius);
		DLOG("TRIGGER_ACTION_DELIVER_FOLLOWERS: " << followers.size() << " creature(s) of entry " << entryId
			<< " handed in by player " << log_hex_digit(player.GetGuid()));

		for (GameCreatureS* creature : followers)
		{
			player.OnQuestKillCredit(creature->GetGuid(), creature->GetEntry());

			creature->ClearFollowedUnit();
			if (hasEmote)
			{
				creature->ChatEmote(emoteText, &action.texts_loc());
			}

			creature->TriggerDespawnTimer(despawnDelay);
		}
	}

	void TriggerHandler::HandleTaunt(const proto::TriggerAction& action, TriggerContext& context)
	{
		// The creature to taunt is the action target (defaults to owner).
		GameObjectS* creatureObj = (action.target() != trigger_action_target::None) ? GetActionTarget(action, context) : context.owner;
		if (!creatureObj)
		{
			creatureObj = context.owner;
		}

		auto* creature = dynamic_cast<GameCreatureS*>(creatureObj);
		if (!creature)
		{
			WLOG("TRIGGER_ACTION_TAUNT: Target is not a creature - action ignored");
			return;
		}

		// The taunter is the triggering unit by default.
		GameUnitS* taunter = context.triggeringUnit.lock().get();
		if (!taunter)
		{
			WLOG("TRIGGER_ACTION_TAUNT: No triggering unit to taunt with - action ignored");
			return;
		}

		if (!creature->Taunt(*taunter))
		{
			WLOG("TRIGGER_ACTION_TAUNT: Creature is not in combat - action ignored");
		}
	}

	void TriggerHandler::HandleModifyThreat(const proto::TriggerAction& action, TriggerContext& context)
	{
		// The creature whose threat table is modified is the owner.
		auto* creature = dynamic_cast<GameCreatureS*>(context.owner);
		if (!creature)
		{
			WLOG("TRIGGER_ACTION_MODIFY_THREAT: Owner is not a creature - action ignored");
			return;
		}

		GameObjectS* targetObj = GetActionTarget(action, context);
		if (!targetObj || !targetObj->IsUnit())
		{
			WLOG("TRIGGER_ACTION_MODIFY_THREAT: Needs a unit target - action ignored");
			return;
		}

		const float amount = static_cast<float>(GetActionData(action, 0));
		if (!creature->ModifyThreat(targetObj->AsUnit(), amount))
		{
			WLOG("TRIGGER_ACTION_MODIFY_THREAT: Creature is not in combat - action ignored");
		}
	}

	void TriggerHandler::HandleResetThreat(const proto::TriggerAction& action, TriggerContext& context)
	{
		// The creature whose threat is reset is the action target (defaults to owner).
		GameObjectS* creatureObj = (action.target() != trigger_action_target::None) ? GetActionTarget(action, context) : context.owner;
		if (!creatureObj)
		{
			creatureObj = context.owner;
		}

		auto* creature = dynamic_cast<GameCreatureS*>(creatureObj);
		if (!creature)
		{
			WLOG("TRIGGER_ACTION_RESET_THREAT: Target is not a creature - action ignored");
			return;
		}

		if (!creature->ResetThreat())
		{
			WLOG("TRIGGER_ACTION_RESET_THREAT: Creature is not in combat - action ignored");
		}
	}

	void TriggerHandler::HandleApplyAura(const proto::TriggerAction& action, TriggerContext& context)
	{
		const auto* spell = m_project.spells.getById(GetActionData(action, 0));
		if (!spell)
		{
			ELOG("TRIGGER_ACTION_APPLY_AURA: Invalid spell id");
			return;
		}

		// The caster is the owning unit if any; otherwise the aura is applied as a self-cast.
		GameUnitS* caster = (context.owner && context.owner->IsUnit()) ? &context.owner->AsUnit() : nullptr;

		ForEachActionTarget(action, context, [spell, caster](GameObjectS& obj)
			{
				if (!obj.IsUnit())
				{
					return;
				}

				GameUnitS& unit = obj.AsUnit();
				GameUnitS* effectiveCaster = caster ? caster : &unit;

				SpellTargetMap targetMap;
				targetMap.SetTargetMap(spell_cast_target_flags::Unit);
				targetMap.SetUnitTarget(unit.GetGuid());

				// Instant, cost-free application (no cast time, treated like a proc).
				effectiveCaster->CastSpell(targetMap, *spell, 0, true);
			});
	}

	void TriggerHandler::HandleRemoveAura(const proto::TriggerAction& action, TriggerContext& context)
	{
		const uint32 spellId = static_cast<uint32>(GetActionData(action, 0));
		if (spellId == 0)
		{
			WLOG("TRIGGER_ACTION_REMOVE_AURA: Needs a valid spell id - action ignored");
			return;
		}

		ForEachActionTarget(action, context, [spellId](GameObjectS& obj)
			{
				if (obj.IsUnit())
				{
					obj.AsUnit().RemoveAuraBySpellId(spellId);
				}
			});
	}

	void TriggerHandler::HandleSetInstanceVariable(const proto::TriggerAction& action, TriggerContext& context)
	{
		WorldInstance* world = GetWorldInstance(context);
		if (!world)
		{
			ELOG("TRIGGER_ACTION_SET_INSTANCE_VARIABLE: No world instance");
			return;
		}

		const uint32 key = static_cast<uint32>(GetActionData(action, 0));
		const int64 value = static_cast<int64>(GetActionData(action, 1));
		world->SetInstanceVariable(key, value);
		DLOG("TRIGGER_ACTION_SET_INSTANCE_VARIABLE: Variable " << key << " = " << value);
	}

	void TriggerHandler::HandleBroadcastMessage(const proto::TriggerAction& action, TriggerContext& context)
	{
		WorldInstance* world = GetWorldInstance(context);
		if (!world)
		{
			ELOG("TRIGGER_ACTION_BROADCAST_MESSAGE: No world instance");
			return;
		}

		const String& message = GetActionText(action, 0);
		if (message.empty() || message == "<INVALID_TEXT>")
		{
			WLOG("TRIGGER_ACTION_BROADCAST_MESSAGE: No message text - action ignored");
			return;
		}

		// Deliver the message to every player currently in the instance via their network session,
		// resolved into each recipient's own client locale.
		// Observing GMs still read the encounter's messages.
		for (auto* player : GetPlayersInWorld(world, true))
		{
			const auto connection = m_playerManager.GetPlayerByCharacterGuid(player->GetGuid());
			if (connection)
			{
				connection->SendSystemMessage(GetLocalizedString(message, action.texts_loc(), connection->GetLocale()));
			}
		}
	}

	double TriggerHandler::EvaluateTriggerFunction(
		proto::TriggerFunction func,
		const google::protobuf::RepeatedField<google::protobuf::int64>& funcData,
		TriggerContext& context)
	{
		GameObjectS* owner = context.owner;

		switch (func)
		{
		case proto::Phase:
			if (owner)
			{
				if (const auto* creature = dynamic_cast<GameCreatureS*>(owner))
				{
					return static_cast<double>(creature->GetCombatPhase());
				}
			}
			return 0.0;

		case proto::Health:
			if (owner && owner->IsUnit())
			{
				return static_cast<double>(owner->AsUnit().GetHealth());
			}
			return 0.0;

		case proto::HealthPct:
			if (owner && owner->IsUnit())
			{
				const uint32 maxHp = owner->AsUnit().GetMaxHealth();
				if (maxHp > 0)
				{
					return static_cast<double>(owner->AsUnit().GetHealth()) / static_cast<double>(maxHp) * 100.0;
				}
			}
			return 0.0;

		case proto::Mana:
			if (owner && owner->IsUnit())
			{
				return static_cast<double>(owner->AsUnit().GetPower());
			}
			return 0.0;

		case proto::ManaPct:
			if (owner && owner->IsUnit())
			{
				const uint32 maxPower = owner->AsUnit().GetMaxPower();
				if (maxPower > 0)
				{
					return static_cast<double>(owner->AsUnit().GetPower()) / static_cast<double>(maxPower) * 100.0;
				}
			}
			return 0.0;

		case proto::IsInCombat:
			if (owner && owner->IsUnit())
			{
				return owner->AsUnit().IsInCombat() ? 1.0 : 0.0;
			}
			return 0.0;

		case proto::EncounterState:
		{
			const uint32 slotId = funcData.size() > 0 ? static_cast<uint32>(funcData[0]) : 0;
			auto* world = GetWorldInstance(context);
			if (!world)
			{
				return 0.0;
			}
			return static_cast<double>(world->GetEncounterState(slotId));
		}

		case proto::PlayerCount:
		{
			auto* world = GetWorldInstance(context);
			return world ? static_cast<double>(world->GetPlayerCount()) : 0.0;
		}

		case proto::TargetHealthPct:
			if (owner && owner->IsUnit())
			{
				if (GameUnitS* victim = owner->AsUnit().GetVictim())
				{
					const uint32 maxHp = victim->GetMaxHealth();
					if (maxHp > 0)
					{
						return static_cast<double>(victim->GetHealth()) / static_cast<double>(maxHp) * 100.0;
					}
				}
			}
			return 0.0;

		case proto::HasAura:
		{
			const uint32 spellId = funcData.size() > 0 ? static_cast<uint32>(funcData[0]) : 0;
			if (spellId != 0 && owner && owner->IsUnit())
			{
				return owner->AsUnit().HasAuraSpell(spellId) ? 1.0 : 0.0;
			}
			return 0.0;
		}

		case proto::RandomValue:
		{
			// FunctionData: [max] (default 100) or [min, max]. Inclusive.
			int64 minValue = 0;
			int64 maxValue = 100;
			if (funcData.size() >= 2)
			{
				minValue = funcData[0];
				maxValue = funcData[1];
			}
			else if (funcData.size() == 1)
			{
				maxValue = funcData[0];
			}

			if (maxValue < minValue)
			{
				std::swap(minValue, maxValue);
			}

			std::uniform_int_distribution<int64> dist(minValue, maxValue);
			return static_cast<double>(dist(randomGenerator));
		}

		case proto::InstanceVariable:
		{
			const uint32 key = funcData.size() > 0 ? static_cast<uint32>(funcData[0]) : 0;
			auto* world = GetWorldInstance(context);
			return world ? static_cast<double>(world->GetInstanceVariable(key)) : 0.0;
		}

		case proto::LivingCreatureCount:
		{
			const uint32 entryId = funcData.size() > 0 ? static_cast<uint32>(funcData[0]) : 0;
			if (entryId == 0)
			{
				WLOG("LivingCreatureCount: no unit entry id given, treating as 0");
				return 0.0;
			}

			auto* world = GetWorldInstance(context);
			if (!world)
			{
				return 0.0;
			}

			// Counted from the world every time it is asked. A tally kept in an instance variable
			// would drift, because SetInstanceVariable can only assign absolute values and there is
			// no hook that reliably fires for every way a summon can leave.
			uint32 livingCount = 0;
			world->ForEachObject([entryId, &livingCount](const GameObjectS& object)
				{
					const auto* creature = dynamic_cast<const GameCreatureS*>(&object);
					if (creature != nullptr && creature->IsAlive() && creature->GetEntry().id() == entryId)
					{
						++livingCount;
					}

					// Keep going; we want the total, not the first match.
					return true;
				});

			return static_cast<double>(livingCount);
		}

		case proto::HourOfDay:
		{
			// The authoritative clock, not the blended one, so a settime transition does not make
			// the town flip back and forth while the sky sweeps to the new time.
			auto* world = GetWorldInstance(context);
			return world ? static_cast<double>(GetHourOfDay(world->GetGameTime().GetTargetTime())) : 0.0;
		}

		case proto::QuestStatus:
		{
			// FunctionData: [questId]. The quest status (quest_status::Type) of the player who raised
			// the trigger, or of the owner if that is a player, or of the player a creature owner
			// is escorting (SetFollowTarget), so an OnTimer trigger can notice an abandoned escort.
			// Without a player this is -1, which matches no status, so a condition on it simply
			// fails.
			const uint32 questId = funcData.size() > 0 ? static_cast<uint32>(funcData[0]) : 0;
			if (questId == 0)
			{
				WLOG("QuestStatus: no quest id given, treating as no status");
				return -1.0;
			}

			const auto triggering = context.triggeringUnit.lock();
			if (triggering && triggering->IsPlayer())
			{
				return static_cast<double>(triggering->AsPlayer().GetQuestStatus(questId));
			}

			if (owner && owner->IsPlayer())
			{
				return static_cast<double>(owner->AsPlayer().GetQuestStatus(questId));
			}

			if (const auto* creature = dynamic_cast<GameCreatureS*>(owner))
			{
				const auto escorted = creature->GetFollowedUnit();
				if (escorted && escorted->IsPlayer())
				{
					return static_cast<double>(escorted->AsPlayer().GetQuestStatus(questId));
				}
			}

			return -1.0;
		}

		case proto::TriggeringUnitInCombat:
		{
			const auto triggering = context.triggeringUnit.lock();
			return (triggering && triggering->IsInCombat()) ? 1.0 : 0.0;
		}

		case proto::PlayerMeetsCondition:
		{
			// FunctionData: [conditionId]
			const uint32 conditionId = funcData.size() > 0 ? static_cast<uint32>(funcData[0]) : 0;
			const auto triggering = context.triggeringUnit.lock();
			const auto* world = GetWorldInstance(context);
			if (conditionId == 0 || !world || !triggering || !triggering->IsPlayer())
			{
				return 0.0;
			}

			return world->GetConditionMgr().PlayerMeetsCondition(triggering->AsPlayer(), conditionId) ? 1.0 : 0.0;
		}

		default:
			WLOG("EvaluateTriggerFunction: Unknown function " << func);
			return 0.0;
		}
	}

	bool TriggerHandler::EvaluateCondition(const proto::TriggerCondition& condition, TriggerContext& context)
	{
		// Logical combinations short-circuit and never touch `operator`: both sides are conditions
		// in their own right, not values to compare. TriggerConditionType has always declared these
		// but nothing carried the choice, so a trigger could only ever be gated on one thing.
		if (condition.type() == proto::AndCondition || condition.type() == proto::OrCondition)
		{
			// A side that is not a condition is silently ignored by the combination below, which is
			// how an authored "A and B" gate can decay into "B alone" without anything to show for
			// it. Warn once per malformed condition — the project outlives the process, so the
			// address is a stable key, and repeating this on every evaluation would drown the log.
			if (!condition.has_leftcondition() || !condition.has_rightcondition())
			{
				static std::set<const proto::TriggerCondition*> warnedConditions;
				if (warnedConditions.insert(&condition).second)
				{
					const char* missing =
						(!condition.has_leftcondition() && !condition.has_rightcondition()) ? "both sides" :
						(!condition.has_leftcondition()) ? "its left side" : "its right side";
					WLOG("EvaluateCondition: " << (condition.type() == proto::AndCondition ? "And" : "Or")
						<< " condition is missing " << missing << "; that is treated as "
						<< (condition.type() == proto::AndCondition ? "passed" : "failed"));
				}
			}

			if (condition.type() == proto::AndCondition)
			{
				return (!condition.has_leftcondition() || EvaluateCondition(condition.leftcondition(), context))
					&& (!condition.has_rightcondition() || EvaluateCondition(condition.rightcondition(), context));
			}

			return (condition.has_leftcondition() && EvaluateCondition(condition.leftcondition(), context))
				|| (condition.has_rightcondition() && EvaluateCondition(condition.rightcondition(), context));
		}

		double leftVal  = 0.0;
		double rightVal = 0.0;

		if (condition.has_leftlong())
		{
			leftVal = static_cast<double>(condition.leftlong());
		}
		else if (condition.has_leftfloat())
		{
			leftVal = static_cast<double>(condition.leftfloat());
		}
		else if (condition.has_leftfunction())
		{
			leftVal = EvaluateTriggerFunction(condition.leftfunction(), condition.leftfunctiondata(), context);
		}
		else if (condition.has_leftcondition())
		{
			leftVal = EvaluateCondition(condition.leftcondition(), context) ? 1.0 : 0.0;
		}

		if (condition.has_rightlong())
		{
			rightVal = static_cast<double>(condition.rightlong());
		}
		else if (condition.has_rightfloat())
		{
			rightVal = static_cast<double>(condition.rightfloat());
		}
		else if (condition.has_rightfunction())
		{
			rightVal = EvaluateTriggerFunction(condition.rightfunction(), condition.rightfunctiondata(), context);
		}
		else if (condition.has_rightcondition())
		{
			rightVal = EvaluateCondition(condition.rightcondition(), context) ? 1.0 : 0.0;
		}

		switch (condition.operator_())
		{
		case proto::Equal:        return leftVal == rightVal;
		case proto::NotEqual:     return leftVal != rightVal;
		case proto::Greater:      return leftVal >  rightVal;
		case proto::GreaterEqual: return leftVal >= rightVal;
		case proto::Less:         return leftVal <  rightVal;
		case proto::LessEqual:    return leftVal <= rightVal;
		default:
			WLOG("EvaluateCondition: Unknown operator");
			return false;
		}
	}
}
