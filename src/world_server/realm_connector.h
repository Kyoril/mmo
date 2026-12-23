// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "auth_protocol/auth_connector.h"
#include "base/clock.h"
#include "base/big_number.h"
#include "base/sha1.h"
#include "game/game.h"
#include "game/mail.h"
#include "game/bug_report.h"
#include "game/character_transit.h"
#include "base/localization.h"
#include "game_server/character_data.h"
#include "base/signal.h"
#include "player_server.h"
#include "prepared_characters.h"
#include "reserved_characters.h"
#include "subsystem_state.h"

#include "asio/io_service.hpp"

#include <functional>
#include <memory>
#include <set>
#include <vector>


namespace mmo
{
	class ConditionMgr;
	class Radian;
	class Vector3;
	struct QuestStatusData;
	struct ItemData;
	struct PersistentPetData;
	class GamePlayerS;
	class GroupManager;
	class BugReportService;

	namespace proto
	{
		class Project;
	}

	class TimerQueue;
	class WorldInstanceManager;
	class PlayerManager;
	class Player;
	class WorldInstance;

	/// A connector which will try to log in to a realm server.
	class RealmConnector final
		: public auth::Connector
		, public auth::IConnectorListener
		, public IPlayerServerHost
	{
	public:
		/// Initializes a new instance of the TestConnector class.
		/// @param io The io service to be used in order to create the internal socket.
		/// @param queue A timer queue.
		/// @param defaultHostedMapIds A set of map ids that can be hosted by default.
		explicit RealmConnector(asio::io_service& io, TimerQueue& queue, const std::set<uint64>& defaultHostedMapIds, PlayerManager& playerManager, WorldInstanceManager& worldInstanceManager,
			const proto::Project& project, ConditionMgr& conditionMgr, GroupManager& groupManager);

		/// Default destructor.
		~RealmConnector() override;

	public:
		/// Sends a login request to the realm in order to authenticate this world node.
		bool Login(const std::string& serverAddress, uint16 port, const std::string& worldName, std::string password);

		/// Closes the link to the realm and stops the reconnect loop.
		///
		/// Needed at shutdown: without the flag, the pending reconnect fires five seconds later
		/// and dials the realm back up while the process is trying to exit, which both keeps the
		/// io_service from ever running dry and makes the realm see a node that reconnects only
		/// to vanish.
		void Shutdown();

		/// Saves and removes a character, then tells the realm that it left. In this order: the realm
		/// may hand the character to another world node as soon as it hears that it left here.
		/// @param characterGuid The character. Nothing happens if it is not on this node.
		/// @param reason Why it leaves, passed on to the realm.
		void RemoveCharacter(ObjectGuid characterGuid, auth::WorldLeftReason reason);

		/// Removes all players and instances without telling anybody. Without its realm this node
		/// cannot save anything, and the realm gives the characters to other nodes.
		void DiscardWorld();

		/// Removes a character on the next turn of the io loop, for callers which are still inside
		/// one of the player's own functions.
		/// @param characterGuid The character to remove.
		void QueueKick(ObjectGuid characterGuid);

		/// Removes every player from this node the way PlayerCharacterLeave does, which sends each
		/// character's data to the realm. Used before shutting down, so progress is saved.
		void RemoveAllPlayers();

		/// Fired when the realm orders this node to shut down for good (scheduled realm shutdown).
		signal<void()> shutdownRequested;

		/// Updates the list of map ids that can be hosted by this world node and if connected, propagates this
		///	list to the realm server.
		///	@param mapIds Set of map ids that can be hosted.
		/// Lets clients connect to this node themselves instead of through the realm. Call before Login.
		/// @param port Port to listen on.
		/// @param publicAddress Address (ip or dns name) under which clients reach this node.
		/// @param publicPort Port under which clients reach this node.
		/// @returns false if the port cannot be used.
		bool AcceptPlayers(uint16 port, const String& publicAddress, uint16 publicPort);

		void UpdateHostedMapList(const std::set<uint64>& mapIds);
		
		/// Notifies the realm that a world instance has been created.
		///	@param instanceId The id of the instance that has been created.
		void NotifyInstanceCreated(InstanceId instanceId);

		/// Notifies the realm that a world instance has been destroyed.
		///	@param instanceId The id of the instance that has been destroyed.
		void NotifyInstanceDestroyed(InstanceId instanceId);

		/// Sets how many players this node is meant to carry, which it reports to the realm.
		void SetPlayerCapacity(const uint32 capacity) { m_playerCapacity = capacity; }

		/// @brief Sends a proxy packet directly to the client with the given character guid.
		/// @param characterGuid The guid of the character to send to.
		/// @param packetId The packet opcode.
		/// @param packetSize The packet payload size in bytes.
		/// @param packetContent The packet payload buffer.
		void SendProxyPacket(uint64 characterGuid, uint16 packetId, uint32 packetSize, const std::vector<char>& packetContent, bool flush = true);

		/// Sends character data to the realm server for proxying to the client.
		void SendCharacterData(uint32 mapId, const InstanceId& instanceId, uint32 timePlayed, const GamePlayerS& character);

		/// Sends quest data updates to the realm server.
		void SendQuestData(uint64 characterGuid, uint32 questId, const QuestStatusData& questData);

		/// Sends the current state of a character's stored pets to the realm, which saves it.
		void SendPetData(uint64 characterGuid, const std::vector<PersistentPetData>& pets);

		/// Asks the realm to create a stored pet (answered with realm_world_packet::PetCreated).
		void SendCreatePet(uint64 characterGuid, const PersistentPetData& request);

		/// Sends a teleport request to the realm server.
		void SendTeleportRequest(uint64 characterGuid, uint32 mapId, const Vector3& position, const Radian& facing, bool landsSafely);

		/// Tells the realm that a character may go to another shard now.
		void SendShardMoveReady(uint64 characterGuid, const InstanceId& target);

		/// Tells the realm that a character may not go to another shard at the moment.
		void SendShardMoveRefused(uint64 characterGuid);

		/// Tells the realm that a character stays although it was to be handed over.
		void SendHandOverGivenUp(uint64 characterGuid, uint64 ticketId);

		/// Sends what a character takes along to another shard besides its data.
		/// @param ordersSeen How many orders for the character this node carried out since it was told
		///        to hand it over.
		void SendCharacterTransit(uint64 characterGuid, uint32 ordersSeen, const CharacterTransit& transit);

		/// Notifies the realm server that a character left the world instance.
		void NotifyWorldInstanceLeft(uint64 characterGuid, auth::WorldLeftReason reason);

		/// Sends a group update to the realm.
		void SendCharacterGroupUpdate(GamePlayerS& character, const std::vector<uint64>& nearbyMembers);

		/// Sends a batch of inventory items to persist on the realm server.
		/// @param characterGuid The character whose inventory is being saved.
		/// @param operationId Unique ID for tracking this operation.
		/// @param items Vector of item data to save.
		void SendSaveInventoryItems(uint64 characterGuid, uint32 operationId, const std::vector<ItemData>& items);

		/// Sends a request to delete inventory items on the realm server.
		/// @param characterGuid The character whose items are being deleted.
		/// @param operationId Unique ID for tracking this operation.
		/// @param slots Vector of absolute slot indices to delete.
		void SendDeleteInventoryItems(uint64 characterGuid, uint32 operationId, const std::vector<uint16>& slots);

		/// Sends a mail draft (escrowed money and items) to the realm for persistence.
		void SendMailDraft(const MailDraft& draft);

		/// Asks the realm to take the money out of a mail.
		void SendMailTakeMoney(uint64 characterGuid, uint64 mailId);

		/// Asks the realm to take an item attachment out of a mail.
		void SendMailTakeItem(uint64 characterGuid, uint64 mailId, uint64 attachmentId);

		/// Asks the realm to re-attach an item to a mail after a failed delivery.
		void SendMailRestoreItem(uint64 mailId, const MailAttachment& attachment);

		/// Sets the time between two regular saves of a character, 0 for none.
		void SetCharacterSaveInterval(GameTime interval) { m_characterSaveInterval = interval; }

		/// @brief Sets the fall damage configuration values.
		/// @param minHeight Minimum fall distance in meters before fall damage starts.
		/// @param lethalHeight Fall distance in meters at which fall damage becomes lethal.
		void SetFallDamageConfig(float minHeight, float lethalHeight);

		/// Wires up bug reports and subsystem status. The status is pushed to the realm after every
		/// logon and whenever it changes.
		void SetBugReporting(WorldSubsystemState& subsystems, BugReportService& bugReports);

		/// Sends subsystem status entries to the realm (no-op while not logged in).
		void SendSubsystemStatus(const WorldSubsystemState::StatusList& entries);

		/// Dismisses (switched off) or brings back (switched on) the pets of every player on this
		/// node after the PETS subsystem changed (GamePlayerS::OnPetsAvailabilityChanged).
		/// @param available Whether pets are available now.
		void OnPetsAvailabilityChanged(bool available);

		/// Sends the answer to a bug report back to the realm.
		void SendBugReportResult(uint64 characterGuid, game::BugReportResult result);

		/// Whether a world-owned subsystem is available on this node. Without subsystem state
		/// (SetBugReporting not called) everything is available.
		[[nodiscard]] bool IsSubsystemAvailable(game::Subsystem subsystem) const;

	private:
		/// Perform client-side srp6-a calculations after we received server values
		void DoSRP6ACalculation();

		/// Handles the LogonChallenge packet from the server.
		///	@param packet Incoming packet which contains the data sent by the realm.
		///	@returns Enum value which decides whether to continue the connection or destroy it.
		PacketParseResult OnLogonChallenge(auth::Protocol::IncomingPacket& packet);

		/// Handles the LogonProof packet from the server.
		///	@param packet Incoming packet which contains the data sent by the realm.
		///	@returns Enum value which decides whether to continue the connection or destroy it.
		PacketParseResult OnLogonProof(auth::IncomingPacket& packet);

		/// Handles a packet of a character that wants to enter a world.
		///	@param packet Incoming packet which contains the data sent by the realm.
		///	@returns Enum value which decides whether to continue the connection or destroy it.
		PacketParseResult OnPlayerCharacterJoin(auth::IncomingPacket& packet);

		/// Handles a packet of a character that should leave a world.
		///	@param packet Incoming packet which contains the data sent by the realm.
		///	@returns Enum value which decides whether to continue the connection or destroy it.
		PacketParseResult OnPlayerCharacterLeave(auth::IncomingPacket& packet);

		/// @brief Handles a proxy packet forwarded directly from the game client.
		/// @param packet The packet that has been forwarded.
		/// @return Enum value which decides whether to continue the connection or destroy it.
		PacketParseResult OnProxyPacket(auth::IncomingPacket& packet);

		PacketParseResult OnLocalChatMessage(auth::IncomingPacket& packet);

		PacketParseResult OnFetchCharacterLocation(auth::IncomingPacket& packet);

		PacketParseResult OnTeleportRequest(auth::IncomingPacket& packet);

		PacketParseResult OnPlayerGroupChanged(auth::IncomingPacket& packet);

		PacketParseResult OnPlayerGuildChanged(auth::IncomingPacket& packet);

		/// Handles a loot method change notification from the realm server.
		PacketParseResult OnPlayerGroupLootMethodChanged(auth::IncomingPacket& packet);

		/// Handles the realm's response to a mail draft.
		PacketParseResult OnMailDraftResult(auth::IncomingPacket& packet);

		/// Handles the realm's response to a mail take money request.
		PacketParseResult OnMailTakeMoneyResult(auth::IncomingPacket& packet);

		/// Handles the realm's response to a mail take item request.
		PacketParseResult OnMailTakeItemResult(auth::IncomingPacket& packet);

		/// Handles the realm-wide time of day sent by the realm after login and on every change.
		PacketParseResult OnTimeOfDay(auth::IncomingPacket& packet);

		/// Handles the realm's order to open a shard of a persistent map.
		PacketParseResult OnCreateShard(auth::IncomingPacket& packet);

		/// The realm wants a character in another shard as soon as it is not busy.
		PacketParseResult OnMoveToShard(auth::IncomingPacket& packet);

		/// The realm no longer wants a character in another shard.
		PacketParseResult OnCancelMoveToShard(auth::IncomingPacket& packet);

		/// Handles the realm's request to destroy an empty instance (dungeon reset, shard closing).
		PacketParseResult OnResetInstance(auth::IncomingPacket& packet);

		PacketParseResult OnEndShard(auth::IncomingPacket& packet);

		/// Gets the characters inside an instance.
		[[nodiscard]] static std::vector<uint64> GetPlayersIn(const WorldInstance& instance);

		/// Saves and logs out whoever is still in an instance, unless it would lose something.
		void LogOutPlayers(const WorldInstance& instance);

		/// Handles a bug report forwarded by the realm.
		PacketParseResult OnBugReport(auth::IncomingPacket& packet);

		/// Handles a GM / REST toggle of a world-owned subsystem.
		PacketParseResult OnSetSubsystemEnabled(auth::IncomingPacket& packet);

		/// Handles the stored pets of a character, sent by the realm right after its join.
		PacketParseResult OnPlayerPetData(auth::IncomingPacket& packet);

		/// Handles the realm's answer to a CreatePet request.
		PacketParseResult OnPetCreated(auth::IncomingPacket& packet);
		/// Handles the realm's order to shut down for good: removes the remaining players the same
		/// way as PlayerCharacterLeave so their data is saved, then fires shutdownRequested.
		PacketParseResult OnShutdown(auth::IncomingPacket& packet);

		/// Handles the result of an inventory operation (save/delete).
		/// @param packet Incoming packet containing operation result.
		/// @returns Enum value which decides whether to continue the connection or destroy it.
		PacketParseResult OnInventoryOperationResult(auth::IncomingPacket& packet);
		
		/// Resets this instance to an unauthenticated state.
		void Reset();

		/// Handles login error results received by the realm server after a login attempt.
		///	@param result The error code received by the realm server.
		void OnLoginError(auth::AuthResult result);

		/// Adds a termination event to the global queue to terminate the server after a certain amount of time.
		void QueueReconnect();

		/// Reacts to a lost realm link, whatever the reason.
		void OnLinkDown();

		/// Hides the base function: drops everything while the realm link is down.
		template <class F>
		void sendSinglePacket(F generator, const bool autoFlush = true)
		{
			if (m_linkUp)
			{
				auth::Connector::sendSinglePacket(std::move(generator), autoFlush);
			}
		}

		/// Sends the set of map ids that can be hosted to the realm server.
		void PropagateHostedMapIds();

	private:
		/// A character the realm handed over, with everything needed to bring it into the world.
		struct JoinRequest
		{
			CharacterData characterData;
			std::vector<std::string> accountFeatures;
			LocaleIndex locale {};
			uint8 gmLevel { 0 };

			/// Whether the first landing costs no health.
			bool landsSafely { false };

			/// Keeps the instance open until the character is inside.
			std::shared_ptr<void> reservation;

			/// Set if the character comes from another shard and its client waited here.
			std::optional<CharacterTransit> transit;
		};

		/// Creates the character's player and puts it into its instance.
		void SpawnCharacter(const JoinRequest& request);

		void SendJoinFailed(ObjectGuid characterGuid);

		/// Runs RemoveExpiredCharacters when a ticket given out now has run out.
		void ScheduleExpiry(GameTime lifetime);

		/// Ends a reservation and the connection that waits for it.
		void DropReservation(uint64 characterGuid, uint64 ticketId);

		void SendReservationStatus(uint64 characterGuid, uint64 ticketId, auth::ReservationStatus status);

		/// Drops what is left of an earlier visit of the character, without a report to the realm.
		void RemoveStaleCharacter(ObjectGuid characterGuid);

		/// Gives characters back whose clients did not come in time.
		void RemoveExpiredCharacters();

		/// Runs an order of the realm for a character, or keeps it until the character is in the world.
		/// @param isCounted Whether it is one the realm repeats if it comes too late (auth::IsCharacterOrder).
		/// @returns false if this node does not have the character.
		bool WithPlayer(ObjectGuid characterGuid, std::function<void(Player&)> order, bool isCounted = true);

		PacketParseResult OnSetGmFlags(auth::IncomingPacket& packet);
		PacketParseResult OnReserveCharacter(auth::IncomingPacket& packet);
		PacketParseResult OnCancelReservation(auth::IncomingPacket& packet);
		PacketParseResult OnHandOverCharacter(auth::IncomingPacket& packet);

	public:
		// ~ Begin IPlayerServerHost
		std::optional<TicketInfo> FindTicket(uint64 ticketId) override;
		void OnClientReady(uint64 characterGuid) override;
		void OnClientPacket(uint64 characterGuid, uint16 opCode, std::vector<uint8>& body) override;
		void OnClientLost(uint64 characterGuid, ClientLossReason reason) override;
		void OnWaitingClientReady(uint64 characterGuid, uint64 ticketId) override;
		void OnWaitingClientLost(uint64 characterGuid, uint64 ticketId) override;
		// ~ End IPlayerServerHost

	private:
		/// Set if clients connect to this node themselves.
		std::unique_ptr<PlayerServer> m_playerServer;
		String m_publicAddress;
		uint16 m_publicPort = 0;

		PreparedCharacters m_preparedCharacters;
		ReservedCharacters m_reservedCharacters;

		/// Characters whose clients have, or had, their own connection. What is sent to them never
		/// goes through the realm.
		std::set<uint64> m_directCharacters;

		// Internal io service
		asio::io_service& m_ioService;
		TimerQueue& m_timerQueue;
		PlayerManager& m_playerManager;
		WorldInstanceManager& m_worldInstanceManager;
		
		std::string m_authName;

		// Server srp6 numbers
		BigNumber m_B;
		BigNumber m_s;
		BigNumber m_unk;

		// Client srp6 numbers
		BigNumber m_a;
		BigNumber m_x;
		BigNumber m_v;
		BigNumber m_u;
		BigNumber m_A;
		BigNumber m_S;

		// Session key
		BigNumber m_sessionKey;

		// Used for check
		SHA1Hash M1hash;
		SHA1Hash M2hash;

		/// A hash that is built by the salted password provided to the Connect method.
		SHA1Hash m_authHash;

		String m_realmAddress;
		uint16 m_realmPort;
		
		/// Whether the realm connector will request application termination due to wrong login requests at the
		/// realm server (termination is logical since we have to guess for wrong credentials, which can only be
		/// fixed after a server restart anyway).
		bool m_willReconnect;

		/// Set by Shutdown(). Suppresses any further reconnect attempt.
		bool m_shuttingDown = false;

		std::vector<uint32> m_hostedMapIds;

		const proto::Project& m_project;

		ConditionMgr& m_conditionMgr;

		GroupManager& m_groupManager;

		/// @brief Minimum fall distance in meters before fall damage starts being applied.
		float m_fallDamageMinHeight{ 5.0f };

		/// @brief Fall distance in meters at which fall damage becomes lethal (100% of max HP).
		float m_fallDamageLethalHeight{ 40.0f };

		GameTime m_characterSaveInterval{ constants::OneMinute };

		WorldSubsystemState* m_subsystems = nullptr;
		BugReportService* m_bugReports = nullptr;
		scoped_connection m_subsystemStatusChanged;

		/// True between a successful logon proof and the loss of the connection.
		bool m_loggedIn = false;

		/// Whether the realm link is up. Nothing is sent while it is down.
		bool m_linkUp = false;

		uint32 m_playerCapacity = 0;

	public:
		/// Gets the synchronized world-side group manager.
		/// @returns The world-side group manager.
		[[nodiscard]] GroupManager& GetGroupManager() { return m_groupManager; }

		// ~ Begin IConnectorListener
		bool connectionEstablished(bool success) override;
		void connectionLost() override;
		void connectionMalformedPacket() override;
		PacketParseResult connectionPacketReceived(auth::IncomingPacket& packet) override;
		// ~ End IConnectorListener
	};
}

