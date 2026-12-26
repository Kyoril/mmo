// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "auth_protocol/auth_protocol.h"
#include "base/clock.h"
#include "game/game.h"
#include "game/mail.h"
#include "game/bug_report.h"
#include "game/character_transit.h"
#include "base/localization.h"
#include "game_server/character_data.h"
#include "base/signal.h"
#include "character_workers.h"
#include "player_server.h"
#include "prepared_characters.h"
#include "realm_link/realm_links.h"
#include "realm_link/save_keeper.h"
#include "reserved_characters.h"
#include "subsystem_state.h"

#include "asio/io_service.hpp"

#include <chrono>
#include <optional>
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

	/// What a world node has to do with its realm: it logs in at the hub, which controls its instances, and simulates
	/// characters for the workers. Everything about a character goes to the worker that sent it.
	class RealmConnector final
		: public IPlayerServerHost
		, public NonCopyable
		, public std::enable_shared_from_this<RealmConnector>
	{
	public:
		/// How long the realm has to confirm the last saves when this node leaves.
		static constexpr GameTime LeaveLimit = constants::OneSecond * 5;

	public:
		/// @param io The io service of the connections.
		/// @param queue A timer queue.
		/// @param hostedMapIds The maps this node can host.
		explicit RealmConnector(asio::io_service& io, TimerQueue& queue, const std::set<uint64>& hostedMapIds, PlayerManager& playerManager, WorldInstanceManager& worldInstanceManager,
			const proto::Project& project, ConditionMgr& conditionMgr, GroupManager& groupManager);

		/// Default destructor.
		~RealmConnector() override;

	public:
		/// Logs in at the realm, and goes on trying until it works. Needs Update.
		/// @returns false if the password hash is none.
		bool Login(const std::string& serverAddress, uint16 port, const std::string& worldName, const std::string& password);

		/// Keeps the links to the realm alive, again and again until the timer queue stops. To be called once.
		void Update();

		/// Saves and removes all players, waits until the realm has confirmed everything, and says goodbye.
		/// @param done Called once, at most LeaveLimit later. The timer queue has to run until then.
		void Leave(std::function<void()> done);

		/// Saves and removes a character, then tells the realm that it left. In this order: the realm
		/// may hand the character to another world node as soon as it hears that it left here.
		/// @param characterGuid The character. Nothing happens if it is not on this node.
		/// @param reason Why it leaves, passed on to the realm.
		void RemoveCharacter(ObjectGuid characterGuid, auth::WorldLeftReason reason);

		/// Removes a character on the next turn of the io loop, for callers which are still inside
		/// one of the player's own functions.
		/// @param characterGuid The character to remove.
		void QueueKick(ObjectGuid characterGuid);

		/// Removes every player from this node the way PlayerCharacterLeave does, which sends each
		/// character's data to the realm. Used before shutting down, so progress is saved.
		void RemoveAllPlayers();

		/// Fired when the realm orders this node to shut down for good (scheduled realm shutdown).
		signal<void()> shutdownRequested;

		/// Lets clients connect to this node themselves instead of through the realm. Call before Login.
		/// @param port Port to listen on.
		/// @param bindAddress Address to listen on.
		/// @param publicAddress Address (ip or dns name) under which clients reach this node.
		/// @param publicPort Port under which clients reach this node.
		/// @param sendInterval How long packets to a client are collected, see PlayerServerLimits.
		/// @returns false if the port cannot be used.
		bool AcceptPlayers(uint16 port, const asio::ip::address& bindAddress, const String& publicAddress, uint16 publicPort,
			std::chrono::milliseconds sendInterval);

		/// Sets how many players this node is meant to carry, which it reports to the realm.
		void SetPlayerCapacity(const uint32 capacity) { m_playerCapacity = capacity; }

		/// @brief Sends a proxy packet directly to the client with the given character guid.
		/// @param characterGuid The guid of the character to send to.
		/// @param packetId The packet opcode.
		/// @param packetSize The packet payload size in bytes.
		/// @param packetContent The packet payload buffer.
		void SendProxyPacket(uint64 characterGuid, uint16 packetId, uint32 packetSize, const std::vector<char>& packetContent, bool flush = true);

		/// Sends what SendProxyPacket held back for a character.
		void Flush(uint64 characterGuid);

		/// Sends character data to the realm server for proxying to the client.
		void SendCharacterData(uint32 mapId, const InstanceId& instanceId, uint32 timePlayed, const GamePlayerS& character);

		/// Sends quest data updates to the realm server.
		void SendQuestData(uint64 characterGuid, uint32 questId, const QuestStatusData& questData);

		/// Sends the current state of a character's stored pets to the realm, which saves it.
		void SendPetData(uint64 characterGuid, const std::vector<PersistentPetData>& pets);

		/// Asks the realm to create a stored pet (answered with realm_world_packet::PetCreated).
		void SendCreatePet(uint64 characterGuid, const PersistentPetData& request);

		/// Sends a teleport request to the realm server.
		void SendTeleportRequest(uint64 characterGuid, uint32 number, uint32 mapId, const Vector3& position, const Radian& facing, bool landsSafely);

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
		/// @param items Vector of item data to save.
		void SendSaveInventoryItems(uint64 characterGuid, const std::vector<ItemData>& items);

		/// Sends a request to delete inventory items on the realm server.
		/// @param characterGuid The character whose items are being deleted.
		/// @param slots Vector of absolute slot indices to delete.
		void SendDeleteInventoryItems(uint64 characterGuid, const std::vector<uint16>& slots);

		/// Whether there is a connection to the worker of a character now. What is sent without one may never arrive.
		[[nodiscard]] bool IsWorkerConnected(uint64 characterGuid) const;

		/// Sends a mail draft (escrowed money and items) to the realm for persistence.
		void SendMailDraft(const MailDraft& draft);

		/// Asks the realm to take the money out of a mail.
		void SendMailTakeMoney(uint64 characterGuid, uint64 mailId);

		/// Asks the realm to take an item attachment out of a mail.
		void SendMailTakeItem(uint64 characterGuid, uint64 mailId, uint64 attachmentId);

		/// Asks the realm to re-attach an item to a mail after a failed delivery.
		void SendMailRestoreItem(uint64 characterGuid, uint64 mailId, const MailAttachment& attachment);

		/// Sets the time between two regular saves of a character, 0 for none.
		void SetCharacterSaveInterval(GameTime interval) { m_characterSaveInterval = interval; }

		/// @brief Sets the fall damage configuration values.
		/// @param minHeight Minimum fall distance in meters before fall damage starts.
		/// @param lethalHeight Fall distance in meters at which fall damage becomes lethal.
		void SetFallDamageConfig(float minHeight, float lethalHeight);

		/// Wires up bug reports and subsystem status. Every worker of the realm gets the status when it is linked
		/// and whenever it changes.
		void SetBugReporting(WorldSubsystemState& subsystems, BugReportService& bugReports);

		/// Dismisses (switched off) or brings back (switched on) the pets of every player on this
		/// node after the PETS subsystem changed (GamePlayerS::OnPetsAvailabilityChanged).
		/// @param available Whether pets are available now.
		void OnPetsAvailabilityChanged(bool available);

		/// Whether a world-owned subsystem is available on this node. Without subsystem state
		/// (SetBugReporting not called) everything is available.
		[[nodiscard]] bool IsSubsystemAvailable(game::Subsystem subsystem) const;

	private:
		PacketParseResult OnHubPacket(auth::IncomingPacket& packet);
		PacketParseResult OnWorkerPacket(WorkerId worker, auth::IncomingPacket& packet);

		/// Whether a character is here for another worker than the one that gives an order. Logs it.
		[[nodiscard]] bool IsOfOther(WorkerId worker, uint64 characterGuid) const;

		/// Tells the hub which maps this node hosts and how many players it carries.
		void AnnounceMaps();

		/// Tells a hub that has taken this node over what there is.
		void ReportToHub();

		/// Removes the characters and reservations of a worker that is lost.
		void RemoveWorker(WorkerId worker, uint64 link);

		/// Removes all players and instances. The realm that knew them is gone; the workers may still save the players.
		void DiscardWorld();

		/// Sends something about a character to its worker. Dropped if it is not on this node.
		template<class F>
		void SendAbout(const uint64 characterGuid, F generator, const bool flush = true)
		{
			if (const auto worker = m_characterWorkers.Find(characterGuid))
			{
				m_links.SendTo(*worker, std::move(generator), flush);
			}
		}

		/// Handles a packet of a character that wants to enter a world.
		///	@param packet Incoming packet which contains the data sent by the realm.
		///	@returns Enum value which decides whether to continue the connection or destroy it.
		PacketParseResult OnPlayerCharacterJoin(WorkerId worker, auth::IncomingPacket& packet);

		/// Handles a packet of a character that should leave a world.
		///	@param packet Incoming packet which contains the data sent by the realm.
		///	@returns Enum value which decides whether to continue the connection or destroy it.
		PacketParseResult OnPlayerCharacterLeave(WorkerId worker, auth::IncomingPacket& packet);

		/// @brief Handles a proxy packet forwarded directly from the game client.
		/// @param packet The packet that has been forwarded.
		/// @return Enum value which decides whether to continue the connection or destroy it.
		PacketParseResult OnProxyPacket(WorkerId worker, auth::IncomingPacket& packet);

		PacketParseResult OnLocalChatMessage(WorkerId worker, auth::IncomingPacket& packet);

		PacketParseResult OnFetchCharacterLocation(WorkerId worker, auth::IncomingPacket& packet);

		PacketParseResult OnTeleportRequest(WorkerId worker, auth::IncomingPacket& packet);

		/// The realm has or has not found a place for a character that is to change maps.
		PacketParseResult OnTeleportAnswer(WorkerId worker, auth::IncomingPacket& packet);

		PacketParseResult OnPlayerGroupChanged(WorkerId worker, auth::IncomingPacket& packet);

		PacketParseResult OnPlayerGuildChanged(WorkerId worker, auth::IncomingPacket& packet);

		/// Handles a loot method change notification from the realm server.
		PacketParseResult OnPlayerGroupLootMethodChanged(WorkerId worker, auth::IncomingPacket& packet);

		/// Handles the realm's response to a mail draft.
		PacketParseResult OnMailDraftResult(WorkerId worker, auth::IncomingPacket& packet);

		/// Handles the realm's response to a mail take money request.
		PacketParseResult OnMailTakeMoneyResult(WorkerId worker, auth::IncomingPacket& packet);

		/// Handles the realm's response to a mail take item request.
		PacketParseResult OnMailTakeItemResult(WorkerId worker, auth::IncomingPacket& packet);

		/// Handles the realm-wide time of day sent by the realm after login and on every change.
		PacketParseResult OnTimeOfDay(auth::IncomingPacket& packet);

		/// Handles the realm's order to open a shard of a persistent map.
		PacketParseResult OnCreateShard(auth::IncomingPacket& packet);

		/// The realm wants a character in another shard as soon as it is not busy.
		PacketParseResult OnMoveToShard(WorkerId worker, auth::IncomingPacket& packet);

		/// The realm no longer wants a character in another shard.
		PacketParseResult OnCancelMoveToShard(WorkerId worker, auth::IncomingPacket& packet);

		/// Handles the realm's request to destroy an empty instance (dungeon reset, shard closing).
		PacketParseResult OnResetInstance(auth::IncomingPacket& packet);

		PacketParseResult OnEndShard(auth::IncomingPacket& packet);

		/// Gets the characters inside an instance.
		[[nodiscard]] static std::vector<uint64> GetPlayersIn(const WorldInstance& instance);

		/// Saves and logs out whoever is still in an instance, unless it would lose something.
		void LogOutPlayers(const WorldInstance& instance);

		/// Handles a bug report forwarded by the realm.
		PacketParseResult OnBugReport(WorkerId worker, auth::IncomingPacket& packet);

		/// Handles a GM / REST toggle of a world-owned subsystem.
		PacketParseResult OnSetSubsystemEnabled(auth::IncomingPacket& packet);

		/// Handles the stored pets of a character, sent by the realm right after its join.
		PacketParseResult OnPlayerPetData(WorkerId worker, auth::IncomingPacket& packet);

		/// Handles the realm's answer to a CreatePet request.
		PacketParseResult OnPetCreated(WorkerId worker, auth::IncomingPacket& packet);
		/// Handles the realm's order to shut down for good: removes the remaining players the same
		/// way as PlayerCharacterLeave so their data is saved, then fires shutdownRequested.
		PacketParseResult OnShutdown(auth::IncomingPacket& packet);

		/// Handles what became of a save.
		PacketParseResult OnSaveDone(auth::IncomingPacket& packet);

		/// Sends a save to the worker of a character, and keeps it until the realm is done with it.
		/// @param opCode Which of the saves it is, see auth::realm_world_packet::SaveDone.
		/// @param questId The quest, if it is about one.
		/// @param write Writes what follows the character.
		void SendSave(uint64 characterGuid, uint8 opCode, uint32 questId, const std::function<void(io::Writer&)>& write);
		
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

		void SendHandOverGivenUp(WorkerId worker, uint64 characterGuid, uint64 ticketId);
		void SendBugReportResult(WorkerId worker, uint64 characterGuid, game::BugReportResult result);
		void SendReservationStatus(WorkerId worker, uint64 characterGuid, uint64 ticketId, auth::ReservationStatus status);

		/// Drops what is left of an earlier visit of the character, without a report to the realm.
		void RemoveStaleCharacter(ObjectGuid characterGuid);

		/// Gives characters back whose clients did not come in time.
		void RemoveExpiredCharacters();

		/// Runs an order of the realm for a character, or keeps it until the character is in the world.
		/// @param isCounted Whether it is one the realm repeats if it comes too late (auth::IsCharacterOrder).
		/// @returns false if this node does not have the character.
		bool WithPlayer(ObjectGuid characterGuid, std::function<void(Player&)> order, bool isCounted = true);

		PacketParseResult OnSetGmFlags(WorkerId worker, auth::IncomingPacket& packet);
		PacketParseResult OnReserveCharacter(WorkerId worker, auth::IncomingPacket& packet);
		PacketParseResult OnCancelReservation(WorkerId worker, auth::IncomingPacket& packet);
		PacketParseResult OnHandOverCharacter(WorkerId worker, auth::IncomingPacket& packet);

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

		CharacterWorkers m_characterWorkers;
		SaveKeeper m_saves;

		// Internal io service
		asio::io_service& m_ioService;
		TimerQueue& m_timerQueue;
		PlayerManager& m_playerManager;
		WorldInstanceManager& m_worldInstanceManager;
		
		RealmLinks m_links;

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

		uint32 m_playerCapacity = 0;

	public:
		/// Gets the synchronized world-side group manager.
		/// @returns The world-side group manager.
		[[nodiscard]] GroupManager& GetGroupManager() { return m_groupManager; }

	};
}

