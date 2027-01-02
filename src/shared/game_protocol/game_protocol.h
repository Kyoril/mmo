// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game_incoming_packet.h"
#include "game_outgoing_packet.h"

namespace mmo
{
	namespace game
	{
		struct Protocol
		{
			typedef game::IncomingPacket IncomingPacket;
			typedef game::OutgoingPacket OutgoingPacket;
		};

		namespace guild_command
		{
			enum Type
			{
				Invite,
				Uninvite,
				Promote,
				Demote,
				SetLeader,
				SetMOTD,
				Leave,
				Disband,
			};
		}

		namespace guild_command_result
		{
			enum Type
			{
				Ok,

				NotInGuild,

				AlreadyInGuild,

				NotAllowed,

				PlayerNotFound,

				AlreadyInOtherGuild,

				InvitePending,

				/// Guilds are switched off (GUILD subsystem unavailable). Sent for any guild request
				/// and for guild chat; the command byte then only names the closest command.
				Disabled
			};
		}

		namespace friend_command_result
		{
			enum Type
			{
				Success,
				AlreadyFriends,
				FriendListFull,
				TargetFriendListFull,
				PlayerNotFound,
				CannotAddSelf,
				InvitePending,
				NotFriends,
				/// The friend list is switched off (FRIENDS subsystem unavailable).
				Disabled
			};
		}

		/// Where a PlaySoundById sound comes from.
		namespace play_sound_source
		{
			enum Type
			{
				/// Not positioned: played as a 2D sound.
				None = 0,

				/// A fixed world position.
				Position = 1,

				/// A unit, followed while the sound plays. Carries the unit's position as a fallback.
				Unit = 2,
			};
		}

		/// Why objects appear at a client. Not a field of its own on the wire: Spawned sets
		/// object_update_flags::Spawned in the objects' creation blocks.
		namespace spawn_reason
		{
			enum Type
			{
				/// The objects came into the client's sight (it moved, they moved, they became visible).
				CameIntoSight = 0,

				/// The objects were just added to the world instance (summoned, respawned, entered it).
				Spawned = 1,
			};
		}

		/// Why the objects of a DestroyObjects packet disappear from the client. Sent once per
		/// packet, right after the object count.
		namespace despawn_reason
		{
			enum Type
			{
				/// The objects left the client's sight (moved away, became invisible) but still exist.
				/// The client removes them at once.
				OutOfSight = 0,

				/// The objects were removed from the world instance (expired, dismissed, despawned).
				/// The client may play a unit's despawn effect before it removes the unit.
				Destroyed = 1,
			};
		}

		constexpr uint32 MAX_FRIENDS = 50;

		/// Version of the game protocol this binary speaks.
		///
		/// Unlike auth::ProtocolVersion this one is not exchanged on the link that uses it: the
		/// client<->realm connection never carries it. It is presented to the login server during
		/// the auth handshake instead, by both the client and the realm, and the login server
		/// rejects a mismatch before either is allowed any further. The realm<->world link, which
		/// proxies game packets, checks it directly at its own handshake.
		///
		/// BUMP THIS whenever the wire format changes -- see the note on auth::ProtocolVersion,
		/// which applies here in full.
		///
		/// After bumping: python tools/protocol_version_check.py --update
		/// See docs/protocol_versions.md for what each version changed.
		constexpr uint32 ProtocolVersion = 0x00000041;

		/// Largest payload, in bytes, that a single incoming game packet may announce.
		/// See mmo::auth::MaxIncomingPacketSize — same reasoning, same value.
		constexpr uint32 MaxIncomingPacketSize = 16 * 1024 * 1024;

		////////////////////////////////////////////////////////////////////////////////
		// BEGIN: Client <-> Realm section

		/// Enumerates possible op codes sent by the client to a realm server.
		namespace client_realm_packet
		{
			enum Type
			{
				/// Sent by the client to respond to a AuthChallenge from a realm server.
				AuthSession = 0x00,
				/// Sent by the client to request the character list.
				CharEnum = 0x01,
				/// Creates a new character.
				CreateChar = 0x02,
				/// Deletes an existing character.
				DeleteChar = 0x03,
				/// Enters the world with a selected character.
				EnterWorld = 0x04,

				// Movement Codes
				MoveStartForward = 0x05,
				MoveStartBackward = 0x06,
				MoveStop = 0x07,
				MoveStartStrafeLeft = 0x08,
				MoveStartStrafeRight = 0x09,
				MoveStopStrafe = 0x0A,
				MoveStartTurnLeft = 0x0B,
				MoveStartTurnRight = 0x0C,
				MoveStopTurn = 0x0D,
				MoveHeartBeat = 0x0E,
				MoveSetFacing = 0x0F,

				NameQuery = 0x10,

				ChatMessage = 0x11,

				SetSelection = 0x12,

				CheatCreateMonster = 0x13,	// GAME MASTER
				CheatDestroyMonster = 0x14, // GAME MASTER

				CastSpell = 0x15,
				CancelCast = 0x16,
				CancelAura = 0x17,
				ChannelStart = 0x18,
				ChannelUpdate = 0x19,
				CancelChanneling = 0x1A,
				AttackSwing = 0x1B,
				AttackStop = 0x1C,

				CheatLearnSpell = 0x1D, // GAME MASTER
				CheatRecharge = 0x1E,	// GAME MASTER

				UseItem = 0x1F,

				CheatFollowMe = 0x20, // GAME MASTER
				CheatFaceMe = 0x21,	  // GAME MASTER

				CreatureQuery,
				ItemQuery,
				QuestQuery,

				ReviveRequest,

				ForceMoveSetWalkSpeedAck,
				ForceMoveSetRunSpeedAck,
				ForceMoveSetRunBackSpeedAck,
				ForceMoveSetSwimSpeedAck,
				ForceMoveSetSwimBackSpeedAck,
				ForceMoveSetTurnRateAck,
				ForceSetFlightSpeedAck,
				ForceSetFlightBackSpeedAck,
				MoveTeleportAck,

				AutoStoreLootItem,
				AutoEquipItem,
				SwapItem,
				SwapInvItem,
				SplitItem,
				DestroyItem,

				Loot,
				LootMoney,
				LootRelease,
				LootRoll,

				MoveJump,
				MoveFallLand,

				CheatLevelUp,	// GAME MASTER
				CheatGiveMoney, // GAME MASTER

				GossipHello,

				CheatAddItem, // GAME MASTER

				SellItem,
				BuyItem,

				AttributePoint,
				SetActionBarButton,
				TrainerBuySpell,

				QuestGiverStatusQuery,

				QuestGiverHello,
				TrainerMenu,
				ListInventory,

				AcceptQuest,
				QuestGiverQueryQuest,
				AbandonQuest,
				QuestGiverCompleteQuest,
				QuestGiverChooseQuestReward,

				MoveEnded,

				CheatWorldPort, // GAME MASTER

				MoveWorldPortAck,

				CheatSpeed,			   // GAME MASTER
				CheatSummon,		   // GAME MASTER
				CheatTeleportToPlayer, // GAME MASTER

				GroupInvite,
				GroupUninvite,
				GroupAccept,
				GroupDecline,

				RandomRoll,

				MoveSplineDone,

				GossipAction,

				GuildCreate,
				GuildInvite,
				GuildAccept,
				GuildDecline,
				GuildRemove,
				GuildLeave,
				GuildDisband,
				GuildPromote,
				GuildDemote,
				GuildMotd,

				GuildQuery,
				ObjectQuery,

				LogoutRequest,

				GuildRoster,

				MoveRootAck,

				MoveStunAck,
				MoveSleepAck,
				MoveFearAck,
				MoveDisorientAck,

				LearnTalent,

				TimePlayedRequest,

				TimeSyncResponse,

				FriendInvite,
				FriendAccept,
				FriendDecline,
				FriendRemove,
				FriendListRequest,

				AreaTriggerTriggered,

				AreaTriggerLeft,

				GroupLeave,
				GroupDisband,

				/// Sent by the group leader to change the group's loot method.
				SetLootMethod,

				UseObject,

				/// Sent by the client to place a ping at their current world position, broadcast to party.
				PartyPing,

				/// Sent by the client to initiate a trade with the current target.
				TradeInitiate,

				/// Sent by the client to cancel the active trade session.
				TradeCancelRequest,

				/// Sent by the client to add an inventory item to a trade slot.
				TradeAddItem,

				/// Sent by the client to remove an item from a trade slot.
				TradeRemoveItem,

				/// Sent by the client to set the money amount offered in the trade.
				TradeSetMoney,

				/// Sent by the client to accept the current trade terms.
				TradeAccept,

				/// Sent by the target player to accept a trade invitation.
				TradeInviteAccept,

				/// Sent by the target player to decline a trade invitation.
				TradeInviteDecline,

				/// Sent by the client to request a server-side line of sight check against the current target. Dev/debug only.
				CheatCheckLineOfSight, // GAME MASTER

				/// Sent by the client to change the display model of the selected unit (or self). Dev/debug only.
				CheatMorph, // GAME MASTER

				/// Sent by the client to instantly kill the selected unit (or self). Dev/debug only.
				CheatKill, // GAME MASTER

				/// Sent by the client to instantly revive a dead unit at its current position. Dev/debug only.
				CheatRevive, // GAME MASTER

				/// Sent by the client when the local player starts swimming (enters deep enough water).
				/// This is the only packet permitted to add the Swimming movement flag.
				MoveStartSwim,

				/// Sent by the client when the local player stops swimming (leaves the water).
				/// This is the only packet permitted to remove the Swimming movement flag.
				MoveStopSwim,

				/// Sent by the client when the player switches to walk mode (adds WalkMode flag).
				MoveStartWalk,

				/// Sent by the client when the player switches to run mode (removes WalkMode flag).
				MoveStopWalk,

				/// Sent by the client to join a chat channel by name.
				ChannelJoin,

				/// Sent by the client to leave a chat channel by its global id.
				ChannelLeave,

				/// Sent by a dead player in response to a ReviveRequest prompt, accepting or
				/// declining a revival offered by another player's revive spell.
				ReviveResponse,

				/// Sent by the client to open the bank window at a banker npc. Payload: uint64 bankerGuid.
				BankerActivate,

				/// Sent by the client to purchase the next bank bag slot. Payload: uint64 bankerGuid.
				BuyBankBagSlot,

				/// Sent by the client to request the mail list. Handled directly by the realm.
				MailListRequest,

				/// Sent by the client to delete an empty mail. Handled directly by the realm. Payload: uint64 mailId.
				MailDelete,

				/// Sent by the client to flag a mail as read. Handled directly by the realm. Payload: uint64 mailId.
				MailMarkRead,

				/// Sent by the client to send a mail at a mailbox. Handled by the world node (escrow).
				/// Payload: string recipient, string subject, string body, uint32 money, uint8 slotCount, uint16 itemSlots[].
				SendMail,

				/// Sent by the client to take the money attached to a mail. Handled by the world node. Payload: uint64 mailId.
				MailTakeMoney,

				/// Sent by the client to take an item attached to a mail. Handled by the world node. Payload: uint64 mailId, uint64 attachmentId.
				MailTakeItem,

				/// Sent by the client to acknowledge a MoveCharge packet. After this ack the server
				/// starts the actual charge movement. Payload: uint32 ackId, MovementInfo, float speed.
				MoveChargeAck,

				/// Sent by the client to perform an animated emote. Payload: uint32 emoteId, uint64 targetGuid (0 = none).
				Emote,

				/// Sent by the client to cycle the pose variant of the current stand-state context (/pose). No payload.
				CyclePose,

				/// Dev command: learn an emote for testing. Payload: uint32 emoteId. Requires MMO_WITH_DEV_COMMANDS.
				CheatLearnEmote,

				/// Dev command: accept a quest without a questgiver interaction. Payload: uint32 questId. Requires MMO_WITH_DEV_COMMANDS.
				CheatAcceptQuest,

				/// Dev command: turn in a completed quest without a quest ender interaction. Payload: uint32 questId, uint8 rewardChoice. Requires MMO_WITH_DEV_COMMANDS.
				CheatTurnInQuest,

				/// Dev command: destroy every item in the character's backpack (equipment is kept). No payload. Requires MMO_WITH_DEV_COMMANDS.
				CheatClearInventory,

				/// Dev command: increase the selected player's active class level. Payload: uint8 levels. Requires MMO_WITH_DEV_COMMANDS.
				CheatClassLevelUp,

				/// Dev command: spawn a temporary world object (e.g. a door) at the player's position.
				/// Payload: uint32 objectEntry, uint32 state. Requires MMO_WITH_DEV_COMMANDS.
				CheatCreateObject,

				/// GAME MASTER. Toggles damage immunity on the sender's character. Payload: uint8 (0/1).
				/// Test-harness lever: the E2E client is capped at level 10 and cannot otherwise
				/// survive dungeon-boss content long enough to exercise it.
				CheatGodmode, // GAME MASTER

				/// GAME MASTER. Sets an instance-scoped variable on the sender's world instance.
				/// Payload: uint32 key, int32 value.
				/// Test-harness lever: encounter triggers gate on instance variables that are only
				/// set by the encounter itself, so without this a scenario cannot reach any of that
				/// logic without first winning a pull it has no business depending on.
				CheatSetInstanceVariable, // GAME MASTER

				/// GAME MASTER. Deals raw damage to the sender's current target (or to the sender
				/// when nothing is targeted). Payload: uint32 amount.
				/// Test-harness lever: boss phases are gated on health percentage, and a level-10
				/// test character cannot chew through an elite's health pool quickly or reliably
				/// enough to cross those thresholds. Damage is dealt through the normal path, so
				/// OnHealthDroppedBelow triggers fire exactly as they would in a real fight.
				CheatDamage, // GAME MASTER

				/// GAME MASTER. Handled by the realm server: changes the realm-wide time of day for
				/// every world node and every connected client.
				/// Payload: uint8 reset (1 = go back to the realm's system time, ignoring timeOfDay),
				/// uint32 timeOfDay (milliseconds since midnight), uint32 transitionMs.
				CheatSetTimeOfDay, // GAME MASTER

				/// GAME MASTER. Clears every spell, spell category and global cooldown of the sender's
				/// current target (or of the sender when nothing is targeted); a creature's combat
				/// spells become available again as well. No payload.
				CheatResetCooldowns, // GAME MASTER

				/// GAME MASTER. Heals the sender's current target (or the sender) to full health.
				/// Dead units are left alone (use the revive cheat). No payload.
				CheatHeal, // GAME MASTER

				/// GAME MASTER. Fills mana, rage and energy of the sender's current target (or the
				/// sender) to their maximum. No payload.
				CheatRestorePower, // GAME MASTER

				/// Files a bug report. Handled by the realm (rate limit, identity) and forwarded to the
				/// world node. Payload: uint8 subjectType (bug_report_subject), uint32 subjectId,
				/// uint64 subjectGuid, uint8-prefixed subjectName, uint16-prefixed comment, uint32
				/// uncompressedSize, uint32-prefixed zlib compressed client JSON.
				BugReport,

				/// GAME MASTER. Switches a subsystem on or off realm-wide. Payload: uint8 subsystem
				/// (game::subsystem), uint8 enabled.
				CheatSetSubsystem, // GAME MASTER

				/// OPERATOR (gm_level::Operator). Schedules or cancels a realm shutdown. Handled by the
				/// realm; available in every build, not only with dev commands. Payload: uint8 action
				/// (gm_shutdown_action), uint32 delaySeconds (ignored for Cancel; 0 = immediately).
				GmShutdown,

				/// Sent by the client to reset the dungeon instances it is bound to (/resetinstance).
				/// Handled by the realm. No payload.
				ResetInstances,

				/// Sent by the loot master to hand a master loot item of the open loot to a party member.
				/// Proxied to the world node. Payload: uint8 loot slot, uint64 target character guid.
				MasterLootItem,

				/// GAME MASTER. Toggles game master invisibility on the sender's character: hidden from
				/// players and creatures, visible to other game masters. Persisted by the realm.
				/// Payload: uint8 (0/1).
				CheatInvisible, // GAME MASTER

				/// GAME MASTER. Ghosts an online player: every transfer of the sender onto the target's
				/// map joins the target's instance, and the target's instance changes take the sender
				/// along, without a group. Lasts until either character logs out. Handled by the realm.
				/// Payload: uint8-length string target name (empty = stop ghosting).
				CheatGhost, // GAME MASTER

				/// Saves the order in which the account's characters are listed. Must contain every
				/// character of the account exactly once. Handled by the realm.
				/// Payload: uint8 count, then count uint64 character guids in the desired order.
				SetCharacterOrder,

				/// Sent by the client to buy an item it sold to the open vendor back. Proxied to the
				/// world node. Payload: uint64 vendor guid, uint32 buyback slot index (zero based).
				BuyBackItem,

				/// Gives a command to all pets of the sender (temporary pets and the summoned persistent
				/// pet). Proxied to the world node. Payload (game::PetCommandRequest): uint8 command
				/// (pet_command), uint64 target (Attack, otherwise 0), uint32 param (the pet_strategy
				/// for SetStrategy, otherwise 0).
				PetCommand,

				/// Makes the sender's summoned persistent pet cast one of its spells. Proxied to the
				/// world node. Payload (game::PetCastSpellRequest): uint32 spellId, SpellTargetMap (as
				/// CastSpell). Failures are answered with SpellFailure for the pet's guid, or PetResult.
				PetCastSpell,

				/// Renames the sender's summoned persistent pet, if its pet entry allows it. Proxied to
				/// the world node. Payload (game::PetRenameRequest): uint8-length name. Answered with
				/// PetSpells on success and PetResult (InvalidName, NamingNotAllowed, NoPet) otherwise.
				PetRename,

				/// Asks for the name of a persistent pet; any client may ask for any pet. Proxied to the
				/// world node. Payload (game::PetNameQueryRequest): uint64 guid. Answered with
				/// PetNameQueryResult.
				PetNameQuery,

				/// GAME MASTER. Grants the selected player (the sender if none) a stored pet of a pet
				/// entry. Proxied to the world node. Payload: uint32 petEntry.
				CheatPetAdd, // GAME MASTER

				/// GAME MASTER. Removes the stored pet of a pet entry from the selected player (the
				/// sender if none), dismissing it if summoned. Proxied to the world node. Payload:
				/// uint32 petEntry.
				CheatPetRemove, // GAME MASTER

				/// GAME MASTER. Tames the sender's selected creature, ignoring the level and tamable
				/// checks. Proxied to the world node. No payload.
				CheatPetTame, // GAME MASTER

				/// GAME MASTER. Makes the sender's selected creature the sender's temporary pet without
				/// a duration. Proxied to the world node. No payload.
				CheatPetMake, // GAME MASTER

				/// Asks for the positions of the sender's online guild mates in the sender's world
				/// instance. Handled by the realm, answered with realm_client_packet::GuildMemberPositions.
				/// Requests closer together than one second are dropped. No payload.
				GuildMemberPositions,

				/// The sender's client has the world around the camera loaded and starts playing the
				/// cutscene announced by realm_client_packet::CutsceneStart. The world node starts moving
				/// the sender's point of view along the camera path from this moment. Proxied to the
				/// world node. Payload: uint32 cutscene id.
				CutsceneBegin,

				/// The sender's client stopped playing its cutscene: it reached the end, or the player
				/// skipped it. A skip is only honoured for a skippable cutscene. Proxied to the world
				/// node. Payload: uint32 cutscene id, uint8 skipped (0 or 1).
				CutsceneEnd,

				/// GAME MASTER. Plays a cutscene for the sender. Proxied to the world node.
				/// Payload: uint32 cutscene id.
				CheatPlayCutscene, // GAME MASTER

				/// Sent by the client when the local player starts gliding (opens the glider while falling).
				/// This is the only packet permitted to add the Gliding movement flag.
				MoveStartGlide,

				/// Sent by the client when the local player stops gliding (closes the glider or lands).
				/// This is the only packet permitted to remove the Gliding movement flag.
				MoveStopGlide,

				/// Stacks up and sorts the items in the sender's backpack and bags. Proxied to the world
				/// node. Requests closer together than half a second are dropped. No payload.
				SortInventory,

				/// GAME MASTER (gm_level::SeniorGm). Requests the shards of the realm. Handled by the
				/// realm; available in every build. No payload.
				GmShardList,

				/// GAME MASTER (gm_level::SeniorGm). Moves the sender into another shard of its map,
				/// at its current position. Handled by the realm; available in every build.
				/// Payload: uint8-length string with the shard id or a unique start of it.
				GmShardGoto,

				/// The player no longer wants to wait for a place in the world (see LoginQueueStatus).
				/// Handled by the realm. No payload.
				LeaveLoginQueue,

				/// Sent on both connections while the player is logged in, so that neither looks dead. Empty.
				KeepAlive,

				/// Tells the realm that the connection to the world node is gone or was never possible.
				/// Payload: uint64 ticketId of the EnterNode it belongs to.
				NodeConnectionLost,

				/// Sent to a world node only: proves that the client may play the character of the ticket.
				/// Payload: uint64 ticketId, NodeNonce clientNonce, NodeKey proof (see node_ticket.h).
				NodeProof,

				/// Asks the realm whether a name is free for a new character. Answered by CharacterNameChecked,
				/// except when a newer question of the same client overtakes it.
				/// Payload: container<uint8> name (UTF-8).
				CheckCharacterName,

				/// The account has learned a tutorial lesson. Payload: uint16 lessonId (1 to MaxTutorialLessonId).
				TutorialLessonCompleted,

				/// Switches the tutorial hints of the account on or off. Payload: uint8 enabled.
				TutorialSetEnabled,

				/// Forgets every completed lesson of the account and switches its hints on. Empty.
				TutorialReset,

				/// First packet to the new world node after a change of the shard: where the character got
				/// to and how it moves. Payload: MovementInfo.
				ShardArrival,

				/// The player does not want to wait until its shard closes (see WorldClosing). Handled by
				/// the realm. Empty.
				SwitchWorldNow,

				/// GAME MASTER (gm_level::SeniorGm). Closes a shard, its players move to others. Handled by
				/// the realm; available in every build. Payload: uint8-length string with the shard id or a
				/// unique start of it, uint32 seconds until it closes.
				GmShardClose,

				/// GAME MASTER (gm_level::SeniorGm). Stops a shard from attracting players, it closes once it is
				/// empty. Handled by the realm; available in every build. Payload: uint8-length string with the
				/// shard id or a unique start of it.
				GmShardDrain,

				/// GAME MASTER (gm_level::SeniorGm). Requests the world nodes of the realm. Handled by the
				/// realm; available in every build. No payload.
				GmNodeList,

				/// GAME MASTER (gm_level::SeniorGm). Takes a world node out of the pool: its players move to other
				/// nodes and it shuts down once it is empty. Handled by the realm; available in every build.
				/// Payload: uint8-length node name, uint32 seconds until its shards close, 0 for the realm's setting.
				GmNodeRetire,

				/// GAME MASTER (gm_level::SeniorGm). Takes a retiring world node back into the pool. Handled by
				/// the realm; available in every build. Payload: uint8-length node name.
				GmNodeRetireCancel,

				/// GAME MASTER. Sets the base swim speed of the own character. Payload: float units per second.
				CheatSwimSpeed,

				/// Buys the next bag slot of a kind. Handled by the world node. Payload: uint8 kind (bag_slot_kind),
				/// uint8 number of bought slots of this kind the client believes to have.
				BuyBagSlot,

				/// Chooses whether looted items go into the realm bags first. Handled by the world node, which ignores it
				/// without a realm bag slot. The answer is the player field LootToRealmBags. Payload: uint8 enabled.
				SetLootToRealmBags,

				/// Measures the round trip to the server this connection ends at. Handled by the realm and by a
				/// world node, which answer with Pong at once. Payload: uint32 sequence, chosen by the client.
				Ping,

				/// The same for a world node the client reaches through the realm only: the realm passes it on.
				/// Payload: uint32 sequence.
				PingNode,

				/// Counter constant
				Count_,
			};
		}

		/// Enumerates possible op codes sent by the client to a realm server.
		namespace realm_client_packet
		{
			enum Type
			{
				/// Sent by the client immediately after connecting to challenge it for authentication.
				AuthChallenge = 0x00,
				/// Send by the realm as response.
				AuthSessionResponse = 0x01,
				/// Sent by the realm as response to the CharEnum packet.
				CharEnum = 0x02,
				/// Resonse of the server for a character creation packet.
				CharCreateResponse = 0x03,
				/// Response of the server for a character deletion packet.
				CharDeleteResponse = 0x04,
				/// Response of the server for a enter world packet.
				LoginVerifyWorld = 0x05,
				/// Entering the world failed.
				EnterWorldFailed = 0x06,

				/// Sent right after successful auth; contains disabled race and class IDs.
				RealmConfig = 0x07,

				/// [PROXY] Update game objects.
				UpdateObject,
				/// [PROXY] Compressed update game objects.
				CompressedUpdateObject,
				/// [PROXY] Destroy game objects.
				DestroyObjects,

				// Movement Codes

				/// [PROXY]
				MoveStartForward,
				/// [PROXY]
				MoveStartBackward,
				/// [PROXY]
				MoveStop,
				/// [PROXY]
				MoveStartStrafeLeft,
				/// [PROXY]
				MoveStartStrafeRight,
				/// [PROXY]
				MoveStopStrafe,
				/// [PROXY]
				MoveStartTurnLeft,
				/// [PROXY]
				MoveStartTurnRight,
				/// [PROXY]
				MoveStopTurn,
				/// [PROXY]
				MoveHeartBeat,
				/// [PROXY]
				MoveSetFacing,

				NameQueryResult,

				ChatMessage,

				InitialSpells,
				LearnedSpell,
				UnlearnedSpell,
				AttackStart,
				AttackStop,
				AttackSwingError,

				CastFailed,
				SpellStart,
				SpellGo,
				SpellFailure,
				SpellCooldown,
				UpdateAuraDuration,
				ChannelStart,
				ChannelUpdate,

				CreatureMove,

				SpellDamageLog,
				NonSpellDamageLog,
				XpLog,

				CreatureQueryResult,
				ItemQueryResult,
				QuestQueryResult,

				ForceMoveSetWalkSpeed,
				ForceMoveSetRunSpeed,
				ForceMoveSetRunBackSpeed,
				ForceMoveSetSwimSpeed,
				ForceMoveSetSwimBackSpeed,
				ForceMoveSetTurnRate,
				ForceSetFlightSpeed,
				ForceSetFlightBackSpeed,

				MoveSetWalkSpeed,
				MoveSetRunSpeed,
				MoveSetRunBackSpeed,
				MoveSetSwimSpeed,
				MoveSetSwimBackSpeed,
				MoveSetTurnRate,
				SetFlightSpeed,
				SetFlightBackSpeed,

				LootResponse,
				LootReleaseResponse,
				LootRemoved,
				LootMoneyNotify,
				LootItemNotify,
				LootClearMoney,
				StartLootRoll,
				LootRollWon,
				LootAllPassed,
				LootRollResult,

				MoveTeleportAck,

				MoveJump,
				MoveFallLand,

				ListInventory,

				LevelUp,
				AuraUpdate,

				PeriodicAuraLog,
				ActionButtons,

				TrainerList,
				TrainerBuyError,
				TrainerBuySucceeded,

				QuestGiverStatus,
				QuestGiverQuestList,
				QuestGiverQuestDetails,
				QuestGiverRequestItems,
				QuestGiverOfferReward,
				QuestGiverQuestComplete,
				QuestLogFull,
				QuestUpdateComplete,
				QuestUpdateAddKill,
				QuestUpdateAddItem,

				GossipComplete,

				SpellEnergizeLog,
				MoveEnded,

				QuestAccepted,
				QuestAbandoned,

				TransferPending,

				NewWorld,
				TransferAborted,

				PartyCommandResult,
				PartyMemberStats,

				GroupInvite,
				GroupCancel,
				GroupDecline,
				GroupUninvite,
				GroupSetLeader,
				GroupDestroyed,
				GroupList,

				RandomRollResult,

				AttackerStateUpdate,

				SpellHealLog,

				MoveSplineDone,
				GossipMenu,

				GuildInvite,
				GuildDecline,
				GuildCommandResult,
				GuildQueryResponse,
				GuildUninvite,
				GuildEvent,

				ObjectQueryResult,

				ItemPushResult,

				/// Inventory error message sent to the client
				InventoryError,

				LogoutResponse,
				GuildRoster,
				/// Message of the day packet sent to the client
				MessageOfTheDay,

				MoveRoot,

				MoveStun,
				MoveSleep,
				MoveFear,
				MoveDisorient,

				/// Game time notification packet sent to the client.
				/// Payload: uint64 gameTime (milliseconds since midnight), float timeSpeed,
				/// uint32 transitionMs (how long the client blends from its current time to the new
				/// one; 0 = periodic clock sync, which never interrupts a running blend).
				GameTimeInfo,

				SpellSuperceeded,
				SetProficiency,

				/// Sent to the client when a spell modifier changes on the player's character.
				/// Contains: uint8 modType (Flat=0/Pct=1), uint8 effectIndex, uint8 modOp, int32 totalValue
				SpellModChanged,

				/// Environmental damage log packet (fall damage, drowning, lava, etc.)
				EnvironmentalDamageLog,

				/// Time played response packet sent to the client
				TimePlayedResponse,

				/// Time sync request packet sent to the client
				TimeSyncRequest,

				FriendInvite,
				FriendListUpdate,
				FriendStatusChange,
				FriendCommandResult,

				/// Broadcast ping from a party member (sender guid, x, z world position).
				PartyPing,

				/// Sent to the target player when someone requests a trade.
				TradeInvite,

				/// Sent to the initiating player with the result of the trade request.
				TradeRequestResult,

				/// Sent to both players when a trade session is successfully opened.
				TradeSessionOpened,

				/// Sent to both players when a trade session ends for any reason.
				TradeSessionClosed,

				/// Sent to a player when the other player's trade offer changes.
				TradeUpdate,

				/// Sent to both players when the acceptance state changes.
				TradeAcceptUpdate,

				/// Sent to the client with the result of a CheatCheckLineOfSight request.
				/// Contains: uint8 hasLos, 3×float from, 3×float to, 3×float hitPoint
				DebugLineOfSightResult,

				/// [PROXY] A unit started swimming.
				MoveStartSwim,

				/// [PROXY] A unit stopped swimming.
				MoveStopSwim,

				/// [PROXY] A unit switched to walk mode.
				MoveStartWalk,

				/// [PROXY] A unit switched to run mode.
				MoveStopWalk,

				/// Sent to the client with the full list of chat channels it is currently a member
				/// of (e.g. on login). Payload: uint8 count, then per channel: uint32 id,
				/// dynamic<uint8> name, uint32 flags.
				ChannelList,

				/// Sent to the client when a single channel membership changes (join/leave) or a
				/// join request fails. Payload: uint8 notifyType (see channel_notify), uint32 id,
				/// dynamic<uint8> name.
				ChannelNotify,

				/// Sent to a dead client when another player casts a revive spell on it, prompting
				/// the player to accept or decline the revival. Payload: packed uint64 casterGuid,
				/// uint32 spellId.
				ReviveRequest,

				/// Sent to the client when the character's talent points or attribute points have
				/// been reset (e.g. due to a ResetTalents / ResetAttributePoints spell effect), so
				/// the client can show a localized system chat notification. Payload: uint8 type
				/// (see character_points_reset_type).
				CharacterPointsReset,

				/// Sent to the client with the full set of classes the character has learned and
				/// their per-class levels (e.g. on spawn and after a class switch), so the UI can show
				/// the multi-class list. Payload: uint8 count, then per class: uint32 classId,
				/// uint8 classLevel. The currently active class is the one in object_fields::Class.
				KnownClasses,

				/// Sent to the client to make it show the bank window. Payload: uint64 bankerGuid.
				ShowBank,

				/// Sent to the client as response to a bank bag slot purchase attempt. Payload:
				/// uint8 result (see buy_bank_bag_slot_result), uint8 new bank bag slot count.
				BuyBankBagSlotResult,

				/// Sent to the client to make it show the mailbox window. Payload: uint64 mailboxGuid.
				ShowMailbox,

				/// Sent to the client with the full mail list. Payload: uint16 count, MailInfo[].
				MailList,

				/// Sent to the client as response to a SendMail request. Payload: uint8 result (see mail_result).
				MailSendResult,

				/// Sent to the client as response to a take money/item request. Payload: uint8 result (see mail_result).
				MailTakeResult,

				/// Sent to the client when the number of unread mails changes. Payload: uint32 unreadCount.
				MailNotify,

				/// Sent to the client when units it already knows change stealth visibility, so the
				/// client can hide/show them without despawning. Payload: uint16 visibleCount,
				/// packed guid[visibleCount], uint16 invisibleCount, packed guid[invisibleCount].
				UnitVisibilityList,

				/// Sent to a stealthed client when a hostile creature has spotted it and entered
				/// its alert state. Payload: packed uint64 detectorGuid.
				StealthDetected,

				/// Sent to the client when the character gains class XP for the active class.
				/// Payload: uint32 classId, uint32 xpGained, uint8 classLevel, uint32 classXp,
				/// uint32 xpToNextLevel (0 = class max level reached), uint8 leveledUp.
				ClassXpUpdate,

				/// Sent to the client to play a SoundEntry (ClientDB sounds) by id.
				/// Payload: uint32 soundId, uint8 source (see play_sound_source), then
				/// [3 x float position] for Position, or [packed guid + 3 x float position] for Unit.
				/// A Unit sound follows that unit while it plays; the position is where it stood when
				/// the server sent it, used when the client does not know the unit.
				PlaySoundById,

				/// Sent to the controlled client before the server starts moving the character
				/// with a charge effect. The client has to stop sending movement packets and
				/// acknowledge with MoveChargeAck; only then does the server start the movement.
				/// Payload: uint32 ackId, float speed.
				MoveCharge,

				/// Sent to nearby clients when a unit performs a one-shot animated emote.
				/// Payload: packed uint64 sourceGuid, uint32 emoteId.
				Emote,

				/// Sent to the client after spawn with all unlocked (non-default) emote ids.
				/// Payload: uint16 count, uint32 emoteId[count].
				InitialEmotes,

				/// Sent to the client when it unlocks a new emote. Payload: uint32 emoteId.
				EmoteLearned,

				/// Sent immediately before the realm closes a session it is terminating, so the
				/// client can tell the player why rather than showing a generic connection error.
				/// Payload: uint8 reason (mmo::auth::session_kick_reason).
				KickReason,

				/// Sent to every client that can see a unit, to play a spell visualization on it by
				/// id. Unlike the visuals driven by SpellStart / SpellGo this one carries no spell:
				/// it is how non-spell events (level up, quest completion) get a spell-quality
				/// visual, and it is what the PlaySpellVisual trigger action emits.
				/// Payload: packed uint64 targetGuid, uint32 visualizationId, uint8 event
				/// (SpellVisualEvent; 4 = IMPACT is the usual one-shot).
				PlaySpellVisual,

				/// Answer to a BugReport. Payload: uint8 result (bug_report_result).
				BugReportResult,

				/// Availability of server subsystems. The full list after entering the world, only the
				/// changed entries afterwards; either way the client overwrites what it receives.
				/// Payload: uint8 count, count x (uint8 subsystem, uint8 status (subsystem_status)).
				SubsystemStatus,

				/// A pending realm shutdown: sent to every player in the world at each announcement
				/// mark, and once on world entry while a shutdown is pending. Payload: uint32 seconds
				/// remaining, or 0xFFFFFFFF (ShutdownCountdownCancelled) when it was cancelled.
				ShutdownCountdown,

				/// A spell zone (PersistentAreaAura) appeared on the ground: clients show its
				/// GROUND_ACTIVE kits at the position until SpellZoneEnd or the time runs out.
				/// Only clients in sight of the position when it is created receive this.
				/// Payload: uint32 zoneId, packed uint64 casterGuid, uint32 spellId,
				/// float x, float y, float z, float radius, uint32 remainingMs.
				SpellZoneStart,

				/// A spell zone ended. Payload: uint32 zoneId, uint8 expired (1 = it ran its full
				/// duration and clients play its GROUND_EXPIRED kits, 0 = it was removed early,
				/// e.g. because its caster died).
				SpellZoneEnd,

				/// The character's full profession skill list. Sent on world entry and whenever a
				/// profession is learned or its cap changes. Payload: uint8 count, then per skill
				/// uint32 skillId, uint16 value, uint16 max.
				TradeSkills,

				/// One profession skill value changed (skill-up). Payload: uint32 skillId,
				/// uint16 value, uint16 max.
				TradeSkillUpdate,

				/// Result of a ResetInstances request, or a notification about someone else's.
				/// Payload: uint8 result (see instance_reset_result), dynamic<uint8> map name
				/// (empty when the result refers to no particular map).
				InstanceResetResult,

				/// Tells the loot master why a MasterLootItem request was refused. Payload: uint8 loot_error.
				MasterLootResult,

				/// The items the character sold to a vendor during this world session and can buy
				/// back while the vendor window is open. Sent together with ListInventory and again
				/// whenever the list changes. Buyback offers are never persisted, so the list is
				/// empty again after a logout or a world node change. Payload: uint64 vendor guid,
				/// uint8 count, then per entry uint32 buyback slot index, uint32 itemId, uint32
				/// displayId, uint32 stackCount, uint32 price, uint32 durability.
				BuyBackList,

				/// The receiver's summoned persistent pet: sent when it is summoned, dismissed, killed or
				/// changes (spells, level, strategy, name). Payload (game::PetSpellsData): uint64 petGuid
				/// (0 = no persistent pet, the client clears its pet state), uint32 petEntry,
				/// uint8-length name, uint8 levelMode (pet_level_mode), uint8 strategy (pet_strategy),
				/// uint8 canRename, uint8 count, count x uint32 spellId. Temporary pets have no packet.
				PetSpells,

				/// The receiver's summoned persistent pet learned a spell (followed by PetSpells).
				/// Payload (game::PetLearnedSpellData): uint32 spellId.
				PetLearnedSpell,

				/// Experience of the receiver's summoned persistent pet (pet_level_mode::OwnLevel pets
				/// only). Payload (game::PetXpData): uint32 xp, uint32 nextLevelXp.
				PetXp,

				/// Answer to PetNameQuery, also sent unasked to the clients in sight of a pet that was
				/// renamed. Payload (game::PetNameQueryResultData): uint64 guid, uint8 found,
				/// uint8-length name (empty if not found).
				PetNameQueryResult,

				/// A pet action of the receiver failed. Payload (game::PetResultData): uint8 pet_result.
				PetResult,

				/// Answer to client_realm_packet::GuildMemberPositions: the receiver's online guild mates
				/// in the receiver's world instance at their last positions reported by the world node.
				/// Payload: uint16 count, then per member uint64 guid, uint8-length name, float x, float z.
				GuildMemberPositions,

				/// The receiver's character enters a cutscene. The client plays it once its world is
				/// loaded and answers with client_realm_packet::CutsceneBegin. Payload: uint32 cutscene id.
				CutsceneStart,

				/// The receiver's cutscene is over on the server: the answer to
				/// client_realm_packet::CutsceneEnd, or the server ending it on its own.
				/// Payload: uint32 cutscene id, uint8 cutscene_end_reason.
				CutsceneEnd,

				/// [PROXY] A unit started gliding.
				MoveStartGlide,

				/// [PROXY] A unit stopped gliding.
				MoveStopGlide,

				/// Sent to the client when the server ends its gliding (e.g. out of vigor). Payload: uint64 guid.
				ForceStopGlide,

				/// Tells the player why it is not in the world of its group. Sent once per entered world.
				/// Payload: uint8 (world_notice).
				WorldNotice,

				/// Answer to GmShardList. Payload: see game/shard_list.h.
				GmShardListResult,

				/// Answer to EnterWorld if the world is full, and sent again when the position changes.
				/// The character is not in the world; the client may enter with any character meanwhile,
				/// which gives up the position of this one. Payload: uint32 position, starting at 1.
				LoginQueueStatus,

				/// A place is held for the waiting character. The client answers with EnterWorld for the
				/// same character. No payload.
				LoginQueueReady,

				/// Names the way to the world node the character is on. Payload: EnterNodeData.
				EnterNode,

				/// First packet of a world node to a client that connects to it. Payload: NodeNonce.
				NodeChallenge,

				/// The world node's proof. Everything after it is encrypted. Payload: NodeKey.
				NodeProof,

				/// The world node is about to close the connection on purpose. The realm says how it goes on. Empty.
				NodeFarewell,

				/// Answer to CheckCharacterName. Payload: container<uint8> name (as asked), uint8 (character_name_result).
				CharacterNameChecked,

				/// What the account has learned from the tutorial, once per login. Payload: game::TutorialState.
				TutorialState,

				/// Names a world node the character may go to soon. The client connects and waits there while
				/// it plays on. Replaces an earlier one. Payload: EnterNodeData, always direct.
				PrepareNode,

				/// The character will not go there after all. Payload: uint64 ticketId of the PrepareNode.
				CancelNode,

				/// Last packet of the old world node: from now on the node the client waits at has the
				/// character. Payload: uint64 ticketId of the PrepareNode.
				SwitchNode,

				/// The new world node has sent everything the character sees after a change of the shard. Empty.
				ShardArrived,

				/// The shard of the character closes soon. Sent again whenever something changes and after
				/// every arrival in such a shard. Payload: uint8 (world_closing_notice), uint32 seconds left,
				/// uint8-length string with the name of the group member (GroupSwitches only).
				WorldClosing,

				/// Answer to GmNodeList. Payload: see game/shard_list.h.
				GmNodeListResult,

				/// Answer to BuyBagSlot. Payload: uint8 kind (bag_slot_kind), uint8 result (buy_bag_slot_result),
				/// uint8 number of bought slots of this kind.
				BuyBagSlotResult,

				/// Answer to Ping and PingNode. Payload: uint32 sequence of the question.
				Pong,

				/// Counter constant
				Count_,
			};
		}

		/// Result codes sent in an InstanceResetResult packet.
		namespace instance_reset_result
		{
			enum Type : uint8
			{
				/// The instance of the named map was reset. Sent to everyone bound to it.
				Success = 0,
				/// The named map's instance could not be reset because characters are still
				/// inside it. Sent to the character which requested the reset.
				PlayersInside = 1,
				/// The group leader tried to reset the named map's instance while this character
				/// is still inside it. Sent to each character inside.
				BlockedByYou = 2,
				/// Only the group leader may reset the group's instances.
				NotGroupLeader = 3,
				/// The character is not bound to any dungeon instance.
				NothingToReset = 4,
			};
		}

		/// What a WorldNotice packet says.
		namespace world_notice
		{
			enum Type : uint8
			{
				/// The world of the group has no room. The player follows as soon as it has.
				GroupWorldFull = 0,

				/// The player changed worlds too often to follow its group now.
				GroupMovePaused = 1,

				/// What the player asked for needs a part of the realm that is away at the moment.
				ServicesUnavailable = 2,

				/// Where the player wants to go is no place at the moment.
				NoPlace = 3,

				Count_
			};
		}

		/// Action carried by a GmShutdown packet.
		namespace gm_shutdown_action
		{
			enum Type : uint8
			{
				/// Schedules a shutdown, replacing a pending one.
				Start = 0,
				/// Cancels the pending shutdown.
				Cancel = 1,
			};
		}

		/// Identifies which kind of character points were reset in a CharacterPointsReset packet.
		namespace character_points_reset_type
		{
			enum Type
			{
				/// The character's spent talent points were refunded.
				Talents = 0,
				/// The character's spent attribute points were refunded.
				Attributes = 1,
			};
		}

		/// Notification types sent in the ChannelNotify packet.
		namespace channel_notify
		{
			enum Type
			{
				/// The character successfully joined the channel.
				Joined = 0,
				/// The character left the channel.
				Left = 1,
				/// A join request failed because no channel with the given name exists.
				DoesNotExist = 2,
				/// A join request was ignored because the character is already a member.
				AlreadyMember = 3,
			};
		}

		/// Result codes sent in TradeRequestResult.
		namespace trade_result
		{
			enum Type
			{
				Success = 0,
				TargetBusy = 1,
				TooFarAway = 2,
				PlayerNotFound = 3,
				YouAreDead = 4,
				TargetIsDead = 5,
				AlreadyTrading = 6,
				TargetAlreadyTrading = 7,
				Hostile = 8,
				TargetIsLoggingOut = 9,
				YouAreInCombat = 10,
				TargetIsInCombat = 11,
				Declined = 12,
			};
		}

		/// Reason codes sent in TradeSessionClosed.
		namespace trade_close_reason
		{
			enum Type
			{
				Completed = 0,
				Cancelled = 1,
				TooFarAway = 2,
				Death = 3,
				Hostile = 4,
				Disconnected = 5,
			};
		}

		namespace player_login_response
		{
			enum Type
			{
				NoWorldServer,
				NoCharacter,
				RaceOrClassDisabled,

				/// The connection to the world node broke while the character was in the world.
				ConnectionLost,

				/// The character, or the last one of the account, is still being saved. It is worth trying again in a moment.
				CharacterBeingSaved,
			};
		};

		////////////////////////////////////////////////////////////////////////////////
		// Typedefs

		/// Enumerates possible authentification result codes.
		namespace auth_result
		{
			enum Type
			{
				/// Success.
				Success,
				/// Could not log in at this time. Please try again later.
				FailDbBusy,
				/// Unable to validate game version. This may be caused by file corruption or interference of another program. Please visit <site> for more information and possible solutions to this issue.
				FailVersionInvalid,
				/// Downloading...
				FailVersionUpdate,
				/// Unable to connect.
				FailInvalidServer,
				/// Unable to connect.
				FailNoAccess,
				/// Internal error.
				FailInternalError,

				Count_
			};
		}

		typedef auth_result::Type AuthResult;

		/// Enumerates possible character creation results.
		namespace char_create_result
		{
			enum Type
			{
				Unknown,

				/// Something went wrong like unknown class, race etc.
				Error,

				/// The character name is in use.
				NameInUse,

				/// The character class / race is disabled.
				Disabled,

				/// Number of characters on the realm has been reached.
				ServerLimit,

				/// Number of characters on the account has been reached.
				AccountLimit,

				/// The server currently only allows creating characters for players who already have an existing character on the server.
				OnlyExisting,
			};
		}

		typedef char_create_result::Type CharCreateResult;

		/// Enumerates the possible answers to a CheckCharacterName packet.
		namespace character_name_result
		{
			enum Type : uint8
			{
				/// A character with that name can be created right now. The name is not reserved.
				Available = 0,

				/// The name belongs to another character.
				InUse = 1,

				/// The name breaks the naming rules.
				Invalid = 2
			};
		}

		namespace transfer_abort_reason
		{
			enum Type
			{
				None,

				/// Transfer Aborted: instance is full
				MaxPlayers,

				/// Transfer aborted: instance not found
				NotFound,

				/// You have entered too many instances recently.
				TooManyInstances,

				/// Unable to zone in while an encounter is in progress.
				ZoneInCombat
			};
		}

		typedef transfer_abort_reason::Type TransferAbortReason;
	}
}
