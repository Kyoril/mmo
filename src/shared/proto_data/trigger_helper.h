#pragma once

namespace mmo
{
	namespace trigger_flags
	{
		enum Type
		{
			/// No trigger flags set.
			None				= 0x0000,
			/// Trigger execution is cancelled as soon as the owner dies.
			AbortOnOwnerDeath	= 0x0001,
			/// Trigger is only executed while owner is in combat (and is aborted if owner leaves combat).
			OnlyInCombat		= 0x0002,
			/// Only one trigger of this type should be running concurrently.
			OnlyOneInstance		= 0x0004,
			/// Trigger is evaluated for every player character. Player characters have no entry of
			/// their own to carry a trigger list (unlike creatures and objects), so this flag is
			/// what makes a trigger global to all players. Only meaningful together with a
			/// player-raised event such as OnPlayerLevelUp.
			PlayerTrigger		= 0x0008,

			/// Used for automatic enumeration.
			Count_				= 2
		};
	}

	namespace trigger_event
	{
		enum Type
		{
			/// Executed when the unit is spawned.
			/// Data: NONE;
			OnSpawn,
			/// Executed when the unit will despawn.
			/// Data: NONE;
			OnDespawn,
			/// Executed when the unit enters the combat.
			/// Data: NONE;
			OnAggro,
			/// Executed when the unit was killed.
			/// Data: NONE;
			OnKilled,
			/// Executed when the unit killed another unit.
			/// Data: NONE;
			OnKill,
			/// Executed when the unit was damaged.
			/// Data: NONE;
			OnDamaged,
			/// Executed when the unit was healed.
			/// Data: NONE;
			OnHealed,
			/// Executed when the unit made an auto attack swing.
			/// Data: NONE;
			OnAttackSwing,
			/// Executed when the unit resets.
			/// Data: NONE;
			OnReset,
			/// Executed when the unit reached it's home point after reset.
			/// Data: NONE;
			OnReachedHome,
			/// Executed when a player is interacting with this object. Only works on GameObjects right now, but could also be used
			/// for npc interaction.
			/// Data: NONE;
			OnInteraction,
			/// Executed when a units health drops below a certain percentage.
			/// Data: <HEALTH_PERCENTAGE:0-100>;
			OnHealthDroppedBelow,
			/// Executed when a unit reaches it's target point for a move that was triggered by a trigger.
			/// Data: NONE;
			OnReachedTriggeredTarget,
			/// Executed when a unit was hit by a specific spell.
			/// Data: <SPELL-ID>;
			OnSpellHit,
			/// Executed when a spell aura is removed.
			/// Data: <SPELL-ID>;
			OnSpellAuraRemoved,
			/// Executed when a unit is target of a specific emote.
			/// Data: <EMOTE-ID>;
			OnEmote,
			/// Executed when a unit successfully casted a specific spell.
			/// Data: <SPELL-ID>;
			OnSpellCast,
			/// Executed when a specific gossip action is selected.
			/// Data: <GOSSIP MENU ID>,<GOSSIP ACTION ID>;
			OnGossipAction,
			/// Executed when a specific quest was accepted.
			/// Data: <QUEST ID>;
			OnQuestAccept,
			/// Executed when all players in the instance are dead (wipe).
			/// Data: NONE
			OnAllPlayersDead,
			/// Executed when a player enters the instance (or map for non-instanced).
			/// Data: NONE
			OnPlayerEnterInstance,
			/// Executed when a player leaves the instance (or map for non-instanced).
			/// Data: NONE
			OnPlayerLeaveInstance,
			/// Executed periodically on a fixed interval. For unit-owned triggers the timer runs while the
			/// owner is spawned (or, if the OnlyInCombat flag is set, only between aggro and reset). For
			/// instance-owned triggers the timer runs as long as the instance has at least one player.
			/// Data: <INTERVAL-MS>[,<INTERVAL-MAX-MS>]; If a max is given the interval is randomized in [min,max].
			OnTimer,
			/// Executed when a creature that was summoned by this owner (via SummonCreature) dies.
			/// Data: NONE; The triggering unit is the summoned creature that died.
			OnSummonedUnitDied,
			/// Executed when an encounter slot of the instance changes state.
			/// Data: [<ENCOUNTER-SLOT-ID>],[<NEW-STATE:0-3>]; When given, only fires for that slot/state.
			OnEncounterStateChanged,
			/// Executed on a player character right after it gained a level. Requires the
			/// PlayerTrigger flag, since players carry no trigger list of their own.
			/// Data: [<LEVEL>]; When given, only fires on reaching exactly that level.
			OnPlayerLevelUp,
			/// Executed on a player character right after its stand state changed. Requires the
			/// PlayerTrigger flag, since players carry no trigger list of their own.
			/// Data: [<STAND-STATE>]; When given, only fires on entering exactly that state.
			///
			/// Event data treats zero as a wildcard (see proto::TriggerEventDataMatches), so
			/// Stand (0) cannot be filtered on - an unfiltered trigger fires on every change,
			/// standing up included. Nothing needs to filter on standing up: auras flagged
			/// NotSeated are already removed by SetStandState itself.
			OnPlayerStandStateChanged,
			/// Executed on the world instance when its game time of day reaches a full hour, so a map
			/// trigger (MapEntry.instance_triggers) can mark the hour, e.g. with town bells. Also fires
			/// when a game master sets the time of day to a full hour (settime 14), which is how the
			/// hour is tested without waiting for it.
			/// Data: [<HOUR:1-24>]; When given, only fires at that hour. Midnight is 24, because
			/// event data treats zero as a wildcard.
			OnHourOfDay,
			/// Executed on a quest giver unit after a player turned in a specific quest there. The
			/// triggering unit is the player, so a CastSpell action can aim a reward at them.
			/// Data: <QUEST ID>;
			OnQuestReward,
			/// Executed on the world instance once, right after it was created with all of its
			/// spawners, so a map trigger (MapEntry.instance_triggers) can decide what this instance
			/// contains, e.g. activate a treasure chest spawner with a probability of 20 percent. No
			/// player is in the instance yet.
			/// Data: NONE
			OnInstanceCreated,
			/// Executed on an idle creature when a living player it can see comes close, e.g. to make a
			/// class trainer greet the players walking past. The triggering unit is the player. Fires
			/// once per approach: the player has to walk away before it can fire for them again. Never
			/// fires while the creature is dead, fighting or on its way home.
			/// Data: [<RADIUS>]; In world units, 10 when not given and 40 at most.
			OnPlayerApproach,

			Invalid,
			Count_ = Invalid
		};
	}

	namespace trigger_actions
	{
		enum Type
		{
			/// Execute another trigger.
			/// Targets: NONE; Data: <TRIGGER-ID>; Texts: NONE;
			Trigger = 0,
			/// Makes a unit say a text.
			/// Targets: UNIT; Data: <SOUND-ID>,<LANGUAGE>; Texts: <TEXT>;
			Say = 1,
			/// Makes a unit say a text.
			/// Targets: UNIT; Data: <SOUND-ID>,<LANGUAGE>; Texts: <TEXT>;
			Yell = 2,
			/// Sets the state of a world object.
			/// Targets: NAMED_OBJECT; Data: <NEW-STATE>; Texts: NONE;
			SetWorldObjectState = 3,
			/// Activates or deactivates a creature or object spawner. Deactivating only stops further
			/// spawns; with DESPAWN set, a creature spawner also removes the creatures it has out
			/// (those in combat stay until they die or are reset). With ATTACK set, the creatures of an
			/// activated creature spawner attack the unit that raised the trigger right away, e.g. for
			/// an ambush. Without it they stand around for a few seconds after spawning and then only
			/// attack whoever comes into their aggro radius.
			/// Targets: NAMED_CREATURE/NAMED_OBJECT; Data: <0/1>, [<DESPAWN:0/1>], [<ATTACK-TRIGGERING-UNIT:0/1>]; Texts: NONE;
			SetSpawnState = 4,
			/// Activates or deactivates respawn of a creature or object spawner.
			/// Targets: NAMED_CREATURE/NAMED_OBJECT; Data: <0/1>; Texts: NONE;
			SetRespawnState = 5,
			/// Casts a spell.
			/// Targets: UNIT; Data: <SPELL-ID>; Texts: NONE;
			CastSpell = 6,
			/// Delays the following actions.
			/// Targets: NONE; Data: <DELAY-TIME-MS>; Texts: NONE;
			Delay = 7,
			/// Makes a unit move towards a specified position.
			/// Targets: UNIT; Data: <X>, <Y>, <Z>; Texts: NONE;
			MoveTo = 8,
			/// Enables or disables a units combat movement.
			/// Targets: UNIT; Data: <0/1>; Texts: NONE;
			SetCombatMovement = 9,
			/// Stops auto attacking the current victim.
			/// Targets: UNIT; Data: NONE; Texts: NONE;
			StopAutoAttack = 10,
			/// Cancels the current cast (if any).
			/// Targets: UNIT; Data: NONE; Texts: NONE;
			CancelCast = 11,
			/// Updates the target units stand state.
			/// Targets: UNIT; Data: <STAND-STATE>; Texts: NONE;
			SetStandState = 12,
			/// Updates the target units virtual equipment slot.
			/// Targets: UNIT; Data: <SLOT:0-2>, <ITEM-DISPLAY-ID>; Texts: NONE;
			SetVirtualEquipmentSlot = 13,
			/// Updates the target creatures AI combat phase.
			/// Targets: UNIT; Data: <PHASE>; Texts: NONE;
			SetPhase = 14,
			/// Sets spell cooldown for a unit.
			/// Targets: UNIT; Data: <SPELL-ID>,<TIME-MS>; Texts: NONE;
			SetSpellCooldown = 15,
			/// Rewards a player character with a kill credit of a certain unit.
			/// Targets: PLAYER; Data: <CREATURE-ENTRY-ID>; Texts: NONE;
			QuestKillCredit = 16,
			/// Sets spell cooldown for a unit.
			/// Targets: PLAYER; Data: <QUEST-ID>; Texts: NONE;
			QuestEventOrExploration = 17,
			/// Sets an object variable.
			/// Targets: OBJECT; Data: <VARIABLE-ID>, [<NUMERIC-VALUE>]; Texts: [<STRING_VALUE>];
			SetVariable = 18,
			/// Dismounts a unit if mounted.
			/// Targets: UNIT; Data: NONE; Texts: NONE;
			Dismount = 19,
			/// Sets the mount display id of a unit and makes it enter the mounted state.
			/// Targets: UNIT; Data: <MOUNT-DISPLAY-ID>; Texts: NONE;
			SetMount = 20,
			/// Despawns an object by removing it from the world.
			/// Targets: UNIT; Data: NONE; Texts: NONE;
			Despawn = 21,

			/// Teleports a player to a specific map and location.
			/// Targets: PLAYER; Data: <MAP-ID>, <X>, <Y>, <Z>, [<FACING>]; Texts: NONE;
			Teleport = 22,

			/// Makes a unit perform an emote.
			/// Targets: UNIT; Data: <SOUND-ID>; Texts: <TEXT>;
			Emote = 23,

			/// Sets the state of a dungeon encounter slot.
			/// Targets: None; Data: <ENCOUNTER-SLOT-ID>, <NEW-STATE:0-3>; Texts: NONE;
			SetEncounterState = 24,

			/// Summons a new creature into the world instance. The summoned creature is owned by the
			/// trigger owner so that its death can raise OnSummonedUnitDied on the owner.
			/// Targets: UNIT (origin, optional - defaults to owner); Data: <CREATURE-ENTRY>, [<X>, <Y>, <Z>], [<DESPAWN-MS>], [<ATTACK-NEAREST:0/1>]; Texts: NONE;
			/// X, Y and Z all zero mean "at the origin", so a summon at the owner can still give the
			/// despawn time and the attack flag.
			SummonCreature = 25,

			/// Forces a creature's threat towards the given target to the top of its threat table (taunt).
			/// Targets: UNIT (the creature to taunt); Data: NONE (uses triggering unit as the taunter unless a victim target is set); Texts: NONE;
			Taunt = 26,

			/// Modifies the threat the target unit has generated on the owning creature.
			/// Targets: UNIT (threatener); Data: <AMOUNT> (signed, may be negative); Texts: NONE;
			ModifyThreat = 27,

			/// Resets (wipes) the entire threat table of the target creature.
			/// Targets: UNIT (the creature whose threat is reset); Data: NONE; Texts: NONE;
			ResetThreat = 28,

			/// Applies the auras of a spell directly to the target (no cast time, no line of sight check).
			/// Targets: UNIT; Data: <SPELL-ID>; Texts: NONE;
			ApplyAura = 29,

			/// Removes all auras of a spell from the target.
			/// Targets: UNIT; Data: <SPELL-ID>; Texts: NONE;
			RemoveAura = 30,

			/// Sets an instance-scoped variable (counter) owned by the world instance.
			/// Targets: NONE; Data: <VARIABLE-KEY>, <VALUE>; Texts: NONE;
			SetInstanceVariable = 31,

			/// Broadcasts a system message to all players in the instance, resolved into each
			/// recipient's own client locale.
			/// Targets: NONE; Data: NONE; Texts: <MESSAGE>;
			/// @note A raid-warning message type was once documented here as data[0], but no
			///       handler ever read it - every message is sent as ChatType::System.
			BroadcastMessage = 32,

			/// Marks the exploration/event objective of an active quest as completed for a player
			/// without force-completing the quest's other objectives. The quest is only marked
			/// complete once all remaining requirements are fulfilled as well.
			/// Targets: PLAYER; Data: <QUEST-ID>; Texts: NONE;
			QuestExplorationCredit = 33,

			/// Fails an active quest for a player (e.g. when an escorted npc dies). Players who do
			/// not have the quest in their quest log are unaffected.
			/// Targets: PLAYER; Data: <QUEST-ID>; Texts: NONE;
			QuestFailQuest = 34,

			/// Makes a creature follow the unit that raised this trigger (escort mode). Follow
			/// movement takes priority over idle patrol/random movement; combat interrupts it and
			/// following resumes after the creature resets.
			/// Targets: UNIT (the creature that should follow); Data: [<DISTANCE-TENTHS>] (default 25 = 2.5 units); Texts: NONE;
			SetFollowTarget = 35,

			/// Stops a creature from following its current follow target and resumes its
			/// configured idle movement.
			/// Targets: UNIT; Data: NONE; Texts: NONE;
			ClearFollowTarget = 36,

			/// Plays a spell visualization on the target unit for every client that can see it.
			/// The visualization is played by id, so it needs no spell of its own -- this is how
			/// non-spell events (level up, quest completion) get a spell-quality visual.
			/// Targets: UNIT; Data: <VISUALIZATION-ID>, [<EVENT:0-8, default 4 = IMPACT>]; Texts: NONE;
			PlaySpellVisual = 37,

			/// Plays a sound entry at a fixed position for every player within a radius of it,
			/// optionally several times in a row. Every repetition looks for listeners anew, so a player
			/// who walks into the radius halfway through still hears the remaining ones.
			/// Targets: NONE; Data: <SOUND-ENTRY-ID>, <X>, <Y>, <Z>, <RADIUS>, [<COUNT>], [<INTERVAL-MS>];
			/// Texts: NONE;
			/// COUNT defaults to 1. A COUNT of -1 plays it once per hour of the world instance's time of
			/// day on a 12-hour clock (1 to 12), which is how bells strike the hour. INTERVAL-MS is the
			/// time between two starts and defaults to 3000.
			PlaySound = 38,

			/// Executes one of several triggers, picked at random with equal chance, e.g. a market
			/// trader calling out one of a handful of lines. The picked trigger still checks its own
			/// probability and condition.
			/// Targets: NONE; Data: <TRIGGER-ID>, [<TRIGGER-ID>...]; Texts: NONE;
			RandomTrigger = 39,

			/// Overrides the faction template of a creature, e.g. to turn a talkative toll keeper
			/// hostile once the player refuses to pay. The override ends on its own when the creature
			/// resets (evades) or respawns, so a trigger never has to restore it.
			/// Targets: UNIT (creature); Data: <FACTION-TEMPLATE-ID> (0 = back to the entry's own),
			/// [<ATTACK-TRIGGERING-UNIT:0/1>]; Texts: NONE;
			/// With ATTACK-TRIGGERING-UNIT set, the creature starts fighting the triggering unit right
			/// away if its new faction is hostile to it.
			SetFaction = 40,

			/// Hands in the creatures that currently follow a player (SetFollowTarget), e.g. strayed
			/// livestock led back to its pen or rescued prisoners brought to a camp. Every living
			/// creature of the given entry that follows the target player within the radius grants
			/// the player a quest kill credit for that entry, stops following and despawns.
			/// Targets: PLAYER; Data: <CREATURE-ENTRY>, [<RADIUS, default 15>],
			/// [<DESPAWN-DELAY-MS, default 3000>]; Texts: [<EMOTE-TEXT>];
			/// The optional text is emoted by every creature that was handed in.
			DeliverFollowers = 41,

			/// Plays a cutscene for a player, e.g. a camera flight through a dungeon when the player
			/// steps through its entrance. The cutscene has to belong to the map the player is on, and
			/// it does not start for a player who is dead, in combat or already watching one.
			/// Targets: PLAYER; Data: <CUTSCENE-ID>; Texts: NONE;
			PlayCutscene = 42,

			/// Plays the animation of a one-shot emote, e.g. a wave. No chat line is sent; pair it
			/// with Say or Emote for that.
			/// Targets: UNIT; Data: <EMOTE-ID>; Texts: NONE;
			PlayEmote = 43,

			/// Turns a creature on the spot, towards the triggering unit or back to the direction it
			/// was spawned with. Does nothing while the creature is dead, fighting, moving or unable
			/// to act, so a trigger may turn it back later without checking what happened meanwhile.
			/// Targets: UNIT (creature); Data: <DIRECTION:0 = triggering unit, 1 = spawn facing>;
			/// Texts: NONE;
			Turn = 44,

			Invalid,
			Count_ = Invalid
		};
	}

	namespace trigger_action_target
	{
		enum Type
		{
			/// No target. May be invalid for some actions.
			None = 0,
			/// Unit which owns this trigger. May be invalid for some triggers.
			OwningObject = 1,
			/// Current victim of the unit which owns this trigger. May be invalid.
			OwningUnitVictim = 2,
			/// Random unit in the map instance.
			RandomUnit = 3,
			/// Named world object.
			NamedWorldObject = 4,
			/// Named creature.
			NamedCreature = 5,
			/// Unit which raised this trigger by causing an event.
			TriggeringUnit = 6,
			/// A random living player in the world instance. On persistent maps a creature in combat
			/// picks from the players it is fighting.
			RandomPlayer = 7,
			/// The player nearest to the trigger owner.
			NearestPlayer = 8,
			/// The unit with the highest threat on the owning creature (current tank).
			HighestThreat = 9,
			/// All players currently in the world instance. Actions that support multiple targets are
			/// applied to each player; actions that do not are applied to the first resolved player.
			AllPlayers = 10,

			/// A random living player other than the owner's current victim, so the tank is spared
			/// (boss ground zones meant for ranged and healers). Falls back to the victim when no one
			/// else is there.
			RandomPlayerNotVictim = 11,

			Invalid,
			Count_ = Invalid
		};
	}

	namespace trigger_spell_cast_target
	{
		enum Type
		{
			/// Target is the casting unit.
			Caster = 0,
			/// Target is the casting units target. Will fail if the unit does not have a current target.
			CurrentTarget = 1,

			TriggeringUnit = 2,

			Invalid,
			Count_ = Invalid
		};
	}

	namespace encounter_state
	{
		enum Type
		{
			NotStarted = 0,
			InProgress = 1,
			Done       = 2,
			Fail       = 3,
		};
	}
}
