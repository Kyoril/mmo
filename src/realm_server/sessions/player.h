// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "world.h"
#include "delayed_write.h"
#include "shard_change.h"
#include "shard_move.h"
#include "world_entry.h"
#include "game_protocol/enter_node.h"

#include "player_manager.h"
#include "session_limits.h"

#include "base/non_copyable.h"
#include "base/localization.h"
#include "game_protocol/game_protocol.h"
#include "game_protocol/game_connection.h"
#include "base/big_number.h"

#include <memory>
#include <functional>
#include <map>
#include <cassert>
#include <algorithm>
#include <limits>
#include <optional>
#include <vector>
#include <set>

#include "map_change.h"
#include "services/placement/placement_messages.h"
#include "game/action_button.h"
#include "game/mail.h"
#include "realm_subsystem_table.h"
#include "game_server/character_data.h"
#include "game/character_view.h"
#include "game/group.h"

namespace mmo
{
	class RealmModules;
}

namespace mmo
{
	namespace proto
	{
		class Project;
	}

	class AsyncDatabase;
	struct SessionVerified;
	class WorldManager;
	class World;
	class FollowLinks;
	class GroupSessions;
	class HubWait;
	class RealmBagHandover;
	class MessageBus;
	enum class WhisperResult : uint8;

	/// This class represents a player connction on the login server.
	class Player final
		: public NonCopyable,
		  public game::IConnectionListener,
		  public std::enable_shared_from_this<Player>
	{
	public:
		typedef game::EncryptedConnection<game::Protocol> Client;
		typedef std::function<PacketParseResult(game::IncomingPacket &)> PacketHandler;

	public:
		explicit Player(
			TimerQueue &timerQueue,
			PlayerManager &manager,
			WorldManager &worldManager,
			AsyncDatabase &database,
			std::shared_ptr<Client> connection,
			std::string address,
			const proto::Project &project,
			RealmModules &modules,
			MessageBus &messageBus,
			const GroupSessions &groupSessions,
			const FollowLinks &followLinks,
			HubWait &hubWait,
			RealmBagHandover &realmBagHandover);

		/// Disconnects the player if still connected.
		///
		/// @param reason Sent to the client before the connection closes so it can tell the player
		///	       why. Omit for teardowns that need no explanation (shutdown), where the client
		///	       showing a plain connection error is the honest outcome.
		void Kick(std::optional<auth::SessionKickReason> reason = std::nullopt);

		/// Gets the player connection class used to send packets to the client.
		Client &GetConnection()
		{
			assert(m_connection);
			return *m_connection;
		}

		/// Gets the player manager which manages all connected players.
		PlayerManager &GetManager() const { return m_manager; }

		/// Gets the world manager which manages all connected world nodes.
		WorldManager &GetWorldManager() const { return m_worldManager; }

		/// Returns true if character data has been loaded for this player.
		[[nodiscard]] bool HasCharacterGuid() const { return m_characterData.has_value(); }

		/// Whether the connection is over. Nothing can be sent then.
		[[nodiscard]] bool IsDestroyed() const { return m_destroyed; }

		/// Gets the character data for the active character.
		[[nodiscard]] const CharacterData& GetCharacterData() const { return m_characterData.value(); }

		/// Gets the active character guid, or 0 if not set.
		[[nodiscard]] uint64 GetCharacterGuid() const { return m_characterData.has_value() ? m_characterData.value().characterId : 0; }

		/// Determines whether the player is authentificated.
		/// @returns true if the player is authentificated.
		bool IsAuthenticated() const { return !m_sessionKey.isZero(); }

		/// Gets the IP address of the client.
		const std::string& GetAddress() const { return m_address; }

		/// Gets when the client connected.
		GameTime GetConnectedAt() const { return m_connectedAt; }

		/// Gets how many bytes wait to be sent to the client.
		size_t GetPendingSendSize() const { return m_connection ? m_connection->GetPendingSendSize() : 0; }

		/// Gets the account name the player is logged in with.
		const std::string &GetAccountName() const { return m_accountName; }

		/// Gets the account id the player is logged in with.
		uint64 GetAccountId() const { return m_accountId; }

		/// Gets the language of the client.
		[[nodiscard]] LocaleIndex GetLocale() const { return m_locale; }

		/// Gets the number that identifies this login of a character among all logins at the worker, 0 without one. It is the
		/// number of the claim on the character.
		[[nodiscard]] uint64 GetSessionId() const { return m_sessionId; }

		/// Gets the number that identifies this connection among all the worker ever had.
		[[nodiscard]] uint64 GetConnectionId() const { return m_connectionId; }

		/// Set once by the player manager, when it takes the player.
		void SetConnectionId(const uint64 connectionId) { m_connectionId = connectionId; }

		/// Gets the number the gate gave to the login of this client, 0 before.
		[[nodiscard]] uint64 GetVerification() const { return m_verification; }

		/// Gets the GM level of the player.
		uint8 GetGMLevel() const { return m_gmLevel; }

		/// Checks if the player has a specific GM level or higher.
		bool HasGMLevel(uint8 level) const { return m_gmLevel >= level; }

		/// Gets the active account feature keys (entitlements) of this player's account.
		const std::vector<std::string>& GetAccountFeatures() const { return m_accountFeatures; }

		/// Checks whether this player's account has been granted a specific feature.
		bool HasAccountFeature(const std::string& key) const
		{
			return std::find(m_accountFeatures.begin(), m_accountFeatures.end(), key) != m_accountFeatures.end();
		}

		/// Gets the active character name.
		[[nodiscard]] const String &GetCharacterName() const { return m_characterData->name; }

		/// Gets the active character level.
		[[nodiscard]] uint32 GetCharacterLevel() const { return m_characterData->level; }

		/// Gets the active character race id.
		[[nodiscard]] uint32 GetCharacterRace() const { return m_characterData->raceId; }

		/// Gets the active character class id.
		[[nodiscard]] uint32 GetCharacterClass() const { return m_characterData->classId; }

		/// The world node wants to send the character to another map, or to another instance of its own. It is let go as soon as
		/// placement holds a place, and stays otherwise.
		/// @param question What the node has said. The rest is filled in.
		void ChangeMap(MapChange::Question question);

		/// Initializes a character transfer to a new map.
		bool InitializeTransfer(uint32 map, const Vector3 &location, float o, bool shouldLeaveNode = false, bool landsSafely = false);

		/// Commits an initialized transfer (if any).
		void CommitTransfer();

		/// Gets the world instance id the character is currently in.
		const InstanceId &GetWorldInstanceId() const { return m_instanceId; }

		/// Gets the world node this player is currently on.
		std::shared_ptr<World> GetWorld() const { return m_world.lock(); }

		/// Gets the world node that has the character or was asked to take it. Changes of the character go there:
		/// a node that waits for the client keeps them until the character enters. Null in the middle of a map change.
		[[nodiscard]] std::shared_ptr<World> GetOwningWorld() const
		{
			const std::shared_ptr<World> world = m_world.lock();
			return world ? world : m_joiningWorld.lock();
		}

		/// Notifies the player that their guild membership has changed.
		void GuildChange(uint64 guildId);

		/// Sends the complete mail list to the client.
		void SendMailList(std::vector<MailInfo> mails);

		/// Tells the client the name of a character. It replaces the one it knows.
		void SendName(uint64 guid, const String& name);

		/// Sends the current unread mail count to the client (new-mail notification).
		void SendMailNotify();

		/// Writes the action bar if it was changed a while ago. To be called about once a second.
		void Update(GameTime now);

		/// Notifies the client about a character update from a world node.
		void NotifyCharacterUpdate(uint32 mapId, InstanceId instanceId, const GamePlayerS &character, uint32 timePlayed);

		/// Sends the result of an instance reset request (or a notification about someone
		/// else's) to the client, which turns it into a localized chat message.
		/// @param result One of game::instance_reset_result.
		/// @param mapName Name of the map the result refers to, empty if it refers to none.
		void SendInstanceResetResult(uint8 result, const String& mapName);

	public:
		/// Send an auth challenge packet to the client in order to ask it for authentication data.
		void SendAuthChallenge();

		/// Initializes the session by providing a session key. The connection to the client will
		/// be encrypted from here on.
		void InitializeSession(const BigNumber &sessionKey);

		/// Asks the login server whether the client is who it says.
		void VerifyClient();

		/// Asks for the character and the realm bags, and goes on with loading them.
		void ClaimCharacter(uint64 guid);

		/// The gate has answered, or did not in time.
		void OnSessionVerified(const std::optional<SessionVerified>& answer);

		/// Sends a proxy packet to the connected world node.
		void SendProxyPacket(uint16 packetId, const std::vector<char> &buffer);

		/// Sends the Message of the Day to the player
		void SendMessageOfTheDay(const std::string &motd);

		/// Sends a pending shutdown's remaining seconds (or ShutdownCountdownCancelled) to the client.
		void SendShutdownCountdown(uint32 seconds);

		/// Tells the client about the closing of its shard.
		/// @param type Value of game::world_closing_notice.
		/// @param name Name of the group member who switches, empty for every other type.
		void SendWorldClosing(uint8 type, uint32 seconds, const String& name);

		/// Sends subsystem availability entries to the client.
		void SendSubsystemStatus(const SubsystemStatusList& entries);

		/// Sends the availability of every subsystem for the player's current world node.
		void SendFullSubsystemStatus();

		/// Whether a subsystem is available to this player: realm-owned ones by the realm's switch,
		/// world-owned ones by the status of the world node the player is on (none: unavailable).
		[[nodiscard]] bool IsSubsystemAvailable(game::Subsystem subsystem) const;

		/// Sends a plain system chat message to the client.
		/// @param message The message text.
		void SendSystemMessage(const String &message);

		/// Sends a whisper, or a system message about one, to the client.
		/// @param sender The character that whispers, 0 for a system message.
		void SendWhisperPacket(uint64 sender, ChatType type, const String& text);


		/// Informs a game master about the persistent GM flags that are active for the character.
		void SendGmFlagStatus();

		/// Teleports the character, into a given instance if it is not nil. Dropped if it is on no world node.
		void TeleportIntoInstance(uint32 mapId, const Vector3& position, const Radian& facing, const InstanceId& instanceId);

		typedef std::function<void(bool succeeded, uint32 mapId, Vector3 position, Radian facing)> CharacterLocationAsyncCallback;

		/// Asks the world node where the character is.
		void FetchCharacterLocationAsync(CharacterLocationAsyncCallback &&callback);

		/// Notifies the player that the world node was left.
		void OnWorldLeft(const std::shared_ptr<World> &world, auth::WorldLeftReason reason);

		/// The world node says that the character may go to another shard now, without a loading screen.
		void OnShardMoveReady(const World& world, const InstanceId& target);

		/// The world node says that the character may not go at the moment. Only game masters who
		/// want to go at once get this answer.
		void OnShardMoveRefused();

		/// The node of the new shard reports whether the client can wait there.
		void OnReservationStatus(uint64 ticketId, auth::ReservationStatus status);

		/// The world node keeps the character.
		void OnHandOverGivenUp(uint64 ticketId);

		/// What the character takes along to its new shard, right before OnWorldLeft.
		/// @param ordersSeen How much of what the node was told about the character reached it in time.
		void SetTransit(const CharacterTransit& transit, uint32 ordersSeen);

		/// Placement wants the character to go to another shard, instead of any other one.
		void OnMoveOrdered(const MoveCharacter& move);

		/// Placement wants the character to stay after all.
		/// @param move Number of the order. An older one means nothing any more.
		void OnMoveCancelled(uint64 move);

		/// The character moved up in the login queue, or has a place.
		void OnQueueMoved(const QueueMoved& moved);

		/// Sends a game master to another shard, without a loading screen if possible.
		void GotoShard(const ShardFound& shard);

		/// Gets the number placement knows the stay of the character under, 0 if it is nowhere.
		[[nodiscard]] uint64 GetPlacementSession() const { return m_placement.session; }

		/// Describes for a new hub where the character is or is on its way to, or that it waits in the login queue.
		/// @returns Nothing without a character, or in between two maps: it asks for a new place then.
		[[nodiscard]] std::optional<PlaceReturned> GetPlace() const;

		/// Whether the client shows that its shard closes.
		[[nodiscard]] bool IsWorldClosingShown() const { return m_isClosingShown; }

		/// Whether the character entered the world and did not leave it since, also while it changes maps.
		[[nodiscard]] bool IsInGame() const { return m_isInGame; }

		/// Responds to a character location request.
		void CharacterLocationResponseNotification(bool succeeded, uint64 ackId, uint32 mapId, const Vector3 &position, const Radian &facing);

		/// Handles an incoming group update from a world node.
		PacketParseResult OnGroupUpdate(auth::IncomingPacket &packet);

		/// Sends quest data updates to the client.
		void NotifyQuestData(uint32 questId, const QuestStatusData &questData);

	private:
		/// Enables or disables handling of EnterWorld packets from the client.
		void EnableEnterWorldPacket(bool enable);

		void EnableProxyPackets(bool enable);


		void OnWorldJoined(const std::shared_ptr<World> &world, const InstanceId instanceId);

		void OnWorldChanged(const std::shared_ptr<World> &world, const InstanceId instanceId);

		void OnWorldJoinFailed(const game::player_login_response::Type response);

		void OnWorldTransferAborted(const game::TransferAbortReason reason);

		/// Loads the character the client wants to play, once no world node simulates it any more.
		void LoadCharacter(uint64 characterGuid);

		void OnCharacterData(std::optional<CharacterData> characterData);

		/// Sets or resets the character of this session. The only place that may do so: others find the session by it.
		void SetCharacterData(std::optional<CharacterData> characterData);

		/// Gives up a character that was loaded but does not enter the world (now).
		void AbandonCharacter();

		/// This session no longer uses its character. Others get it as soon as no world node has it either.
		void ReleaseCharacter();

		/// Finds a place on the map in the character data and joins the world node that has it.
		/// @param login Whether the character enters the game, as opposed to changing maps.
		/// @param overrideInstance The instance to join whatever the rules say, for game masters.
		/// @param dungeonEntrance Where the character comes from, if it enters a dungeon from outside.
		void EnterMap(bool login, const std::optional<InstanceId>& overrideInstance, const std::optional<MapPlace>& dungeonEntrance = std::nullopt);

		/// Placement answered.
		/// @param placed Empty if it did not.
		void OnPlaced(const std::optional<CharacterPlaced>& placed, bool login);

		/// Sends the character to the world node it got a place on.
		void JoinWorldNode(const CharacterPlaced& placement, bool login);

		/// Handles the answers of a world node that was asked to take the character.
		JoinWorldCallback MakeJoinCallback(const std::shared_ptr<World>& world, const std::optional<World::Ticket>& ticket, bool login);

		/// Whether a character on this node can go to another one without a loading screen.
		[[nodiscard]] bool CanChangeShardSeamlessly(const World* target) const;

		/// Takes the next step of a change of the shard without a loading screen.
		void RunShardChange(ShardChange::Action action);

		/// Tells placement that the character does not go to the shard it was to go to. Does nothing if it is to go
		/// somewhere else by now.
		/// @param move Number of the order.
		/// @param isGivenUp Whether it could have gone, but not in time. Otherwise something went wrong.
		void EndMove(uint64 move, bool isGivenUp);

		/// The current move does not work without a loading screen, so the game master gets one.
		void FinishMoveWithLoadingScreen();

		/// The change is over for the node of the new shard and for the client.
		void DropShardReservation();

		/// The character leaves its node for another reason, so it does not change the shard.
		void AbortShardChange();

		/// Gives a character its node released to the node of its new shard.
		void AdoptCharacter();

		/// Neither the old nor the new node has the character. The client gets the loading screen
		/// and enters its map again.
		void ReenterMap();

		/// Sends a game master to a shard of the same map, with a loading screen.
		void GotoShardWithLoadingScreen(const InstanceId& shardId);

		/// Shows the loading screen at the client.
		void SendTransferPending(uint32 mapId);

		/// Gets the instance of the player a game master follows, if it is one of this map.
		[[nodiscard]] std::optional<InstanceId> GetFollowedInstance(MapId map) const;

		/// The world node did not take the character. Tries another place once, then gives up.
		void OnJoinRefused(bool login);

		/// The world is full: forgets the character until there is a place and tells the client to wait.
		void WaitInLoginQueue(uint32 position);

		void SendLoginQueueStatus(uint32 position);

		/// Gives up the position in the login queue or the place held for the waiting character.
		void LeaveLoginQueue();

		/// The character no longer waits in the login queue.
		void StopWaiting();

		/// The character is out of the world, or does not come. Its place is free.
		/// @param isConnectionLost Whether it was in the world and did not leave by itself.
		void LeavePlacement(bool isConnectionLost);

		template<class T>
		void SendToPlacement(T message) const;

		/// Tells the client once why it was not placed with its group, if that is so.
		void SendWorldNotice();

		/// Sends the player a notice right away.
		void SendNotice(game::world_notice::Type notice);

		/// There is no way into the world: sends the client back to its character list.
		void OnEnterMapFailed(bool login);

		/// Whether every group or character has its own instance of the map.
		[[nodiscard]] bool IsDungeonMap(MapId mapId) const;

		void OnWorldDestroyed(World &world);

		/// Takes the character out of the game on the realm side and sends the client back to its
		/// character list. For a character that is on no world node any more and cannot get onto one.
		/// @param reason Tells the client why.
		void ReturnToCharacterSelection(game::player_login_response::Type reason);

		void NotifyWorldNodeChanged(World *worldNode);

		void OnQueryCreature(uint64 entry);

		void OnQueryQuest(uint64 entry);

		void OnQueryItem(uint64 entry);

		void OnQueryObject(uint64 entry);

		void OnActionButtons(const ActionButtons &actionButtons);

		/// Persists the live action bar (if it has unsaved changes) under the class it currently
		/// belongs to. Used before swapping classes and when leaving the world.
		void SaveActionButtonsIfPending();

		/// Writes the action bar of a class of the character in use.
		void WriteActionButtons(uint32 classId, const ActionButtons& buttons);

		/// Reacts to the active class changing: saves the previous class's action bar and loads the
		/// new class's bar (sending it to the client). No-op if the class is unchanged.
		void SwitchActionBarClass(uint32 newClassId);

		/// Builds the default action bar for a class from its ability spells (non-passive, non-hidden,
		/// learnable at or below the character's current level), mirroring character creation.
		[[nodiscard]] ActionButtons BuildDefaultActionButtons(uint32 classId) const;

		/// Persists a default action bar for a freshly-acquired class so switching to it later loads a
		/// populated bar instead of an empty one.
		void SeedDefaultActionButtons(uint32 classId);

		/// Asks the current world node to teleport the character.
		/// @param instanceId Instance the character should end up in, or nil to let the world node decide.
		void SendTeleportRequest(uint32 mapId, const Vector3 &position, const Radian &facing, const InstanceId &instanceId = {}) const;

	public:
		struct PacketHandlerRegistrationHandle final
		{
		private:
			std::weak_ptr<Player> m_player;
			uint16 m_opCode;

		public:
			// Copy operations are deleted to prevent copying
			PacketHandlerRegistrationHandle(const PacketHandlerRegistrationHandle &) = delete;
			PacketHandlerRegistrationHandle &operator=(const PacketHandlerRegistrationHandle &) = delete;

			PacketHandlerRegistrationHandle(Player &player, const uint16 opCode)
				: m_player(player.shared_from_this()), m_opCode(opCode)
			{
			}

			PacketHandlerRegistrationHandle(PacketHandlerRegistrationHandle &&other)
				: m_player(std::move(other.m_player)), m_opCode(other.m_opCode)
			{
				other.m_opCode = std::numeric_limits<uint16>::max();
			}

			~PacketHandlerRegistrationHandle()
			{
				const std::shared_ptr<Player> strongPlayer = m_player.lock();
				if (m_opCode != std::numeric_limits<uint16>::max() && strongPlayer)
				{
					strongPlayer->ClearPacketHandler(m_opCode);
				}
			}
		};

		struct PacketHandlerHandleContainer final
		{
		private:
			std::vector<PacketHandlerRegistrationHandle> m_handles;

		public:
			void Add(PacketHandlerRegistrationHandle &&handle)
			{
				m_handles.push_back(std::move(handle));
			}

			void Clear()
			{
				m_handles.clear();
			}

			[[nodiscard]] bool IsEmpty() const
			{
				return m_handles.empty();
			}

		public:
			PacketHandlerHandleContainer &operator+=(PacketHandlerRegistrationHandle &&handle)
			{
				m_handles.push_back(std::move(handle));
				return *this;
			}
		};

		/// Registers a packet handler.
		void RegisterPacketHandler(uint16 opCode, PacketHandler &&handler);

		/// Syntactic sugar implementation of RegisterPacketHandler to avoid having to use std::bind.
		template <class Instance, class Class, class... Args1>
		void RegisterPacketHandler(uint16 opCode, Instance &object, PacketParseResult (Class::*method)(Args1...))
		{
			RegisterPacketHandler(opCode, [&object, method](Args1... args)
								  { return (object.*method)(Args1(args)...); });
		}

		/// Syntactic sugar implementation of RegisterPacketHandler to avoid having to use std::bind.
		template <class Instance, class Class, class... Args1>
		[[nodiscard]] PacketHandlerRegistrationHandle RegisterAutoPacketHandler(uint16 opCode, Instance &object, PacketParseResult (Class::*method)(Args1...))
		{
			RegisterPacketHandler(opCode, [&object, method](Args1... args)
								  { return (object.*method)(Args1(args)...); });

			return {*this, opCode};
		}

		/// Registers a packet handler and returns a handle that clears it again when destroyed.
		[[nodiscard]] PacketHandlerRegistrationHandle RegisterAutoPacketHandler(uint16 opCode, PacketHandler &&handler)
		{
			RegisterPacketHandler(opCode, std::move(handler));
			return {*this, opCode};
		}

		/// Registers a handler of something the player asks of a service. While the services are away the player
		/// is told so instead.
		[[nodiscard]] PacketHandlerRegistrationHandle RegisterServiceHandler(const uint16 opCode, PacketHandler handler)
		{
			return RegisterAutoPacketHandler(opCode, [this, handler = std::move(handler)](game::IncomingPacket& packet)
			{
				return RefuseWithoutServices() ? PacketParseResult::Pass : handler(packet);
			});
		}

		/// Tells the player that something is not possible now, if the services are away.
		/// @returns false if the services can be reached.
		bool RefuseWithoutServices();

		/// Clears a packet handler so that the opcode is no longer handled.
		void ClearPacketHandler(uint16 opCode);

		/// Sends an encrypted packet to the game client
		/// @param generator Packet writer function pointer.
		template <class F>
		void SendPacket(F generator)
		{
			WritePacket(generator);
			m_connection->flush();
		}

		/// Sends several packets to the game client at once, which costs little more than one.
		/// @param writeAll Called with a function that takes a packet writer like the one of SendPacket, and is
		///        to be called once per packet.
		template <class F>
		void SendPackets(F writeAll)
		{
			writeAll([this](const auto& generator) { WritePacket(generator); });
			m_connection->flush();
		}

	private:
		/// Appends an encrypted packet to the send buffer, without sending it.
		template <class F>
		void WritePacket(F& generator)
		{
			// Write native packet
			Buffer &sendBuffer = m_connection->getSendBuffer();
			io::StringSink sink(sendBuffer);

			// Get the end of the buffer (needed for encryption)
			size_t bufferPos = sink.Position();

			typename game::Protocol::OutgoingPacket packet(sink);
			generator(packet);

			// Crypt packet header
			game::Connection *cryptCon = m_connection.get();
			cryptCon->GetCrypt().EncryptSend(reinterpret_cast<uint8 *>(&sendBuffer[bufferPos]), game::Crypt::CryptedSendLength);
		}

	private:
		TimerQueue &m_timerQueue;
		PlayerManager &m_manager;
		WorldManager &m_worldManager;
		AsyncDatabase &m_database;
		const proto::Project &m_project;
		std::shared_ptr<Client> m_connection;
		std::string m_address;	   // IP address in string format
		GameTime m_connectedAt = GetAsyncTimeMs();
		ClientRequestLimiter m_requestLimiter{ m_connectedAt };
		std::string m_accountName; // Account name in uppercase letters
		uint32 m_build;			   // Build version: 0.0.0.XXXXX
		LocaleIndex m_locale = LocaleIndex::enUS; // Client locale, used to serve localized game data
		std::map<uint16, PacketHandler> m_packetHandlers;
		std::mutex m_packetHandlerMutex;
		uint32 m_seed; // Random generated seed used for packet header encryption
		uint32 m_clientSeed;
		uint64 m_accountId;
		uint64 m_connectionId = 0;

		/// See GetVerification.
		uint64 m_verification = 0;
		uint64 m_sessionId = 0;

		/// The character m_sessionId stands for, also before it is loaded.
		uint64 m_claimedCharacter = 0;
		/// Whether the database is looking up a character name for this client. Only one lookup runs at a time.
		bool m_nameCheckRunning{false};
		/// The latest name the client asked for while a lookup was running.
		std::optional<std::string> m_nextNameCheck;
		SHA1Hash m_clientHash;
		/// Session key of the game client, retrieved by login server on successful login request.
		BigNumber m_sessionKey;
		uint8 m_gmLevel = 0; // GM level of the player account (0: normal player, 1+: GM levels)
		/// Whether this session has already been torn down. See Destroy().
		bool m_destroyed = false;

		/// The character the modules are loading for a login, 0 if there is none.
		uint64 m_loadingCharacter = 0;
		std::vector<std::string> m_accountFeatures; // Active account feature keys (entitlements) granted to the account
		ActionButtons m_actionButtons;

		/// How long changes of the action bar wait for more of them.
		static constexpr GameTime ActionButtonsDelay = 5 * constants::OneSecond;
		DelayedWrite m_actionButtonsWrite{ ActionButtonsDelay };

		/// The class id that the currently-loaded `m_actionButtons` belong to. Action bars are stored
		/// per known class (multi-class system); this tracks which class's bar is live so it is saved
		/// back under the right class and swapped when the active class changes.
		uint32 m_actionButtonClassId = 0;
		InstanceId m_instanceId{};
		uint32 m_transferMap = 0;

		/// Whether the first landing after the next map transfer costs no health.
		bool m_landsSafely = false;

		/// Whether the client shows that its shard closes.
		bool m_isClosingShown = false;

		/// The change of the map the character has asked for, and the instance it must join there (GM port to a player).
		MapChange m_mapChange;

		/// True while the character is in an instance it joined through an override: no dungeon
		/// binding is stored for it, so a visiting GM never rebinds their own group or themselves.
		bool m_joinedByInstanceOverride = false;

		/// What to tell the client about the current placement once it is in the world.
		std::optional<game::world_notice::Type> m_worldNotice;

		/// Between two notices that the services are away.
		NoticeInterval m_awayNotice{ constants::OneSecond * 2 };

		Vector3 m_transferPosition{};
		float m_transferFacing = 0.0f;

		PacketHandlerHandleContainer m_proxyHandlers;

		/// Packet handlers registered by the realm modules while the character is in the world.
		PacketHandlerHandleContainer m_moduleHandlers;

		std::mutex m_charViewMutex;
		std::map<uint64, CharacterView> m_characterViews;

		/// Character guids in the roster order last sent with CharEnum or last saved by
		/// OnSetCharacterOrder, so an unchanged order is not written again. Guarded by m_charViewMutex.
		std::vector<uint64> m_characterOrder;

		std::weak_ptr<World> m_world;

		/// The world node a join request is on its way to, until it is answered.
		std::weak_ptr<World> m_joiningWorld;

		/// Where the character is on its way into or out of the world.
		WorldEntry m_entry;

		/// The change of the shard the character is in, without a loading screen.
		ShardChange m_shardChange;

		/// Ends the change if the node of the new shard is lost.
		scoped_connection m_shardChangeNodeLost;

		/// What the character takes along, once its old node gave it away.
		std::optional<CharacterTransit> m_transit;

		/// How many of the orders in the CharacterOrderJournal the old node carried out.
		uint32 m_ordersSeen = 0;

		/// Packets of a client that is loading the world already, although the character has not arrived
		/// yet. They are handled when it has.
		std::vector<std::vector<char>> m_heldPackets;
		size_t m_heldPacketBytes = 0;

		std::optional<CharacterData> m_characterData;
		scoped_connection m_worldDestroyed;

		/// How placement knows a character of this session.
		struct PlacementSession
		{
			uint64 character = 0;

			/// A new number for every map the character enters, 0 if there is none.
			uint64 session = 0;
		};

		/// The character that has a place, or asked for one.
		PlacementSession m_placement;

		/// The character that waits in the login queue.
		PlacementSession m_queued;

		/// The shard the character is to go to.
		ShardMove m_move;

		PacketHandlerHandleContainer m_newWorldAckHandler;

		IdGenerator<uint64> m_callbackIdGenerator;
		std::map<uint64, CharacterLocationAsyncCallback> m_characterLocationCallbacks;

		RealmModules &m_modules;


		MessageBus &m_messageBus;

		/// Where a login waits while the services are away.
		HubWait &m_hubWait;

		/// Gives a character together with the realm bags of the account.
		RealmBagHandover &m_realmBagHandover;

		/// The groups of the characters this worker plays.
		const GroupSessions &m_groupSessions;
		const FollowLinks &m_followLinks;

		/// Whether the character entered the world and did not leave it since. Stays set while it
		/// changes maps.
		bool m_isInGame = false;

		/// Whether a world node refused the current join already.
		bool m_wasJoinRefused = false;

	private:
		/// Closes the connection if still connected.
		void Destroy();

		/// The world node has the character and waits for the client to connect.
		void OnWorldPrepared(const std::shared_ptr<World>& world, const World::Ticket& ticket, bool login);

		/// Tells the client how it reaches the world node its character is on.
		void SendEnterNode(const game::EnterNodeData& data);

		/// Tells the client which map its character logs in to.
		void SendLoginVerifyWorld();

		/// The character is out of the world on the player's wish: back to character selection.
		void FinishLogout();

		/// Keeps a packet that came too early, see m_heldPackets.
		/// @returns false if it has to be dropped.
		bool HoldPacket(const game::IncomingPacket& packet);

		/// Handles the packets that came too early.
		void ReplayHeldPackets();

		PacketParseResult OnNodeConnectionLost(game::IncomingPacket& packet);
		/// Requests the current character list from the database and notifies the client.
		void DoCharEnum();

		/// Sets the group id in the character data sent to a world node to the group the character is
		/// actually a member of right now.
		void SyncCharacterGroupId();

	private:
		/// @copydoc mmo::auth::IConnectionListener::connectionLost()
		void connectionLost() override;

		/// @copydoc mmo::auth::IConnectionListener::connectionMalformedPacket()
		void connectionMalformedPacket() override;

		/// @copydoc mmo::auth::IConnectionListener::connectionPacketReceived()
		PacketParseResult connectionPacketReceived(game::IncomingPacket &packet) override;

	private:
		PacketParseResult OnAuthSession(game::IncomingPacket &packet);
		PacketParseResult OnCharEnum(game::IncomingPacket &packet);
		PacketParseResult OnEnterWorld(game::IncomingPacket &packet);
		PacketParseResult OnCreateChar(game::IncomingPacket &packet);
		PacketParseResult OnCheckCharacterName(game::IncomingPacket &packet);
		/// Looks up in the database whether the name is free and tells the client.
		void CheckCharacterName(const std::string& name);
		void SendCharacterNameChecked(const std::string& name, game::character_name_result::Type result);
		PacketParseResult OnDeleteChar(game::IncomingPacket &packet);
		PacketParseResult OnSetCharacterOrder(game::IncomingPacket &packet);
		PacketParseResult OnProxyPacket(game::IncomingPacket &packet);
		PacketParseResult OnChatMessage(game::IncomingPacket &packet);
		/// Tells the client that a whisper reached nobody.
		void OnWhisperFailed(WhisperResult result, const String& targetName);

		PacketParseResult OnNameQuery(game::IncomingPacket &packet);
		PacketParseResult OnDbQuery(game::IncomingPacket &packet);
		PacketParseResult OnSetActionBarButton(game::IncomingPacket &packet);
		PacketParseResult OnMoveWorldPortAck(game::IncomingPacket &packet);

		PacketParseResult OnLogoutRequest(game::IncomingPacket &packet);

		// Mail packet handlers
		PacketParseResult OnMailListRequest(game::IncomingPacket &packet);
		PacketParseResult OnMailDelete(game::IncomingPacket &packet);
		PacketParseResult OnMailMarkRead(game::IncomingPacket &packet);

		PacketParseResult OnLeaveLoginQueue(game::IncomingPacket &packet);

#ifdef MMO_WITH_DEV_COMMANDS
		PacketParseResult OnCheatGmFlag(game::IncomingPacket &packet);

		/// Sends the character's current godmode and invisibility flags to the world node it just
		/// joined. A toggle made while the join was in flight was persisted but could not be
		/// forwarded (no world yet); the world side applies the values idempotently.
		void ForwardGmFlagsToWorld();
#endif
	};

}
