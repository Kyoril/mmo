// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "game_protocol/node_ticket.h"

#include <optional>

#include "character_writer.h"
#include "node_links.h"
#include "world_manager.h"

#include "base/non_copyable.h"
#include "base/localization.h"
#include "auth_protocol/auth_protocol.h"
#include "game/game.h"

#include <memory>
#include <functional>
#include <vector>

#include "base/signal.h"
#include "game_server/character_data.h"
#include "game/character_transit.h"
#include "game/chat_type.h"

#include "game/bug_report.h"
#include "realm_subsystem_table.h"
#include "join_callback_registry.h"

namespace mmo
{
	class Player;
	class PlayerManager;
	class AsyncDatabase;
	class PetModule;
	struct PersistentPetData;

	/// A world node as this worker sees it: the characters of the worker that play there. It exists from the moment the
	/// hub announces the node until the link is given up.
	class World final
		: public NonCopyable
		, public INodeSession
		, public std::enable_shared_from_this<World>
	{
	public:
		/// Fired once when the node is lost.
		signal<void(World&)> destroyed;

	public:
		/// @param link Where to send packets, until OnLost.
		explicit World(
			const NodeKnown& node,
			LinkSession& link,
			WorldManager& manager,
			PlayerManager& playerManager,
			AsyncDatabase& database,
			const CharacterWriter& characterWriter,
			PetModule& petModule);

		/// @copydoc INodeSession::HandlePacket
		PacketParseResult HandlePacket(auth::IncomingPacket& packet) override;

		/// @copydoc INodeSession::OnLost
		void OnLost() override;

		/// Gets the id of this node, unique while the realm runs.
		NodeId GetNodeId() const { return m_nodeId; }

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

		/// Requests a character to leave this world node.
		void Leave(ObjectGuid characterGuid, auth::WorldLeftReason reason);

	public:
		/// Asks the node to send a character to another shard as soon as that does not disturb it.
		/// @param characterGuid The character.
		/// @param target The shard, which may be on another node.
		void RequestShardMove(uint64 characterGuid, const InstanceId& target, auth::ShardMoveMode mode) const;

		/// Takes RequestShardMove back.
		void CancelShardMove(uint64 characterGuid) const;

		/// Passes a packet of a client on, whose character plays on this node.
		void ForwardPacket(uint64 characterGuid, uint16 opCode, const std::vector<uint8>& content) const;

		/// Sends a local chat message to the world on behalf of a player.
		void LocalChatMessage(uint64 playerGuid, ChatType chatType, const std::string& message) const;

		/// Requests the character's current location asynchronously.
		void SendFetchLocationRequestAsync(uint64 characterId, uint64 ackId);

		/// Requests a teleport for the given character.
		/// @param instanceId Instance the character should end up in, or nil to let the world node decide.
		void SendTeleportRequest(uint64 characterId, uint32 mapId, const Vector3& position, const Radian& facing, const InstanceId& instanceId);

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

		/// The availability of the world-owned subsystems as last reported by this node.
		const SubsystemStatusArray& GetSubsystemStatus() const { return m_subsystemStatus; }

		/// Forwards a bug report to this node, with the identity the realm vouches for.
		void SendBugReport(uint64 characterGuid, uint64 accountId, const String& characterName, const String& realmName, const game::BugReportPayload& payload) const;

		/// Hands the stored pets of a character to this node (right after its join request).
		void SendPlayerPetData(uint64 characterGuid, const std::vector<PersistentPetData>& pets) const;

		/// Answers a CreatePet request of this node with the created pet (id 0 = not created).
		void SendPetCreated(uint64 characterGuid, const PersistentPetData& pet) const;

	private:
		const NodeId m_nodeId;
		const String m_worldName;
		const String m_publicAddress;
		const uint16 m_publicPort;

		/// nullptr when the node is lost. Database requests may come back later than that.
		LinkSession* m_link;

		WorldManager& m_manager;
		PlayerManager& m_playerManager;
		AsyncDatabase& m_database;
		const CharacterWriter& m_characterWriter;
		PetModule& m_petModule;
		JoinCallbackRegistry m_joinCallbacks;
		SubsystemStatusArray m_subsystemStatus = MakeUnavailableSubsystemArray();

	private:
		/// Sends the node a packet. Dropped if it is lost.
		template<class F>
		void SendPacket(F generator) const
		{
			if (m_link)
			{
				m_link->SendPacket(std::move(generator));
			}
		}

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
		PacketParseResult OnPlayerCharacterPrepared(auth::IncomingPacket& packet);

		PacketParseResult OnPlayerCharacterJoined(auth::IncomingPacket& packet);

		PacketParseResult OnPlayerCharacterLeft(auth::IncomingPacket& packet);
		
		PacketParseResult OnPlayerCharacterJoinFailed(auth::IncomingPacket& packet);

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

		/// Reads which character a save is about.
		/// @returns The session number to write it with, or nothing if this worker does not have the character.
		[[nodiscard]] std::optional<uint64> ReadSavedCharacter(auth::IncomingPacket& packet, uint64& character) const;

		/// What to do when a save is written.
		/// @param answer Called if the node is still there.
		[[nodiscard]] CharacterWriter::Done MakeSaveDone(uint64 character, uint64 session, std::function<void(World& world, SaveResult result)> answer = {});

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
