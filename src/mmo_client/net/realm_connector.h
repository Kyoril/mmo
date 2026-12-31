// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "mmo_client/realm_data.h"

#include "login_queue_state.h"
#include "game_protocol/player_connector.h"
#include "auth_protocol/auth_protocol.h"
#include "base/big_number.h"
#include "base/signal.h"
#include "game/bag_slots.h"
#include "game/character_view.h"
#include "game/movement_type.h"

#include "asio/io_service.hpp"
#include "game/action_button.h"
#include "game/chat_type.h"
#include "game/character_customization/customizable_avatar_definition.h"
#include "math/vector3.h"

#include <optional>
#include <unordered_set>


namespace mmo
{
	class SpellTargetMap;
	class MovementInfo;

	/// This class manages the connection to the current realm server if there is any.
	class RealmConnector final
		: public game::PlayerConnector
		, public game::IConnectorListener
	{
	public:
		/// Signal that is fired when the client successfully authenticated at the realm list.
		signal<void(uint8)> AuthenticationResult;
		/// Signal that is fired when the client received a new character list packet.
		signal<void()> CharListUpdated;
		/// Signal that is fired when the connection was lost.
		signal<void()> Disconnected;
		/// Signal that is fired when the client failed to enter a world with a specific error reason.
		signal<void(game::player_login_response::Type)> EnterWorldFailed;
		/// Signal that is fired when the world is full and the character waits, and when it moved up.
		signal<void(uint32 position)> LoginQueueStatus;
		/// Signal that is fired when a place is held for the waiting character.
		signal<void()> LoginQueueReady;

		signal<void(uint32, Vector3, float)> VerifyNewWorld;
		/// The character goes on in another shard. Until it is shown there, nothing reaches the server.
		signal<void()> NodeSwitched;

	public:
		/// Why the realm terminated this session, if it told us before closing the connection.
		///
		/// Deliberately not a signal: the reason packet arrives immediately before the disconnect,
		/// and making the state transition hang off two independent events invites showing the
		/// wrong screen if they interleave unexpectedly. Disconnected stays the single trigger and
		/// consumers read the reason from here when it fires.
		[[nodiscard]] std::optional<auth::SessionKickReason> GetKickReason() const { return m_kickReason; }

	private:
		// Internal io service
		asio::io_service& m_ioService;
		std::string m_realmAddress;
		uint16 m_realmPort;
		std::string m_realmName;
		std::string m_account;
		BigNumber m_sessionKey;
		uint32 m_serverSeed;
		uint32 m_clientSeed;
		uint32 m_realmId;

		/// Set while a pending connection attempt should be discarded once it resolves (user cancelled).
		bool m_cancelled = false;

		/// Set between connectionEstablished(true) and connectionLost(): a receive is in flight, so
		/// closing the socket is guaranteed to end in connectionLost().
		bool m_sessionActive = false;

		/// Realm to connect to once the current session has finished closing (realm switch from the
		/// character screen). While set, the closing session does not fire Disconnected.
		std::optional<RealmData> m_pendingRealm;

		LoginQueueState m_loginQueue;

		/// Reason the realm gave for terminating this session, if any. Cleared on each new connect.
		std::optional<auth::SessionKickReason> m_kickReason;

	public:
		/// Initializes a new instance of the RealmConnector class.
		/// @param io The io service to be used in order to create the internal socket.
		explicit RealmConnector(asio::io_service &io);

	private:
		/// Handles the LogonChallenge packet which is sent immediately after connecting to the realm server.
		///	@param packet The packet to parse.
		PacketParseResult OnAuthChallenge(game::IncomingPacket& packet);

		/// Handles the AuthSessionResponse packet which is sent after we sent the AuthChallenge response to the server.
		///	@param packet The packet to parse.
		PacketParseResult OnAuthSessionResponse(game::IncomingPacket& packet);

		/// Handles the KickReason packet, sent by the realm immediately before it closes a session
		/// it is terminating.
		///	@param packet The packet to parse.
		PacketParseResult OnKickReason(game::IncomingPacket& packet);

		/// Handles the CharEnum packet.
		///	@param packet The packet to parse.
		PacketParseResult OnCharEnum(game::IncomingPacket& packet);

		/// Handles the LoginVerifyWorld packet from the server which is sent when the character successfully entered a world node behind the scenes.
		///	@param packet The packet to parse.
		PacketParseResult OnLoginVerifyWorld(game::IncomingPacket& packet);

		/// Handles the EnterWorldFailed packet from the realm server.
		///	@param packet The packet to parse.
		PacketParseResult OnEnterWorldFailed(game::IncomingPacket& packet);

		PacketParseResult OnLoginQueueStatus(game::IncomingPacket& packet);

		PacketParseResult OnLoginQueueReady(game::IncomingPacket& packet);

		/// Handles the RealmConfig packet that carries disabled race and class IDs.
		///	@param packet The packet to parse.
		PacketParseResult OnRealmConfig(game::IncomingPacket& packet);

	public:
		// ~ Begin IConnectorListener
		bool connectionEstablished(bool success) override;
		void connectionLost() override;
		void connectionMalformedPacket() override;
		PacketParseResult connectionPacketReceived(game::IncomingPacket &packet) override;
		// ~ End IConnectorListener

	protected:
		// ~ Begin game::PlayerConnector
		PacketParseResult HandlePlayerPacket(game::IncomingPacket& packet) override;
		[[nodiscard]] bool HasOwnCharacter() const override;
		void OnNodeSwitched() override;
		// ~ End game::PlayerConnector

	public:
		/// Whether the character has left its shard and the next one has not shown it yet.
		[[nodiscard]] bool IsChangingShard() const { return m_isChangingShard; }

		/// The next shard has shown the character.
		/// @param movement Where the character is by now and how it moves.
		void ConfirmShardArrival(const MovementInfo& movement);

		/// The character does not arrive in the next shard, but enters a world with a loading screen.
		void CancelShardChange()
		{
			m_isChangingShard = false;
			SetPacing(false);
		}

	private:
		bool m_isChangingShard { false };

	public:

		/// Represents a smart-pointer like struct which manages a packet handler registration and automatically unregisters the packet handler when it goes out of scope.
		///	This type can also be managed by a PacketHandlerHandleContainer to manage multiple packet handler registrations at once, which can be useful if you need to
		///	clear multiple specific packet handlers at once without having to free them manually.
		struct PacketHandlerRegistrationHandle final : NonCopyable
		{
		private:
			std::weak_ptr<RealmConnector> m_connector;
			uint16 m_opCode;

		public:
			/// Initializes a new instance of the PacketHandlerRegistrationHandle class and initializes it.
			///	@param connector The realm connector to register the packet handler at.
			///	@param opCode The opcode of the packet to register the handler for.
			PacketHandlerRegistrationHandle(RealmConnector& connector, const uint16 opCode)
				: m_connector(std::static_pointer_cast<RealmConnector>(connector.shared_from_this())), m_opCode(opCode)
			{
			}

			/// Move constructor.
			PacketHandlerRegistrationHandle(PacketHandlerRegistrationHandle&& other)
				: m_connector(std::move(other.m_connector)), m_opCode(other.m_opCode)
			{
				other.m_opCode = std::numeric_limits<uint16>::max();
			}

			/// Move assignment operator.
			PacketHandlerRegistrationHandle& operator=(PacketHandlerRegistrationHandle&& other)
			{
				m_connector = std::move(other.m_connector);
				m_opCode = other.m_opCode;
				other.m_opCode = std::numeric_limits<uint16>::max();
				return *this;
			}

			/// Destructor will automatically unregister the packet handler
			~PacketHandlerRegistrationHandle() override
			{
				const std::shared_ptr<RealmConnector> strongConnector = m_connector.lock();
				if (m_opCode != std::numeric_limits<uint16>::max() && strongConnector)
				{
					strongConnector->ClearPacketHandler(m_opCode);
				}
			}
		};

		/// This struct is a useful helper to store a number of PacketHandlerRegistrationHandle instances and allow adding new ones as well as clearing all of them
		///	which will automatically unregister all packet handler connections at once. This can be thought of as a smart pointer array.
		struct PacketHandlerHandleContainer final
		{
		private:
			std::vector<PacketHandlerRegistrationHandle> m_handles;

		public:
			/// Adds a new packet handler registration handle to the container.
			void Add(PacketHandlerRegistrationHandle&& handle)
			{
				m_handles.push_back(std::move(handle));
			}

			/// Clears all packet handler registration handles from the container and unregisters all associated packet handler registrations.
			void Clear()
			{
				m_handles.clear();
			}

			/// Determines whether the container is empty.
			[[nodiscard]] bool IsEmpty() const
			{
				return m_handles.empty();
			}

		public:
			/// Syntactic sugar to add a new packet handler registration handle to the container.
			PacketHandlerHandleContainer& operator+=(PacketHandlerRegistrationHandle&& handle)
			{
				m_handles.push_back(std::move(handle));
				return *this;
			}
		};

		/// Syntactic sugar implementation of RegisterPacketHandler to avoid having to use std::bind.
		template <class Instance, class Class, class... Args1>
		[[nodiscard]] PacketHandlerRegistrationHandle RegisterAutoPacketHandler(uint16 opCode, Instance& object, PacketParseResult(Class::* method)(Args1...))
		{
			RegisterPacketHandler(opCode, [&object, method](Args1... args) {
				return (object.*method)(Args1(args)...);
				});

			return { *this, opCode };
		}

	public:
		/// Sets the login data required to authenticate at the realm server. This data should have been retrieved from a login server before.
		///	@param accountName The name of the account to log in with in uppercase letters.
		///	@param sessionKey The session key received from the login server.
		void SetLoginData(const std::string& accountName, const BigNumber& sessionKey);

		/// Connects to the realm server using the given realm data received from the login server before.
		void ConnectToRealm(const RealmData& data);

		/// Tries to connect to the given realm server.
		/// @param realmAddress The ip address of the realm.
		/// @param realmPort The port of the realm.
		/// @param accountName Name of the player account.
		/// @param realmName The realm's display name.
		/// @param sessionKey The session key.
		void Connect(const std::string& realmAddress, uint16 realmPort, const std::string& accountName, const std::string& realmName, BigNumber sessionKey);

		/// Aborts a pending connection attempt started by Connect() or ConnectToRealm(). Any resolve/connect
		/// that was already in flight will still complete internally but its result is discarded silently.
		void CancelConnect();

		/// Sends a packet to the realm server requesting an up-to-date character list.
		void RequestCharacterList();

		/// Sends an enter world request using the given character.
		void EnterWorld(const CharacterView& character);

		/// Gets what is known about the place in the login queue.
		[[nodiscard]] LoginQueueState& GetLoginQueue() { return m_loginQueue; }

		/// Gives up the position in the login queue.
		void LeaveLoginQueue();

		/// Sends the command to create a new character to the realm.
		/// Asks the realm whether a name is free for a new character (answered by CharacterNameChecked).
		/// @param name The name, UTF-8 encoded.
		void CheckCharacterName(const std::string& name);

		void CreateCharacter(const std::string& name, uint8 race, uint8 characterClass, uint8 characterGender, const AvatarConfiguration& customization);

		/// Sends the command to delete a character to the realm.
		void DeleteCharacter(const CharacterView& character);

		/// Saves the order of the account's characters on the realm and reorders the local list to match.
		/// @param orderedGuids Every character guid of the account exactly once, in the desired order.
		void SetCharacterOrder(const std::vector<uint64>& orderedGuids);

		/// Gets the name of the currently connected realm.
		const std::string& GetRealmName() const { return m_realmName; }

		/// Sends a movement packet for a character to the server. The character must be currently controlled by the client (the server will check this as well as perform other checks
		///	of the movement info like state changes etc.).
		///	@param characterId The id of the character to move.
		///	@param opCode The opcode of the movement packet to send indicating the type of movement performed.
		///	@param info The movement info to send.
		void SendMovementUpdate(uint64 characterId, uint16 opCode, const MovementInfo& info);

		/// Sends a packet to the server to set the selected target object of the currently controlled player.
		///	@param guid The guid of the object to select. Can be set to 0 to deselect the current target.
		void SetSelection(uint64 guid);

		/// FROM CONSOLE COMMAND: GAME MASTER only. Requests a server-side line of sight check from the player's position to the given target.
		/// The server responds with a DebugLineOfSightResult packet.
		/// @param targetGuid The GUID of the unit to test line of sight against.
		void CheckLineOfSight(uint64 targetGuid);

		/// FROM CONSOLE COMMAND: GAME MASTER only. Spawns a temporary monster which will not respawn if it is despawned somehow or if the server is restarted.
		///	@param entry The entry of the monster to spawn.
		void CreateMonster(uint32 entry);

		/// FROM CONSOLE COMMAND: GAME MASTER only. Destroys the selected monster. If this is a statically spawned monster, it will respawn after a while. If it was a temporary one,
		///	it will be despawned permanently.
		///	@param guid The guid of the monster to destroy.
		void DestroyMonster(uint64 guid);

		/// FROM CONSOLE COMMAND: GAME MASTER only. Makes the selected unit face the controlled player character.
		///	@param guid The guid of the unit which should face the player.
		void FaceMe(uint64 guid);

		/// FROM CONSOLE COMMAND: GAME MASTER only. Makes the selected unit follow the controlled player character.
		/// @param guid The guid of the unit which should follow the player.
		void FollowMe(uint64 guid);

		/// FROM CONSOLE COMMAND: GAME MASTER only. Learns a specific spell for the selected player (or the controlled player if no player is selected).
		///	@param spellId The id of the spell to learn.
		void LearnSpell(uint32 spellId);

		/// FROM CONSOLE COMMAND: GAME MASTER only. Grants the selected player (or the controlled player if no player is selected) a stored pet.
		/// @param petEntry The id of the pet entry.
		void PetAdd(uint32 petEntry);

		/// FROM CONSOLE COMMAND: GAME MASTER only. Removes the stored pet of an entry from the selected player (or the controlled player if no player is selected).
		/// @param petEntry The id of the pet entry.
		void PetRemove(uint32 petEntry);

		/// FROM CONSOLE COMMAND: GAME MASTER only. Tames the selected creature, ignoring the level check.
		void PetTame();

		/// FROM CONSOLE COMMAND: GAME MASTER only. Makes the selected creature a temporary pet of the controlled player.
		void PetMake();

		/// FROM CONSOLE COMMAND: GAME MASTER only. Unlocks a specific emote for the selected player (or the controlled player if no player is selected).
		///	@param emoteId The id of the emote to unlock.
		void LearnEmote(uint32 emoteId);

		/// Requests to perform an animated emote.
		///	@param emoteId The id of the emote entry to perform.
		///	@param targetGuid Optional target unit guid used for the emote chat line (0 = no target).
		void SendEmote(uint32 emoteId, uint64 targetGuid);

		/// Requests to cycle the pose variant of the current stand-state context (/pose).
		void SendCyclePose();

		/// FROM CONSOLE COMMAND: GAME MASTER only. Increases the level of the selected player (or the controlled player if no player is selected) by a specific amount.
		///	@param level The amount of levels to increase the player by.
		void LevelUp(uint8 level);

		/// FROM CONSOLE COMMAND: GAME MASTER only. Increases the active class level of the selected player (or the controlled player if no player is selected) by a specific amount.
		///	@param levels The amount of class levels to increase the player by.
		void ClassLevelUp(uint8 levels);

		/// FROM CONSOLE COMMAND: GAME MASTER only. Gives the selected player (or the controlled player if no player is selected) a specific amount of money.
		///	@param amount The amount of money to give to the player. 10 = 10 copper, 100 = 1 silver, 10000 = 1 gold, etc.
		void GiveMoney(uint32 amount);

		void AddItem(uint32 itemId, uint8 count);

		void WorldPort(uint32 mapId, const Vector3& position, const Radian& facing);

		void SummonPlayer(const String& playerName);

		void TeleportToPlayer(const String& playerName);

		void SetSpeed(float speed);

		/// Sets the base swim speed of the own character (game masters only).
		void SetSwimSpeed(float speed);

		/// FROM CONSOLE COMMAND: GAME MASTER only. Changes the display model of the selected unit (or the player if nothing is targeted).
		/// @param displayId The display model id to apply.
		void Morph(uint32 displayId);

		/// FROM CONSOLE COMMAND: GAME MASTER only. Instantly kills the selected unit (or the player if nothing is targeted).
		void KillTarget();

		/// FROM CONSOLE COMMAND: GAME MASTER only. Revives a dead unit at its current position without teleporting to a bind point.
		void ReviveTarget();

		/// FROM CONSOLE COMMAND: GAME MASTER only. Toggles damage immunity on the controlled character.
		/// @param enable True to become immune to all incoming damage, false to restore normal damage.
		void CheatGodmode(bool enable);

		/// FROM CONSOLE COMMAND: GAME MASTER only. Toggles game master invisibility on the controlled character.
		/// @param enable True to hide the character from players and creatures, false to become visible again.
		void CheatInvisible(bool enable);

		/// FROM CONSOLE COMMAND: GAME MASTER only. Ghosts an online player: you follow them into every
		/// instance they enter, without being in their group, until one of you logs out.
		/// @param playerName Name of the player to ghost, or empty to stop ghosting.
		void CheatGhost(const String& playerName);

		/// GAME MASTER only. Deals raw damage to the current target through the normal damage
		///	path, so health-threshold triggers fire exactly as they would in a real fight.
		void CheatDamage(uint32 amount);

		/// GAME MASTER only. Clears every cooldown of the current target (or of the controlled
		///	character when nothing is targeted).
		void CheatResetCooldowns();

		/// GAME MASTER only. Heals the current target (or the controlled character) to full health.
		void CheatHeal();

		/// GAME MASTER only. Switches a server subsystem on or off realm-wide.
		/// @param subsystem The subsystem id (game::subsystem).
		/// @param enabled Whether the subsystem should be available.
		void CheatSetSubsystem(uint8 subsystem, bool enabled);

		/// GAME MASTER only. Fills mana, rage and energy of the current target (or the controlled
		///	character).
		void CheatRestorePower();

		/// GAME MASTER only. Changes the realm-wide time of day for every player on the realm.
		/// @param timeOfDay The new time of day in milliseconds since midnight.
		/// @param transitionMs How long clients blend towards the new time of day.
		void CheatSetTimeOfDay(GameTime timeOfDay, uint32 transitionMs);

		/// GAME MASTER only. Returns the realm-wide time of day to the realm's system time.
		/// @param transitionMs How long clients blend towards the new time of day.
		void CheatResetTimeOfDay(uint32 transitionMs);

		/// Sends a packet to the server to cast a specific spell. The controlled character must know the spell. This method can not be used to
		///	cast spells from items. Instead, use the UseItem method for this instead.
		///	@param spellId The id of the spell to cast.
		///	@param targetMap A map of targets for the spell. Must be properly filled to fulfill the spell's target requirements.
		void CastSpell(uint32 spellId, const SpellTargetMap& targetMap);

		/// Sends a packet to the server to request revival of the controlled character. On success, the player will probably be teleported by the server.
		void SendReviveRequest();

		/// Sends the player's response to a revive offer made by another player's revive spell.
		/// @param accept True to accept the revival (teleport + restore health), false to decline.
		void SendReviveResponse(bool accept);

		/// Sends a movement speed change acknowledgement packet to the server. This has to be done for movement speed changes to take effect and for the
		///	server to not kick us for speed hacking. All parameters must match the servers notification from before, otherwise we will be kicked as well.
		///	Each acknowledgement has a unique id, as well as a server-side timeout.
		///	@param type The type of movement for which the speed change is acknowledged.
		///	@param ackId The id of the movement speed change acknowledgement.
		///	@param speed The new movement speed as received from the server before.
		///	@param movementInfo The movement info that was received from the server before.
		void SendMovementSpeedAck(MovementType type, uint32 ackId, float speed, const MovementInfo& movementInfo);

		void SendMoveTeleportAck(uint32 ackId, const MovementInfo& movementInfo);

		void SendMoveRootAck(uint32 ackId, const MovementInfo& movementInfo);
		void SendMoveStunAck(uint32 ackId, const MovementInfo& movementInfo);
		void SendMoveSleepAck(uint32 ackId, const MovementInfo& movementInfo);
		void SendMoveFearAck(uint32 ackId, const MovementInfo& movementInfo);
		void SendMoveDisorientAck(uint32 ackId, const MovementInfo& movementInfo);

		/// Acknowledges a MoveCharge packet. The echoed speed is validated by the server
		/// against the pending charge before the actual movement starts.
		void SendMoveChargeAck(uint32 ackId, const MovementInfo& movementInfo, float speed);

		void AutoStoreLootItem(uint8 lootSlot);

		/// Sends a SetLootMethod packet to the realm server to change the group's loot method.
		/// @param method The new loot method (0=FreeForAll, 1=RoundRobin, 2=MasterLoot, 3=GroupLoot).
		/// @param masterGuid The loot master's character GUID (only meaningful for MasterLoot; 0 = server defaults to leader).
		/// @param threshold The item quality threshold for the loot method.
		void SetGroupLootMethod(uint8 method, uint64 masterGuid, uint8 threshold);

		/// Asks the realm to reset the dungeon instances the character is bound to. Only the
		/// group leader may do this for a group, and only while nobody is inside.
		void ResetInstances();

		void AutoEquipItem(uint8 srcBag, uint8 srcSlot);

		void SwapItem(uint8 srcBag, uint8 srcSlot, uint8 dstBag, uint8 dstSlot);

		void SwapInvItem(uint8 srcSlot, uint8 dstSlot);

		/// Asks the server to move part of a stack into an empty slot.
		/// @param count How many items to move. Must be lower than the stack count.
		void SplitItem(uint8 srcBag, uint8 srcSlot, uint8 dstBag, uint8 dstSlot, uint8 count);

		/// Asks the server to stack up and sort the items in the backpack and bags.
		void SortInventory();

		/// Sends a packet to the server to destroy a specific item from the players inventory.
		void DestroyItem(uint8 bag, uint8 slot, uint8 count);

		/// Sends a packet to the server to start looting a specific game object.
		///	@param lootObjectGuid The guid of the game object we want to loot from.
		void Loot(uint64 lootObjectGuid);

		/// Sends a packet to the server to loot money from the currently looted object.
		void LootMoney();

		/// Sends a loot release packet to the server, notifying it about the player's intention to release the loot.
		///	@param lootObjectGuid The guid of the previously looted object.
		void LootRelease(uint64 lootObjectGuid);

		/// Sends a packet to the server requesting to use/interact with a specific world object.
		///	@param objectGuid The guid of the world object to use.
		void UseObject(uint64 objectGuid);

		/// Sends a generic gossip dialog request packet to the server for a specific npc.
		///	@param targetGuid The guid of the npc.
		void GossipHello(uint64 targetGuid);

		/// Sends the packet to load a quest givers quest menu.
		///	@param targetGuid The guid of the quest giver npc.
		void QuestGiverHello(uint64 targetGuid);

		/// Sends the packet to load the trainer menu for a specific npc.
		///	@param targetGuid The guid of the trainer npc.
		void TrainerMenu(uint64 targetGuid);

		/// Sends the packet to list an npcs inventory.
		///	@param targetGuid The guid of the npc.
		void ListInventory(uint64 targetGuid);

		/// Sends the packet to open the bank window at a banker npc.
		///	@param targetGuid The guid of the banker npc.
		void BankerActivate(uint64 targetGuid);

		/// Sends a packet to the server indicating that the player wants to purchase the next bank bag slot.
		///	@param bankerGuid The guid of the banker npc the player is interacting with.
		void BuyBankBagSlot(uint64 bankerGuid);

		/// Asks the server for the next additional bag slot or realm bag slot.
		///	@param kind The kind of the slot.
		///	@param boughtCount How many slots of this kind the client believes to be bought already.
		void BuyBagSlot(bag_slot_kind::Type kind, uint8 boughtCount);

		/// Tells the server whether looted items should go into the realm bags first.
		void SetLootToRealmBags(bool enabled);

		/// Requests the mail list from the realm.
		void MailListRequest();

		/// Sends a new mail. The world node escrows attached money and items.
		void SendMail(const String& recipient, const String& subject, const String& body, uint32 money, const std::vector<uint16>& itemSlots);

		/// Takes the money attached to a mail.
		void MailTakeMoney(uint64 mailId);

		/// Takes an item attached to a mail.
		void MailTakeItem(uint64 mailId, uint64 attachmentId);

		/// Deletes an empty mail.
		void MailDelete(uint64 mailId);

		/// Flags a mail as read.
		void MailMarkRead(uint64 mailId);

		/// Sends a packet to the server indiciating that the player wants to sell an item to a specific vendor. The vendor must be the current vendor, initiated by
		///	either the ListInventory or GossipHello packet.
		///	@param vendorGuid The guid of the vendor npc.
		///	@param itemGuid The guid of the item to sell.
		void SellItem(uint64 vendorGuid, uint64 itemGuid);

		/// Sends a packet to the server indicating that the player wants to buy an item from a specific vendor npc. The vendor must be the current vendor, initiated by
		///	either the ListInventory or GossipHello packet.
		///	@param vendorGuid The guid of the vendor npc.
		///	@param itemId The id of the item to buy.
		///	@param count The amount of stacks to buy (some items can only be bought in stacks of lets say 5, so in this case a value of 2 would actually buy 10 items).
		void BuyItem(uint64 vendorGuid, uint32 itemId, uint8 count);

		/// Sends a packet to the server indicating that the player wants to buy an item back that was sold to a specific vendor npc during this session. The vendor
		///	must be the current vendor, initiated by either the ListInventory or GossipHello packet.
		///	@param vendorGuid The guid of the vendor npc.
		///	@param buyBackSlot The zero based buyback slot index as sent in the BuyBackList packet.
		void BuyBackItem(uint64 vendorGuid, uint32 buyBackSlot);

		/// Sends a packet to the server to spend attribute points on a specific attribute. The amount of attribute points spent is actually determined by the server
		///	and the request will fail if the player does not have enough attribute points to spend.
		///	@param attribute The attribute to spend the point on.
		void AddAttributePoint(uint32 attribute);

		/// Sends a packet to the server indicating that the player wants to use a specific item from the inventory. The item must be in the inventory at the specific
		///	slot and it must be usable. Also, a target map must provide the necessary targets for the item's spell's target requirements.
		///	@param srcBag The bag the item is in.
		///	@param srcSlot The slot the item is in.
		///	@param itemGuid The guid of the item to use.
		///	@param targetMap A map of targets for the item's spell. Must be properly filled to fulfill the item's spell's target requirements.
		void UseItem(uint8 srcBag, uint8 srcSlot, uint64 itemGuid, const SpellTargetMap& targetMap);

		/// Sends a packet to the server which assigns a specific action to an action button on the player's action bar, so that it will be persisted when the player
		///	logs out and back in.
		///	@param index The index of the action button to assign the action to.
		///	@param button The action button to assign to the action bar.
		void SetActionBarButton(uint8 index, const ActionButton& button);

		/// Sends a packet to the server indicating that the current cast or channel should be cancelled. The player needs to be casting or channeling a spell
		///	for this to work, otherwise the server will ignore the request.
		void CancelCast();

		/// Sends a packet to the server indicating that the player wants to cancel an active aura on his character. The aura must exist and be removable for this
		///	to work, otherwise the server will ignore the request.
		/// @param spellId The ID of the spell to cancel the aura for.
		void CancelAura(uint32 spellId);

		/// Gives a command to all pets of the player (temporary pets and the summoned persistent pet).
		/// @param command The command (pet_command).
		/// @param targetGuid The target of an Attack command, otherwise 0.
		/// @param param The pet_strategy of a SetStrategy command, otherwise 0.
		void PetCommand(uint8 command, uint64 targetGuid, uint32 param);

		/// Makes the summoned persistent pet cast one of its spells. Failures are answered with a
		/// SpellFailure for the pet's guid or with a PetResult.
		/// @param spellId The spell, which the pet must know.
		/// @param targetMap The spell targets, as in CastSpell.
		void PetCastSpell(uint32 spellId, const SpellTargetMap& targetMap);

		/// Renames the summoned persistent pet. Answered with PetSpells on success, PetResult otherwise.
		/// @param name The new name.
		void PetRename(const String& name);

		/// Asks for the name of a persistent pet. Answered with PetNameQueryResult.
		/// @param petGuid The guid of the pet.
		void PetNameQuery(uint64 petGuid);

		/// Sends a packet to the server indicating that the player wants to buy a spell from a trainer npc. The spell must be available for the player to buy and
		///	the player must fulfill all requirements such as level and money. The trainer must be the current trainer, initiated by the TrainerMenu or the GossipHello packet.
		///	@param trainerGuid The guid of the trainer npc.
		///	@param spellId The id of the spell to buy.
		void TrainerBuySpell(uint64 trainerGuid, uint32 spellId);

		/// Sends a packet to the server to ask for an npcs quest giver status update. The response will tell the client what quest giver icon to display above
		///	the npc's head. The npc must have the npc_flags::QuestGiver flag set in the object_fields::NpcFlags object field for this to work and must exist in the
		///	world of the currently controlled player character.
		///	@param questGiverGuid The guid of the npc to update the quest status for.
		void UpdateQuestStatus(uint64 questGiverGuid);

		/// Sends a packet to the server to accept a quest from a specified quest giver object.
		///	@param questGiverGuid The guid quest giver object. Must be a valid object guid.
		/// @param questId The id of the quest to accept. Must be a valid quest id offered by the quest giver object.
		void AcceptQuest(uint64 questGiverGuid, uint32 questId);

		/// Sends a packet to the server to ask for quest details from a quest giver object for a specific quest offered by that quest giver.
		///	@param questGiverGuid The guid of the quest giver object. Must be a valid object guid.
		///	@param questId The id of the quest to query details for. Must be a valid quest id offered by the quest giver object.
		void QuestGiverQueryQuest(uint64 questGiverGuid, uint32 questId);

		/// Sends a packet to the server to ask for quest completion from a quest giver object for a specific quest offered by that quest giver.
		///	@param questGiverGuid The guid of the quest giver object. Must be a valid object guid.
		///	@param questId The id of the quest to query details for. Must be a valid quest id offered by the quest giver object.
		void QuestGiverCompleteQuest(uint64 questGiverGuid, uint32 questId);

		/// Sends a packet to the server to abandon a specific quest. The quest must be in the player's quest log which means he must have accepted it
		///	and not been rewarded for it yet.
		///	@param questId The id of the quest to abandon.
		void AbandonQuest(uint32 questId);

		/// Sends a packet to the server to ask for quest completion from a quest giver object for a specific quest offered by that quest giver.
		///	@param questGiverGuid The guid of the quest giver object. Must be a valid object guid.
		///	@param questId The id of the quest to query details for. Must be a valid quest id offered by the quest giver object.
		void QuestGiverChooseQuestReward(uint64 questGiverGuid, uint32 questId, uint32 rewardChoice);

		void SendMoveWorldPortAck();

		void InviteByName(const String& playerName);

		void UninviteByName(const String& playerName);

		void AcceptGroup();

		void DeclineGroup();

		void LeaveGroup();

		void DisbandGroup();

		/// Sends a party ping at the given world position (x, z).
		void SendPartyPingPosition(float x, float y, float z);
		void SendPartyPingUnit(uint64 unitGuid);

		void RandomRoll(int32 min, int32 max);

		void SendChatMessage(const String& message, ChatType chatType, const String& target);

		void ExecuteGossipAction(uint64 npcGuid, uint32 gossipMenu, uint32 gossipIndex);

		void CreateGuild(const String& guildName);

		void Logout();

		void GuildRoster();

		void LearnTalent(uint32 talentId, uint8 rank);

		/// Gets the id of the realm.
		uint32 GetRealmId() const { return m_realmId; }

		void SendTimePlayedRequest();

		/// Tells the world node that this client started playing the announced cutscene.
		void SendCutsceneBegin(uint32 cutsceneId);

		/// Tells the world node that this client stopped playing its cutscene.
		/// @param skipped true if the player skipped it, false if it played to its end.
		void SendCutsceneEnd(uint32 cutsceneId, bool skipped);

		/// FROM CONSOLE COMMAND: GAME MASTER only. Plays a cutscene for the controlled player.
		void PlayCutscene(uint32 cutsceneId);

		void SendTimeSyncResponse(uint32 syncIndex, GameTime clientTimestamp);

		/// Sends a packet to the server notifying it that the player has entered an area trigger.
		/// @param triggerId The id of the area trigger that was entered.
		void SendAreaTriggerTriggered(uint32 triggerId);

		/// Sends a packet to the server notifying it that the player has left an area trigger.
		/// @param triggerId The id of the area trigger that was exited.
		void SendAreaTriggerLeft(uint32 triggerId);

		/// Sends a trade initiation request targeting the player with the given GUID.
		void InitiateTrade(uint64 targetGuid);

		/// Sends a trade invite acceptance.
		void AcceptTradeInvite();

		/// Sends a trade invite decline.
		void DeclineTradeInvite();

		/// Sends a trade session cancellation.
		void CancelTrade();

		/// Adds an inventory item to a trade slot.
		void TradeAddItem(uint8 tradeSlot, uint16 inventorySlot);

		/// Removes an item from a trade slot.
		void TradeRemoveItem(uint8 tradeSlot);

		/// Sets the money offered in the trade.
		void TradeSetMoney(uint32 amount);

		/// Accepts the current trade terms.
		void AcceptTrade();

		/// OPERATOR only. Schedules (gm_shutdown_action::Start) or cancels a realm shutdown.
		/// @param action A game::gm_shutdown_action value.
		/// @param delaySeconds Seconds until the shutdown; ignored for Cancel.
		void GmShutdown(uint8 action, uint32 delaySeconds);

		/// GAME MASTER (gm_level::SeniorGm) only. Requests the shards of the realm.
		void GmShardList();

		/// GAME MASTER (gm_level::SeniorGm) only. Moves the own character into another shard of its map.
		/// @param shard The shard id or a unique start of it.
		void GmShardGoto(const std::string& shard);

		/// GAME MASTER (gm_level::SeniorGm) only. Closes a shard after a countdown.
		/// @param shard The shard id or a unique start of it.
		/// @param seconds The countdown, 0 for the realm's setting.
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

	public:
		/// Gets a constant list of character views.
		const std::vector<CharacterView>& GetCharacterViews() const { return m_characterViews; }

		/// Gets the realm wide time of day (milliseconds since midnight) as of the last character list.
		GameTime GetRealmTimeOfDay() const { return m_realmTimeOfDay; }

		/// Returns true if the given race ID is disabled on this realm.
		bool IsRaceDisabled(uint32 raceId) const { return m_disabledRaces.count(raceId) > 0; }

		/// Returns true if the given class ID is disabled on this realm.
		bool IsClassDisabled(uint32 classId) const { return m_disabledClasses.count(classId) > 0; }

	private:
		/// A list of character views.
		std::vector<CharacterView> m_characterViews;
		GameTime m_realmTimeOfDay = 0;

		/// Set of race IDs that are disabled on this realm.
		std::unordered_set<uint32> m_disabledRaces;

		/// Set of class IDs that are disabled on this realm.
		std::unordered_set<uint32> m_disabledClasses;
	};
}

