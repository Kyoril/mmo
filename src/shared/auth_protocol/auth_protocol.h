// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "auth_incoming_packet.h"
#include "auth_outgoing_packet.h"

namespace mmo
{
	namespace auth
	{
		struct Protocol
		{
			typedef auth::IncomingPacket IncomingPacket;
			typedef auth::OutgoingPacket OutgoingPacket;
		};

		/// Version of the auth protocol this binary speaks. Peers that disagree are rejected at
		/// the handshake on all three links that use it: client<->login, login<->realm and
		/// realm<->world.
		///
		/// BUMP THIS whenever the wire format changes -- a new or renumbered opcode, a changed
		/// packet payload, anything a peer built against the old format would misread. Without a
		/// bump the mismatch is not caught, and an incompatible peer authenticates successfully
		/// and then misparses everything after it.
		///
		/// tools/protocol_version_check.py enforces the bump for changes it can see (opcodes,
		/// framing, cipher) and runs as the first step of the local gate. It cannot see a changed
		/// payload inside a handler, so that case is still yours to remember.
		///
		/// After bumping: python tools/protocol_version_check.py --update
		/// See docs/protocol_versions.md for what each version changed.
		constexpr uint32 ProtocolVersion = 0x0000001c;

		/// Largest payload, in bytes, that a single incoming auth packet may announce.
		///
		/// The size field is read straight off the wire before any of it is trusted, so without
		/// a ceiling a peer can announce an arbitrary length and the receiving connection will
		/// buffer indefinitely waiting for a body that never arrives. The value is deliberately
		/// far above any packet this protocol actually carries: it is a garbage filter, not a
		/// tuning knob. Per-connection tightening is done with
		/// AbstractConnection::SetMaxReceiveBufferSize.
		constexpr uint32 MaxIncomingPacketSize = 16 * 1024 * 1024;

		////////////////////////////////////////////////////////////////////////////////
		// BEGIN: Client <-> Login section

		/// Enumerates all OP codes sent by the client to a login server.
		namespace client_login_packet
		{
			enum Type
			{
				/// Sent by the client right after the connection was established.
				LogonChallenge		= 0x00,
				/// Sent by the client after auth_result::Success was received from the server.
				LogonProof			= 0x01,
				/// <Not sent at the moment>
				ReconnectChallenge	= 0x02,
				/// <Not sent at the moment>
				ReconnectProof		= 0x03,
				/// Sent by the client after receive of successful LogonProof from the server to retrieve
				/// the current realm list.
				RealmList			= 0x04,
			};
		}

		/// Enumerates possible OP codes which the login server can send to the client.
		namespace login_client_packet
		{
			enum Type
			{
				/// Sent as answer on a clients LogonChallenge packet.
				LogonChallenge		= 0x00,
				/// Sent as answer on a clients LogonProof packet.
				LogonProof			= 0x01,
				/// TODO: Packet not yet implemented
				ReconnectChallenge	= 0x02,
				/// TODO: Packet not yet implemented
				ReconnectProof		= 0x03,
				/// Packet contains realm list data.
				RealmList			= 0x04,
				/// Pushed by the login server right after a successful LogonProof. Contains the list of
				/// active account feature keys (entitlements) granted to the account.
				AccountFeatures		= 0x05,
				/// Pushed to a session that is about to be dropped, so the client can tell the player
				/// why instead of showing a generic connection error. Sent immediately before the
				/// socket is closed. Payload: uint8 reason (see session_kick_reason).
				AccountKicked		= 0x06,
			};
		}

		////////////////////////////////////////////////////////////////////////////////
		// BEGIN: Login <-> Realm section

		/// Enumerates possible op codes which a login server can send to a realm server.
		namespace login_realm_packet
		{
			enum Type
			{
				/// Sent as response to a realms LogonChallenge packet for authentication.
				LogonChallenge = 0x00,
				/// Sent as response to a realms LogonProof packet for authentication.
				LogonProof = 0x01,

				/// Sent as response to a realms ClientAuthSession packet and contains authentication results (succeeded or failed,
				/// as well as additional client session details that might be required). On success the packet also carries
				/// the list of active account feature keys (entitlements) so the realm/world can query them.
				ClientAuthSessionResponse = 0x02,

				/// Tells the realm to drop every session belonging to an account, and why. The realm
				/// forwards the reason to the affected clients before closing their connections.
				/// Payload: uint64 accountId, uint8 reason (see session_kick_reason).
				KickAccount = 0x03,

				Pong = 0x04,

				/// Accounts were deleted, the realm should ask for them (see AccountDeletionsRequest). No payload.
				AccountDeletionsAvailable = 0x05,

				/// Answers AccountDeletionsRequest. Payload: AccountDeletionBatch.
				AccountDeletions = 0x06
			};
		}

		/// Enumerates possible op codes which a realm server can send to a login server.
		namespace realm_login_packet
		{
			enum Type
			{
				/// Sent right after successful connect to initiate authentication (handshake).
				LogonChallenge = 0x00,
				/// Sent after the login servers LogonChallenge response to finish authentication.
				LogonProof = 0x01,

				/// Sent to the login server to verify a clients AuthSession request.
				ClientAuthSession = 0x02,

				Ping = 0x03,

				/// Asks for the deleted accounts after the last one the realm has finished. Payload: AccountDeletionPosition.
				AccountDeletionsRequest = 0x04,

				/// Tells where players connect to a realm of several processes. Payload: RealmWorkerList.
				Workers = 0x05,
			};
		}

		////////////////////////////////////////////////////////////////////////////////
		// BEGIN: Links between the processes of a realm

		/// Enumerates the op codes between hub and worker, and between workers. Both sides use the same ones.
		namespace realm_link_packet
		{
			enum Type
			{
				/// Who logs in: its kind, protocol versions and name. Hub: result, and the challenge of the login.
				LogonChallenge = 0x00,
				/// Who logs in: its proof. Hub: result, and its own proof.
				LogonProof = 0x01,
				/// After the login, both sides: who they are and what they have received before.
				Resume = 0x02,
				/// Something to deliver. Its number comes first, but not between workers.
				Message = 0x03,
				/// The number of the last message that arrived, also as a sign of life. Empty between workers.
				Confirm = 0x04,
				/// Between those who know each other through the hub, both sides: kind, number, number of the link and nonce.
				PeerHello = 0x06,
				/// Between the same: proof of the secret from the hub, and to a world node what has arrived before.
				PeerProof = 0x07,
				/// Both sides: ends the link on purpose. Everything before it has been sent.
				Goodbye = 0x08,
			};
		}

		// END: Links between the processes of a realm
		////////////////////////////////////////////////////////////////////////////////

		////////////////////////////////////////////////////////////////////////////////
		// BEGIN: Realm <-> World section

		/// Enumerates possible op codes which a realm server can send to a world server. They are the content of
		/// realm_link_packet::Message, over the link to the hub or to a worker.
		namespace realm_world_packet
		{
			enum Type
			{
				/// Sent when a player character wants to join a world instance. Payload: CharacterData, uint32 stay (which rises with
				/// every node a character is sent to while a worker has it), and what World::SendJoin writes.
				PlayerCharacterJoin = 0x02,
				/// Sent when a player character should leave his world instance on this world node.
				PlayerCharacterLeave = 0x03,
				
				/// A packet which will be forwarded to the game client.
				ProxyPacket = 0x04,

				LocalChatMessage = 0x05,

				FetchCharacterLocation,

				TeleportRequest,

				PlayerGroupChanged,

				PlayerGuildChanged,

				/// Sent by the realm server to notify a world node of a group loot method change.
				PlayerGroupLootMethodChanged,

				/// The realm is done with a save (CharacterData, QuestData, SaveInventoryItems, DeleteInventoryItems, PetData).
				/// Payload: uint64 characterGuid, uint64 save, uint8 result: 0 it
				/// is written, 1 somebody else has the character by now, 2 the database could not write it.
				SaveDone,

				/// Sent as response to a MailDraft. Like SaveDone, it also says that the node need not keep the mail any longer.
				/// Payload: uint64 characterGuid, uint64 save, uint8 result (mail_result).
				MailDraftResult,

				/// Sent as response to a MailTakeMoney request. Payload: uint64 characterGuid, uint64 mailId, uint8 result, uint32 money.
				MailTakeMoneyResult,

				/// Sent as response to a MailTakeItem request. Payload: uint64 characterGuid, uint64 mailId, uint8 result, MailAttachment.
				MailTakeItemResult,

				/// Sets the realm-wide game time of day on the world node. Sent right after the world
				/// node authenticated and whenever the time of day is changed on the realm.
				/// Payload: uint64 timeOfDay (milliseconds since midnight), uint32 transitionMs (how long
				/// clients blend towards the new time, 0 = instantly).
				TimeOfDay,

				/// A bug report filed by a player, with the identity the realm vouches for.
				/// Payload: uint64 characterGuid, uint64 accountId, uint8-prefixed characterName,
				/// uint8-prefixed realmName, followed by the client's BugReport payload unchanged.
				BugReport,

				/// Enables or disables a world-owned subsystem on the world node (GM command or REST).
				/// Payload: uint8 subsystem (game::subsystem), uint8 enabled.
				SetSubsystemEnabled,

				/// Tells the world node to save and remove its remaining players and shut down for
				/// good: it exits instead of reconnecting. Sent when a scheduled realm shutdown is
				/// due, after the realm has logged its players out. No payload.
				Shutdown,

				/// Tells the world node to destroy a dungeon instance so the next group entering
				/// its map gets a fresh one. The node refuses while the instance still holds
				/// players. If forced, it logs them out first, except for those whose items are on
				/// their way. Payload: InstanceId, uint8 isForced.
				ResetInstance,

				/// The stored (persistent) pets of a character, sent right after PlayerCharacterJoin
				/// so the node has them before anything of the character is saved. Payload: uint64
				/// characterGuid, then the pets as WritePersistentPets writes them (uint8 count,
				/// count x PersistentPetData).
				PlayerPetData,

				/// Answer to a CreatePet request: the request echoed back unchanged except for the
				/// database id the realm assigned (0 if the pet could not be created). Payload: uint64
				/// characterGuid, PersistentPetData.
				PetCreated,

				/// Orders a new instance (shard) of a persistent map, with the id the realm chose for it.
				/// Answered with InstanceCreated or ShardCreateFailed. ResetInstance closes it again.
				/// Payload: InstanceId, uint32 mapId.
				CreateShard,

				/// Asks the node to send a character to another shard of its map as soon as it is not
				/// busy. Replaces an earlier request. Payload: uint64 characterGuid, InstanceId target,
				/// uint8 mode (shard_move_mode).
				MoveToShard,

				/// Takes MoveToShard back, and HandOverCharacter with it. Payload: uint64 characterGuid.
				CancelMoveToShard,

				/// Changes the persistent game master state of a character.
				/// Payload: uint64 characterGuid, uint8 flags (gm_flags).
				SetGmFlags,

				/// Lets a client connect to the node ahead of its character, which still plays elsewhere.
				/// The node neither owns the character nor knows anything else about it. Answered with
				/// ReservationStatus. Replaces an earlier reservation of the character. Payload: uint64
				/// characterGuid, InstanceId, uint8 gmLevel, uint64 ticketId, NodeKey.
				ReserveCharacter,

				/// Takes ReserveCharacter back. Payload: uint64 characterGuid, uint64 ticketId.
				CancelReservation,

				/// The client waits at the other node: switch it over as soon as the character may go.
				/// The node answers with CharacterTransit and PlayerCharacterLeft (ShardChange), or with
				/// HandOverGivenUp after the given time. Payload: uint64 characterGuid, uint64 ticketId,
				/// uint32 validForMs.
				HandOverCharacter,

				/// The time of a closing shard is up: trades are cancelled, loot rolls are decided, and
				/// nothing of that kind begins any more. Payload: InstanceId.
				EndShard,

				/// From the hub: all workers of the realm, each with a link of its own to this node. Whoever is missing, or has
				/// another link than before, is lost. Payload: uint16 count, count x (uint16 worker, uint64 link, address, uint16
				/// port, NodeKey secret). An empty address stands for the place where the node reached the hub.
				Workers,

				/// From the hub: have what is kept of a character written, by any worker. Answered with KeptWritten. Payload: KeptStay,
				/// uint64 session to write with.
				WriteKept,

				/// From the hub: nobody needs what is kept of a character. Payload: KeptStay.
				ForgetKept,

				/// A worker is done with KeptSaves, whatever became of them. Payload: KeptStay, uint64 session
				/// number they were to be written with.
				KeptSavesDone,

				/// Answer to TeleportRequest of the node: whether there is a place for the character. Only then may the node let it go.
				/// Payload: uint64 characterGuid, uint32 number, uint8 isGranted.
				TeleportAnswer,
			};
		}

		/// Enumerates possible op codes which a world server can send to a realm server, see realm_world_packet.
		namespace world_realm_packet
		{
			enum Type
			{
				/// Tells the realm what the sending world node offers. Payload: uint16-prefixed list of the
				/// map ids it can host, uint32 playerCapacity (players it is meant to carry).
				PropagateMapList = 0x02,

				/// Send when a map instance has been created.
				InstanceCreated = 0x03,
				/// Sent when a map instance has been destroyed.
				InstanceDestroyed = 0x04,

				/// Sent when a player character joined a world instance on a world node.
				PlayerCharacterJoined = 0x05,
				/// Sent when joining of a player character failed.
				PlayerCharacterJoinFailed = 0x06,
				/// Sent when a player character leaves the instance.
				PlayerCharacterLeft = 0x07,
				
				/// A packet which will be forwarded to the game client.
				ProxyPacket = 0x08,

				/// A save, like the four others SaveDone names. All start with uint64 save (rises with every save of the node), uint64
				/// characterGuid.
				CharacterData,

				QuestData,

				/// Asks for a place for a character that is to go to another map, or to another instance of its own. It stays until
				/// TeleportAnswer comes. Payload: uint64 characterGuid, uint32 number (a newer one replaces the question before),
				/// uint32 mapId, 3 x float position, float facing, uint8 landsSafely.
				TeleportRequest,

				CharacterLocationResponse,

				PlayerGroupUpdate,

				/// Batch save inventory items in single transaction.
				SaveInventoryItems,

				/// Delete specific inventory items by slot.
				DeleteInventoryItems,

				/// Sent to persist a new mail whose money and items were escrowed on the world node. Kept like the other saves until
				/// MailDraftResult arrives. Payload: uint64 save, uint64 characterGuid, MailDraft.
				MailDraft,

				/// Sent to take the money out of a mail. Payload: uint64 characterGuid, uint64 mailId.
				MailTakeMoney,

				/// Sent to take an item attachment out of a mail. Payload: uint64 characterGuid, uint64 mailId, uint64 attachmentId.
				MailTakeItem,

				/// Sent to re-attach an item to a mail after a failed delivery. Payload: uint64 mailId, MailAttachment.
				MailRestoreItem,

				/// Answer to a BugReport. Payload: uint64 characterGuid, uint8 result (game::bug_report_result).
				BugReportResult,

				/// Availability of the world-owned subsystems on this node. The full list after logon, the
				/// changed entries afterwards. Payload: uint8 count, count x (uint8 subsystem, uint8 status).
				SubsystemStatus,

				/// The current state of a character's stored (persistent) pets, to be saved. Sent with
				/// every character save and whenever the stored pets change. Payload: uint64
				/// save, uint64 characterGuid, then the pets as WritePersistentPets writes them.
				PetData,

				/// Asks the realm to create a stored pet (granted or tamed) and assign its database id.
				/// Answered with realm_world_packet::PetCreated. Payload: uint64 characterGuid,
				/// PersistentPetData (dbId 0).
				CreatePet,

				/// A shard ordered with CreateShard could not be created. Payload: InstanceId.
				ShardCreateFailed,

				/// Answer to a PlayerCharacterJoin with a ticket: the node has the character and waits for
				/// its client. PlayerCharacterJoined follows once the client has arrived, or
				/// PlayerCharacterLeft if it does not. Payload: packed characterGuid, InstanceId.
				PlayerCharacterPrepared,

				/// Answer to MoveToShard with one of the seamless modes: the character may go now. It
				/// stays until HandOverCharacter. Payload: uint64 characterGuid, InstanceId target.
				ShardMoveReady,

				/// Answer to MoveToShard with SeamlessNow: the character may not go at the moment.
				/// Payload: uint64 characterGuid.
				ShardMoveRefused,

				/// What became of a ReserveCharacter. Payload: uint64 characterGuid, uint64 ticketId,
				/// uint8 status (reservation_status).
				ReservationStatus,

				/// The character stays: it was not allowed to go in time, or the order was taken back.
				/// Payload: uint64 characterGuid, uint64 ticketId.
				HandOverGivenUp,

				/// Sent right before PlayerCharacterLeft (ShardChange). Payload: uint64 characterGuid,
				/// uint32 number of orders for the character (IsCharacterOrder) the node carried out since
				/// HandOverCharacter, game::CharacterTransit.
				CharacterTransit,

				/// To the hub: the link to a worker was given up. Answered with Workers, unless the hub knows already. Payload:
				/// WorkerLinkReport.
				WorkerLinkLost,

				/// To any worker: the saves of a character whose own worker is lost. Answered with KeptSavesDone. Payload: KeptSaves.
				KeptSaves,

				/// To the hub: what was kept of a character is written, as far as that was possible. Payload: KeptStay.
				KeptWritten,

				/// To a hub that has taken the node over, after the map list. In several parts. Payload: NodeReport.
				NodeReport,
			};
		}

		////////////////////////////////////////////////////////////////////////////////
		// Typedefs

		/// How a character gets to another shard.
		namespace shard_move_mode
		{
			enum Type : uint8
			{
				/// An ordinary map transfer, as soon as the character may go.
				LoadingScreen,

				/// Report with ShardMoveReady as soon as the character may go.
				Seamless,

				/// Answer at once with ShardMoveReady or ShardMoveRefused.
				SeamlessNow,

				/// The shard has closed: like Seamless, but whatever the character does is
				/// interrupted. HandOverCharacter then interrupts it as well.
				Forced,

				/// The same with a map transfer.
				ForcedLoadingScreen,

				Count_
			};
		}

		typedef shard_move_mode::Type ShardMoveMode;

		/// What became of the reservation of a character on a world node.
		namespace reservation_status
		{
			enum Type : uint8
			{
				/// The node expects the client.
				Reserved,

				/// The node cannot take the character.
				Refused,

				/// The client is there and waits.
				ClientWaiting,

				/// The client is gone again, or it did not come in time.
				Lost,

				Count_
			};
		}

		typedef reservation_status::Type ReservationStatus;

		/// How the client of a character that joins a world node is connected to it.
		namespace join_mode
		{
			enum Type : uint8
			{
				/// Through the realm.
				Proxied,

				/// It will connect with a ticket. Followed by uint64 ticketId and NodeKey.
				Ticket,

				/// It waits at the node since ReserveCharacter. Followed by uint64 ticketId and
				/// CharacterTransit.
				Adopt,

				Count_
			};
		}

		typedef join_mode::Type JoinMode;

		/// Whether a realm packet concerns one character and changes something about it, so that it
		/// must reach the node that has the character next if the previous one no longer has it.
		/// Each of them starts with the uint64 characterGuid.
		inline bool IsCharacterOrder(const uint16 opCode)
		{
			switch (opCode)
			{
			case realm_world_packet::TeleportRequest:
			case realm_world_packet::PlayerGroupChanged:
			case realm_world_packet::PlayerGuildChanged:
			case realm_world_packet::PlayerGroupLootMethodChanged:
			case realm_world_packet::PetCreated:
			case realm_world_packet::SetGmFlags:
				return true;
			default:
				return false;
			}
		}

		/// Enumerates possible authentication result codes.
		namespace auth_result
		{
			enum Type
			{
				/// Success.
				Success,
				/// This account has been closed and is no longer available for use. Please go to <site>/banned.html for further information.
				FailBanned,
				/// The information you have entered is not valid. Please check the spelling of the account name and password. If you need help in retrieving a lost or stolen password, see <site> for more information.
				FailWrongCredentials,
				/// This account is already logged in. Please check the spelling and try again.
				FailAlreadyOnline,
				/// You have used up your prepaid time for this account. Please purchase more to continue playing.
				FailNoTime,
				/// Could not log in at this time. Please try again later.
				FailDbBusy,
				/// Unable to validate game version. This may be caused by file corruption or interference of another program. Please visit <site> for more information and possible solutions to this issue.
				FailVersionInvalid,
				/// Downloading...
				FailVersionUpdate,
				/// Unable to connect.
				FailInvalidServer,
				/// This account has been temporarily suspended. Please go to <site>/banned.html for further information.
				FailSuspended,
				/// Unable to connect.
				FailNoAccess,
				/// Access to this account has been blocked by parental controls. Your settings may be changed in your account preferences at <site>.
				FailParentControl,
				/// You have applied a lock to your account. You can change your locked status by calling your account lock phone number.
				FailLockedEnforced,
				/// Your trial subscription has expired. Please visit <site> to upgrade your account.
				FailTrialEnded,
				/// Internal error.
				FailInternalError,

				Count_
			};
		}

		typedef auth_result::Type AuthResult;
		
		/// Enumerates possible client localizations.
		enum class AuthLocale
		{
			/// Unused
			Default = 0x00,
			/// French (France)
			frFR = 0x01,
			/// German (Germany)
			deDE = 0x02,
			/// English (Great Britain)
			enGB = 0x03,
			/// English (USA)
			enUS = 0x04,
			/// Italian (Italy)
			itIT = 0x05,
			/// Korean (Korea)
			koKR = 0x06,
			/// Simplified Chinese (China)
			zhCN = 0x07,
			/// Traditional Chinese (Taiwan)
			zhTW = 0x08,
			/// Russian (Russia)
			ruRU = 0x09,
			/// Spanish (Spain)
			esES = 0x0A,
			/// Spanish (Mexico)
			esMX = 0x0B,
			/// Portuguese (Brazil)
			ptBR = 0x0C
		};

		namespace world_left_reason
		{
			enum Type
			{
				/// The player wants to log out and return to the character screen.
				Logout,

				/// The player was teleported away and thus needs to be transferred to another world instance.
				Teleport,

				/// The player disconnected, or the world node threw it out. Ends the login.
				Disconnect,

				/// The client's own connection to the world node is gone or was never made. The login goes
				/// on in character selection.
				ConnectionLost,

				/// The character was handed over to another shard whose node its client waits at.
				ShardChange,

				/// Unknown reason (placeholder for more reasons...)
				Unknown
			};
		}

		typedef world_left_reason::Type WorldLeftReason;

		/// Enumerates why a server terminated an account's session.
		///
		/// Shared by three links -- login->realm, login->client and realm->client -- so it lives
		/// here rather than in either protocol's own opcode list, the same way world_left_reason
		/// is shared by the realm<->world link. Values are wire values: append, never renumber.
		namespace session_kick_reason
		{
			enum Type
			{
				/// The account was signed in from somewhere else and this session was displaced.
				LoggedInElsewhere = 0,

				/// The account was banned or suspended while this session was live.
				AccountBanned = 1,

				/// The realm is shutting down (scheduled shutdown reached zero).
				RealmShutdown = 2,

				/// The account was deleted for good.
				AccountDeleted = 3,

				/// An administrator changed a character of the account. The player can log in again right away.
				CharacterChanged = 4,

				/// Counter constant. Receivers validate against this rather than against the last
				/// named reason, so adding one does not mean remembering to widen four bounds
				/// checks spread across three tiers.
				Count_
			};
		}

		typedef session_kick_reason::Type SessionKickReason;

		/// Coarse realm population shown to every player in the realm list. The login server
		/// derives it from the realm's connected player count, so the exact count never has to
		/// leave the server for regular accounts.
		namespace realm_population
		{
			enum Type
			{
				Low = 0,
				Medium = 1,
				High = 2,
				Full = 3,

				/// Counter constant: receivers clamp anything at or above it to Full.
				Count_
			};
		}

		typedef realm_population::Type RealmPopulation;

		/// Sent in a realm list entry's player count field to accounts that may not see it.
		constexpr uint32 HiddenRealmPlayerCount = 0xFFFFFFFF;

		/// Maps a realm's connected player count to the population band shown in the realm list,
		/// relative to the realm's capacity: below 25 % Low, below 60 % Medium, below 90 % High,
		/// otherwise Full. A capacity of 0 always reads as Full.
		inline RealmPopulation GetRealmPopulation(const uint32 playerCount, const uint32 capacity)
		{
			const uint64 load = static_cast<uint64>(playerCount) * 100;
			const uint64 cap = capacity;
			if (load < cap * 25)
			{
				return realm_population::Low;
			}
			if (load < cap * 60)
			{
				return realm_population::Medium;
			}
			if (load < cap * 90)
			{
				return realm_population::High;
			}
			return realm_population::Full;
		}

		inline io::Reader& operator>>(io::Reader& reader, AuthLocale& out_locale)
		{
			uint32 val = 0;
			if ((reader >> io::read<uint32>(val)))
			{
				switch (val)
				{
				case 0x66724652: out_locale = AuthLocale::frFR; break;
				case 0x64654445: out_locale = AuthLocale::deDE; break;
				case 0x656e4742: out_locale = AuthLocale::enGB; break;
				case 0x656e5553: out_locale = AuthLocale::enUS; break;
				case 0x69744954: out_locale = AuthLocale::itIT; break;
				case 0x6b6f4b52: out_locale = AuthLocale::koKR; break;
				case 0x7a68434e: out_locale = AuthLocale::zhCN; break;
				case 0x7a685457: out_locale = AuthLocale::zhTW; break;
				case 0x72755255: out_locale = AuthLocale::ruRU; break;
				case 0x65734553: out_locale = AuthLocale::esES; break;
				case 0x65734d58: out_locale = AuthLocale::esMX; break;
				case 0x70744252: out_locale = AuthLocale::ptBR; break;
				default:
					reader.setFailure();
					break;
				}
			}

			return reader;
		}

		/// Enumerate possible account flags.
		namespace account_flags
		{
			enum Type
			{
				/// Player account has game master rights.
				GameMaster	= 0x000001,
				/// Account has administrative rights.
				Admin		= 0x000002,
				/// Account has developer rights.
				Developer	= 0x000004,
				/// Player account is a trial account.
				Trial		= 0x000008,
			};
		}

		typedef account_flags::Type AccountFlags;

		namespace realm_flags
		{
			enum Type
			{
				None			= 0x00,
				Invalid			= 0x01,
				Offline			= 0x02,
				SpecifyBuild	= 0x04,		// Client will show realm version in realm list screen: "Realmname (major.minor.patch.build)"
				NewPlayers		= 0x20,
				Recommended		= 0x40,
				Full			= 0x80
			};
		}

		typedef realm_flags::Type RealmFlags;

		struct RealmEntry
		{
			std::string name;
			std::string address;
			uint16 port;
			uint32 icon;
			RealmFlags flags;

			explicit RealmEntry()
				: name("UNNAMED")
				, address("127.0.0.1")
				, port(8127)
				, icon(0)
				, flags(realm_flags::None)
			{
			}

			RealmEntry(const RealmEntry &Other)
				: name(Other.name)
				, address(Other.address)
				, port(Other.port)
				, icon(Other.icon)
				, flags(Other.flags)
			{
			}

			RealmEntry &operator=(const RealmEntry &Other)
			{
				name = Other.name;
				address = Other.address;
				port = Other.port;
				icon = Other.icon;
				flags = Other.flags;
				return *this;
			}
		};
	}
}
