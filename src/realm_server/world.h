// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "game_protocol/node_ticket.h"

#include <optional>
#include <set>

#include "world_manager.h"

#include "base/non_copyable.h"
#include "base/localization.h"
#include "auth_protocol/auth_protocol.h"
#include "auth_protocol/srp_server.h"
#include "auth_protocol/auth_connection.h"
#include "base/big_number.h"
#include "game/game.h"

#include <memory>
#include <functional>
#include <map>
#include <vector>
#include <cassert>

#include "base/signal.h"
#include "game_server/character_data.h"
#include "game/character_transit.h"
#include "game/chat_type.h"


#include "game/bug_report.h"
#include "realm_subsystem_table.h"
#include "join_callback_registry.h"

namespace mmo
{
	class TimerQueue;
}

namespace mmo
{
	namespace proto
	{
		class Project;
	}

	class Player;
	class PlayerManager;
	class AsyncDatabase;
	class TimeOfDayManager;
	class PetModule;
	struct PersistentPetData;

	/// This class represents a world node connection on the realm server.
	class World final
		: public NonCopyable
		, public auth::IConnectionListener
		, public std::enable_shared_from_this<World>
	{
	public:
		signal<void(World&)> destroyed;

		/// Fired when the node told what it hosts and how many players it carries.
		signal<void(World&)> hostingChanged;

		/// Fired when an instance exists on the node, ordered by the realm or not.
		signal<void(World&, InstanceId)> instanceCreated;

		/// Fired when an instance on the node is gone.
		signal<void(World&, InstanceId)> instanceDestroyed;

		/// Fired when the node could not carry out RequestShard.
		signal<void(World&, InstanceId)> shardCreateFailed;

	public:
		typedef mmo::Connection<auth::Protocol> Client;
		typedef std::function<PacketParseResult(auth::IncomingPacket &)> PacketHandler;

	public:
		explicit World(
			TimerQueue& timerQueue,
			WorldManager &manager,
			PlayerManager& playerManager,
			AsyncDatabase &database,
			std::shared_ptr<Client> connection,
			const std::string &address,
			const proto::Project& project,
			const TimeOfDayManager& timeOfDayManager,
			PetModule& petModule);

		/// Gets the connection class used to send packets to the world node client.
		Client &GetConnection() const { assert(m_connection); return *m_connection; }

		/// Closes this world node's connection. Called on the io thread at shutdown.
		void Disconnect();

		/// Gets the world manager which manages all connected world instances.
		WorldManager &GetManager() const { return m_manager; }

		/// Gets the id of this connection, unique while the realm runs.
		NodeId GetNodeId() const { return m_nodeId; }

		/// Gets the id of this world node in the database.
		uint64 GetWorldId() const { return m_worldId; }

		/// Gets the name of this world.
		const String& GetWorldName() const { return m_worldName; }

		/// What a client needs to connect to this node itself.
		struct Ticket
		{
			uint64 id { 0 };
			game::NodeKey key {};
		};

		/// Whether clients connect to this node themselves. Otherwise the realm forwards their packets.
		[[nodiscard]] bool IsDirect() const { return !m_publicAddress.empty(); }

		/// Gets the address and port under which clients reach this node.
		[[nodiscard]] const String& GetPublicAddress() const { return m_publicAddress; }
		[[nodiscard]] uint16 GetPublicPort() const { return m_publicPort; }

		/// Requests a character to join this world node.
		/// @param ticket Set if the client connects to the node itself. The node prepares the character
		///        then, and lets it into the world when the client has arrived.
		/// @param landsSafely Whether the first landing costs no health, because the character was moved in midair.
		void Join(CharacterData characterData, const std::vector<std::string>& accountFeatures, LocaleIndex locale, uint8 gmLevel,
			const std::optional<Ticket>& ticket, bool landsSafely, JoinWorldCallback callback);

		/// Gives a character to this node that changes the shard. Its client waits here already, see
		/// ReserveCharacter.
		/// @param ticketId The ticket of the reservation.
		/// @param transit What the character takes along besides its data.
		/// @param callback Called with Joined or Failed.
		void Adopt(const CharacterData& characterData, const std::vector<std::string>& accountFeatures, LocaleIndex locale, uint8 gmLevel,
			uint64 ticketId, const CharacterTransit& transit, JoinWorldCallback callback);

		/// Lets the client of a character that still plays elsewhere connect in advance. Answered with
		/// Player::OnReservationStatus.
		void ReserveCharacter(uint64 characterGuid, const InstanceId& instanceId, uint8 gmLevel, const Ticket& ticket) const;

		/// Takes ReserveCharacter back.
		void CancelReservation(uint64 characterGuid, uint64 ticketId) const;

		/// Asks this node to give a character away whose client waits elsewhere. From here on it is
		/// recorded what this node is told about the character.
		/// @param validForMs How long it may try.
		void OrderHandOver(uint64 characterGuid, uint64 ticketId, uint32 validForMs) const;

		/// Passes on what the previous node of a character was told too late.
		void ReplayOrders(const std::vector<CharacterOrderJournal::Order>& orders) const;

		/// Tells the node the persistent game master state of a character (gm_flags).
		void SendGmFlags(ObjectGuid characterGuid, uint8 flags) const;

		/// Treats a dungeon instance as hosted here from now on, before the node reports it. The node
		/// creates it for the first character that joins it, and nobody may be sent elsewhere meanwhile.
		void ExpectInstance(const InstanceId& instanceId);

		/// Takes ExpectInstance back, because the join failed. Does nothing if the node has it by now.
		void ForgetExpectedInstance(const InstanceId& instanceId);

		/// Requests a character to leave this world node.
		void Leave(ObjectGuid characterGuid, auth::WorldLeftReason reason);

	public:
		/// Registers a packet handler.
		void RegisterPacketHandler(uint16 opCode, PacketHandler &&handler);

		/// Syntactic sugar implementation of RegisterPacketHandler to avoid having to use std::bind.
		template <class Instance, class Class, class... Args1>
		void RegisterPacketHandler(uint16 opCode, Instance& object, PacketParseResult(Class::*method)(Args1...))
		{
			RegisterPacketHandler(opCode, [&object, method](Args1... args) {
				return (object.*method)(Args1(args)...);
			});
		}

		/// Clears a packet handler so that the opcode is no longer handled.
		void ClearPacketHandler(uint16 opCode);

	public:
		/// Determines whether a given map id is hosted by this world node.
		bool IsHostingMapId(MapId mapId);

		/// Determines whether a given instance id is hosted by this world node.
		bool IsHostingInstanceId(InstanceId instanceId);

		/// Determines whether the node has confirmed that the instance runs, not only been told to expect players for it.
		bool HasReportedInstance(const InstanceId& instanceId);

		/// Orders a new shard of a persistent map. Answered by instanceCreated or shardCreateFailed.
		/// @param instanceId The id of the new shard.
		/// @param mapId The map.
		void RequestShard(const InstanceId& instanceId, MapId mapId) const;

		/// Asks the node to send a character to another shard as soon as that does not disturb it.
		/// @param characterGuid The character.
		/// @param target The shard, which may be on another node.
		void RequestShardMove(uint64 characterGuid, const InstanceId& target, auth::ShardMoveMode mode) const;

		/// Takes RequestShardMove back.
		void CancelShardMove(uint64 characterGuid) const;

		/// Gets how many players this node is meant to carry.
		uint32 GetPlayerCapacity() const { return m_playerCapacity; }

		/// Gets the maps this node can host.
		const std::vector<MapId>& GetHostedMaps() const { return m_hostedMapIds; }

		/// Gets how many instances, dungeons included, run on this node.
		uint32 GetInstanceCount() const { return static_cast<uint32>(m_hostedInstanceIds.size()); }

		/// Determines whether this world node is authenticated.
		bool IsAuthenticated() const { return !m_sessionKey.isZero(); }

		/// Sends a local chat message to the world on behalf of a player.
		void LocalChatMessage(uint64 playerGuid, ChatType chatType, const std::string& message) const;

		/// Requests the character's current location asynchronously.
		void SendFetchLocationRequestAsync(uint64 characterId, uint64 ackId);

		/// Requests a teleport for the given character.
		/// @param instanceId Instance the character should end up in, or nil to let the world node decide.
		void SendTeleportRequest(uint64 characterId, uint32 mapId, const Vector3& position, const Radian& facing, const InstanceId& instanceId);

		/// Tells the world node the realm-wide time of day.
		/// @param timeOfDay Time of day in milliseconds since midnight.
		/// @param transitionMs How long clients should blend towards the new time, 0 = instantly.
		void SendTimeOfDay(GameTime timeOfDay, uint32 transitionMs) const;

		/// Notifies the world node that a character's group changed.
		/// @param characterId The character whose group changed.
		/// @param groupId The new group id, or 0 if no group.
		/// @param lootMethod The group's loot method.
		/// @param lootThreshold The group's loot quality threshold.
		void NotifyPlayerGroupChanged(uint64 characterId, uint64 groupId, uint8 lootMethod = 0, uint8 lootThreshold = 0);

		/// Notifies the world node that a character's guild changed.
		void NotifyPlayerGuildChanged(uint64 characterId, uint64 guildId);

		/// Notifies the world node of a loot method change for all group members on this world.
		/// @param characterId The character whose group loot method changed.
		/// @param lootMethod The new loot method (sent as uint8 over the wire).
		/// @param lootMasterGuid The new loot master GUID (0 if not MasterLoot).
		/// @param lootThreshold The group's loot quality threshold.
		void NotifyPlayerGroupLootMethodChanged(uint64 characterId, uint8 lootMethod, uint64 lootMasterGuid, uint8 lootThreshold);

		/// Tells the world node to destroy a dungeon instance, so the next group entering its map
		/// gets a fresh one. The node refuses while the instance still holds players.
		/// @param instanceId The instance to destroy.
		/// @param isForced Whether players inside are logged out.
		void RequestInstanceReset(const InstanceId& instanceId, bool isForced = false) const;

		/// Tells the node that the time of a closing shard is up.
		void EndShard(const InstanceId& instanceId, bool hasEnded) const;

		/// The availability of the world-owned subsystems as last reported by this node.
		const SubsystemStatusArray& GetSubsystemStatus() const { return m_subsystemStatus; }

		/// Forwards a bug report to this node, with the identity the realm vouches for.
		void SendBugReport(uint64 characterGuid, uint64 accountId, const String& characterName, const String& realmName, const game::BugReportPayload& payload) const;

		/// Enables or disables a world-owned subsystem on this node.
		void SendSetSubsystemEnabled(game::Subsystem subsystem, bool enabled) const;

		/// Tells the world node to remove its remaining players and shut down for good.
		void SendShutdown() const;

		/// Hands the stored pets of a character to this node (right after its join request).
		void SendPlayerPetData(uint64 characterGuid, const std::vector<PersistentPetData>& pets) const;

		/// Answers a CreatePet request of this node with the created pet (id 0 = not created).
		void SendPetCreated(uint64 characterGuid, const PersistentPetData& pet) const;

	private:
		TimerQueue& m_timerQueue;
		WorldManager &m_manager;
		PlayerManager& m_playerManager;
		AsyncDatabase &m_database;
		std::shared_ptr<Client> m_connection;
		std::string m_address;						// IP address in string format
		std::map<uint16, PacketHandler> m_packetHandlers;
		std::mutex m_packetHandlerMutex;
		std::mutex m_hostedMapIdMutex;
		std::vector<MapId> m_hostedMapIds;
		std::mutex m_hostedInstanceIdMutex;
		std::vector<InstanceId> m_hostedInstanceIds;

		/// Instances the node was asked to create but has not reported yet.
		std::set<InstanceId> m_expectedInstanceIds;

		String m_publicAddress;
		uint16 m_publicPort = 0;
		uint32 m_playerCapacity = 0;
		std::string m_worldName;
		uint64 m_worldId = 0;
		uint8 m_version1;
		uint8 m_version2;
		uint8 m_version3;
		uint16 m_build;
		uint32 m_authProtocol = 0;
		uint32 m_gameProtocol = 0;
		BigNumber m_sessionKey;
		std::optional<SrpServer> m_srp;
		BigNumber m_reconnectProof;
		BigNumber m_reconnectKey;
		SHA1Hash m_m2;
		JoinCallbackRegistry m_joinCallbacks;
		const proto::Project& m_project;
		const TimeOfDayManager& m_timeOfDayManager;
		PetModule& m_petModule;
		NodeId m_nodeId;
		SubsystemStatusArray m_subsystemStatus = MakeUnavailableSubsystemArray();

	private:
		/// Closes the connection if still connected.
		void Destroy();

		void SendAuthProof(auth::AuthResult result);

		/// Sends a join request.
		/// @param writeMode Writes the auth::JoinMode and what belongs to it.
		void SendJoin(const CharacterData& characterData, const std::vector<std::string>& accountFeatures, LocaleIndex locale, uint8 gmLevel,
			JoinWorldCallback callback, const std::function<void(io::Writer&)>& writeMode);

		/// Sends one of the packets that are auth::IsCharacterOrder.
		void SendCharacterOrder(uint64 characterGuid, uint16 opCode, const std::function<void(io::Writer&)>& write) const;

		/// Gets the session of a character that is on this node.
		[[nodiscard]] Player* FindPlayerHere(uint64 characterGuid) const;

		void AnswerJoin(uint64 characterGuid, JoinAnswer answer, const InstanceId& instanceId);
	
	private:
		/// @copydoc mmo::auth::IConnectionListener::connectionLost()
		void connectionLost() override;

		/// @copydoc mmo::auth::IConnectionListener::connectionMalformedPacket()
		void connectionMalformedPacket() override;

		/// @copydoc mmo::auth::IConnectionListener::connectionPacketReceived()
		PacketParseResult connectionPacketReceived(auth::IncomingPacket &packet) override;
		
	private:
		/// Handles an incoming packet with packet id LogonChallenge.
		/// @param packet The packet data.
		PacketParseResult OnLogonChallenge(auth::IncomingPacket& packet);

		/// Handles an incoming packet with packet id LogonProof.
		/// @param packet The packet data.
		PacketParseResult OnLogonProof(auth::IncomingPacket& packet);

		/// Handles an incoming packet with packet id OnPropagateMapList.
		/// @param packet The packet data.
		PacketParseResult OnPropagateMapList(auth::IncomingPacket& packet);
		
		PacketParseResult OnPlayerCharacterPrepared(auth::IncomingPacket& packet);

		PacketParseResult OnPlayerCharacterJoined(auth::IncomingPacket& packet);

		PacketParseResult OnPlayerCharacterLeft(auth::IncomingPacket& packet);
		
		PacketParseResult OnPlayerCharacterJoinFailed(auth::IncomingPacket& packet);

		PacketParseResult OnInstanceCreated(auth::IncomingPacket& packet);

		PacketParseResult OnInstanceDestroyed(auth::IncomingPacket& packet);

		/// Handles that the node could not carry out RequestShard.
		PacketParseResult OnShardCreateFailed(auth::IncomingPacket& packet);

		PacketParseResult OnShardMoveReady(auth::IncomingPacket& packet);

		PacketParseResult OnShardMoveRefused(auth::IncomingPacket& packet);

		PacketParseResult OnReservationStatus(auth::IncomingPacket& packet);

		PacketParseResult OnHandOverGivenUp(auth::IncomingPacket& packet);

		PacketParseResult OnCharacterTransit(auth::IncomingPacket& packet);
		
		PacketParseResult OnProxyPacket(auth::IncomingPacket& packet);

		PacketParseResult OnCharacterData(auth::IncomingPacket& packet);

		PacketParseResult OnQuestData(auth::IncomingPacket& packet);

		PacketParseResult OnTeleportRequest(auth::IncomingPacket& packet);

		PacketParseResult OnCharacterLocationResponse(auth::IncomingPacket& packet);

		PacketParseResult OnPlayerGroupUpdate(auth::IncomingPacket& packet);

		/// Handles an incoming packet to save inventory items.
		/// @param packet The packet data.
		PacketParseResult OnSaveInventoryItems(auth::IncomingPacket& packet);

		/// Handles an incoming packet to delete inventory items.
		/// @param packet The packet data.
		PacketParseResult OnDeleteInventoryItems(auth::IncomingPacket& packet);

		/// Handles an incoming mail draft whose money and items were escrowed on the world node.
		PacketParseResult OnMailDraft(auth::IncomingPacket& packet);

		/// Handles an incoming request to take the money out of a mail.
		PacketParseResult OnMailTakeMoney(auth::IncomingPacket& packet);

		/// Handles an incoming request to take an item attachment out of a mail.
		PacketParseResult OnMailTakeItem(auth::IncomingPacket& packet);

		/// Handles an incoming request to re-attach an item to a mail after failed delivery.
		PacketParseResult OnMailRestoreItem(auth::IncomingPacket& packet);

		/// Handles the node's subsystem availability (full list after logon, changes afterwards).
		PacketParseResult OnSubsystemStatus(auth::IncomingPacket& packet);

		/// Handles the node's answer to a bug report.
		PacketParseResult OnBugReportResult(auth::IncomingPacket& packet);

		/// Handles the current state of a character's stored pets, to be saved.
		PacketParseResult OnPetData(auth::IncomingPacket& packet);

		/// Handles a request to create a stored pet (granted or tamed).
		PacketParseResult OnCreatePet(auth::IncomingPacket& packet);
	};

}
