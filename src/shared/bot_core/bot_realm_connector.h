// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "bot_object_manager.h"
#include "mmo_client/realm_data.h"

#include "game_protocol/player_connector.h"
#include "auth_protocol/auth_protocol.h"
#include "base/big_number.h"
#include "base/localization.h"
#include "base/signal.h"
#include "game/character_view.h"
#include "game/movement_type.h"
#include "game/movement_info.h"
#include "game/chat_type.h"
#include "game/auto_attack.h"
#include "game/spell_target_map.h"
#include "game/bug_report.h"
#include "game/mail.h"
#include "game/subsystem.h"
#include "game/tutorial_state.h"
#include "game/pet_packets.h"
#include "game/shard_list.h"
#include "game/world_closing_notice.h"

#include "binary_io/reader.h"

#include "asio/io_service.hpp"

#include <array>
#include <deque>
#include <map>
#include <optional>
#include <set>

namespace mmo
{
	/// Represents a party member for the bot.
	struct BotPartyMember
	{
		uint64 guid { 0 };
		std::string name;
		uint8 group { 0 };
		bool assistant { false };
		uint32 status { 0 };
		uint16 health { 0 };
		uint16 maxHealth { 0 };
		uint8 powerType { 0 };
		uint16 power { 0 };
		uint16 maxPower { 0 };
		uint16 level { 0 };
		Vector3 position { Vector3::Zero };
		bool hasHealth { false };
		bool hasPower { false };
		bool hasLevel { false };
		bool hasPosition { false };
	};

	/// A chat line the realm delivered to this bot. NPC speech is not reported.
	struct BotChatMessage
	{
		/// Character guid of the speaker; 0 for system messages.
		uint64 senderGuid { 0 };
		ChatType type { ChatType::Unknown };
		std::string message;
		/// Global channel id for ChatType::Channel, otherwise 0.
		uint32 channelId { 0 };
	};

	/// One item in an open loot window.
	struct BotLootItem
	{
		uint8 slot { 0 };
		uint32 itemId { 0 };
		uint32 count { 0 };

		/// loot_slot_type: only AllowLoot (0) may be taken directly.
		uint8 slotType { 0 };
	};

	/// The loot window the server opened for the bot.
	struct BotLootWindow
	{
		uint64 lootGuid { 0 };
		uint32 money { 0 };
		std::vector<BotLootItem> items;
	};

	/// One line of a quest giver's quest list.
	struct BotQuestMenuEntry
	{
		uint32 questId { 0 };

		/// questgiver_status: Available for a quest on offer, Reward for one ready to turn in,
		/// Incomplete for one in the log that is not done yet.
		uint32 menuIcon { 0 };
		int32 level { 0 };
		std::string title;
	};

	/// A ground zone a spell left: a circle the bot does well to stay out of.
	struct BotSpellZone
	{
		uint32 zoneId { 0 };
		uint64 casterGuid { 0 };
		uint32 spellId { 0 };
		Vector3 position { Vector3::Zero };
		float radius { 0.0f };
		GameTime endMs { 0 };
	};

	/// A group loot roll the server opened.
	struct BotLootRoll
	{
		uint64 lootGuid { 0 };
		uint8 slot { 0 };
		uint32 itemId { 0 };
		GameTime endMs { 0 };
	};

	/// Requests whose answer the connector times: the server's response latency, as a bot feels it.
	namespace bot_request
	{
		enum Type
		{
			/// CastSpell, answered by SpellStart, SpellGo (instant casts send nothing else) or
			/// SpellFailure for the bot itself, whichever comes first. Paired by spell id.
			Cast,

			/// Loot, answered by LootResponse.
			Loot,

			/// NameQuery, answered by NameQueryResult.
			NameQuery,

			/// QuestGiverHello, answered by QuestGiverQuestList.
			QuestHello,

			/// QuestGiverStatusQuery, answered by QuestGiverStatus.
			QuestStatus,

			Count_
		};
	}

	/// A short name for a timed request kind.
	const char* GetBotRequestName(bot_request::Type type);

	/// The last notice about the closing of the shard.
	struct WorldClosingNotice
	{
		uint8 type { game::world_closing_notice::Ended };
		uint32 seconds { 0 };
		std::string name;
		uint32 counter { 0 };
	};

	/// Minimal realm connector variant that tolerates unknown packets and exposes the hooks needed for the bot.
	class BotRealmConnector final
		: public game::PlayerConnector
		, public game::IConnectorListener
	{
	public:
		signal<void(uint8)> AuthenticationResult;
		signal<void()> CharListUpdated;
		signal<void()> Disconnected;

		/// @brief Emitted when the connection to the realm server could not be established.
		signal<void()> ConnectFailed;
		signal<void(game::player_login_response::Type)> EnterWorldFailed;

		/// Fired when the world is full and the character waits, and when it moved up in the queue.
		signal<void(uint32 position)> LoginQueueStatus;

		/// Fired when a place is held for the waiting character. EnterWorld takes it.
		signal<void()> LoginQueueReady;
		signal<void(uint32, Vector3, float)> VerifyNewWorld;
		/// @brief Emitted after the server teleported the bot within its map and the teleport was
		///        acknowledged. The bot now falls at the new position (GetMovementInfo).
		signal<void()> Teleported;

		/// Emitted when the world node gave the bot's character to the node of another shard, where it
		/// has not arrived yet. The bot stays in its world and may go on moving.
		signal<void()> NodeSwitched;
		/// @brief Emitted when the server ended the bot's own glide (ForceStopGlide): the glide was
		///        refused, Vigor ran out, or the glider was taken off. The bot answers with
		///        MoveStopGlide.
		signal<void()> GliderForceStopped;
		/// @brief Emitted when the server roots, stuns, puts to sleep, fears or disorients the bot,
		///        or lifts it: the ack opcode to answer with, the ack id, and whether it applies.
		///        Every one of them must be acked with the Rooted flag set or cleared, or the
		///        server kicks the bot at its next movement packet.
		signal<void(uint16, uint32, bool)> MovementControlChanged;
		/// @brief Emitted when another player offers to revive the dead bot: the caster's guid.
		signal<void(uint64)> ReviveOffered;
		signal<void(game::CharCreateResult)> CharacterCreated;
		signal<void(const std::string&)> PartyInvitationReceived;
		/// @brief Emitted when the bot joins a party or receives an updated party list.
		/// @param leaderGuid The GUID of the party leader.
		/// @param memberCount The number of members in the party.
		signal<void(uint64, uint32)> PartyJoined;
		/// @brief Emitted when the bot leaves or is removed from a party.
		signal<void()> PartyLeft;

		/// @brief Emitted when the server opens a loot window for the bot.
		signal<void(const BotLootWindow&)> LootOpened;

		/// @brief Emitted when a loot request is refused.
		/// @param lootGuid The corpse or object the bot tried to loot.
		/// @param error The loot_error code.
		signal<void(uint64, uint8)> LootFailed;

		/// @brief Emitted when the server opens a group loot roll the bot may vote on.
		signal<void(const BotLootRoll&)> LootRollStarted;

		/// @brief Emitted for every inventory error the server reports (bag full, cannot sell...).
		signal<void(uint8)> InventoryErrorReceived;

		// ============================================================
		// Quest Signals
		// ============================================================

		/// @brief Emitted with the answer to QuestGiverStatusQuery.
		/// @param questGiverGuid The unit asked about.
		/// @param status The questgiver_status it has for this character.
		signal<void(uint64, uint8)> QuestGiverStatusReceived;

		/// @brief Emitted when a quest giver opens its quest list, after QuestGiverHello or a turn-in.
		signal<void(uint64, const std::vector<BotQuestMenuEntry>&)> QuestListReceived;

		/// @brief Emitted when a quest giver shows the details of a quest it offers.
		/// @param questGiverGuid The quest giver.
		/// @param questId The quest shown.
		signal<void(uint64, uint32)> QuestDetailsReceived;

		/// @brief Emitted when a quest ender offers the rewards of a completed quest.
		/// @param questGiverGuid The quest ender.
		/// @param questId The quest being turned in.
		/// @param choiceItems The item ids to choose one from; empty when there is no choice.
		signal<void(uint64, uint32, const std::vector<uint32>&)> QuestRewardOffered;

		/// @brief Emitted when the server confirms a quest was accepted into the quest log.
		signal<void(uint32)> QuestAccepted;

		/// @brief Emitted when a quest was turned in and rewarded.
		/// @param questGiverGuid The quest ender.
		/// @param questId The quest.
		/// @param xp Experience rewarded.
		/// @param money Money rewarded.
		signal<void(uint64, uint32, uint32, uint32)> QuestRewarded;

		/// @brief Emitted when a quest could not be accepted because the quest log is full.
		signal<void()> QuestLogFull;

		// ============================================================
		// Trade, mail and logout
		// ============================================================

		/// @brief Someone asked to trade with the bot. Answer with AcceptTradeInvite or DeclineTradeInvite.
		signal<void(const std::string&, uint64)> TradeInviteReceived;

		/// @brief The answer to InitiateTrade (trade_request_result).
		signal<void(uint8)> TradeRequestAnswered;

		/// @brief A trade window opened with the given character.
		signal<void(const std::string&, uint64)> TradeOpened;

		/// @brief The trade window closed (trade_close_reason; completed or cancelled).
		signal<void(uint8)> TradeClosed;

		/// @brief The server opened the bot's mailbox (after UseObject on a mailbox).
		signal<void(uint64)> MailboxOpened;

		/// @brief The answer to RequestMailList.
		signal<void(const std::vector<MailInfo>&)> MailListReceived;

		/// @brief The answers to SendMail and to MailTakeMoney / MailTakeItem (mail_result).
		signal<void(uint8)> MailSendAnswered;
		signal<void(uint8)> MailTakeAnswered;

		/// @brief The realm took the character out of the world after LogoutRequest.
		signal<void()> LoggedOut;

		/// @brief Emitted when the server answered a timed request.
		/// @param type What was asked.
		/// @param latencyMs Time from sending it to the answer.
		signal<void(bot_request::Type, GameTime)> RequestAnswered;

		/// @brief Emitted for every player or system chat line the realm delivers.
		signal<void(const BotChatMessage&)> ChatMessageReceived;

		/// @brief Emitted for every line a creature says, yells or emotes within earshot. Kept apart
		/// from ChatMessageReceived, whose listeners answer people talking to the bot.
		signal<void(const BotChatMessage&)> UnitChatReceived;

		/// @brief Emitted when the answer to a QueryName call arrives.
		/// @param guid The character guid that was queried.
		/// @param name The character name.
		signal<void(uint64, const std::string&)> NameResolved;

		/// @brief Emitted when a new unit is spawned in the world.
		signal<void(const BotUnit&)> UnitSpawned;

		/// @brief Emitted when a unit is despawned from the world.
		signal<void(uint64)> UnitDespawned;

		/// @brief Emitted when a unit's data is updated.
		signal<void(const BotUnit&)> UnitUpdated;

		// ============================================================
		// Combat Signals
		// ============================================================

		/// @brief Emitted when auto-attack starts (confirmed by server).
		/// @param attackerGuid The GUID of the attacker.
		/// @param victimGuid The GUID of the victim.
		signal<void(uint64, uint64)> AttackStarted;

		/// @brief Emitted when auto-attack stops (confirmed by server).
		/// @param attackerGuid The GUID of the attacker.
		signal<void(uint64)> AttackStopped;

		/// @brief Emitted when a unit in sight starts channeling (ChannelStart).
		/// @param casterGuid The GUID of the channeling unit.
		/// @param spellId The channeled spell.
		/// @param durationMs The channel's duration in milliseconds.
		signal<void(uint64, uint32, int32)> ChannelStarted;

		/// Another unit started casting a spell: caster, spell, cast time in milliseconds.
		signal<void(uint64, uint32, GameTime)> UnitCastStarted;

		/// Another unit's cast failed or was interrupted: caster, spell, result.
		signal<void(uint64, uint32, uint8)> UnitCastFailed;

		/// @brief Emitted when a unit in sight finishes a cast (SpellGo), ours or anyone else's.
		/// @param casterGuid The GUID of the casting unit.
		/// @param spellId The spell that went off.
		signal<void(uint64, uint32)> SpellWentOff;

		/// A periodic aura ticked (PeriodicAuraLog): victim, caster, spell, aura type, the amount
		/// the tick dealt, healed or energized, and whether it was critical.
		signal<void(uint64, uint64, uint32, uint32, uint32, bool)> PeriodicAuraTicked;

		/// @brief Emitted on ChannelUpdate. A remaining time of 0 is the server's only signal that
		///		a channel has ended, whether it ran out, was interrupted or never got going.
		/// @param casterGuid The GUID of the channeling unit.
		/// @param remainingMs The channel time left in milliseconds.
		signal<void(uint64, GameTime)> ChannelUpdated;

		/// @brief Emitted when an attack swing error occurs.
		/// @param error The error code (see attack_swing_event). Never attack_swing_event::Success
		///		-- the return to landing swings is reported by AttackSwingRecovered instead.
		signal<void(AttackSwingEvent)> AttackSwingError;

		/// @brief Emitted when swings start landing again after an AttackSwingError. The server
		///		reports swing outcomes as transitions, so this arrives exactly once per recovery.
		signal<void()> AttackSwingRecovered;

		/// Fired when the realm tells why this character is not in the world of its group (world_notice).
		signal<void(uint8 notice)> WorldNotice;

		/// @brief Emitted when an attack hit occurs (attacker state update).
		/// @param attackerGuid The GUID of the attacker.
		/// @param victimGuid The GUID of the victim.
		/// @param damage The total damage dealt.
		/// @param hitInfo Hit flags (miss, crit, etc.).
		/// @param victimState Victim state (dodge, parry, block, etc.).
		signal<void(uint64, uint64, uint32, uint32, uint32)> AttackHit;

		/// @brief Emitted when we take non-spell damage.
		/// @param targetGuid Our GUID (the damage target).
		/// @param damage The damage amount.
		/// @param flags Damage flags (crit, crushing, etc.).
		signal<void(uint64, uint32, uint8)> DamageReceived;

	private:
		asio::io_service& m_ioService;
		std::string m_realmAddress;
		uint16 m_realmPort { 0 };
		uint16 m_realmPortOverride { 0 };
		std::string m_realmName;
		std::string m_account;
		BigNumber m_sessionKey;
		uint32 m_serverSeed { 0 };
		uint32 m_clientSeed { 0 };
		LocaleIndex m_locale { LocaleIndex::enUS };
		uint32 m_realmId { 0 };

		uint64 m_selectedCharacterGuid { 0 };

		/// A transfer to another map was acknowledged and the new world node is not ready for the
		/// bot's movement yet; VerifyNewWorld waits for that, with where the transfer goes.
		bool m_awaitingWorldSpawn { false };

		/// A world node asked for the time since the bot asked to enter, so the bot has been spawned.
		bool m_isSpawned { false };

		/// The bot changes the shard and its character has not arrived there yet.
		bool m_isChangingShard { false };
		GameTime m_shardChangeStart { 0 };
		GameTime m_lastShardChangeMs { 0 };
		float m_arrivalMaxVigor { 0.0f };
		uint32 m_arrivalHealth { 0 };
		uint32 m_arrivalMaxHealth { 0 };
		uint32 m_shardChanges { 0 };
		uint32 m_loadingScreens { 0 };
		bool m_isTransferPending { false };

		bool m_cutNodeOnTransfer { false };
		bool m_logoutWhileEntering { false };
		bool m_acceptPartyOnTransfer { false };

		/// The bot is in the world: the realm confirmed the map and the world node spawned it.
		bool m_worldEntryVerified { false };

		/// A cutscene to skip once the world entry is verified; the intro of a new character is
		/// announced before that.
		std::optional<uint32> m_deferredCutsceneSkip;

		std::unordered_set<uint32> m_proficiencies;
		std::function<MovementInfo()> m_liveMovement;
		uint32 m_transferMapId { 0 };
		Vector3 m_transferPosition { Vector3::Zero };
		float m_transferFacing { 0.0f };
		MovementInfo m_movementInfo;
		std::string m_lastSpellStateIssue;

		/// Reason the realm gave for terminating this session, if any.
		std::optional<auth::SessionKickReason> m_kickReason;

		/// Subsystem availability as announced by the realm.
		std::array<game::SubsystemStatus, game::subsystem::Count_> m_subsystemStatus{};
		uint32 m_subsystemStatusPackets = 0;
		std::string m_lastBugReportResult;

		/// The name of the last CharacterNameChecked packet and its result (game::character_name_result), or -1 for none.
		std::string m_checkedCharacterName;
		int32 m_characterNameResult = -1;

		/// Last FriendCommandResult received (game::friend_command_result), or -1 for none.
		int32 m_lastFriendCommandResult = -1;

		/// Number of FriendListUpdate packets received.
		uint32 m_friendListUpdates = 0;

		/// The account's tutorial progress as the realm sent it last.
		game::TutorialState m_tutorialState;

		/// Number of TutorialState packets received since the connection was established.
		uint32 m_tutorialStates = 0;

		/// Result of the last GuildCommandResult received (game::guild_command_result), or -1 for none.
		int32 m_lastGuildCommandResult = -1;

		/// Whether the character was invited to a guild and has not accepted.
		bool m_hasGuildInvitation = false;

		/// The summoned persistent pet as the last PetSpells described it (petGuid 0 = none).
		game::PetSpellsData m_petSpells;

		/// Number of PetSpells packets received, so a scenario can wait for the next one.
		uint32 m_petSpellsPackets = 0;

		/// Result of the last PetResult received (pet_result), or -1 for none.
		int32 m_lastPetResult = -1;

		/// Result of the last BuyBagSlotResult received (buy_bag_slot_result), or -1 for none.
		int32 m_lastBuyBagSlotResult = -1;

		/// Last spell visualization the server told us to play, if any.
		struct SpellVisual
		{
			uint64 targetGuid { 0 };
			uint32 visualizationId { 0 };
			uint8 visualEvent { 0 };
		};
		std::optional<SpellVisual> m_lastSpellVisual;

		/// Sound entry id -> guid of the unit it came from (0 for a sound without a source unit), for
		/// every PlaySoundById since the last clear.
		std::map<uint32, uint64> m_heardSounds;

		/// Reason of the last DestroyObjects per object guid (game::despawn_reason), for scenarios.
		std::map<uint64, uint8> m_despawnReasons;

		/// Reason of the last creation block per unit guid (game::spawn_reason), for scenarios.
		std::map<uint64, uint8> m_spawnReasons;
		std::map<uint32, uint32> m_heardSoundCounts;

		// Cutscenes, see SetCutsceneAutoSkip
		bool m_cutsceneAutoSkip = true;
		uint32 m_cutsceneStartCount = 0;
		uint32 m_cutsceneEndCount = 0;
		uint32 m_lastCutsceneId = 0;
		int32 m_lastCutsceneEndReason = -1;

		// Ground zones by id
		std::map<uint32, BotSpellZone> m_spellZones;

		// Chat state
		std::map<uint64, std::string> m_nameCache;
		std::set<uint64> m_pendingNameQueries;

		/// Send times of the timed requests still waiting for an answer, oldest first, per kind.
		std::array<std::deque<GameTime>, bot_request::Count_> m_pendingRequests;

		/// Spell id -> when a cast of it was sent and not answered yet.
		std::map<uint32, GameTime> m_pendingCasts;
		uint64 m_packetsReceived { 0 };
		uint64 m_bytesSent { 0 };

		std::vector<std::pair<uint32, std::string>> m_chatChannels;
		bool m_hasChatChannelList { false };

		// Party state
		std::vector<BotPartyMember> m_partyMembers;
		uint64 m_partyLeaderGuid { 0 };
		bool m_inParty { false };
		bool m_hasPendingPartyInvitation { false };

		// Object management
		BotObjectManager m_objectManager;

		// Combat state
		bool m_isAutoAttacking { false };
		uint64 m_autoAttackTargetGuid { 0 };

		// Line of sight debug check state (dev command responses)
		uint32 m_losResultCounter { 0 };
		bool m_lastLosResult { false };
		Vector3 m_lastLosFrom { Vector3::Zero };
		Vector3 m_lastLosTo { Vector3::Zero };
		Vector3 m_lastLosHit { Vector3::Zero };

		// Most recent GameTimeInfo from the server
		uint32 m_gameTimeInfoCounter { 0 };
		uint32 m_shutdownCountdownCounter { 0 };
		uint32 m_lastShutdownCountdown { 0 };
		game::ShardListData m_lastShardList;
		WorldClosingNotice m_worldClosing;
		uint32 m_shardListCounter { 0 };
		game::NodeListData m_lastNodeList;
		uint32 m_nodeListCounter { 0 };
		GameTime m_lastGameTime { 0 };
		uint32 m_lastGameTimeTransitionMs { 0 };

	public:
		/// A list of character views.
		std::vector<CharacterView> m_characterViews;

	public:
		explicit BotRealmConnector(asio::io_service& io);

		/// Accept unhandled packets without disconnecting.
		PacketParseResult HandleIncomingPacket(game::IncomingPacket& packet) override;

		/// Why the realm terminated this session, if it said so before closing the connection.
		[[nodiscard]] std::optional<auth::SessionKickReason> GetKickReason() const { return m_kickReason; }

		/// Visualization id of the most recent PlaySpellVisual the server sent, or 0 for none.
		/// A spell visual has no gameplay side effect to assert on, so a scenario observes the
		/// packet itself.
		[[nodiscard]] uint32 GetLastSpellVisualId() const { return m_lastSpellVisual ? m_lastSpellVisual->visualizationId : 0; }

		/// Guid the last observed spell visual played on, or 0 for none.
		[[nodiscard]] uint64 GetLastSpellVisualTarget() const { return m_lastSpellVisual ? m_lastSpellVisual->targetGuid : 0; }

		/// Visualization event of the last observed spell visual, or 255 for none.
		[[nodiscard]] uint8 GetLastSpellVisualEvent() const { return m_lastSpellVisual ? m_lastSpellVisual->visualEvent : 255; }

		/// Forgets the last observed spell visual, so a scenario can wait for the next one.
		void ClearLastSpellVisual() { m_lastSpellVisual.reset(); }

		/// Whether the server told this client to play the sound entry since the last clear.
		[[nodiscard]] bool HasHeardSound(const uint32 soundId) const { return m_heardSounds.contains(soundId); }

		/// Guid of the unit a heard sound came from, or 0 if it had none or was not heard.
		[[nodiscard]] uint64 GetHeardSoundSource(const uint32 soundId) const
		{
			const auto it = m_heardSounds.find(soundId);
			return it != m_heardSounds.end() ? it->second : 0;
		}

		/// The game::spawn_reason of the unit's last creation block (Spawned when the server set
		/// object_update_flags::Spawned), or -1 if no creation arrived for it.
		[[nodiscard]] int32 GetLastSpawnReason(const uint64 guid) const
		{
			const auto it = m_spawnReasons.find(guid);
			return it != m_spawnReasons.end() ? static_cast<int32>(it->second) : -1;
		}

		/// The game::despawn_reason of the last DestroyObjects that removed the object, or -1 if it
		/// was never destroyed for this client.
		[[nodiscard]] int32 GetLastDespawnReason(const uint64 guid) const
		{
			const auto it = m_despawnReasons.find(guid);
			return it != m_despawnReasons.end() ? static_cast<int32>(it->second) : -1;
		}

		/// How often the server told this client to play the sound entry since the last clear.
		[[nodiscard]] uint32 GetHeardSoundCount(const uint32 soundId) const
		{
			const auto it = m_heardSoundCounts.find(soundId);
			return it != m_heardSoundCounts.end() ? it->second : 0;
		}

		/// Forgets every heard sound.
		void ClearHeardSounds()
		{
			m_heardSounds.clear();
			m_heardSoundCounts.clear();
		}

		/// Chooses what happens when the server starts a cutscene for this client. A bot has no screen
		/// to watch it on, so by default it reports that it plays and skips right away, which frees
		/// its character again. With false the cutscene is left to the caller (CutsceneBegin,
		/// CutsceneEnd), which is what scenarios testing cutscenes want.
		void SetCutsceneAutoSkip(const bool autoSkip) { m_cutsceneAutoSkip = autoSkip; }

		/// How many cutscenes the server started for this client since the connection was established.
		[[nodiscard]] uint32 GetCutsceneStartCount() const { return m_cutsceneStartCount; }

		/// How many cutscenes the server ended for this client since the connection was established.
		[[nodiscard]] uint32 GetCutsceneEndCount() const { return m_cutsceneEndCount; }

		/// Id of the cutscene the server started or ended last, or 0.
		[[nodiscard]] uint32 GetLastCutsceneId() const { return m_lastCutsceneId; }

		/// The cutscene_end_reason of the last CutsceneEnd, or -1 if none arrived yet.
		[[nodiscard]] int32 GetLastCutsceneEndReason() const { return m_lastCutsceneEndReason; }

		/// Tells the world node that this client started playing the announced cutscene.
		void CutsceneBegin(uint32 cutsceneId);

		/// Tells the world node that this client stopped playing its cutscene.
		void CutsceneEnd(uint32 cutsceneId, bool skipped);

		/// GAME MASTER only. Plays a cutscene for the sender.
		void CheatPlayCutscene(uint32 cutsceneId);

		/// Whether the realm announced the subsystem as available.
		[[nodiscard]] bool IsSubsystemAvailable(game::Subsystem subsystem) const
		{
			return subsystem < game::subsystem::Count_ && m_subsystemStatus[subsystem] == game::subsystem_status::Available;
		}

		/// Number of SubsystemStatus packets received, so a scenario can wait for the next one.
		[[nodiscard]] uint32 GetSubsystemStatusPacketCount() const { return m_subsystemStatusPackets; }

		/// Result of the last bug report ("ACCEPTED", "RATE_LIMITED", ...), or empty for none.
		[[nodiscard]] const std::string& GetLastBugReportResult() const { return m_lastBugReportResult; }

		/// Forgets the last bug report result.
		void ClearLastBugReportResult() { m_lastBugReportResult.clear(); }

		/// Asks the realm whether a name is free for a new character and forgets the last answer.
		void CheckCharacterName(const std::string& name);

		/// The name the realm answered about last, empty for none.
		[[nodiscard]] const std::string& GetCheckedCharacterName() const { return m_checkedCharacterName; }

		/// The realm's last answer about a name (game::character_name_result), or -1 for none.
		[[nodiscard]] int32 GetCharacterNameResult() const { return m_characterNameResult; }

		/// Files a bug report with the given (uncompressed) client JSON.
		void SubmitBugReport(const game::BugReportPayload& payload);

		/// Last friend command result (game::friend_command_result), or -1 for none.
		[[nodiscard]] int32 GetLastFriendCommandResult() const { return m_lastFriendCommandResult; }

		/// Forgets the last friend command result.
		void ClearLastFriendCommandResult() { m_lastFriendCommandResult = -1; }

		/// Number of friend lists received, so a scenario can wait for the next one.
		[[nodiscard]] uint32 GetFriendListUpdateCount() const { return m_friendListUpdates; }

		/// The account's tutorial progress as the realm sent it last. Own changes only show up here after
		/// the next login, so scenarios see what the realm stored.
		[[nodiscard]] const game::TutorialState& GetTutorialState() const { return m_tutorialState; }

		/// Number of tutorial states received since the connection was established.
		[[nodiscard]] uint32 GetTutorialStateCount() const { return m_tutorialStates; }

		/// Reports a completed tutorial lesson.
		void CompleteTutorialLesson(uint16 lessonId);

		/// Switches the tutorial hints of the account on or off.
		void SetTutorialEnabled(bool enabled);

		/// Forgets the account's tutorial progress.
		void ResetTutorial();

		/// Adds a character to the friend list by name.
		void FriendInvite(const String& name);

		/// Asks the realm for the friend list.
		void RequestFriendList();

		/// Result of the last guild command (game::guild_command_result), or -1 for none.
		[[nodiscard]] int32 GetLastGuildCommandResult() const { return m_lastGuildCommandResult; }

		/// Forgets the last guild command result.
		void ClearLastGuildCommandResult() { m_lastGuildCommandResult = -1; }

		/// The summoned persistent pet as the last PetSpells described it; petGuid is 0 if there is none.
		[[nodiscard]] const game::PetSpellsData& GetPetSpells() const { return m_petSpells; }

		/// Number of PetSpells packets received in this session.
		[[nodiscard]] uint32 GetPetSpellsPacketCount() const { return m_petSpellsPackets; }

		/// Result of the last pet action that failed (pet_result), or -1 for none.
		[[nodiscard]] int32 GetLastPetResult() const { return m_lastPetResult; }

		/// Forgets the last pet result.
		void ClearLastPetResult() { m_lastPetResult = -1; }

		/// Gives a command (pet_command) to all pets of the character.
		void PetCommand(uint8 command, uint64 target, uint32 param);

		/// Renames the summoned persistent pet.
		void PetRename(const String& name);

		/// Whether the character was invited to a guild and has not accepted.
		[[nodiscard]] bool HasGuildInvitation() const { return m_hasGuildInvitation; }

		/// Accepts the last invitation to a guild.
		void GuildAccept();

		/// Invites a character to the own guild by name.
		void GuildInvite(const String& name);

		/// Leaves the own guild (disbands it if the character leads it).
		void GuildLeave();

		/// GAME MASTER only. Creates a guild led by this character.
		void CheatCreateGuild(const String& name);

		/// GAME MASTER only. Switches a subsystem realm-wide.
		void CheatSetSubsystem(game::Subsystem subsystem, bool enabled);

	public:
		// ~ Begin IConnectorListener
		bool connectionEstablished(bool success) override;
		void connectionLost() override;
		void connectionMalformedPacket() override;
		PacketParseResult connectionPacketReceived(game::IncomingPacket& packet) override;
		// ~ End IConnectorListener

		void SetLoginData(const std::string& accountName, const BigNumber& sessionKey);

		/// Sets the language to log in with. Takes effect with the next connection to a realm.
		void SetLocale(const LocaleIndex locale) { m_locale = locale; }

		[[nodiscard]] LocaleIndex GetLocale() const { return m_locale; }

		void ConnectToRealm(const RealmData& data);

		/// The port of the realm the client connected to last.
		[[nodiscard]] uint16 GetRealmPort() const { return m_realmPort; }

		/// Test aid: connects to this port instead of the one in the realm list, to choose a worker. 0 turns it off.
		void SetRealmPortOverride(const uint16 port) { m_realmPortOverride = port; }

		void Connect(const std::string& realmAddress, uint16 realmPort, const std::string& accountName, const std::string& realmName, BigNumber sessionKey);

		void EnterWorld(const CharacterView& character);

		void CreateCharacter(const std::string& name, uint8 race, uint8 characterClass, uint8 characterGender, const AvatarConfiguration& customization);

		void RequestCharEnum();

		/// Deletes one of the account's characters at character select. The realm answers with a
		/// fresh character list.
		void DeleteCharacter(uint64 guid);

		void SendChatMessage(const String& message, ChatType chatType, const String& target);

		/// Asks the realm for a character name. The answer is cached and announced through
		/// NameResolved; a guid already cached or already asked for is not asked for again.
		void QueryName(uint64 guid);

		/// The cached name of a character, or null if it was never resolved.
		[[nodiscard]] const std::string* GetCachedName(uint64 guid) const;

		/// Asks the realm to add this character to a chat channel by name.
		void JoinChatChannel(const std::string& name);

		/// Global id of a joined chat channel by case-insensitive name, or 0 if not a member.
		[[nodiscard]] uint32 FindChatChannelId(const std::string& name) const;

		/// Whether the realm has sent the channel membership list for this session yet.
		[[nodiscard]] bool HasChatChannelList() const { return m_hasChatChannelList; }

		void SendMovementUpdate(uint64 characterId, uint16 opCode, const MovementInfo& info);

		void SendTimeSyncResponse(uint32 syncIndex, GameTime clientTimestamp);

		void SendMoveWorldPortAck();

		void SendMovementSpeedAck(MovementType type, uint32 ackId, float speed, const MovementInfo& movementInfo);

		void SendMoveTeleportAck(uint32 ackId, const MovementInfo& movementInfo);

		/// Acknowledges a MoveCharge packet so the server can start the charge movement.
		void SendMoveChargeAck(uint32 ackId, const MovementInfo& movementInfo, float speed);

		const std::vector<CharacterView>& GetCharacterViews() const { return m_characterViews; }

		const MovementInfo& GetMovementInfo() const { return m_movementInfo; }

		uint64 GetSelectedGuid() const { return m_selectedCharacterGuid; }

		/// How often the bot arrived in another shard without a loading screen.
		[[nodiscard]] uint32 GetShardChangeCount() const { return m_shardChanges; }

		/// How long the bot was without a world node at the last of these changes.
		[[nodiscard]] GameTime GetLastShardChangeMs() const { return m_lastShardChangeMs; }

		/// The maximum Vigor (it takes a glider) of the character in the very first packet of the new world node.
		[[nodiscard]] float GetArrivalMaxVigor() const { return m_arrivalMaxVigor; }

		/// The health of the character in that packet, before regeneration can hide a loss.
		[[nodiscard]] uint32 GetArrivalHealth() const { return m_arrivalHealth; }

		/// The maximum health of the character in that packet.
		[[nodiscard]] uint32 GetArrivalMaxHealth() const { return m_arrivalMaxHealth; }

		/// How often a real client would have shown a loading screen since it entered the world.
		[[nodiscard]] uint32 GetLoadingScreenCount() const { return m_loadingScreens; }

		void AcceptPartyInvitation();

		void DeclinePartyInvitation();

		// ============================================================
		// Party Information Methods
		// ============================================================

		/// Checks if the bot is currently in a party.
		bool IsInParty() const { return m_inParty; }

		/// Whether a party invitation arrived that was not yet accepted or declined. The realm
		/// disconnects a client that accepts without one, so check this before accepting.
		bool HasPendingPartyInvitation() const { return m_hasPendingPartyInvitation; }

		/// Gets the number of members in the party (including the bot).
		uint32 GetPartyMemberCount() const { return m_inParty ? static_cast<uint32>(m_partyMembers.size()) : 0; }

		/// Gets the GUID of the party leader.
		uint64 GetPartyLeaderGuid() const { return m_partyLeaderGuid; }

		/// Checks if the bot is the party leader.
		bool IsPartyLeader() const { return m_inParty && m_partyLeaderGuid == m_selectedCharacterGuid; }

		/// Gets a party member by index.
		const BotPartyMember* GetPartyMember(uint32 index) const;

		/// Gets a party member by GUID.
		const BotPartyMember* GetPartyMemberByGuid(uint64 guid) const;

		/// Gets all party member GUIDs.
		std::vector<uint64> GetPartyMemberGuids() const;

		// ============================================================
		// Party Action Methods
		// ============================================================

		/// Leaves the current party.
		void LeaveParty();

		/// Resets the dungeon instances the character is bound to (/resetinstance). Alone, it
		/// resets its own; in a group, only the leader may. Fails while anyone is inside.
		void ResetInstances();

		/// Kicks a player from the party by name.
		void KickFromParty(const std::string& playerName);

		/// Invites a player to the party by name.
		void InviteToParty(const std::string& playerName);

		/// Equips the item in the given bag slot into the first matching equipment slot.
		/// @param bag The bag index (255 for the backpack).
		/// @param slot The slot inside that bag.
		void AutoEquipItem(uint8 bag, uint8 slot);

		/// Where acks read the bot's movement state from. The session's is the live one; without a
		/// source the connector's own copy is used, which is wherever the bot last teleported to.
		void SetLiveMovementSource(std::function<MovementInfo()> source) { m_liveMovement = std::move(source); }

		/// Answers a MovementControlChanged with the bot's movement state after the change.
		void SendMovementControlAck(uint16 ackOpCode, uint32 ackId, const MovementInfo& movementInfo);

		/// The weapon and armor proficiencies the server has granted the character.
		[[nodiscard]] const std::unordered_set<uint32>& GetProficiencies() const { return m_proficiencies; }

		/// Uses an item - drinks, eats, reads - on the given targets.
		void UseItem(uint8 bag, uint8 slot, uint64 itemGuid, const SpellTargetMap& targetMap);

		/// Destroys the given number of items of the stack in a bag slot.
		void DestroyItem(uint8 bag, uint8 slot, uint8 count);

		/// Swaps the contents of two slots of the character's own inventory (equipment, backpack and
		/// bag slots, all relative to Bag_0), e.g. to equip a backpack item into a specific equipment
		/// slot such as the off hand, which AutoEquipItem never picks for a one-handed weapon.
		/// @param srcSlot The source slot.
		/// @param dstSlot The destination slot.
		void SwapInventoryItems(uint8 srcSlot, uint8 dstSlot);

		/// Moves an item to another slot, also into or out of a bag. An item there comes back in a swap.
		/// @param srcBag The bag of the item: 255, or the slot of a bag in bag 255.
		/// @param srcSlot The slot inside that bag.
		/// @param dstBag The bag of the destination.
		/// @param dstSlot The slot inside that bag.
		void SwapItem(uint8 srcBag, uint8 srcSlot, uint8 dstBag, uint8 dstSlot);

		/// Moves part of a stack into an empty slot.
		/// @param srcBag The bag of the stack (255 for the backpack).
		/// @param srcSlot The slot of the stack inside that bag.
		/// @param dstBag The bag of the empty slot.
		/// @param dstSlot The empty slot inside that bag.
		/// @param count How many items to move.
		void SplitItem(uint8 srcBag, uint8 srcSlot, uint8 dstBag, uint8 dstSlot, uint8 count);

		/// Stacks up and sorts the items in the backpack and bags.
		void SortInventory();

		// ============================================================
		// Object Management Methods
		// ============================================================

		/// Gets the object manager containing all known units.
		BotObjectManager& GetObjectManager() { return m_objectManager; }

		/// Gets the object manager containing all known units (const).
		const BotObjectManager& GetObjectManager() const { return m_objectManager; }

		/// Gets the latest spell-state issue mirrored by packet handling or cast validation.
		const std::string& GetLastSpellStateIssue() const { return m_lastSpellStateIssue; }

		// ============================================================
		// Combat Methods
		// ============================================================

		/// Starts auto-attack against a target.
		/// @param targetGuid The GUID of the target to attack.
		void SendAttackStart(uint64 targetGuid);

		/// Stops auto-attack.
		void SendAttackStop();

		/// Releases the corpse and revives at the bind point, the same way a player does after
		/// dying. Deliberately not the GM revive cheat: the point of a bot is to walk the paths a
		/// player walks, and the release path is where the interesting server work happens.
		void SendReviveRequest();

		/// Accepts or declines a revive another player offered (ReviveOffered).
		void SendReviveResponse(bool accept);

		/// Sends a spell cast request using the standard spell target map contract.
		/// @return True if the request was queued locally, false if it was rejected before send.
		bool SendCastSpell(uint32 spellId, const SpellTargetMap& targetMap, bool autoFlush = true);

		/// Checks if the bot is currently auto-attacking.
		bool IsAutoAttacking() const { return m_isAutoAttacking; }

		/// Gets the GUID of the current auto-attack target.
		uint64 GetAutoAttackTarget() const { return m_autoAttackTargetGuid; }

		/// Registers the world/runtime packet handlers without going through live auth.
		/// Exposed to keep packet-level unit tests deterministic.
		void PrimeWorldSessionForTesting(uint64 selectedGuid = 0);

		// ============================================================
		// Target Selection & GM Commands (server built with MMO_WITH_DEV_COMMANDS)
		// ============================================================

		/// Sets the selected target object of the controlled player (0 to deselect).
		void SetSelection(uint64 guid);

		/// GAME MASTER only. Spawns a temporary monster near the player.
		void CheatCreateMonster(uint32 entry);

		/// GAME MASTER only. Destroys the monster with the given guid.
		void CheatDestroyMonster(uint64 guid);

		/// GAME MASTER only. Spawns a temporary world object (e.g. a door) at the player's
		/// position with the given initial state (doors: 0 = closed, 1 = open).
		void CheatCreateObject(uint32 entry, uint32 state);

		/// GAME MASTER only. Requests a server-side line of sight check from the player to the
		/// object with the given guid. The result arrives asynchronously — poll GetLosResultCounter
		/// for a change and then read GetLastLosResult.
		void CheatCheckLineOfSight(uint64 targetGuid);

		/// Cancels the cast the bot is casting, as a player does to free itself for another.
		void CancelCast();

		/// Returns how many DebugLineOfSightResult packets have been received so far.
		uint32 GetLosResultCounter() const { return m_losResultCounter; }

		/// Returns the result of the most recent line of sight check (true = clear).
		bool GetLastLosResult() const { return m_lastLosResult; }

		/// The ray the most recent line of sight check tested (eye to eye) and where it was
		/// blocked; the hit point is the ray's end when it was clear.
		const Vector3& GetLastLosFrom() const { return m_lastLosFrom; }
		const Vector3& GetLastLosTo() const { return m_lastLosTo; }
		const Vector3& GetLastLosHit() const { return m_lastLosHit; }

		/// GAME MASTER only. Changes the realm-wide time of day. Every player on the realm, this
		/// one included, then receives a GameTimeInfo with a non-zero transition.
		void CheatSetTimeOfDay(GameTime timeOfDay, uint32 transitionMs);

		/// GAME MASTER only. Returns the realm-wide time of day to the realm's system time.
		void CheatResetTimeOfDay(uint32 transitionMs);

		/// Returns how many GameTimeInfo packets have been received so far.
		uint32 GetGameTimeInfoCounter() const { return m_gameTimeInfoCounter; }

		/// Returns the time of day of the most recent GameTimeInfo, in milliseconds since midnight.
		GameTime GetLastGameTime() const { return m_lastGameTime; }

		/// Returns the transition length of the most recent GameTimeInfo (0 = plain clock sync).
		uint32 GetLastGameTimeTransitionMs() const { return m_lastGameTimeTransitionMs; }

		/// Schedules (gm_shutdown_action::Start) or cancels a realm shutdown. Needs gm_level 3.
		void GmShutdown(uint8 action, uint32 delaySeconds);

		/// Incremented for every ShutdownCountdown received.
		uint32 GetShutdownCountdownCounter() const { return m_shutdownCountdownCounter; }

		/// Seconds of the last ShutdownCountdown (ShutdownCountdownCancelled after a cancel).
		uint32 GetLastShutdownCountdown() const { return m_lastShutdownCountdown; }

		/// Requests the shards of the realm. Needs gm_level 2.
		void GmShardList();

		/// Moves this character into another shard of its map. Needs gm_level 2.
		void GmShardGoto(const std::string& shard);

		/// Closes a shard after a countdown (senior game master).
		void GmShardClose(const std::string& shard, uint32 seconds);

		/// GAME MASTER (gm_level::SeniorGm) only. Stops a shard from attracting players, it closes once it is empty.
		/// @param shard The shard id or a unique start of it.
		void GmShardDrain(const std::string& shard);

		/// GAME MASTER (gm_level::SeniorGm) only. Requests the world nodes of the realm.
		void GmNodeList();

		/// GAME MASTER (gm_level::SeniorGm) only. Moves the players of a world node to others and shuts it down.
		/// @param name The name of the node.
		/// @param seconds The countdown, 0 for the realm's setting.
		void GmNodeRetire(const std::string& name, uint32 seconds);

		/// GAME MASTER (gm_level::SeniorGm) only. Takes a retiring world node back into the pool.
		/// @param name The name of the node.
		void GmNodeRetireCancel(const std::string& name);

		/// Asks to leave the closing shard now.
		void SwitchWorldNow();

		[[nodiscard]] const WorldClosingNotice& GetWorldClosing() const { return m_worldClosing; }

		/// Incremented for every shard list received.
		uint32 GetShardListCounter() const { return m_shardListCounter; }

		/// The most recent shard list.
		const game::ShardListData& GetLastShardList() const { return m_lastShardList; }

		/// Incremented for every node list received.
		uint32 GetNodeListCounter() const { return m_nodeListCounter; }

		/// The most recent node list.
		const game::NodeListData& GetLastNodeList() const { return m_lastNodeList; }

		/// GAME MASTER only. Learns the given spell.
		void CheatLearnSpell(uint32 spellId);

		/// GAME MASTER only. Unlocks the given emote.
		void CheatLearnEmote(uint32 emoteId);

		/// GAME MASTER only. Grants the selected player (the sender if none) a stored pet.
		void CheatPetAdd(uint32 petEntry);

		/// GAME MASTER only. Removes a stored pet from the selected player (the sender if none).
		void CheatPetRemove(uint32 petEntry);

		/// GAME MASTER only. Tames the selected creature, ignoring the level check.
		void CheatPetTame();

		/// GAME MASTER only. Makes the selected creature the sender's temporary pet.
		void CheatPetMake();

		/// Performs an animated emote (one-shot, pose or mood).
		void SendEmote(uint32 emoteId, uint64 targetGuid);

		/// Cycles the pose variant of the current stand-state context (/pose).
		void SendCyclePose();

		/// GAME MASTER only. Increases the player level by the given amount.
		void CheatLevelUp(uint8 levels);

		/// Spends one attribute point on the attribute with the given id.
		void AddAttributePoint(uint32 attributeId);

		/// GAME MASTER only. Increases the active class level by the given amount.
		void CheatClassLevelUp(uint8 levels);

		/// GAME MASTER only. Gives money (in copper) to the player.
		void CheatGiveMoney(uint32 amount);

		/// GAME MASTER only. Adds an item to the player inventory.
		void CheatAddItem(uint32 itemId, uint8 count);

		/// GAME MASTER only. Teleports the player to the given map position.
		void CheatWorldPort(uint32 mapId, const Vector3& position, float facing);

		/// Teleports the named player to this character (GM).
		void CheatSummon(const std::string& playerName);

		/// Teleports this character to the named player (GM).
		void CheatTeleportToPlayer(const std::string& playerName);

		/// Follows the named player into every instance from now on, or nobody without a name (GM).
		void CheatGhost(const std::string& playerName);

		/// GAME MASTER only. Changes the player movement speed.
		void CheatSpeed(float speed);

		/// GAME MASTER only. Instantly kills the selected unit.
		void CheatKill();

		/// @brief Requests the loot window for a corpse or world object.
		/// @param lootObjectGuid Guid of the unit or object to loot.
		void Loot(uint64 lootObjectGuid);

		/// @brief Closes the loot window for a corpse or world object.
		/// @param lootObjectGuid Guid of the unit or object being looted.
		void LootRelease(uint64 lootObjectGuid);

		/// @brief Takes one item from the open loot window into the bags.
		void AutoStoreLootItem(uint8 lootSlot);

		/// @brief Takes the money from the open loot window.
		void LootMoney();

		/// @brief Sells a whole item stack to a vendor the bot stands next to.
		void SellItem(uint64 vendorGuid, uint64 itemGuid);

		/// @brief Buys items from a vendor the bot stands next to.
		void BuyItem(uint64 vendorGuid, uint32 itemId, uint8 count);

		/// @brief Buys a spell from a trainer the bot stands next to.
		void TrainerBuySpell(uint64 trainerGuid, uint32 spellId);

		/// @brief Tells the server the bot walked into an area trigger (a portal, say).
		void SendAreaTriggerTriggered(uint32 triggerId);

		/// @brief Votes on a group loot roll (roll_vote: 0 pass, 1 need, 2 greed).
		void SendLootRoll(uint64 lootGuid, uint8 slot, uint8 vote);

		/// @brief The ground zones currently active around the bot, by zone id.
		[[nodiscard]] const std::map<uint32, BotSpellZone>& GetSpellZones() const { return m_spellZones; }

		/// @brief Spends talent points on a talent.
		/// @param rank Zero-based rank to learn.
		void LearnTalent(uint32 talentId, uint8 rank);

		/// GAME MASTER only. Toggles damage immunity on the sender's character.
		void CheatGodmode(bool enable);

		/// GAME MASTER only. Toggles game master invisibility on the sender's character.
		void CheatInvisible(bool enable);

		/// GAME MASTER only. Sets an instance-scoped variable in the world instance the character is
		///	in, so a scenario can put an encounter into a given state without having to reach it
		///	through gameplay.
		///	@param key The variable key, matching the one an InstanceVariable condition reads.
		///	@param value The value to assign.
		void CheatSetInstanceVariable(uint32 key, int64 value);

		/// GAME MASTER only. Deals raw damage to the currently selected unit, through the normal
		///	damage path so health-threshold triggers fire. Lets a scenario walk a boss across its
		///	phase thresholds without depending on the test character's damage output.
		///	@param amount The amount of damage to deal.
		void CheatDamage(uint32 amount);

		/// Opens the bank at a banker within reach and buys the next bank bag slot there.
		void BuyBankBagSlot(uint64 bankerGuid);

		/// Buys the next bag slot of a kind. Forgets the result of the last purchase.
		/// @param kind The kind of the slot.
		/// @param expectedCount How many slots of this kind the bot believes to have bought already.
		void BuyBagSlot(bag_slot_kind::Type kind, uint8 expectedCount);

		/// Tells the server whether looted items should go into the realm bags first.
		void SetLootToRealmBags(bool enabled);

		/// Result of the last purchase of a bag slot (buy_bag_slot_result), or -1 for none.
		[[nodiscard]] int32 GetLastBuyBagSlotResult() const { return m_lastBuyBagSlotResult; }

		/// GAME MASTER only. Clears every cooldown of the current target (or of the character).
		void CheatResetCooldowns();

		/// GAME MASTER only. Heals the current target (or the character) to full health.
		void CheatHeal();

		/// GAME MASTER only. Revives the current target (or the character without one).
		void CheatRevive();

		/// GAME MASTER only. Fills mana, rage and energy of the current target (or the character).
		void CheatRestorePower();

		/// @brief Packets received and bytes sent over the realm connection since the connector was
		///        made. Never reset, so a host can sample them for rates across reconnects.
		[[nodiscard]] uint64 GetPacketsReceived() const { return m_packetsReceived; }
		[[nodiscard]] uint64 GetBytesSent() const { return m_bytesSent; }

		/// @brief Uses a world object that is used without a spell, such as a mailbox.
		void UseObject(uint64 objectGuid);

		/// @brief Picks an option of an npc's gossip menu.
		/// @param npcGuid The npc the bot is talking to.
		/// @param gossipMenu Id of the menu page the option is on.
		/// @param gossipOption Id of the option within that page.
		void ExecuteGossipAction(uint64 npcGuid, uint32 gossipMenu, uint32 gossipOption);

		/// @brief Asks to trade with a character the bot stands next to.
		void InitiateTrade(uint64 targetGuid);
		void AcceptTradeInvite();
		void DeclineTradeInvite();

		/// @brief Puts money on the trade window, in copper.
		void TradeSetMoney(uint32 amount);

		/// @brief Accepts the trade as it stands; it completes once both sides accepted.
		void AcceptTrade();
		void CancelTrade();

		/// @brief Mail at an open mailbox.
		void RequestMailList();
		void SendMail(const std::string& recipient, const std::string& subject, const std::string& body, uint32 money);
		void MailTakeMoney(uint64 mailId);

		/// @brief Asks the realm to take the character out of the world, back to the character list.
		void Logout();

		/// Cuts the connection to the world node as soon as the next map change is announced.
		void CutNodeOnTransfer() { m_cutNodeOnTransfer = true; }

		/// Accepts the pending party invitation in the middle of the next map change, while no world node has the character.
		void AcceptPartyOnTransfer() { m_acceptPartyOnTransfer = true; }

		/// Asks for the logout as soon as the realm confirmed the next login, before the character is there.
		void LogoutWhileEntering() { m_logoutWhileEntering = true; }

		/// @brief Sets the party's loot rules; the leader only.
		/// @param method loot_method value.
		void SetLootMethod(uint8 method, uint64 masterGuid, uint8 threshold);

		/// @brief Asks for the quest giver status of a unit the bot can see.
		void QuestGiverStatusQuery(uint64 questGiverGuid);

		/// @brief Opens a quest giver's quest list. The bot must stand next to it.
		void QuestGiverHello(uint64 questGiverGuid);

		/// @brief Asks a quest giver for the details of a quest it offers.
		void QuestGiverQueryQuest(uint64 questGiverGuid, uint32 questId);

		/// @brief Accepts a quest a quest giver offers.
		void AcceptQuest(uint64 questGiverGuid, uint32 questId);

		/// @brief Starts turning in a quest at its quest ender; the server answers with the rewards.
		void QuestGiverCompleteQuest(uint64 questGiverGuid, uint32 questId);

		/// @brief Takes the rewards of a completed quest.
		/// @param rewardChoice Index into the quest's reward choices; ignored without any.
		void QuestGiverChooseQuestReward(uint64 questGiverGuid, uint32 questId, uint32 rewardChoice);

		/// @brief Removes a quest from the quest log.
		void AbandonQuest(uint32 questId);

		/// GAME MASTER only. Accepts the given quest without a questgiver interaction.
		void CheatAcceptQuest(uint32 questId);

		/// GAME MASTER only. Turns in the given completed quest without a quest ender interaction.
		void CheatTurnInQuest(uint32 questId, uint8 rewardChoice);

		/// GAME MASTER only. Destroys every item in the characters backpack (equipment is kept).
		void CheatClearInventory();

	private:
		/// Notes that a timed request was sent, and that its answer arrived. Answers pair with the
		/// oldest outstanding request of the kind; one older than a few seconds is given up on.
		void BeginRequest(bot_request::Type type);
		void EndRequest(bot_request::Type type);

		/// Cast requests pair by spell: a cast is answered by the first SpellStart, SpellGo or
		/// SpellFailure of that spell, and a newer cast of the same spell replaces an unanswered one.
		void BeginCastRequest(uint32 spellId);
		void EndCastRequest(uint32 spellId);

		void connectionDataSent(size_t size) override;

		// ~ Begin game::PlayerConnector
		PacketParseResult HandlePlayerPacket(game::IncomingPacket& packet) override;
		[[nodiscard]] bool HasOwnCharacter() const override { return GetSelf() != nullptr; }
		void OnNodeDataSent(size_t size) override { m_bytesSent += size; }
		void OnNodeSwitched() override;
		// ~ End game::PlayerConnector

		/// Forgets everything the world node told the bot about its surroundings.
		void ForgetSurroundings();

		/// Tells the world node of the new shard where the bot is by now.
		void ReportShardArrival();

		/// The bot's character is in the world and the world node takes its packets.
		void EnterVerifiedWorld(const Vector3& position);

		void RegisterWorldPacketHandlers();
		BotUnit* GetSelfMutable();
		const BotUnit* GetSelf() const;
		void UpdateSpellStateIssue(const std::string& issue);
		void ClearSpellStateIssue();

		PacketParseResult OnAuthChallenge(game::IncomingPacket& packet);

		PacketParseResult OnAuthSessionResponse(game::IncomingPacket& packet);

		PacketParseResult OnKickReason(game::IncomingPacket& packet);

		PacketParseResult OnPlaySpellVisual(game::IncomingPacket& packet);

		PacketParseResult OnPlaySoundById(game::IncomingPacket& packet);

		PacketParseResult OnCutsceneStart(game::IncomingPacket& packet);

		PacketParseResult OnCutsceneEnd(game::IncomingPacket& packet);

		PacketParseResult OnSubsystemStatus(game::IncomingPacket& packet);

		PacketParseResult OnBugReportResult(game::IncomingPacket& packet);

		PacketParseResult OnCharacterNameChecked(game::IncomingPacket& packet);

		PacketParseResult OnFriendCommandResult(game::IncomingPacket& packet);

		PacketParseResult OnFriendListUpdate(game::IncomingPacket& packet);

		PacketParseResult OnTutorialState(game::IncomingPacket& packet);

		PacketParseResult OnGuildCommandResult(game::IncomingPacket& packet);
		PacketParseResult OnGuildInvite(game::IncomingPacket& packet);

		PacketParseResult OnCharEnum(game::IncomingPacket& packet);

		PacketParseResult OnLoginVerifyWorld(game::IncomingPacket& packet);

		PacketParseResult OnEnterWorldFailed(game::IncomingPacket& packet);
		PacketParseResult OnLoginQueueStatus(game::IncomingPacket& packet);
		PacketParseResult OnLoginQueueReady(game::IncomingPacket& packet);

		PacketParseResult OnTimeSyncRequest(game::IncomingPacket& packet);

		PacketParseResult OnTransferPending(game::IncomingPacket& packet);

		PacketParseResult OnNewWorld(game::IncomingPacket& packet);

		PacketParseResult OnCharCreateResponse(game::IncomingPacket& packet);

		PacketParseResult OnMoveTeleport(game::IncomingPacket& packet);

		/// Handles the MoveCharge packet: acknowledges immediately so the server starts the
		/// charge movement (the bot does not simulate the path; the server moves the character).
		PacketParseResult OnMoveCharge(game::IncomingPacket& packet);

		PacketParseResult OnForceMovementSpeedChange(game::IncomingPacket& packet);

		PacketParseResult OnIgnoredPacket(game::IncomingPacket& packet);

		PacketParseResult OnGroupInvite(game::IncomingPacket& packet);

		PacketParseResult OnGroupList(game::IncomingPacket& packet);

		PacketParseResult OnGroupDestroyed(game::IncomingPacket& packet);

		PacketParseResult OnGroupSetLeader(game::IncomingPacket& packet);

		PacketParseResult OnPartyMemberStats(game::IncomingPacket& packet);

		PacketParseResult OnUpdateObject(game::IncomingPacket& packet);

		PacketParseResult OnCompressedUpdateObject(game::IncomingPacket& packet);

		PacketParseResult HandleObjectUpdate(io::Reader& reader);

		PacketParseResult OnDestroyObjects(game::IncomingPacket& packet);

		PacketParseResult OnDebugLineOfSightResult(game::IncomingPacket& packet);

		PacketParseResult OnGameTimeInfo(game::IncomingPacket& packet);

		PacketParseResult OnShutdownCountdown(game::IncomingPacket& packet);
		PacketParseResult OnGmShardListResult(game::IncomingPacket& packet);
		PacketParseResult OnGmNodeListResult(game::IncomingPacket& packet);

		PacketParseResult OnWorldClosing(game::IncomingPacket& packet);
		PacketParseResult OnWorldNotice(game::IncomingPacket& packet);

		PacketParseResult OnPetSpells(game::IncomingPacket& packet);
		PacketParseResult OnPetResult(game::IncomingPacket& packet);
		PacketParseResult OnPetNameQueryResult(game::IncomingPacket& packet);

		PacketParseResult OnNameQueryResult(game::IncomingPacket& packet);
		PacketParseResult OnChatMessage(game::IncomingPacket& packet);
		PacketParseResult OnLootResponse(game::IncomingPacket& packet);
		PacketParseResult OnSpellZoneStart(game::IncomingPacket& packet);
		PacketParseResult OnSpellZoneEnd(game::IncomingPacket& packet);
		PacketParseResult OnStartLootRoll(game::IncomingPacket& packet);
		PacketParseResult OnSetProficiency(game::IncomingPacket& packet);
		PacketParseResult OnMovementControl(game::IncomingPacket& packet);
		PacketParseResult OnReviveOffer(game::IncomingPacket& packet);
		PacketParseResult OnInventoryError(game::IncomingPacket& packet);
		PacketParseResult OnBuyBagSlotResult(game::IncomingPacket& packet);
		PacketParseResult OnQuestGiverStatus(game::IncomingPacket& packet);
		PacketParseResult OnQuestGiverQuestList(game::IncomingPacket& packet);
		PacketParseResult OnQuestGiverQuestDetails(game::IncomingPacket& packet);
		PacketParseResult OnQuestGiverOfferReward(game::IncomingPacket& packet);
		PacketParseResult OnQuestGiverQuestComplete(game::IncomingPacket& packet);
		PacketParseResult OnQuestAccepted(game::IncomingPacket& packet);
		PacketParseResult OnQuestLogFull(game::IncomingPacket& packet);
		PacketParseResult OnTradeInvite(game::IncomingPacket& packet);
		PacketParseResult OnTradeRequestResult(game::IncomingPacket& packet);
		PacketParseResult OnTradeSessionOpened(game::IncomingPacket& packet);
		PacketParseResult OnTradeSessionClosed(game::IncomingPacket& packet);
		PacketParseResult OnShowMailbox(game::IncomingPacket& packet);
		PacketParseResult OnMailList(game::IncomingPacket& packet);
		PacketParseResult OnMailSendResult(game::IncomingPacket& packet);
		PacketParseResult OnMailTakeResult(game::IncomingPacket& packet);
		PacketParseResult OnLogoutResponse(game::IncomingPacket& packet);

		PacketParseResult OnForceStopGlide(game::IncomingPacket& packet);
		PacketParseResult OnChannelList(game::IncomingPacket& packet);
		PacketParseResult OnChannelNotify(game::IncomingPacket& packet);

		/// @brief Handles movement packets from other units.
		PacketParseResult OnMovementPacket(game::IncomingPacket& packet);

		/// @brief Handles AI-driven spline movement (CreatureMove) from NPCs. The bot does not
		/// interpolate the spline - it jumps the tracked unit straight to the announced
		/// destination so later position/facing queries (FaceUnit, GetPosX/Y/Z) reflect where a
		/// moving creature ends up instead of staying frozen at its spawn position.
		PacketParseResult OnCreatureMove(game::IncomingPacket& packet);

		PacketParseResult OnInitialSpells(game::IncomingPacket& packet);
		PacketParseResult OnLearnedSpell(game::IncomingPacket& packet);
		PacketParseResult OnTradeSkills(game::IncomingPacket& packet);
		PacketParseResult OnTradeSkillUpdate(game::IncomingPacket& packet);
		PacketParseResult OnUnlearnedSpell(game::IncomingPacket& packet);
		PacketParseResult OnSpellStart(game::IncomingPacket& packet);
		PacketParseResult OnSpellGo(game::IncomingPacket& packet);
		PacketParseResult OnSpellFailure(game::IncomingPacket& packet);
		PacketParseResult OnSpellCooldown(game::IncomingPacket& packet);
		PacketParseResult OnAuraUpdate(game::IncomingPacket& packet);
		PacketParseResult OnChannelStart(game::IncomingPacket& packet);
		PacketParseResult OnChannelUpdate(game::IncomingPacket& packet);

		// ============================================================
		// Combat Packet Handlers
		// ============================================================

		/// @brief Handles the AttackStart packet from server.
		PacketParseResult OnAttackStart(game::IncomingPacket& packet);

		/// @brief Handles the AttackStop packet from server.
		PacketParseResult OnAttackStop(game::IncomingPacket& packet);

		/// @brief Handles the AttackSwingError packet from server.
		PacketParseResult OnAttackSwingError(game::IncomingPacket& packet);

		/// @brief Handles the AttackerStateUpdate packet from server.
		PacketParseResult OnAttackerStateUpdate(game::IncomingPacket& packet);

		/// @brief Handles the NonSpellDamageLog packet from server.
		PacketParseResult OnNonSpellDamageLog(game::IncomingPacket& packet);

		/// @brief Handles the PeriodicAuraLog packet from server (raises PeriodicAuraTicked).
		PacketParseResult OnPeriodicAuraLog(game::IncomingPacket& packet);

		/// @brief Parses a single object update from the packet stream.
		/// @param packet The packet to read from.
		/// @param creation Whether this is a creation (new object) or update.
		/// @param typeId The type ID of the object.
		/// @return True if parsing succeeded.
		bool ParseObjectUpdate(io::Reader& reader, bool creation, ObjectTypeId typeId);
	};
}
