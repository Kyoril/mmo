// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "map_departure.h"
#include "realm_connector.h"

#include <optional>
#include <utility>
#include "vector_sink.h"
#include "game_server/character_data.h"
#include "game/bag_slots.h"
#include "game/bank.h"
#include "game/chat_type.h"
#include "game/character_transit.h"
#include "game/cutscene.h"
#include "game/mail.h"
#include "game/vendor.h"
#include "game_server/objects/game_object_s.h"
#include "game_server/objects/game_player_s.h"
#include "game_server/movement/glide_rules.h"
#include "game_server/shard_move_rules.h"
#include "game_server/world/tile_index.h"
#include "game_server/world/tile_subscriber.h"
#include "game_protocol/game_protocol.h"
#include "base/countdown.h"
#include "base/clock.h"
#include "base/localization.h"
#include "anti_cheat_tracker.h"
#include "movement_rules.h"
#include "base/packet_budget.h"
#include "combat_event_log.h"
#include "trade_session.h"

#include "save_schedule.h"

#include <algorithm>
#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

namespace mmo
{
	class ConditionMgr;
	class LuaScriptMgr;
}

namespace mmo
{
	class LootInstance;

	namespace proto
	{
		class GossipMenuOption;
		class GossipMenuEntry;
		class TrainerEntry;
		class VendorEntry;
		class CutsceneEntry;
		class Project;
	}

	class RemoteView;

	/// @brief This class represents the connection to a player on a realm server that this
	///	       world node is connected to.
	class Player final : public TileSubscriber, public NetUnitWatcherS, public NetPlayerWatcher, public std::enable_shared_from_this<Player>
	{
	public:
		/// Creates a player connection proxy for a world node.
		explicit Player(PlayerManager& manager, RealmConnector& realmConnector, std::shared_ptr<GamePlayerS> characterObject,
		                CharacterData characterData, const proto::Project& project, WorldInstance& instance, ConditionMgr& conditionMgr);
		~Player() override;

	public:
		/// @brief Sends a network packet directly to the client.
		/// @tparam F Type of the packet generator function.
		/// @param generator The packet generator function.
		template<class F>
		void SendPacket(F generator, bool flush = true) const
		{
			std::vector<char> buffer;
			io::VectorSink sink(buffer);

			typename game::Protocol::OutgoingPacket packet(sink);
			generator(packet);

			DeliverPacket(packet.GetId(), packet.GetSize(), buffer, flush);
		}

	public:
		/// @copydoc TileSubscriber::GetGameUnit
		GameUnitS& GetGameUnit() const override { return *m_character; }

		/// @brief Gets the player's character object.
		[[nodiscard]] GamePlayerS& GetCharacter() const { return *m_character; }

		/// Sets the GM level of the account, which decides on the commands the client may send.
		void SetGmLevel(const uint8 gmLevel) { m_gmLevel = gmLevel; }

		/// Sets the active account feature keys (entitlements) for this player's account.
		void SetAccountFeatures(std::vector<std::string> features) { m_accountFeatures = std::move(features); }

		/// Gets the active account feature keys (entitlements) of this player's account.
		[[nodiscard]] const std::vector<std::string>& GetAccountFeatures() const { return m_accountFeatures; }

		/// Checks whether this player's account has been granted a specific feature.
		[[nodiscard]] bool HasAccountFeature(const std::string& key) const
		{
			return std::find(m_accountFeatures.begin(), m_accountFeatures.end(), key) != m_accountFeatures.end();
		}

		/// Sets the client locale, used to serve localized game data (gossip / quest-giver text).
		void SetLocale(const LocaleIndex locale) { m_locale = locale; }

		/// Gets the client locale used to serve localized game data.
		[[nodiscard]] LocaleIndex GetLocale() const override { return m_locale; }

		/// Notifies the client about updated objects.
		void NotifyObjectsUpdated(const std::vector<GameObjectS*>& objects) override;

		/// @copydoc TileSubscriber::NotifyObjectsSpawned
		void NotifyObjectsSpawned(const std::vector<GameObjectS*>& object, game::spawn_reason::Type reason = game::spawn_reason::CameIntoSight) override;

		/// @copydoc TileSubscriber::NotifyObjectsDespawned
		void NotifyObjectsDespawned(const std::vector<GameObjectS*>& object, game::despawn_reason::Type reason) override;

		/// @copydoc TileSubscriber::SendPacket
		void SendPacket(game::Protocol::OutgoingPacket& packet, const std::vector<char>& buffer, bool flush = true) override;

		/// Every packet to the client passes here.
		void DeliverPacket(uint16 packetId, uint32 packetSize, const std::vector<char>& buffer, bool flush) const;

		/// @brief Sends an object update body to the client. The body (object count + update blocks)
		///        is sent as a plain UpdateObject packet, or - if it exceeds a size threshold - as a
		///        zlib-compressed CompressedUpdateObject packet to save bandwidth.
		/// @param updateBody The serialized update body (without packet header).
		/// @param flush Whether to flush the connection after sending.
		void SendObjectUpdate(const std::vector<char>& updateBody, bool flush);

		/// @copydoc TileSubscriber::IsObjectKnown
		bool IsObjectKnown(uint64 guid) const override { return m_spawnedGuids.contains(guid); }

		/// Turns godmode of the character on or off and tells the client which objects it can use now.
		///	@param enable True to enable godmode, false to disable it.
		void SetGodmode(bool enable);

		/// @copydoc TileSubscriber::NotifyUnitVisibilityChanged
		void NotifyUnitVisibilityChanged(GameUnitS& unit, bool visible) override;

		/// @copydoc TileSubscriber::IsObjectHiddenForClient
		bool IsObjectHiddenForClient(uint64 guid) const override { return m_hiddenGuids.contains(guid); }

		/// Recent combat events of this player, recorded for bug reports.
		[[nodiscard]] const CombatEventLog& GetCombatEvents() const { return m_combatEvents; }

		/// Gets the character data this player joined the world with.
		[[nodiscard]] const CharacterData& GetCharacterData() const { return m_characterData; }

		/// Handles a proxy packet received from the realm server.
		void HandleProxyPacket(game::client_realm_packet::Type opCode, std::vector<uint8>& buffer);

		/// Lets the character say, yell or emote something to everybody in range.
		/// @param type Say, Yell or Emote. Every other type is ignored.
		/// @param message The text of the message.
		void LocalChatMessage(ChatType type, const std::string& message);

		/// Shows a line without a speaker in the chat window of this player only.
		/// @param message The text, already in the language of this player.
		void SendSystemMessage(const std::string& message) const;

		/// Persists current character data to the database.
		void SaveCharacterData() const;

		/// Persists inventory and character data (money) right away. Call it before anything that
		/// commits the other side of a transfer on the realm (a mail draft), so a world node
		/// crash cannot roll this side back while the other side is already stored.
		void SaveEconomyState();

		/// Opens the loot dialog for a loot instance.
		void OpenLootDialog(std::shared_ptr<LootInstance> lootInstance, std::shared_ptr<GameObjectS> source);

		/// Closes the currently open loot dialog.
		void CloseLootDialog();

		/// Returns true if the player is currently looting.
		bool IsLooting() const;

		/// Notifies the client that an item was created in a slot.
		void OnItemCreated(std::shared_ptr<GameItemS> item, uint16 slot);

		/// Notifies the client that an item was updated in a slot.
		void OnItemUpdated(std::shared_ptr<GameItemS> item, uint16 slot);

		/// Notifies the client that an item was destroyed in a slot.
		void OnItemDestroyed(std::shared_ptr<GameItemS> item, uint16 slot);
		
		/// @brief Sends the current game time information to the client.
		void SendGameTimeInfo() const;

		/// @brief Sends an inventory error message to the client.
		/// @param error The inventory error code to send.
		void SendInventoryError(InventoryChangeFailure error) const;

		/// Updates the group data stored on this player's GamePlayerS and synchronized world-side group object.
		/// @param groupId The new group GUID, or 0 if the player is no longer grouped.
		/// @param lootRules The group's loot method and quality threshold, or nullopt to keep the rules this
		///        node already knows for the group (a character spawning with its group id only: the realm
		///        sends the rules separately, and the defaults must not overwrite the other members' rules).
		void UpdateCharacterGroup(uint64 groupId, std::optional<std::pair<LootMethod, uint8>> lootRules = std::nullopt);

		/// Sends the client the fields it may see now but could not before, after this player's relation
		/// to other units has changed (it joined their group, or changed its faction). Does nothing as
		/// long as no field depends on such a relation.
		void RefreshFieldAudiences();

		/// Sends a guild update to the realm server for this character.
		void UpdateCharacterGuild(uint64 guildId);

		/// Starts the periodic member report to the realm while the character is in a group or a guild
		/// and stops it otherwise.
		void RefreshMemberReports();

		/// Updates the loot method stored on this player's GamePlayerS and synchronized world-side group object.
		/// @param lootMethod The new loot method.
		/// @param lootMasterGuid The loot master GUID (0 if not MasterLoot).
		/// @param lootThreshold The group's loot quality threshold.
		void UpdateCharacterGroupLootMethod(LootMethod lootMethod, uint64 lootMasterGuid, uint8 lootThreshold = 0);

	public:
		/// Gets the current tile index for the character.
		TileIndex2D GetTileIndex() const;

	public:
		/// Starts a cutscene for this player: the character is flagged as being in a cutscene (it
		/// stands still, takes no damage and is ignored by creatures), and the client is told to play.
		/// Once the client reports that it plays, the player's point of view follows the camera path.
		/// @param cutsceneId Id of the cutscene to play.
		/// @return false if the cutscene does not exist, has nothing to play or belongs to another
		///         map, or if the character is dead, in combat or in a cutscene already.
		/// @param force true to start right after another cutscene (GM command); otherwise a
		///        cutscene does not start within a short time after the previous one.
		bool StartCutscene(uint32 cutsceneId, bool force = false);

		/// Ends the running cutscene, if any: the point of view returns to the character, the flag
		/// is removed and the client is told to stop playing.
		/// @param reason Why it ends.
		void EndCutscene(cutscene_end_reason::Type reason);

		/// Whether a cutscene runs for this player.
		[[nodiscard]] bool IsInCutscene() const { return m_cutscene != nullptr; }

	private:
		/// Tells the client that objects are gone and forgets that it knows them. No questions asked:
		/// NotifyObjectsDespawned decides which objects that is.
		void DespawnForClient(const std::vector<GameObjectS*>& objects, game::despawn_reason::Type reason);

		/// Drops the cutscene state without telling the client that the cutscene ended.
		/// @param notifyClient true to despawn what only the camera saw; false if the character
		///        leaves the world anyway.
		void ResetCutsceneState(bool notifyClient);

		/// Fired by m_cutsceneTick: moves the point of view on, or ends the cutscene.
		void OnCutsceneTick();

		/// Puts the point of view where the camera is after the given time.
		/// @param elapsed Milliseconds since the client started playing.
		void UpdateCutsceneView(GameTime elapsed);

		/// Whether a movement packet means that the client walks during a cutscene.
		bool IsCutsceneMovementViolation(const MovementInfo& info) const;

		/// The client started playing the announced cutscene.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCutsceneBegin(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// The client stopped playing its cutscene.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCutsceneEnd(uint16 opCode, uint32 size, io::Reader& contentReader);

	private:
		// Client Network Handlers, Implemented in player_trade_handlers.cpp

		/// Handles the client's request to initiate a trade with the current target.
		void OnTradeInitiate(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to cancel the active trade session.
		void OnTradeCancelRequest(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client adding an inventory item to a trade slot.
		void OnTradeAddItem(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client removing an item from a trade slot.
		void OnTradeRemoveItem(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client setting the money amount offered in the trade.
		void OnTradeSetMoney(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client accepting the current trade terms.
		void OnTradeAccept(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the target player accepting a trade invitation.
		void OnTradeInviteAccept(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the target player declining a trade invitation.
		void OnTradeInviteDecline(uint16 opCode, uint32 size, io::Reader& contentReader);

	public:
		/// @brief Opens a trade session for this player with the given partner.
		/// @param session Shared trade session object.
		void SetTradeSession(std::shared_ptr<TradeSession> session);

		/// @brief Starts or stops the periodic trade distance check timer based on whether a session is active.
		void UpdateTradeDistanceCheck();

		/// @brief Returns the active trade session, or nullptr if none.
		[[nodiscard]] std::shared_ptr<TradeSession> GetTradeSession() const { return m_tradeSession; }

		/// @brief Cancels the active trade session, notifying the other player.
		/// @param reason The reason code to send in TradeSessionClosed.
		void CancelTradeSession(uint8 reason);

		/// @brief Returns true if the player is currently in a trade session.
		[[nodiscard]] bool IsTrading() const { return m_tradeSession != nullptr; }

		/// @brief Returns true if the given absolute inventory slot is locked by the active trade session.
		[[nodiscard]] bool IsInventorySlotTradeLocked(uint16 absoluteSlot) const
		{
			if (!m_tradeSession)
			{
				return false;
			}
			const int myIndex = m_tradeSession->GetPlayerIndex(*this);
			if (myIndex < 0)
			{
				return false;
			}
			return m_tradeSession->IsSlotLocked(myIndex, absoluteSlot);
		}

		/// @brief Returns the GUID of the player who sent a pending trade invitation, or 0 if none.
		[[nodiscard]] ObjectGuid GetTradeInviterGuid() const { return m_tradeInviterGuid; }

		/// @brief Sets a pending trade invite from the given player GUID.
		void SetTradeInviterGuid(ObjectGuid guid) { m_tradeInviterGuid = guid; }

	public:
		/// Sends the character to another shard of its map, once it is not busy anymore.
		/// Replaces an earlier request.
		/// @param target The shard. The realm holds a place there and decides again on arrival.
		/// @param mode With one of the seamless modes the character stays, and the realm is told once
		///        it may go.
		void RequestShardMove(const InstanceId& target, auth::ShardMoveMode mode);

		/// Gives the character away to the node its client waits at, as soon as it may go.
		/// @param ticketId The ticket the client connected with there.
		/// @param validFor How long to try, in milliseconds.
		void HandOver(uint64 ticketId, GameTime validFor);

		/// Whether the character would lose something if it left now.
		[[nodiscard]] bool MustStay() const { return MustStayInShard(GetShardMoveState()); }

		/// The character was moved in midair: its first landing costs no health.
		void SetLandsSafely() { m_landsSafely = true; }

		/// Takes RequestShardMove and HandOver back.
		void CancelShardMove();

		/// The character comes from another shard without a loading screen. Call before it spawns.
		void SetArrival(const CharacterTransit& transit);

		/// Counts an order of the realm for the character (auth::IsCharacterOrder), so that the realm
		/// can repeat those that come too late for this node.
		void CountOrder() { ++m_ordersSeen; }

	private:
		/// Goes on with a requested move, or tries again soon if the character is busy.
		void TryShardMove();

		[[nodiscard]] ShardMoveState GetShardMoveState() const;

		/// Whether the last order to move came because the shard has closed.
		[[nodiscard]] bool IsMoveForced() const
		{
			return m_shardMoveMode == auth::shard_move_mode::Forced || m_shardMoveMode == auth::shard_move_mode::ForcedLoadingScreen;
		}

		/// Goes on with a move out of a closed shard.
		void TryForcedMove(GameTime now);

		/// Ends whatever the character is busy with.
		void InterruptEverything();

		/// Forgets the pending order or ticket, but not whether the character is forced to leave.
		void StopShardMove();

		/// The character stays: tells the realm that HandOver did not happen.
		void GiveUpHandOver();

		/// Gives the character to the node its client waits at. Destroys this object.
		void ChangeShard(uint64 ticketId);

		/// Removes the character from its world instance, which saves it. Destroys this object.
		/// @param beforeReport Called when the character is gone, before the realm learns that.
		void LeaveWorldInstance(auth::WorldLeftReason reason, const std::function<void()>& beforeReport = nullptr);

		void SaveInventoryIfDirty();

		/// The regular save: inventory, character and pets, unless nothing has changed since the last one.
		void SaveIfChanged();

		/// Sends everything around the character, nearest first and in small packets. The client of a
		/// character that changed the shard creates it while the game goes on.
		void SpawnSurroundings();

		/// The client's first report after a change of the shard.
		void OnShardArrival(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Tells the clients around a tile how the character moves.
		void BroadcastMovement(uint16 opCode, const MovementInfo& info, const TileIndex2D& moverTile);

		/// Notes that the character deals with an npc or a mailbox, which holds up a shard move.
		void OnServiceUsed(uint64 objectGuid);

		void OnAreaTriggerTriggered(uint16 opCode, uint32 size, io::Reader& contentReader);
		void OnAreaTriggerLeft(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// @brief Executed when the character spawned on a world instance.
		/// @param instance The world instance that the character spawned in.
		void OnSpawned(WorldInstance& instance);

		void OnDespawned(GameObjectS& object);

		/// @brief Executed when the character dies. Closes any open loot dialog immediately -
		/// otherwise a player who dies while looting stays kneeling in the loot pose after
		/// reviving, since nothing else clears the Looting unit flag.
		void OnKilled(GameUnitS* killer);

		/// Ends the character's glide on the server's side and tells the client to close its glider
		/// (ForceStopGlide). Vigor stops draining at once; the client's MoveStopGlide (or landing)
		/// clears the Gliding flag. Gliding packets later than glide_rules::StopGraceMs after this are
		/// violations. The fall from here on is measured from the current height.
		/// @param reason Why the glide ends, for the log.
		void ForceStopGlide(const char* reason);

		/// Counts how far the character has moved against what its speed allows. Costs a few additions, no
		/// lookup in the world.
		/// @param previous The movement the server knew before.
		/// @param info The movement the client reports.
		void CheckTravelledDistance(const MovementInfo& previous, const MovementInfo& info);

		/// Records an anti-cheat violation and kicks the player once the tracker's threshold is reached.
		/// @param what What the violation was, for the kick log.
		/// @return Whether the player was kicked (the packet must then be dropped).
		bool RecordMovementViolation(const char* what);

		/// Applies the glide part of an accepted movement packet: starts or ends the server-side glide,
		/// checks the glide's speed and height gain, follows updrafts for the Vigor drain and restarts
		/// the fall height where a glide ends.
		/// @param change How the packet changes the Gliding flag (never GlideFlagChange::Invalid).
		/// @param previous The movement info before the packet.
		/// @param info The movement info of the packet.
		/// @return False if the player was kicked (the packet must then be dropped).
		bool ApplyGlideState(GlideFlagChange change, const MovementInfo& previous, const MovementInfo& info);

		void OnTileChangePending(VisibilityTile& oldTile, VisibilityTile& newTile);

		void SpawnTileObjects(VisibilityTile& tile);

		/// Adds everything in a tile that the client can see and does not know.
		void CollectTileObjects(VisibilityTile& tile, std::vector<GameObjectS*>& objects) const;

		void Kick();

		/// Kicks the player if a client-supplied position cannot be held by the world.
		/// @param position The position read from the packet.
		/// @param opCode The packet it came from, for the log.
		/// @return true if the position is valid; false if the player was kicked and the packet must be dropped.
		bool ValidateClientPosition(const Vector3& position, uint16 opCode);

		void SendTrainerBuyError(uint64 trainerGuid, trainer_result::Type result) const;

		void SendTrainerBuySucceeded(uint64 trainerGuid, uint32 spellId) const;

		void SendQuestDetails(uint64 questgiverGuid, const proto::QuestEntry& quest);

		/// Checks whether the given item guid refers to an inventory item of the character whose
		/// entry starts the given quest (quest-starting items act as their own quest giver).
		bool ProvidesQuestFromItem(uint64 itemGuid, uint32 questId) const;

		void SendQuestReward(uint64 questgiverGuid, const proto::QuestEntry& quest);

		void SendGossipMenu(const GameCreatureS& npc, const proto::GossipMenuEntry& menu);

		/// Sends the quest giver quest list (greeting text plus offered and rewardable quests) of the given unit to the client.
		void SendQuestGiverQuestList(const GameCreatureS& unit);

		void SerializeQuestList(const GameCreatureS& unit, io::Writer& writer);

	public:
		/// @brief Gets the character guid.
		[[nodiscard]] uint64 GetCharacterGuid() const { return m_character->GetGuid(); }

		/// @brief Sets the inventory repository for persistence.
		/// @param repo The inventory repository instance.
		void SetInventoryRepository(std::shared_ptr<IInventoryRepository> repo);

		/// Sets the time between two regular saves of the character, 0 for none. Takes effect when the inventory
		/// repository is set.
		void SetSaveInterval(GameTime interval);

		/// @brief Sets the fall damage configuration values.
		/// @param minHeight Minimum fall distance in meters before fall damage starts.
		/// @param lethalHeight Fall distance in meters at which fall damage becomes lethal.
		void SetFallDamageConfig(float minHeight, float lethalHeight);

		/// Tells the client that its attribute points were refunded (e.g. because the attribute set
		///	changed) as soon as the player has spawned. Used for refunds made while logging in.
		void NotifyAttributePointsRefundedOnSpawn() { m_notifyAttributeRefundOnSpawn = true; }

		/// Applies the stored pets the realm sent after the join (PlayerPetData). From then on the
		/// stored pets are reported to the realm with every save: before, the character's (empty)
		/// list is not what the realm has, so nothing is saved.
		void ApplyStoredPets(std::vector<PersistentPetData> pets);

	private:
		// Client Network Handlers, Implemented in player.cpp

		/// Handles the client's request to change the selected game object.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnSetSelection(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles a client's movement op code. Also does movement validation.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnMovement(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Checks the targets a client sent for a spell, and drops those that no client uses.
		/// @param targets The targets from the packet.
		/// @returns false if the client aims at something it does not know or cannot see.
		bool CheckClientSpellTargets(SpellTargetMap& targets) const;

		/// Handles the client's request to cast a known spell.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnSpellCast(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to cancel the currently cast spell.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCancelCast(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to cancel an active aura on the character.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCancelAura(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to start auto attacking a target.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnAttackSwing(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to stop auto attacking his current target.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnAttackStop(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to revive his dead controlled player character.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnReviveRequest(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles a client ack packet for a change in movement speed or major movement capability changes or teleports.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnClientAck(uint16 opCode, uint32 size, io::Reader& contentReader);

	private:
		// Client Network Handlers, Implemented in player_inventory_handlers.cpp

		/// Handles the client's request to store an item from the currently looted game object into his inventory at the best possible slot.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnAutoStoreLootItem(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to equip an item from his inventory in the best possible slot.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnAutoEquipItem(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to swap two items in his inventory.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnSwapItem(uint16 opCode, uint32 size, io::Reader& contentReader);

		void OnSwapInvItem(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to split a stack of items in his inventory into multiple stacks.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnSplitItem(uint16 opCode, uint32 size, io::Reader& contentReader);

		void OnSortInventory(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to destroy an item from his inventory.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnDestroyItem(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to start looting a lootable game object.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnLoot(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to look money from the currently looted game object.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnLootMoney(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to stop looting the currently looted game object.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnLootRelease(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's group-loot vote for a specific loot slot.
		/// @param opCode The op code of the packet.
		/// @param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packet content bytes.
		void OnLootRoll(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the loot master handing a master loot item of the open loot to a party member.
		/// @param opCode The op code of the packet.
		/// @param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packet content bytes.
		void OnMasterLootItem(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Tells the looter's party members in sight that the receiver got an item from a loot window.
		/// @param receiver The character who received the item.
		/// @param item The item that was received.
		/// @param count The number of items received.
		void NotifyGroupOfLootedItem(const GamePlayerS& receiver, const proto::ItemEntry& item, uint32 count);

		/// Handles the client's request to use an item from his inventory or of an equipped item. This will trigger the item's
		///	assigned spells with trigger type set to "On Use" if any.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnUseItem(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to increase an attribute with attribute points.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnAttributePoint(uint16 opCode, uint32 size, io::Reader& contentReader);

	private:
		// Client Network Handlers, Implemented in player_npc_handlers.cpp

		/// Handles the client's request to interact with an interactable friendly npc with multiple options like dynamic menus, simply static text,
		///	questgivers, vendors, trainers etc.. This is only expected to be sent when an npc has nothing specifically to offer like being only a quest
		///	giver and nothing else. Otherwise, the client is expected to send a specific packet to handle the specific interaction type like the "OnTrainerMenu" method.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnGossipHello(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to sell an item from his inventory to the currently interacted vendor npc.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnSellItem(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to buy an item from the currently interacted vendor npc.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnBuyItem(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to buy an item back that it sold to the currently interacted vendor npc.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnBuyBackItem(uint16 opCode, uint32 size, io::Reader& contentReader);

		// === Pets (player_pet_handlers.cpp) ===

		/// Handles a PetCommand: a command for all pets of the character.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnPetCommand(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles a PetCastSpell: the summoned persistent pet casts one of its spells.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnPetCastSpell(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles a PetRename: renames the summoned persistent pet (GamePlayerS::RenamePersistentPet).
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnPetRename(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles a PetNameQuery: answers with the name of a persistent pet in the character's world.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnPetNameQuery(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Sends a PetResult to the client.
		/// @param result The result.
		void SendPetResult(pet_result::Type result);

		/// Handles the client's request to buy a spell from the currently interacted trainer npc.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnTrainerBuySpell(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to get the current status of a quest giver npc to display an icon above the npcs heads like a yellow "!" to
		///	indicate that this quest giver has quests available for the player character to accept.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnQuestGiverStatusQuery(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// 
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnQuestGiverCompleteQuest(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to ask for an npc's trainer menu. This is expected to be sent when the npc is just a trainer and nothing more.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnTrainerMenu(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to ask for an npc's vendor inventory. This is expected to be sent when the npc is just a vendor and nothing more.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnListInventory(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to open the bank window at a banker npc.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnBankerActivate(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to purchase the next bank bag slot.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnBuyBankBagSlot(uint16 opCode, uint32 size, io::Reader& contentReader);

		// Bag slot handler, implemented in player_bag_slot_handlers.cpp

		/// Handles the client's request to buy another bag slot, of the character or for realm bags.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnBuyBagSlot(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's choice whether looted items go into the realm bags first.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnSetLootToRealmBags(uint16 opCode, uint32 size, io::Reader& contentReader);

		// Mail handlers, implemented in player_mail_handlers.cpp

		/// Handles the client's request to send a mail. Escrows money and items before the
		/// draft is forwarded to the realm for persistence.
		void OnSendMail(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to take the money attached to a mail.
		void OnMailTakeMoney(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to take an item attached to a mail.
		void OnMailTakeItem(uint16 opCode, uint32 size, io::Reader& contentReader);

	public:
		/// Called with the realm's response to a mail draft. Refunds the escrow on failure.
		void OnMailDraftResult(uint8 result);

		/// Called with the realm's response to a take money request.
		void OnMailTakeMoneyResult(uint64 mailId, uint8 result, uint32 money);

		/// Called with the realm's response to a take item request.
		void OnMailTakeItemResult(uint64 mailId, uint8 result, const MailAttachment& attachment);

	private:

		void SendShowMailbox(uint64 mailboxGuid);

		void SendMailSendResult(uint8 result);

		void SendMailTakeResult(uint8 result);

		/// @brief Returns true if the player currently has access to a mailbox world object nearby.
		[[nodiscard]] bool IsMailboxAccessible() const;

		/// Handles the client's request to directly use a world object (currently mailboxes only).
		/// Validates object type and distance, then calls GameWorldObjectS::Use().
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnUseObject(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to ask for an npc's quest dialog. This is expected to be sent when the npc is just a quest giver / quest acceptor and nothing more.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnQuestGiverHello(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to accept a quest from the current quest giver.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnAcceptQuest(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to abandon a quest from his quest log. This will also make the player loose progress of that quest.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnAbandonQuest(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Refreshes dynamic flags of world objects that gate on a quest, sending updates to this player.
		///	Called after accepting or completing a quest to immediately reflect interactability changes.
		///	@param questId The quest ID that changed status.
		void RefreshQuestObjectInteractability(uint32 questId);

		/// Refreshes dynamic flags of the world objects the client knows, sending updates to this player.
		///	@param filter Selects the objects to refresh.
		void RefreshObjectInteractability(const std::function<bool(const GameWorldObjectS&)>& filter);

		/// Accepts a quest for the character and notifies the client (QuestLogFull or QuestAccepted packet).
		///	Questgiver-independent part shared by the regular accept handler and the accept cheat.
		///	@param questId The ID of the quest to accept.
		///	@param quest The quest entry matching questId.
		///	@returns true if the quest was accepted, false otherwise (the client has been notified on a full quest log).
		bool AcceptQuestAndNotify(uint32 questId, const proto::QuestEntry& quest);

		/// Handles the client's request to query a quest giver for an offered quest.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnQuestGiverQueryQuest(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to query a quest giver for an offered quest.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void QuestGiverChooseQuestReward(uint16 opCode, uint32 size, io::Reader& contentReader);

		void OnRandomRoll(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to perform an animated emote (one-shot, pose or mood).
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnEmote(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to cycle the pose variant of its current stand-state
		/// context (/pose): idle, sitting and sleeping each remember their own selection.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCyclePose(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Cycles the pose variant of the character's current stand-state context (idle,
		/// sitting or sleeping). Shared by the /pose packet handler and the CyclePose emote.
		/// Assumes the character is alive.
		void CycleCurrentPose();

		void OnGossipAction(uint16 opCode, uint32 size, io::Reader& contentReader);

		void OnLearnTalent(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to get the current time played on this character.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnTimePlayedRequest(uint16 opCode, uint32 size, io::Reader& contentReader);

	private:
		const proto::GossipMenuEntry* GetActiveGossipMenuFromNpc(const GameCreatureS& npc) const;

		/// Gets the script manager of the player's world instance, or nullptr if there is none.
		LuaScriptMgr* GetScriptMgr() const;

		void HandleGossipAction(GameCreatureS& unit, uint32 menuId, const proto::GossipMenuOption& action);

		void CloseGossip();

	private:
		// Implemented in player_dev_handlers.cpp

#if MMO_WITH_DEV_COMMANDS
		/// Handles the client's request to spawn a temporary monster at the players position. The monster will not respawn when defeated and not persist in the world on restart.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatCreateMonster(uint16 opCode, uint32 size, io::Reader& contentReader) const;

		/// Handles the client's request to spawn a temporary world object (e.g. a door) at the player's
		/// position, facing the player's direction. The object will not respawn or persist on restart.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatCreateObject(uint16 opCode, uint32 size, io::Reader& contentReader) const;

		/// Handles the client's request to destroy a monster. This will remove the monster from the world. Temporary monsters will be removed entirely, static monsters will respawn
		///	if they are configured to do so in the game files.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatDestroyMonster(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to teach a spell to the selected player or himself. This will add the spell to the players spellbook and make it available for casting.
		///	The spell will also be persisted in the database and will be available after a restart of the server.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatLearnSpell(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to teach an emote to the selected player or himself. The emote
		///	will also be persisted in the database and will be available after a restart of the server.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatLearnEmote(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to make a unit follow the player. This will make the unit follow the player until the creature dies or the player logs out, or the unit enters combat.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatFollowMe(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// GM command: grants the selected player (or the sender) a stored pet of a pet entry.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes (uint32 petEntry).
		void OnCheatPetAdd(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// GM command: removes the stored pet of a pet entry from the selected player (or the sender).
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes (uint32 petEntry).
		void OnCheatPetRemove(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// GM command: tames the selected creature, ignoring the level check.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes (none).
		void OnCheatPetTame(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// GM command: makes the selected creature the sender's temporary pet.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes (none).
		void OnCheatPetMake(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// GM command: plays a cutscene for the sender.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatPlayCutscene(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// @return The player a GM pet command acts on: the sender's selected unit if it is a
		///	        player, else the sender.
		GamePlayerS& GetCheatPetTargetPlayer() const;

		/// Handles the client's request to make a selected unit face the player.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatFaceMe(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to increase the selected players level by a specific amount. This will increase the players level and adjust the players stats accordingly.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		///	@param contentReader Reader object used to read the packets content bytes.
		void OnCheatLevelUp(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to increase the selected players active class level by a specific amount. Grants class experience until the target class level is reached.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		///	@param contentReader Reader object used to read the packets content bytes.
		void OnCheatClassLevelUp(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to increase the selected players money by a specific amount.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		///	@param contentReader Reader object used to read the packets content bytes.
		void OnCheatGiveMoney(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to add an item to the selected players inventory. This might create multiple stacks of this item depending on the amount to give.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		///	@param contentReader Reader object used to read the packets content bytes.
		void OnCheatAddItem(uint16 opCode, uint32 size, io::Reader& contentReader);

		void OnCheatWorldPort(uint16 opCode, uint32 size, io::Reader& contentReader);

		void OnCheatSpeed(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Sets the base swim speed of the sender's character. Swimming backwards changes in proportion.
		void OnCheatSwimSpeed(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// @brief Handles a client request for a debug line of sight check.
		/// Reads the target GUID, performs an LOS check against the world nav mesh,
		/// and sends back a DebugLineOfSightResult packet.
		void OnCheatCheckLineOfSight(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to change the display model of the selected unit or the player themselves.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatMorph(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to instantly kill the selected unit (or the player if nothing is targeted).
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatKill(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to revive a dead unit at its current position without teleporting to a bind point.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatRevive(uint16 opCode, uint32 size, io::Reader& contentReader);



		/// Handles the client's request to deal raw damage to their current target. Routed through
		///	the normal damage path so health-threshold triggers, threat and death handling all run.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatDamage(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to clear every cooldown of their current target (or of
		///	their own character when nothing is targeted).
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatResetCooldowns(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to heal their current target (or themselves) to full health.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatHeal(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to fill mana, rage and energy of their current target (or
		///	themselves).
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatRestorePower(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Resolves the unit a target-or-self GM command acts on: the character's current target,
		///	or the character itself when nothing is targeted.
		///	@param commandName Name used in the error log when the target cannot be resolved.
		///	@returns The unit, or nullptr (already logged) if the target is not a unit in this world.
		GameUnitS* GetCheatTargetUnit(const char* commandName) const;

		/// Handles the client's request to set an instance-scoped variable in the player's world
		///	instance, which trigger conditions can then read back through the InstanceVariable
		///	function. Used by the E2E harness to put an encounter into a given state directly.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatSetInstanceVariable(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to accept a quest without any questgiver interaction or proximity check.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatAcceptQuest(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to turn in a completed quest without any quest ender interaction or proximity check.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatTurnInQuest(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Handles the client's request to destroy every item in the characters backpack. Equipped items are kept.
		///	@param opCode The op code of the packet.
		///	@param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnCheatClearInventory(uint16 opCode, uint32 size, io::Reader& contentReader);
#endif

	private:
		void OnSpellLearned(GameUnitS& unit, const proto::SpellEntry& spellEntry);

		void OnSpellUnlearned(GameUnitS& unit, const proto::SpellEntry& spellEntry);

		/// Notifies the client that a deferred spell cooldown has started (e.g. after a
		/// "Disabled While Active" spell's aura faded), so the action bar shows the cooldown.
		void OnSpellCooldownStarted(uint32 spellId, GameTime cooldownMs);

		/// Notifies the client that the character's cooldowns were reset, so the action bar
		/// clears them.
		void OnSpellCooldownsReset(const std::vector<uint32>& spellIds);

		/// Notifies the client that the character's talent points have been reset.
		void OnTalentsReset();

		/// Notifies the client that the character's attribute points have been reset.
		void OnAttributePointsReset();

		/// Sends the active spellbook (current class + persistent spells) to the client.
		void SendInitialSpells();

		/// Sends the character's full profession skill list to the client.
		void SendTradeSkills();

		/// Sends the current value of a single profession skill to the client (skill-up).
		/// @param skillId Id of the profession skill that changed.
		void SendTradeSkillUpdate(uint32 skillId);

		/// Notifies the client about a newly unlocked emote.
		void OnEmoteLearned(uint32 emoteId);

		/// Sends the unlocked emote ids to the client (used on spawn).
		void SendInitialEmotes();

		/// Sends the full set of known classes and their per-class levels to the client (used on
		/// spawn and after a class switch) so the UI can show the multi-class list.
		void SendKnownClasses();

		/// Called after the active class was switched: re-sends the active spellbook to the client.
		void OnClassChanged();

		/// Called when the set of known classes changed without an active-class switch (e.g. a
		/// class-change spell was learned): refreshes the client's class list and persists.
		void OnKnownClassesChanged();

		void HandleVendorGossip(const proto::VendorEntry& vendor, const GameCreatureS& vendorUnit);

		void SendVendorInventory(const proto::VendorEntry& vendor, const GameCreatureS& vendorUnit);

		void SendVendorInventoryError(uint64 vendorGuid, vendor_result::Type result);

		/// Sends the items the character sold during this world session and can buy back right now.
		/// @param vendorGuid The vendor npc the list belongs to.
		void SendBuyBackList(uint64 vendorGuid);

		/// Returns true if the player's active class may use this trainer. Class trainers with a
		/// configured class id only serve that class; all other trainers serve everyone.
		bool IsTrainerClassAllowed(const proto::TrainerEntry& trainer) const;

		void HandleTrainerGossip(const proto::TrainerEntry& trainer, const GameCreatureS& trainerUnit);

		void SendTrainerList(const proto::TrainerEntry& trainer, const GameCreatureS& trainerUnit);

		/// Validates the banker interaction and on success remembers the npc as active banker and shows the bank to the client.
		void HandleBankerGossip(const GameCreatureS& bankerUnit);

		void SendShowBank(uint64 bankerGuid);

		void SendBuyBankBagSlotResult(buy_bank_bag_slot_result::Type result);

		void SendBuyBagSlotResult(bag_slot_kind::Type kind, buy_bag_slot_result::Type result);

		/// @brief Returns true if the player currently has access to his bank through a nearby, alive banker npc.
		[[nodiscard]] bool IsBankAccessible() const;

		/// @brief Ensures an inventory operation touching the given slots is allowed to access bank slots.
		///	Sends an inventory error to the client if bank slots are involved but no banker is nearby.
		/// @returns false if the operation has to be aborted.
		bool CheckBankSlotAccess(uint16 srcAbsolute, uint16 dstAbsolute);

		/// Gets the total time played for the current character in seconds
		uint32 GetTimePlayed() const;
		
		/// Gets the current session duration in seconds
		uint32 GetCurrentSessionDuration() const;

		/// Stands the caster up ahead of a client-initiated spell cast, unless the spell seats
		/// the caster or is explicitly castable while seated.
		///
		/// This deliberately lives here and not in GameUnitS::CastSpell: only a cast the player
		/// asked for should move them. A server-side cast must not, or the trigger that casts
		/// the resting buff on a player who just sat down would stand them straight back up and
		/// cancel the aura it had just applied.
		///
		/// Called before the cast itself (the spell-cast path only - using an item has never
		/// stood a character up), because standing up is independent of whether the cast
		/// eventually succeeds.
		///	@param spell The spell about to be cast.
		void StandUpForCast(const proto::SpellEntry& spell);

		/// Seats the caster if the given spell carries the SitsCaster attribute.
		///
		/// This deliberately lives here and not in GameUnitS::CastSpell, for the same reason as
		/// StandUpForCast above. Unlike standing up, seating the caster must only happen once
		/// the cast has actually succeeded: a rejected cast (out of range, silenced, in combat,
		/// on cooldown, ...) must not leave the character seated - and, in the Resting-buff case,
		/// exposed to +100% crit-taken - for no reason. Call this after
		/// spell_cast_result::CastOkay on both the spell-cast and item-use paths.
		///	@param spell The spell that was just cast successfully.
		void SeatCasterForCast(const proto::SpellEntry& spell);

	public:
		void OnAttackSwingEvent(AttackSwingEvent attackSwingEvent) override;

		void OnXpLog(uint32 amount) override;

		void OnSpellDamageLog(uint64 targetGuid, uint32 amount, uint8 school, DamageFlags flags, const proto::SpellEntry& spell, uint32 blocked = 0) override;

		void OnOwnedUnitSpellDamageLog(uint64 sourceGuid, uint64 targetGuid, uint32 amount, uint8 school, DamageFlags flags, const proto::SpellEntry& spell, uint32 blocked) override;

		void OnNonSpellDamageLog(uint64 targetGuid, uint32 amount, DamageFlags flags) override;

		void OnEnvironmentalDamageLog(uint64 targetGuid, uint32 amount, EnvironmentalDamageType type) override;

		void OnSpeedChangeApplied(MovementType type, float speed, uint32 ackId) override;

		void OnTeleport(uint32 mapId, const Vector3& position, const Radian& facing) override;

		/// Brings the dead character back to life at a place. On another map it stays dead until it leaves.
		/// @param setHealth Gives it the health it wakes up with.
		void ReviveAt(uint32 mapId, const Vector3& position, const Radian& facing, std::function<void()> setHealth);

		/// Asks the realm for a place on mapId. The character goes on playing until OnMapTransferAnswered —
		/// also used for a same-map move into another instance. Nothing happens if it is asked for this map already.
		/// @param mapId The map to transfer to.
		/// @param position The target position on that map.
		/// @param facing The target facing.
		/// @param landsSafely Whether the first landing costs no health.
		/// @param onDeparture What happens to the character right before it goes. May be empty.
		void BeginMapTransfer(uint32 mapId, const Vector3& position, const Radian& facing, bool landsSafely = false, std::function<void()> onDeparture = {});

		/// The realm has answered. With a place the character leaves, which destroys this object.
		void OnMapTransferAnswered(uint32 number, bool isGranted);

		void OnLevelUp(uint32 newLevel, int32 healthDiff, int32 manaDiff, const std::array<int32, MaxAttributes>& attributeDiffs,
			int32 talentPoints, int32 attributePoints) override;

		void OnSpellModChanged(SpellModType type, uint8 effectIndex, SpellModOp op, int32 value) override;

		void OnQuestKillCredit(const proto::QuestEntry&, uint64 guid, uint32 entry, uint32 count, uint32 maxCount) override;

		void OnQuestItemCredit(const proto::QuestEntry&, uint32 entry, uint32 count, uint32 maxCount) override;

		void OnQuestObjectRequirementMet(uint32 questId) override;

		void OnQuestDataChanged(uint32 questId, const QuestStatusData& data) override;

		void OnQuestCompleted(uint64 questgiverGuid, uint32 questId, uint32 rewardedXp, uint32 rewardMoney) override;

		void OnItemAdded(uint16 slot, uint16 amount, bool wasLooted, bool wasCreated) override;

		/// Tells the other in-sight members of the player's group that an item was created.
		/// @param itemId Entry id of the created item.
		/// @param amount Number of created items.
		void NotifyGroupOfCreatedItem(uint32 itemId, uint16 amount);

		void OnObjectLoot() override;

		void OnMailboxUsed(uint64 mailboxGuid) override;
		void OnInventoryError(InventoryChangeFailure error) override { SendInventoryError(error); }

		/// Sends a lightweight ClassXpUpdate packet. On a class level-up additionally refreshes the
		/// full known-class list and persists the character (kills are too frequent to save on
		/// every XP gain; between level-ups class XP is covered by the regular save points).
		void OnClassXpGained(uint32 classId, uint32 xpGained, uint8 classLevel, uint32 classXp, uint32 xpToNextLevel, bool leveledUp, uint32 talentPointsGained) override;

		void OnRootChanged(bool applied, uint32 ackId) override;

		/// The PETS subsystem of this node.
		[[nodiscard]] bool ArePetsAvailable() const override;

		/// Whether the realm's PlayerPetData for the character arrived (ApplyStoredPets).
		[[nodiscard]] bool AreStoredPetsLoaded() const override;

		/// Sends PetSpells with the summoned persistent pet's state (GamePlayerS::GetPetSpellsData).
		void OnPetSpellsChanged() override;

		/// Sends PetXp.
		void OnPetXpChanged(uint32 xp, uint32 nextLevelXp) override;

		/// Sends PetLearnedSpell.
		void OnPetLearnedSpell(uint32 spellId) override;

		/// Sends PetResult.
		void OnPetResult(pet_result::Type result) override;

		/// Reports the stored pets to the realm, once the realm sent them (ApplyStoredPets).
		void SaveStoredPets() const;

		void OnStunChanged(bool applied, uint32 ackId) override;

		void OnSleepChanged(bool applied, uint32 ackId) override;

		void OnFearChanged(bool applied, uint32 ackId) override;

		void OnDisorientChanged(bool applied, uint32 ackId) override;

		/// @copydoc NetUnitWatcherS::OnPendingCharge
		void OnPendingCharge(float speed, uint32 ackId) override;

		void OnProficiencyChanged(uint32 proficiencyId, bool added) override;

		/// @copydoc NetUnitWatcherS::OnStealthDetected
		void OnStealthDetected(uint64 detectorGuid) override;

		/// Makes the client play a SoundEntry (ClientDB sounds) as a global 2D sound.
		void SendPlaySound(uint32 soundId);

		/// Makes the client play a SoundEntry (ClientDB sounds) at a world position.
		void SendPlaySound(uint32 soundId, const Vector3& position);

		/// Makes the client play a SoundEntry (ClientDB sounds) from a unit, following it while it plays.
		/// @param soundId The SoundEntry to play.
		/// @param sourceGuid The unit the sound comes from.
		/// @param position The unit's current position, used if the client does not know the unit.
		void SendPlaySound(uint32 soundId, uint64 sourceGuid, const Vector3& position);

		void OnReviveOffer(uint64 casterGuid, uint32 spellId, uint32 reviveHealth, uint32 mapId, const Vector3& position, const Radian& facing) override;

	private:
		/// Handles the ReviveResponse packet sent by the client in reply to a revive offer.
		void OnReviveResponse(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// Clears any pending revive offer and cancels its expiry timer.
		void ClearPendingRevive();

	private:
		void RecordCombatEvent(CombatEventType type, uint64 otherGuid, uint32 spellId, uint32 amount, uint32 school);

	private:
		PlayerManager& m_manager;
		RealmConnector& m_connector;
		std::shared_ptr<GamePlayerS> m_character;
		WorldInstance* m_worldInstance { nullptr };
		CharacterData m_characterData;
		uint8 m_gmLevel = 0;
		std::vector<std::string> m_accountFeatures;	// Active account feature keys (entitlements) granted to the account
		LocaleIndex m_locale = LocaleIndex::enUS;	// Client locale, used to serve localized game data
		scoped_connection_container m_characterConnections;
		CombatEventLog m_combatEvents;
		uint32 m_lastCastSpellId = 0;
		const proto::Project& m_project;
		std::shared_ptr<LootInstance> m_loot{ nullptr };
		std::shared_ptr<GameObjectS> m_lootSource{ nullptr };

		/// @brief The Y position when the player started falling (for fall damage calculation).
		float m_fallStartHeight{ 0.0f };

		/// @brief Whether the player is currently tracking a fall (started via MoveJump).
		bool m_trackingFall{ false };

		/// @brief Whether the player may transition into falling state without a jump packet.
		/// Set after teleport or spawn so that air-spawned falls pass the anti-cheat check.
		bool m_pendingFallStart{ false };

		/// Whether the next landing costs no health, because the character was moved in midair.
		bool m_landsSafely{ false };

		/// @brief Minimum fall distance in meters before fall damage starts being applied.
		float m_fallDamageMinHeight{ 5.0f };

		/// @brief Fall distance in meters at which fall damage becomes lethal (100% of max HP).
		float m_fallDamageLethalHeight{ 40.0f };

		/// @brief Checks the speed and height gain of the character's glides.
		GlideMoveValidator m_glideValidator;

		/// @brief The vertical speed of the character's glide, for the fall damage after it.
		GlideFallModel m_glideFallModel;

		/// @brief When the server last ended the character's glide (ForceStopGlide), or 0 while the
		/// client has no forced stop to answer. Cleared once the Gliding flag is gone.
		GameTime m_glideForceStopTime{ 0 };

		scoped_connection_container m_lootSignals;
		scoped_connection m_onLootSourceDespawned;

		/// Reports the character's position and stats to the realm every few seconds while it is in a
		/// group or a guild (party frames, and party and guild dots on world maps and minimaps).
		Countdown m_groupUpdate;

		ConditionMgr& m_conditionMgr;

		bool m_spawned{ false };

		/// Whether the realm sent the character's stored pets (ApplyStoredPets).
		bool m_storedPetsReceived{ false };

		/// Send the attribute points reset notification once spawned (see NotifyAttributePointsRefundedOnSpawn).
		bool m_notifyAttributeRefundOnSpawn{ false };

		std::chrono::steady_clock::time_point m_sessionStartTime;

		// Time sync related members
		uint32 m_timeSyncIndex{ 0 };
		bool m_hasReceivedTimeSyncResponse{ false };
		GameTime m_clientTimestamp{ 0 };
		GameTime m_serverTimestamp{ 0 };
		int64 m_timeOffset{ 0 };  // Client timestamp - Server timestamp
		Countdown m_timeSyncTimer;

		/// @brief Server-side timestamp and position of the last packet that carried
		/// an authoritative position update (start/stop/heartbeat). Excludes facing-only
		/// packets (MoveSetFacing, MoveStopTurn) so the speed check doesn't compute a
		/// near-zero elapsed time after rapid facing updates.
		GameTime m_lastPositionPacketTimestamp{ 0 };
		Vector3 m_lastPositionPacketPos;
		uint32 m_lastPositionPacketFlags{ 0 };

		// Inventory persistence repository (World Server only)
		std::shared_ptr<IInventoryRepository> m_inventoryRepo{ nullptr };

		/// When the player last sorted the inventory, to drop requests that come too fast.
		GameTime m_lastInventorySort{ 0 };

		/// Saves the character regularly, so that a crash of the node costs little.
		Countdown m_saveTimer;

		/// Time between two regular saves, 0 for none.
		GameTime m_saveInterval{ constants::OneMinute };

		SaveFilter m_saveFilter;

		// Periodic trade distance check (fires every 2 s while trading)
		Countdown m_tradeDistanceCheckTimer;

		/// The map the character wants to go to, while the realm looks for a place there.
		MapDeparture m_departure;

		/// The shard the character is to be sent to, if any.
		std::optional<InstanceId> m_shardMoveTarget;

		/// Since when the character has to leave its closed shard, or 0.
		GameTime m_forcedMoveSince{ 0 };

		/// Whether it was logged that a character cannot leave because of a missing answer.
		bool m_isLateMoveReported{ false };
		auth::ShardMoveMode m_shardMoveMode { auth::shard_move_mode::LoadingScreen };

		/// Ticket of the node the character is to be given to, or 0, and until when.
		uint64 m_handOverTicket{ 0 };
		GameTime m_handOverDeadline{ 0 };

		/// Orders of the realm since HandOver.
		uint32 m_ordersSeen{ 0 };

		/// Runs while m_shardMoveTarget or m_handOverTicket is set.
		Countdown m_shardMoveTimer;

		/// Set from the arrival by a change of the shard until the client reports where it is.
		std::optional<CharacterTransit> m_transit;
		GameTime m_arrivalTime{ 0 };

		/// The npc or mailbox the character dealt with last, or 0, and when.
		uint64 m_lastServiceGuid{ 0 };
		GameTime m_lastServiceTime{ 0 };

		/// Guid of the banker npc the player is currently interacting with, or 0 if none.
		/// Bank slot operations re-validate distance and state against this npc.
		uint64 m_activeBankerGuid{ 0 };

		/// Guid of the mailbox world object the player is currently interacting with, or 0 if none.
		/// Mail operations re-validate distance against this object.
		uint64 m_activeMailboxGuid{ 0 };

		/// Money and items escrowed for a mail draft that is awaiting the realm's response.
		struct PendingMail
		{
			bool active = false;
			uint32 escrowedMoney = 0;
			std::vector<MailAttachment> attachments;

			/// The slots the attachments were taken from, in the same order.
			std::vector<uint16> itemSlots;
		};
		PendingMail m_pendingMail;

		/// How often the character took something out of a mail that the realm has not answered yet.
		uint32 m_pendingMailTakes{ 0 };

		/// this (dead) player. Cleared on accept, decline, expiry, or when the body is released.
		bool m_hasPendingRevive{ false };
		uint64 m_pendingReviveCaster{ 0 };
		uint32 m_pendingReviveSpellId{ 0 };
		uint32 m_pendingReviveHealth{ 0 };
		uint32 m_pendingReviveMap{ 0 };
		Vector3 m_pendingRevivePosition;
		Radian m_pendingReviveFacing;

		/// @brief Expiry timer for a pending revive offer (auto-declines after a timeout).
		Countdown m_pendingReviveTimeout;

		/// @brief Tracks anti-cheat violations (position drift and speed hacks) for kick logic.
		AntiCheatTracker m_antiCheatTracker;

		/// @brief How far the character may still get, by the clock of the server.
		TravelBudget m_travelBudget;

		/// @brief Teleports on this map which the client has not acknowledged yet. Until it does, its
		/// packets may still come from the old place.
		uint32 m_pendingTeleports{ 0 };

		/// @brief The area triggers the character is in.
		AreaTriggerPresence m_areaTriggers;

		/// @brief Limits actions that every player in sight is told about (emotes, dice rolls, attack
		/// starts). Far above what a person can do.
		PacketBudget m_broadcastBudget{ 10, 30, GetAsyncTimeMs() };

		/// @brief Active trade session, or nullptr if not trading.
		std::shared_ptr<TradeSession> m_tradeSession{ nullptr };

		/// @brief GUID of the player who sent us a pending trade invitation, or 0 if none.
		ObjectGuid m_tradeInviterGuid{ 0 };

		/// @brief Tracks the GUIDs of all objects currently spawned at this client, each with the
		/// audiences (field_audience::Type) this player belonged to when it was last sent the object.
		/// Used to ASSERT that no object is spawned twice without an intermediate despawn.
		std::unordered_map<uint64, uint8> m_spawnedGuids;

		struct HeldPacket
		{
			uint16 id;
			uint32 size;
			std::vector<char> buffer;
		};

		/// Set while the character arrives from another shard and is not complete yet. The client must see
		/// it with its final values first, and everything else after that.
		mutable std::optional<std::vector<HeldPacket>> m_heldPackets;

		/// @brief GUIDs of units the client knows (spawned) but which are currently hidden
		/// from it due to stealth. Kept in client memory and toggled via UnitVisibilityList
		/// packets instead of spawn/despawn to avoid packet churn while stealth visibility
		/// flips during movement.
		std::unordered_set<uint64> m_hiddenGuids;

		/// The cutscene that runs for this player, or nullptr.
		const proto::CutsceneEntry* m_cutscene{ nullptr };

		/// When the cutscene was announced to the client.
		GameTime m_cutsceneRequestTime{ 0 };

		/// When the client started playing the cutscene, or 0 while it has not yet.
		GameTime m_cutsceneStartTime{ 0 };

		/// Where the character stood when the cutscene was announced.
		Vector3 m_cutsceneStartPosition;

		/// No cutscene starts before this time, unless forced.
		GameTime m_cutsceneCooldownEnd{ 0 };

		/// Moves the point of view along the camera path, and ends a cutscene the client does not end.
		Countdown m_cutsceneTick;

		/// The player's second point of view at the camera of the cutscene. Only exists while the
		/// client plays one.
		std::unique_ptr<RemoteView> m_cutsceneView;

	public:
		/// @brief Sends a time sync request to the client with incremented index.
		void SendTimeSyncRequest();

		/// @brief Handles the client's time sync response.
		/// @param opCode The op code of the packet.
		/// @param size The size of the packet content in bytes, excluding the packet header.
		/// @param contentReader Reader object used to read the packets content bytes.
		void OnTimeSyncResponse(uint16 opCode, uint32 size, io::Reader& contentReader);

		/// @brief Converts a client timestamp to server timestamp.
		/// @param clientTimestamp The client timestamp to convert.
		/// @return The equivalent server timestamp.
		[[nodiscard]] GameTime ClientToServerTime(GameTime clientTimestamp) const override;

		/// @brief Converts a server timestamp to client timestamp.
		/// @param serverTimestamp The server timestamp to convert.
		/// @return The equivalent client timestamp.
		[[nodiscard]] GameTime ServerToClientTime(GameTime serverTimestamp) const override;

		/// @brief Checks if the player has received a time sync response.
		/// @return True if the player has responded to at least one time sync request.
		[[nodiscard]] bool HasReceivedTimeSyncResponse() const override { return m_hasReceivedTimeSyncResponse; }
	};
}
